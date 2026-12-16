[CmdletBinding(SupportsShouldProcess=$true)]
param(
    [Parameter(Mandatory)][string]$Workspace,
    [switch]$RunNext,
    [string]$Project,
    [string]$AdapterPath,
    [string]$AdapterSha256,
    [string]$JcmdPath,
    [string]$JcmdSha256,
    [ValidateRange(60,1800)][int]$TimeoutSeconds=900,
    [ValidateSet('Cold','Seeded')][string]$CacheMode='Cold',
    [string]$CacheSourceAttempt
)
$ErrorActionPreference='Stop'
$root='D:\WitherDev\Audit\Wither-Java-Parity-Private'
$ws=[IO.Path]::GetFullPath($Workspace)
if($env:COMPUTERNAME -ine 'DASHA' -or
   !$ws.StartsWith($root+'\',[StringComparison]::OrdinalIgnoreCase)){
    throw 'Only the dedicated DashPC audit workspace may run real game QA.'
}
function Assert-Plain([string]$name, [switch]$File){
    $p=[IO.Path]::GetFullPath($name)
    if(!$p.StartsWith($root+'\',[StringComparison]::OrdinalIgnoreCase)){throw "Outside audit scope: $p"}
    $current=Get-Item -LiteralPath $p -Force
    if(($File -and $current.PSIsContainer) -or (!$File -and !$current.PSIsContainer)){throw 'Invalid target type'}
    do {
        if(($current.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0){throw 'Redirected audit path'}
        $up=[IO.Path]::GetDirectoryName($current.FullName)
        if(!$up){break}
        $current=Get-Item -LiteralPath $up -Force
    } while($current)
    return $p
}
$null=Assert-Plain $ws
$manifest=Assert-Plain (Join-Path $ws 'manifest.json') -File
if((Get-Item -LiteralPath $manifest).Length -gt 4mb){throw 'Manifest budget exceeded'}
$fixtures=Assert-Plain (Join-Path $ws 'archives')
$ledger=Join-Path $ws 'attempts.jsonl'
$lockPath=Join-Path $ws 'one-real-pack.lock'
foreach($p in $ledger,$lockPath){if(Test-Path -LiteralPath $p){$null=Assert-Plain $p -File}}
$items=Get-Content -LiteralPath $manifest -Raw|ConvertFrom-Json
if($items.schema -ne 1 -or !$items.packs -or @($items.packs).Count -gt 5000){throw 'Invalid fixture manifest'}

$excludedRuns=@{}
$reviewPath=Join-Path $ws 'strict-review-exclusions.json'
if(Test-Path -LiteralPath $reviewPath){
    $null=Assert-Plain $reviewPath -File
    if((Get-Item -LiteralPath $reviewPath).Length -gt 64kb){throw 'Strict review budget exceeded'}
    $decision=Get-Content -LiteralPath $reviewPath -Raw|ConvertFrom-Json
    if($decision.schema -ne 1){throw 'Invalid strict review schema'}
    foreach($item in $decision.exclusions){
        if($item.attempt -notmatch '\A[0-9a-f]{32}\z' -or $item.menuProof -notmatch '\A[0-9a-f]{64}\z' -or
           !$item.reason -or $excludedRuns.ContainsKey($item.attempt)){throw 'Invalid strict exclusion record'}
        $excludedRuns[$item.attempt]=$item
    }
}
function Read-RunHistory(){
    if(!(Test-Path -LiteralPath $ledger)){return}
    if((Get-Item -LiteralPath $ledger).Length -gt 64mb){throw 'Ledger exceeds audit limits'}
    $lineNumber=0
    foreach($line in Get-Content -LiteralPath $ledger){
        $lineNumber++
        if([string]::IsNullOrWhiteSpace($line)){continue}
        try{
            $row=$line|ConvertFrom-Json -ErrorAction Stop
            if($row.schema -ne 1 -or !$row.attempt -or !$row.project -or !$row.result){throw 'Invalid object'}
            if($row.result -ceq 'pass' -and $excludedRuns.ContainsKey($row.attempt)){
                $review=$excludedRuns[$row.attempt]
                if($row.proof.menuProof -cne $review.menuProof){throw 'Reviewed proof digest mismatch'}
                $row.result='excluded'
                $row | Add-Member -NotePropertyName exclusionReason -NotePropertyValue ([string]$review.reason)
            }
            Write-Output $row
        } catch {throw "Ledger row $lineNumber is invalid; recover from the local trace before resuming."}
    }
}
function Append-Row($row){
    $utf=[Text.UTF8Encoding]::new($false)
    $bytes=$utf.GetBytes(($row|ConvertTo-Json -Depth 6 -Compress)+[Environment]::NewLine)
    $handle=[IO.File]::Open($ledger,[IO.FileMode]::Append,[IO.FileAccess]::Write,[IO.FileShare]::Read)
    try{$handle.Write($bytes,0,$bytes.Length);$handle.Flush($true)} finally{$handle.Dispose()}
}
function Checked-Trace([string]$file,[string]$nonce,[string]$sha,[string]$exeSha){
    $plain=Assert-Plain $file -File
    if((Get-Item -LiteralPath $plain).Length -gt 256kb){throw 'Proof file exceeds budget'}
    $t=Get-Content -LiteralPath $plain -Raw|ConvertFrom-Json
    if($t.schema -ne 1 -or $t.run -cne $nonce -or $t.archiveSha256 -ine $sha -or $t.adapterSha256 -ine $exeSha){
        throw 'Proof identity invalid'
    }
    $events=@($t.events)
    if($events.Count -ne 5 -or $t.loaderPrompts -ne 0 -or $t.playClicks -ne 1 -or !$t.ownedGameClosed){throw 'Incomplete or invalid proof'}
    $names=@('qt-library-real-drop','catalog-committed','qt-primary-play-click','java-game-spawned','main-menu-confirmed')
    $prior=-1
    for($i=0;$i -lt $names.Count;++$i){
        $e=$events[$i]
        $ms=0L
        if($e.type -cne $names[$i] -or ![long]::TryParse([string]$e.millis,[ref]$ms) -or $ms -le $prior){throw "Invalid proof step $i"}
        $prior=$ms
    }
    $cat=$events[1];$click=$events[2];$spawn=$events[3];$menu=$events[4]
    $id=[guid]::Empty
    if(![guid]::TryParse([string]$cat.pack,[ref]$id) -or $id -eq [guid]::Empty -or $click.pack -cne $cat.pack -or
       $spawn.pack -cne $cat.pack -or $menu.pack -cne $cat.pack -or $spawn.javaPid -le 0 -or
       $menu.javaPid -ne $spawn.javaPid -or $menu.method -cnotin @('mapped-TitleScreen-render','exact-game-owned-title-screen-event') -or
       $menu.proofSha256 -notmatch '\A[a-fA-F0-9]{64}\z' -or $cat.minecraft -notmatch '\A[0-9A-Za-z.+_-]{1,60}\z' -or
       $cat.loader -cnotin @('Vanilla','Forge','NeoForge','Fabric','Quilt') -or $cat.build -notmatch '\A[0-9A-Za-z.+_-]{0,60}\z'){
        throw 'Game menu/pack agreement invalid'
    }
    return @{minecraft=$cat.minecraft;loader=$cat.loader;build=$cat.build;pack=$cat.pack;menuProof=$menu.proofSha256;menuMethod=$menu.method}
}
function Stats($history){
    $confirmed=@($history|Where-Object result -eq 'pass')
    $sha=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $ids=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    foreach($row in $confirmed){
        if($sha.Contains($row.archiveSha256) -or $ids.Contains($row.project)){continue}
        $null=$sha.Add($row.archiveSha256);$null=$ids.Add($row.project)
    }
    [pscustomobject]@{StrictPassed=$ids.Count;Target=500;Attempts=@($history|Where-Object result -ne 'started').Count}
}
function Minor-Cohort([string]$version) {
    $m=[regex]::Match($version,'\A(1\.[0-9]{1,3})(?:\.[0-9]{1,3})?\z')
    if($m.Success){return $m.Groups[1].Value}
    return ''
}
function Archive-MinorCohort([string]$path,[string]$provider) {
    # Caller already matched exact archive SHA-256 against the reviewed-original corpus.
    $entry=if($provider -eq 'modrinth'){'modrinth.index.json'}elseif($provider -eq 'curseforge'){'manifest.json'}else{return ''}
    try {
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $zip=[IO.Compression.ZipFile]::OpenRead($path)
        try {
            $picked=@($zip.Entries | Where-Object FullName -CEQ $entry)
            if($picked.Count -ne 1 -or $picked[0].Length -gt 8MB){return ''}
            $stream=$picked[0].Open()
            try {
                $read=[IO.StreamReader]::new($stream,[Text.UTF8Encoding]::new($false,$true),$true,16384,$true)
                try {
                    $chars=[char[]]::new(8192);$body=[Text.StringBuilder]::new()
                    while(($n=$read.Read($chars,0,$chars.Length)) -gt 0){
                        if($body.Length+$n -gt 8MB){return ''}
                        $null=$body.Append($chars,0,$n)
                    }
                    $meta=$body.ToString()|ConvertFrom-Json -Depth 40
                } finally {$read.Dispose()}
            } finally {$stream.Dispose()}
        } finally {$zip.Dispose()}
        if($provider -eq 'modrinth' -and $meta.formatVersion -eq 1 -and $meta.game -ceq 'minecraft'){
            return Minor-Cohort ([string]$meta.dependencies.minecraft)
        }
        if($provider -eq 'curseforge' -and $meta.manifestType -ceq 'minecraftModpack' -and $meta.manifestVersion -eq 1){
            return Minor-Cohort ([string]$meta.minecraft.version)
        }
    } catch { return '' }
    return ''
}
if(!$RunNext){Stats @(Read-RunHistory);return}
if(!$AdapterPath -or $AdapterSha256 -notmatch '\A[a-fA-F0-9]{64}\z'){throw 'Exact reviewed QA driver and SHA-256 required'}
$adapter=Assert-Plain $AdapterPath -File
if((Get-FileHash -LiteralPath $adapter -Algorithm SHA256).Hash -ine $AdapterSha256){throw 'QA driver digest mismatch'}
if(!$JcmdPath -or $JcmdSha256 -notmatch '\A[a-fA-F0-9]{64}\z'){throw 'Exact reviewed JDK jcmd and SHA-256 required'}
$jcmd=[IO.Path]::GetFullPath($JcmdPath)
$jinfo=Get-Item -LiteralPath $jcmd -Force
if($jinfo.PSIsContainer -or $jinfo.Name -ine 'jcmd.exe' -or ($jinfo.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
   (Get-FileHash -LiteralPath $jcmd -Algorithm SHA256).Hash -ine $JcmdSha256){throw 'Reviewed jcmd mismatch'}
if(!(Test-Path -LiteralPath "$ws\ALLOW-OWNED-REAL-PACK-QA.txt" -PathType Leaf)){throw 'No explicit audit workspace mark'}
$null=Assert-Plain "$ws\ALLOW-OWNED-REAL-PACK-QA.txt" -File
$lock=[IO.File]::Open($lockPath,[IO.FileMode]::OpenOrCreate,[IO.FileAccess]::ReadWrite,[IO.FileShare]::None)
try{
    $history=@(Read-RunHistory)
    $totals=Stats $history
    if($totals.StrictPassed -ge $totals.Target){$totals;return}
    $passed=@($history|Where-Object result -eq 'pass')
    $attempted=@($history|Where-Object {$_.adapterSha256 -ieq $AdapterSha256})
    $candidate=$null
    foreach($row in $items.packs){
        if($row.project -notmatch '\A[a-z0-9][a-z0-9:_.-]{2,100}\z' -or $row.provider -notin @('modrinth','curseforge','author') -or
           $row.providerProjectId -notmatch '\A[A-Za-z0-9_-]{1,80}\z' -or $row.archiveSha256 -notmatch '\A[a-fA-F0-9]{64}\z' -or
           $row.file -notmatch '\A[A-Za-z0-9 .()+_-]{1,200}\.(?:zip|mrpack)\z' -or !$row.verifiedOriginal){
            throw 'Manifest contains malformed or non-reviewed fixture'
        }
        if($Project -and $row.project -ine $Project){continue}
        if(@($passed|Where-Object {$_.project -ieq $row.project -or $_.archiveSha256 -ieq $row.archiveSha256 -or
            ($_.provider -ieq $row.provider -and $_.providerProjectId -ieq $row.providerProjectId)}).Count){continue}
        if(!$Project -and @($attempted|Where-Object project -eq $row.project).Count){continue}
        $candidate=$row;break
    }
    if(!$candidate){$totals;return}
    if(@(Get-Process -Name java,javaw,Wither,obs64,ffmpeg,ninja,cmake -ErrorAction SilentlyContinue).Count){throw 'DashPC is busy'}
    $fixture=Assert-Plain (Join-Path $fixtures $candidate.file) -File
    $sha=(Get-FileHash -LiteralPath $fixture -Algorithm SHA256).Hash
    if($sha -ine $candidate.archiveSha256){throw 'Original archive digest mismatch'}
    if(!$PSCmdlet.ShouldProcess($candidate.project,'Run one owned isolated real-pack QA attempt')){return}
    $nonce=[guid]::NewGuid().ToString('N');$isolate=Join-Path $ws "case-$nonce"
    $null=New-Item -ItemType Directory -Path $isolate
    $profile=Join-Path $isolate 'portable';$null=New-Item -ItemType Directory -Path $profile
    $cache=[pscustomobject]@{cacheMode='Cold';cacheFiles=0;cacheBytes=0;cacheSourceAttempt=''}
    $ordinal=[int]$totals.StrictPassed+1
    if($CacheMode -ceq 'Seeded' -and $ordinal -gt 1 -and $ordinal % 10 -ne 0){
        $minor=Archive-MinorCohort $fixture ([string]$candidate.provider)
        if($minor -and @($passed|Where-Object {(Minor-Cohort ([string]$_.proof.minecraft)) -ceq $minor}).Count){
            $helper=Assert-Plain (Join-Path $root 'mojang-qa-cache-seed-draft\Initialize-OwnedQaMojangCache.ps1') -File
            if((Get-Item -LiteralPath $helper).Length -gt 64KB){throw 'Unbounded QA helper'}
            if((Get-FileHash -LiteralPath $helper -Algorithm SHA256).Hash -cne 'F917B4DCB2AE4B84F747867A3FC1070BC1371F19A5E1995CC25AAD2912704C25'){throw 'QA seeder digest mismatch'}
            $cache=& $helper -Workspace $ws -TargetAttempt $nonce -Ordinal $ordinal -Mode Seeded -CompletedSourceAttempt $CacheSourceAttempt
            if($cache.cacheMode -cne 'Seeded' -or $cache.cacheFiles -le 0 -or $cache.cacheSourceAttempt -cne $CacheSourceAttempt){
                throw 'QA helper did not produce the expected seed provenance'
            }
        }
    }
    $base=[ordered]@{schema=1;attempt=$nonce;project=$candidate.project;provider=$candidate.provider;providerProjectId=$candidate.providerProjectId;archiveSha256=$sha;adapterSha256=$AdapterSha256}
    foreach($k in 'cacheMode','cacheFiles','cacheBytes','cacheSourceAttempt'){$base[$k]=$cache.$k}
    $start=[ordered]@{};foreach($k in $base.Keys){$start[$k]=$base[$k]};$start.result='started';$start.time=[DateTimeOffset]::UtcNow.ToString('o');Append-Row $start
    $last=[ordered]@{};foreach($k in $base.Keys){$last[$k]=$base[$k]}
    try{
        $t=Join-Path $isolate 'proof.json'
        $psi=[Diagnostics.ProcessStartInfo]::new($adapter)
        $psi.UseShellExecute=$false
        $psi.WorkingDirectory=Split-Path $adapter -Parent
        foreach($key in @($psi.Environment.Keys)){if($key -match 'TOKEN|SECRET|PASSWORD|COOKIE|AUTH|WITHER_OWNED_REAL_CLIENT_TEST'){$null=$psi.Environment.Remove($key)}}
        $psi.Environment['WITHER_OWNED_REAL_PACK_QA']='1'
        $null=$psi.Environment.Remove('WITHER_QA_SEEDED_CACHE_RUN')
        if($cache.cacheMode -ceq 'Seeded'){$psi.Environment['WITHER_QA_SEEDED_CACHE_RUN']=$nonce}
        $psi.Environment['WITHER_QA_JCMD_FILE']=$jcmd
        $psi.Environment['WITHER_QA_JCMD_SHA256']=$JcmdSha256
        foreach($arg in @('--owned-real-pack-qa','--portable-data',$profile,'--qa-archive',$fixture,'--qa-archive-sha256',$sha,'--qa-run-id',$nonce,'--qa-proof',$t)){
            $psi.ArgumentList.Add($arg)
        }
        $p=[Diagnostics.Process]::Start($psi)
        try{
            if(!$p.WaitForExit($TimeoutSeconds*1000)){
                if(!$p.HasExited){$p.Kill();$null=$p.WaitForExit(5000)}
                throw 'Timeout; killed only the QA driver. Recheck for a surviving owned game before any retry.'
            }
            if($p.ExitCode -ne 0){throw "QA driver refused or failed ($($p.ExitCode))"}
        } finally {$p.Dispose()}
        $last.proof=Checked-Trace $t $nonce $sha $AdapterSha256
        $last.result='pass'
    } catch {
        $last.result='failed'
        $last.reason=$_.Exception.Message
        throw
    } finally {$last.time=[DateTimeOffset]::UtcNow.ToString('o');Append-Row $last}
    Stats @(Read-RunHistory)
} finally {$lock.Dispose()}