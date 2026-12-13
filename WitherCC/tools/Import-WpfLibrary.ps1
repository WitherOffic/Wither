#requires -Version 7.4
[CmdletBinding(DefaultParameterSetName='Inspect')]
param(
    [Parameter(Mandatory)][string]$SourceHome,
    [Parameter(Mandatory,ParameterSetName='Copy')][switch]$Copy,
    [Parameter(Mandatory,ParameterSetName='Copy')][string]$Destination,
    [Parameter(ParameterSetName='Copy')][guid[]]$InstanceId,
    [Parameter(ParameterSetName='Copy')][switch]$All
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if(!$IsWindows){throw 'Use PowerShell 7.4+ on Windows.'}
if($Copy -and ([bool]$All -eq [bool]$InstanceId)){throw 'Choose exactly one of -All or -InstanceId for a copy.'}

function Full([string]$path) {
    $out=[IO.Path]::TrimEndingDirectorySeparator($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($path))
    if($out -notmatch '\A[A-Za-z]:\\'){throw 'Only local Windows paths are supported.'}
    $out
}
function Test-Inside([string]$path,[string]$base) {
    $path.StartsWith($base+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)
}
function Assert-Plain([string]$path) {
    $item=$path
    while($item) {
        $info=Get-Item -LiteralPath $item -Force -ErrorAction SilentlyContinue
        if($info -and ($info.Attributes -band [IO.FileAttributes]::ReparsePoint)){
            throw "Links and junctions are not copied: $item"
        }
        $item=[IO.Path]::GetDirectoryName($item)
    }
}
function SafeName([string]$name) {
    $name -notin '','.', '..' -and !$name.EndsWith(' ') -and !$name.EndsWith('.') -and
    $name -notmatch '[\p{Cc}\p{Cf}<>:"/\\|?*]' -and
    $name.Split('.')[0].TrimEnd() -notmatch '\A(?:CON|PRN|AUX|NUL|CONIN\$|CONOUT\$|(?:COM|LPT)[1-9¹²³])\z'
}
function Path-Child([string]$base,[string]$relative) {
    $p=[IO.Path]::GetFullPath([IO.Path]::Combine($base,$relative))
    if(!(Test-Inside $p $base)){throw 'A path is outside the selected folder.'}
    $p
}
function Read-Json([string]$path,[long]$max=8MB) {
    Assert-Plain $path
    $f=Get-Item -LiteralPath $path
    if($f.PSIsContainer -or $f.Length -lt 2 -or $f.Length -gt $max){throw "Invalid JSON size: $path"}
    ConvertFrom-Json -InputObject ([IO.File]::ReadAllText($path)) -AsHashtable -Depth 40 -NoEnumerate
}
function Hash([string]$path) {(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash}
function Set-NewJson([string]$path,$object) {
    $data=[Text.UTF8Encoding]::new($false).GetBytes((ConvertTo-Json -InputObject $object -Depth 36 -Compress))
    if($data.Length -gt 8MB){throw 'The new catalogue exceeds its size limit.'}
    $file=[IO.File]::Open($path,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
    try { $file.Write($data); $file.Flush($true) } finally { $file.Dispose() }
}
$sourceRoot=Full $SourceHome
$index=Path-Child $sourceRoot 'data\game\instances.json'
$oldInstances=Path-Child $sourceRoot 'data\game\instances'
Assert-Plain $index
$indexSha=Hash $index
$oldRows=Read-Json $index
if($oldRows -isnot [array] -or $oldRows.Count -gt 5000){throw 'Expected a WPF instance array.'}
$ids=[Collections.Generic.HashSet[guid]]::new()
$folders=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
$rows=@(foreach($row in $oldRows){
    if($row -isnot [Collections.IDictionary]){throw 'Invalid entry in the WPF catalogue.'}
    $guid=[guid]::Empty
    if(![guid]::TryParse([string]$row['Id'],[ref]$guid) -or $guid -eq [guid]::Empty -or !$ids.Add($guid)){
        throw 'Missing or duplicate WPF instance ID.'
    }
    $folder=if($null -eq $row['Folder']){$guid.ToString('N')}else{[string]$row['Folder']}
    if($folder.Length -gt 90 -or !(SafeName $folder) -or !$folders.Add($folder)){throw 'Unsafe or duplicate WPF instance folder.'}
    $slot=Path-Child $oldInstances $folder
    $game=Path-Child $slot 'game'
    $title=([string]$row['Name']).Trim()
    $minecraft=[string]$row['Minecraft']
    $loader=[string]$row['Loader']
    $build=[string]$row['LoaderVersion']
    $memory=if($row['MemoryMiB'] -is [long] -or $row['MemoryMiB'] -is [int]){[int][Math]::Clamp([long]$row['MemoryMiB'],512,32768)}else{2048}
    $memory=$memory-($memory%512)
    $state='Ready'
    try {
        Assert-Plain $game
        if([IO.File]::Exists((Path-Child $slot 'package-transaction.json'))){$state='WPF update pending'}
        $pkg=Path-Child $slot 'package.json'
        if([IO.File]::Exists($pkg)){
            $package=Read-Json $pkg 128KB
            if($package -isnot [Collections.IDictionary] -or $package['Current'] -isnot [Collections.IDictionary]){
                throw 'Invalid package state.'
            }
            if($loader -cne 'Vanilla' -and $null -ne $package['Current']['Build']){$build=[string]$package['Current']['Build']}
        }
        if(![IO.Directory]::Exists($game)){$state='Game folder absent'}
    } catch { $state='Unsafe or unreadable source' }
    if($loader -cnotin 'Vanilla','Forge','Fabric','NeoForge'){$state='Unsupported loader'}
    if(!$title -or $title.Length -gt 84 -or $title -match '[\p{Cc}\p{Cf}]' -or
       $minecraft -notmatch '\A[0-9][A-Za-z0-9.+_-]{0,59}\z' -or
       ($loader -cne 'Vanilla' -and $build -notmatch '\A[0-9][A-Za-z0-9.+_-]{0,59}\z')){$state='Invalid metadata'}
    [pscustomobject]@{
        Id=$guid; Name=$title; Minecraft=$minecraft; Loader=$loader
        LoaderVersion=$(if($loader -ceq 'Vanilla'){''}else{$build})
        MemoryMiB=$memory; Source=$game; Status=$state
    }
})
if(!$Copy){$rows;return}
$target=Full $Destination
if([IO.Path]::GetFileName($target) -ine 'WitherCCData' -or $target -ieq $sourceRoot -or
   (Test-Inside $target (Path-Child $sourceRoot 'data')) -or (Test-Inside $sourceRoot $target)){
    throw 'Select the WitherCCData folder, not the legacy data directory.'
}
$selected=@(if($All){$rows}else{foreach($id in ($InstanceId|Select-Object -Unique)){
    $wanted=@($rows|Where-Object Id -eq $id)
    if($wanted.Count -ne 1){throw "Unknown WPF instance: $id"}
    $wanted[0]
}})
if(!$selected.Count){throw 'No matching WPF instance to copy.'}
if(!$All -and @($selected | Where-Object Status -ne 'Ready').Count){throw 'The selected WPF instance is not ready to copy.'}
$notReady=@($selected | Where-Object Status -ne 'Ready')
$selected=@($selected | Where-Object Status -eq 'Ready')
foreach($r in $notReady){[pscustomobject]@{Id=$r.Id;Name=$r.Name;Status=$r.Status;Files=0;Bytes=0}}
if(!$selected.Count){return}

$gameFolders=@('mods','config','defaultconfigs','resourcepacks','shaderpacks','texturepacks','kubejs','scripts','crafttweaker',
 'groovy','datapacks','global_packs','globalpacks','global_data','global_resources','openloader','paxi','configureddefaults',
 'moonlight-global-datapacks','patchouli_books','structures','schematics','coremods','tacz','saves','screenshots')
$settingsFiles=@('options.txt','optionsshaders.txt','servers.dat','servers.dat_old')
function Skip([string]$name,[int]$depth) {
    $name -match '\A(?:session\.lock|\.git|\.env(?:\..*)?|\.index|\.wither.*|logs|crash-reports|webcache|cache|accounts?(?:\..*)?|launcher_(?:accounts|profiles)\.json|(?:oauth|tokens?|credentials?|passwords?|secrets?)(?:\..*)?)\z' -or
    $name -match '\.(?:pem|pfx|p12|key|exe|dll|msi|lnk|url|ps1|bat|cmd|sh)\z'
}
function Inventory([string]$game) {
    Assert-Plain $game
    $stack=[Collections.Generic.Stack[string]]::new()
    $stack.Push($game)
    $count=0
    $keys=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    while($stack.Count) {
        $dir=$stack.Pop()
        Assert-Plain $dir
        foreach($f in Get-ChildItem -LiteralPath $dir -Force){
            $rel=[IO.Path]::GetRelativePath($game,$f.FullName)
            $parts=$rel.Split('\')
            if($parts.Length -eq 1 -and ($f.PSIsContainer ? $f.Name -notin $gameFolders : $f.Name -notin $settingsFiles)){continue}
            if(Skip $f.Name $parts.Length){continue}
            if(++$count -gt 100000 -or $parts.Length -gt 32 -or $rel.Length -gt 800 -or !(SafeName $f.Name) -or
               ($f.Attributes -band [IO.FileAttributes]::ReparsePoint) -or !$keys.Add($rel.Normalize())){
                throw "Unsafe content in the selected WPF instance: $rel"
            }
            if($f.PSIsContainer){
                $stack.Push($f.FullName)
                [pscustomobject]@{Path=$rel;Dir=$true;Size=0;Written=0}
            } else {
                if($f.Name -ieq 'level.dat' -and $parts.Length -eq 3 -and $parts[0] -ieq 'saves'){
                    $session=Join-Path $f.DirectoryName 'session.lock'
                    Assert-Plain $session
                    if([IO.File]::Exists($session)){
                        $probe=[IO.File]::Open($session,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::None)
                        $probe.Dispose()
                    }
                }
                [pscustomobject]@{Path=$rel;Dir=$false;Size=[long]$f.Length;Written=$f.LastWriteTimeUtc.Ticks}
            }
        }
    }
}
function Lock([string]$path) {
    Assert-Plain $path
    if([IO.File]::Exists($path)){throw 'Close the C++ launcher, and retry after any ongoing catalogue change.'}
    [IO.FileStream]::new($path,[IO.FileMode]::CreateNew,[IO.FileAccess]::ReadWrite,[IO.FileShare]::None,4096,[IO.FileOptions]::DeleteOnClose)
}
Assert-Plain $target
[IO.Directory]::CreateDirectory($target) | Out-Null
$catalog=Path-Child $target 'pack-catalog.json'
$instances=Path-Child $target 'instances'
$queue=[Collections.Generic.List[object]]::new()
$moved=[Collections.Generic.List[object]]::new()
$windowLock=$null; $catalogLock=$null; $stage=$null; $published=$false
try {
    $windowLock=Lock (Path-Child $target '.wither-launcher-window.lock')
    $catalogLock=Lock ($catalog+'.lock')
    Assert-Plain $instances
    [IO.Directory]::CreateDirectory($instances) | Out-Null
    $existing=[Collections.Generic.List[object]]::new()
    $targetIds=[Collections.Generic.HashSet[guid]]::new()
    $names=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $previous=''
    if([IO.File]::Exists($catalog)){
        Assert-Plain $catalog
        $previous=Hash $catalog
        $json=Read-Json $catalog
        if($json -isnot [Collections.IDictionary] -or $json['version'] -ne 1 -or $json['packs'] -isnot [array]){
            throw 'The target catalogue is not a valid Wither catalogue. No records will be replaced.'
        }
        foreach($row in $json['packs']){
            $id=[guid]::Empty
            if($row -isnot [Collections.IDictionary] -or ![guid]::TryParse([string]$row['Id'],[ref]$id) -or
               $id -eq [guid]::Empty -or !$targetIds.Add($id) -or !([string]$row['Name']).Trim() -or
               !([string]$row['Minecraft']).Trim() -or !([string]$row['Loader']).Trim()){
                throw 'The target catalogue has an invalid entry. No records will be replaced.'
            }
            $existing.Add($row)
            $null=$names.Add(([string]$row['Name']).Normalize())
        }
    }
    $stage=Path-Child $instances ('.withercc-migrate-'+[Guid]::NewGuid().ToString('N'))
    [IO.Directory]::CreateDirectory($stage)|Out-Null
    foreach($row in $selected){
        if($targetIds.Contains($row.Id)){
            [pscustomobject]@{Id=$row.Id;Name=$row.Name;Status='Already present';Files=0;Bytes=0}
            continue
        }
        if($existing.Count -ge 5000){throw 'The target catalogue would exceed 5000 packs.'}
        $id=$row.Id.ToString('D')
        $final=Path-Child $instances $id
        if([IO.Directory]::Exists($final) -or [IO.File]::Exists($final)){throw "Unregistered target directory exists for $id."}
        $pending=Path-Child $stage $id
        $destGame=Path-Child $pending 'game'
        [IO.Directory]::CreateDirectory($destGame)|Out-Null
        $snapshot=@(Inventory $row.Source | Sort-Object -Property Path)
        $total=0L
        foreach($f in $snapshot){$total+=$f.Size; if($total -gt 64GB){throw 'The selected pack exceeds 64 GiB.'}}
        if([IO.DriveInfo]::new([IO.Path]::GetPathRoot($target)).AvailableFreeSpace -lt $total+16MB){throw 'Not enough free space.'}
        $digests=@{}
        foreach($f in $snapshot){
            $write=Path-Child $destGame $f.Path
            if($f.Dir){[IO.Directory]::CreateDirectory($write)|Out-Null;continue}
            $read=Path-Child $row.Source $f.Path
            Assert-Plain $read
            [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($write))|Out-Null
            $source=[IO.File]::Open($read,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
            try {
                if($source.Length -ne $f.Size){throw 'WPF source changed; close WPF and retry.'}
                $dest=[IO.File]::Open($write,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
                try {$source.CopyTo($dest); $dest.Flush($true)} finally {$dest.Dispose()}
                $source.Position=0
                $digests.Add($f.Path,[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($source)))
            } finally {$source.Dispose()}
            if((Hash $write) -cne $digests[$f.Path]){throw 'A copied file does not match the WPF source.'}
        }
        $after=@(Inventory $row.Source | Sort-Object -Property Path)
        if($snapshot.Count -ne $after.Count){throw 'WPF source changed; close WPF and retry.'}
        for($i=0;$i -lt $snapshot.Count;$i++){
            $pre=$snapshot[$i]; $post=$after[$i]
            if($pre.Path -cne $post.Path -or $pre.Dir -ne $post.Dir -or $pre.Size -ne $post.Size -or $pre.Written -ne $post.Written -or
               (!$post.Dir -and (Hash (Path-Child $row.Source $post.Path)) -cne $digests[$post.Path])){
                throw 'WPF source changed; close WPF and retry.'
            }
        }
        $name=$row.Name
        for($n=2;!$names.Add($name.Normalize());$n++){
            $suffix=" (WPF $n)"
            $name=$row.Name.Substring(0,[Math]::Min($row.Name.Length,84-$suffix.Length)).TrimEnd()+$suffix
        }
        $existing.Add([ordered]@{Id=$id;Name=$name;Minecraft=$row.Minecraft;Loader=$row.Loader;LoaderVersion=$row.LoaderVersion;MemoryMiB=$row.MemoryMiB;Provider='';CoverId=''})
        $queue.Add([pscustomobject]@{Id=$row.Id;Name=$name;Status='Copied';Files=$digests.Count;Bytes=$total;Pending=$pending;Final=$final})
    }
    if($queue.Count){
        if((Hash $index) -cne $indexSha -or ($previous -and (Hash $catalog) -cne $previous) -or (!$previous -and [IO.File]::Exists($catalog))){
            throw 'A source or destination catalogue changed during copy.'
        }
        $new=Path-Child $stage 'pack-catalog.json'
        Set-NewJson $new ([ordered]@{version=1;packs=$existing.ToArray()})
        foreach($entry in $queue){[IO.Directory]::Move($entry.Pending,$entry.Final);$moved.Add($entry)}
        [IO.File]::Move($new,$catalog,[bool]$previous)
        $published=$true
        $queue | Select-Object Id,Name,Status,Files,Bytes
    }
} finally {
    try {
        if(!$published){
            foreach($entry in $moved){[IO.Directory]::Move($entry.Final,$entry.Pending)}
        }
        if($stage -and [IO.Directory]::Exists($stage)){
            $resolved=(Resolve-Path -LiteralPath $stage).ProviderPath
            if((Test-Inside $resolved $instances) -and [IO.Path]::GetFileName($resolved).StartsWith('.withercc-migrate-')){
                Assert-Plain $resolved
                Remove-Item -LiteralPath $resolved -Recurse -Force
            }
        }
    } finally {
        if($catalogLock){$catalogLock.Dispose()}
        if($windowLock){$windowLock.Dispose()}
    }
}
