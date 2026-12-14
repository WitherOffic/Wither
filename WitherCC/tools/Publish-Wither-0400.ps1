#requires -Version 7.4
[CmdletBinding()]
param(
    [ValidateSet('DryRun','Draft','Publish')][string]$Mode='DryRun',
    [switch]$WindowsOnly,
    [switch]$LegacyLatest,
    [switch]$NonLatest,
    [ValidatePattern('\A[0-9A-Fa-f]{40}\z')][string]$TargetCommit,
    [ValidatePattern('\A[0-9A-Fa-f]{64}\z')][string]$ExpectedManifestHash,
    [string]$ConfirmAction,
    [switch]$BrowserDraft,
    [switch]$UseGitCredentialTransport,
    [string]$FixtureDirectory,
    [string]$ReleaseRoot,
    [ValidatePattern('\A[0-9A-Fa-f]{64}\z')][string]$ExpectedMatrixHash
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false

$repo='WitherOffic/Wither'
$tag='v0.40.0'
$root=Split-Path -Parent $PSScriptRoot
$assetsRoot=Join-Path $root 'build/Wither-0.40.0-Release-20261214/publish'
if($FixtureDirectory){
    if($Mode -ne 'DryRun'){throw 'FixtureDirectory can only be used in DryRun.'}
    $assetsRoot=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($FixtureDirectory)
}
if($BrowserDraft -and ($Mode -ne 'Draft' -or !$LegacyLatest -or !$ReleaseRoot)){throw 'BrowserDraft requires an anchored LegacyLatest draft.'}
if($LegacyLatest -and $NonLatest){throw 'Choose either LegacyLatest or NonLatest.'}
if($Mode -eq 'Publish' -and !$LegacyLatest -and !$NonLatest){
    throw 'Publish requires explicit -LegacyLatest (signed WPF pair) or -NonLatest.'
}
if($Mode -ne 'DryRun'){
    $action=if($Mode -eq 'Draft'){'UPLOAD'}elseif($LegacyLatest){'PUBLISH-LATEST'}else{'PUBLISH'}
    if(!$TargetCommit -or !$ExpectedManifestHash -or $ConfirmAction -cne "$action $repo $tag"){
        throw "Nothing sent. Supply -TargetCommit, -ExpectedManifestHash and -ConfirmAction '$action $repo $tag'."
    }
}

$final=$null
if([bool]$ReleaseRoot -ne [bool]$ExpectedMatrixHash){throw 'Use ReleaseRoot with an independently reviewed ExpectedMatrixHash.'}
if($ReleaseRoot){
    if($FixtureDirectory -or $WindowsOnly){throw 'The final r4 matrix cannot be combined with FixtureDirectory or WindowsOnly.'}
    . (Join-Path $PSScriptRoot 'Assert-WitherFinalMatrix-0400.ps1')
    $final=Assert-WitherFinalMatrix0400 $root $ReleaseRoot $ExpectedMatrixHash -AllowLegacyPair:$LegacyLatest
    $assetsRoot=$final.Publish
    if($final.MissingOptionalTarget){Write-Warning "$($final.MissingOptionalTarget) is not in this verified matrix."}
}

$windows=@('WitherInstaller.exe','WitherPortable.exe','Wither-windows-x64.zip')
$corePlatform=@('Wither-macos-arm64.dmg','Wither-macos-arm64.zip','Wither-linux-x64.tar.gz')
$extraPlatform=@('Wither-macos-x64.dmg','Wither-macos-x64.zip','Wither-linux-arm64.tar.gz')
$required=@($windows)
if(!$WindowsOnly){$required+= $corePlatform}
$allowed=@($windows)
if(!$WindowsOnly){$allowed+=$corePlatform+$extraPlatform}
if($LegacyLatest){
    $legacyAssets=@('Wither.exe','release.json')
    $required+=$legacyAssets
    $allowed+=$legacyAssets
}
$indexName='SHA256SUMS.txt'
$handles=[Collections.Generic.List[IO.FileStream]]::new()

function Open-Asset([string]$Name,[long]$Maximum=2147483647L) {
    $file=Get-Item -LiteralPath (Join-Path $assetsRoot $Name) -Force
    if($file.Name -cne $Name -or $file.PSIsContainer -or ($file.Attributes -band [IO.FileAttributes]::ReparsePoint)){
        throw "Expected an ordinary, exact file: $Name"
    }
    # Keep read-only handles without write/delete sharing through upload or publication.
    $stream=[IO.File]::Open($file.FullName,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    try{
        if($stream.Length -le 0 -or $stream.Length -gt $Maximum){throw "Invalid asset length: $Name"}
        $handles.Add($stream)
        return $stream
    }catch{$stream.Dispose();throw}
}
function Read-Hash([IO.FileStream]$Stream) {
    $Stream.Position=0
    [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($Stream))
}
function Assert-ArchiveShape([string]$Name,[IO.FileStream]$Stream) {
    if($Name.EndsWith('.zip',[StringComparison]::Ordinal)){
        $Stream.Position=0
        $zip=[IO.Compression.ZipArchive]::new($Stream,[IO.Compression.ZipArchiveMode]::Read,$true)
        try{
            $needed=if($Name -ceq 'Wither-windows-x64.zip'){'bin/Wither.exe'}else{'Wither.app/Contents/MacOS/Wither'}
            $main=@($zip.Entries | Where-Object FullName -ieq $needed)
            if($main.Count -ne 1 -or $main[0].FullName -cne $needed -or $main[0].Length -le 0){
                throw "Unexpected ZIP layout: $Name"
            }
        }finally{$zip.Dispose()}
    }elseif($Name.EndsWith('.dmg',[StringComparison]::Ordinal)){
        if($Stream.Length -lt 512){throw "Missing DMG trailer: $Name"}
        $Stream.Position=$Stream.Length-512
        $trail=[byte[]]::new(4)
        $Stream.ReadExactly($trail)
        if([Text.Encoding]::ASCII.GetString($trail) -cne 'koly'){throw "Missing DMG trailer: $Name"}
    }elseif($Name.EndsWith('.tar.gz',[StringComparison]::Ordinal)){
        $Stream.Position=0
        $gz=[IO.Compression.GZipStream]::new($Stream,[IO.Compression.CompressionMode]::Decompress,$true)
        try{
            # Confirm a real tar header, not just a filename or magic-byte placeholder.
            $tar=[System.Formats.Tar.TarReader]::new($gz,$true)
            try{
                if($null -eq $tar.GetNextEntry()){throw "Empty tar archive: $Name"}
            }finally{$tar.Dispose()}
        }finally{$gz.Dispose()}
    }
}
function Invoke-Gh([string[]]$Arguments){
    if($UseGitCredentialTransport){return ((Invoke-WitherGitReleaseTransport $Arguments) -join [Environment]::NewLine)}
    $output=& $script:gh @Arguments
    if($LASTEXITCODE -ne 0){throw "GitHub command failed (exit $LASTEXITCODE). No retry, cleanup, replacement or publication was attempted after the failure."}
    return ($output -join "`n")
}
function Read-GitHub([string]$Endpoint,[switch]$Paginate){
    $argsList=@('api','--hostname','github.com',$Endpoint)
    if($Paginate){$argsList+=@('--paginate','--slurp')}
    return ,((Invoke-Gh $argsList) | ConvertFrom-Json -AsHashtable -NoEnumerate)
}
function Find-ExactRelease {
    $pages=Read-GitHub "repos/$repo/releases?per_page=100" -Paginate
    foreach($page in $pages){foreach($item in $page){
        if($item.tag_name -ieq $tag){$item}
    }}
}
function Find-TagRef {
    foreach($item in (Read-GitHub "repos/$repo/git/matching-refs/tags/$tag")){
        if($item.ref -ieq "refs/tags/$tag"){$item}
    }
}
function Assert-Draft($Draft,[string]$Commit,[string]$Body) {
    if($null -eq $Draft -or $Draft.id -isnot [ValueType] -or $Draft.id -le 0 -or
       $Draft.tag_name -cne $tag -or $Draft.draft -isnot [bool] -or !$Draft.draft -or
       $Draft.target_commitish -ine $Commit -or $Draft.body -cne $Body){
        throw 'Existing v0.40.0 is not the matching draft; nothing will be overwritten or published.'
    }
}
function Assert-RemoteAssets([long]$Id,$Expected){
    $pages=Read-GitHub "repos/$repo/releases/$Id/assets?per_page=100" -Paginate
    $seen=[Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach($page in $pages){foreach($asset in $page){
        if(!$Expected.ContainsKey([string]$asset.name) -or !$seen.Add([string]$asset.name)){
            throw 'Unexpected or duplicate remote asset. Draft left unchanged.'
        }
        $wanted=$Expected[[string]$asset.name]
        if($asset.state -cne 'uploaded' -or $asset.size -ne $wanted.Length -or
           $asset.digest -ine "sha256:$($wanted.Hash)"){
            throw "Remote digest, size or status missing/mismatched: $($asset.name). Draft left unchanged."
        }
    }}
    if($seen.Count -ne $Expected.Count){throw 'Draft does not contain every verified local file. No resume or publication.'}
}

try{
    $folder=Get-Item -LiteralPath $assetsRoot -Force -ErrorAction Stop
    if(!$folder.PSIsContainer -or $folder.FullName.StartsWith('\\')){throw 'Stage a local ordinary publish directory.'}
    for($p=$folder;$p;$p=$p.Parent){
        if($p.Attributes -band [IO.FileAttributes]::ReparsePoint){throw "Reparse point not accepted: $($p.FullName)"}
    }
    $assetsRoot=$folder.FullName
    $manifest=Open-Asset $indexName 65536
    $manifestHash=Read-Hash $manifest
    if($ExpectedManifestHash -and $manifestHash -ine $ExpectedManifestHash){throw 'SHA256SUMS.txt differs from the reviewed manifest.'}
    $manifest.Position=0
    $reader=[IO.StreamReader]::new($manifest,[Text.UTF8Encoding]::new($false,$true),$false,4096,$true)
    try{$index=$reader.ReadToEnd()}finally{$reader.Dispose()}
    $listed=[Collections.Generic.Dictionary[string,string]]::new([StringComparer]::Ordinal)
    foreach($line in ([regex]::Split($index.TrimEnd("`r","`n"),'\r?\n'))){
        if($line -cnotmatch '\A([0-9A-Fa-f]{64})[ \t]+\*?([A-Za-z0-9_.-]+)\z'){throw 'Malformed checksum entry.'}
        $hash=$Matches[1].ToUpperInvariant(); $name=$Matches[2]
        if($name -cnotin $allowed -or !$listed.TryAdd($name,$hash)){throw "Unexpected, duplicate or unsafe checksum asset: $name"}
    }
    foreach($name in $required){if(!$listed.ContainsKey($name)){throw "Missing required checksum asset: $name"}}
    if($listed.ContainsKey('Wither-macos-x64.dmg') -ne $listed.ContainsKey('Wither-macos-x64.zip')){
        throw 'macOS x64 requires both the indexed DMG and ZIP or neither.'
    }
    foreach($file in Get-ChildItem -LiteralPath $assetsRoot -Force){
        if($file.Name -cne $indexName -and !$listed.ContainsKey($file.Name)){throw "Unindexed file or directory in publish folder: $($file.Name)"}
    }
    $files=[Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
    foreach($name in @($listed.Keys | Sort-Object -CaseSensitive)){
        $stream=Open-Asset $name
        $actual=Read-Hash $stream
        if($actual -cne $listed[$name]){throw "SHA-256 mismatch: $name"}
        if($name -cin @('WitherInstaller.exe','WitherPortable.exe')){
            $info=[Diagnostics.FileVersionInfo]::GetVersionInfo($stream.Name)
            if($info.FileVersion -cnotmatch '\A0\.40\.0(?:\.0)?\z' -or
               $info.ProductVersion -cnotmatch '\A0\.40\.0(?:\.0| Preview)?\z'){
                throw "Windows file is not stamped as Wither 0.40.0: $name"
            }
        }
        Assert-ArchiveShape $name $stream
        $files.Add($name,@{Name=$name;Path=$stream.Name;Length=$stream.Length;Hash=$actual})
    }
    if($LegacyLatest){
        # Existing WPF verifier and pinned public key; never produce an unsigned manifest.
        $local=if($FixtureDirectory){$env:LOCALAPPDATA}else{[Environment]::GetFolderPath('LocalApplicationData')}
        if(!$local){throw 'The Windows user LocalAppData directory is unavailable.'}
        $public=Join-Path $local 'WitherReleaseSigning/release-public.spki'
        $validator=Join-Path $PSScriptRoot 'legacy-release/Test-WitherGitHubRelease.ps1'
        & $validator -ReleaseDirectory $assetsRoot -PublicKeyFile $public -Repository $repo | Out-Host
        $bridge=$files['Wither.exe']
        if([Diagnostics.FileVersionInfo]::GetVersionInfo($bridge.Path).ProductVersion -cne '0.40.0'){
            throw 'The verified legacy bridge is not v0.40.0.'
        }
        . (Join-Path $PSScriptRoot 'Assert-WitherRuntime.ps1')
        $nativeDigest=Get-WitherEmbeddedLauncherDigest $bridge.Path
        if((Get-WitherEmbeddedLauncherDigest $files['WitherPortable.exe'].Path) -cne $nativeDigest){
            throw 'The signed legacy bridge and portable launcher contain different native EXEs.'
        }
        $zip=[IO.Compression.ZipFile]::OpenRead($files['Wither-windows-x64.zip'].Path)
        try{
            $inside=$zip.GetEntry('bin/Wither.exe').Open()
            try { $zipDigest=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($inside)) }
            finally{$inside.Dispose()}
        }finally{$zip.Dispose()}
        if($zipDigest -cne $nativeDigest){throw 'The signed legacy bridge and Windows ZIP contain different native EXEs.'}
    }
    $files.Add($indexName,@{Name=$indexName;Path=$manifest.Name;Length=$manifest.Length;Hash=$manifestHash})
    $profile=if($WindowsOnly){'WindowsOnly'}else{'CrossPlatform'}
    $publication=if($LegacyLatest){'LegacyLatest'}else{'NonLatest'}
    "Wither $tag | $repo | $profile | $publication | $Mode"
    "Source: $assetsRoot"
    "ManifestSHA256: $manifestHash"
    if($final){"ReviewedMatrixSHA256: $($final.MatrixSHA256)"}
    foreach($item in $files.Values){'{0}  {1,12}  {2}' -f $item.Hash,$item.Length,$item.Name}
    if($Mode -eq 'DryRun'){
        'DRY RUN: verified local assets only. GitHub was not contacted.'
        return
    }

    $env:GH_PROMPT_DISABLED='1'
    $env:GH_NO_UPDATE_NOTIFIER='1'
    $env:GH_NO_EXTENSION_UPDATE_NOTIFIER='1'
    if($UseGitCredentialTransport){
        if(!$BrowserDraft){throw 'Git Credential Manager используется только для браузерного черновика.'}
        . (Join-Path $PSScriptRoot 'Wither-GitCredentialReleaseTransport.ps1')
        if(!(Initialize-WitherGitReleaseTransport $repo)){throw 'Git Credential Manager не подтвердил доступ. Ничего не загружено.'}
    }else{
        $script:gh=(Get-Command gh.exe -CommandType Application -ErrorAction Stop).Source
    }
    $TargetCommit=$TargetCommit.ToLowerInvariant()
    $commitReply=Read-GitHub "repos/$repo/commits/$TargetCommit"
    if($commitReply.sha -cne $TargetCommit){throw 'Target commit is not the exact GitHub repository commit.'}
    $previous=Read-GitHub "repos/$repo/releases/latest"
    if(!$previous.id -or $previous.tag_name -ieq $tag){throw 'No separate previous Latest to protect.'}
    if($LegacyLatest -and ($previous.tag_name -notmatch '\A[vV]?([0-9]+\.[0-9]+\.[0-9]+)\z' -or
       [version]$Matches[1] -ge [version]'0.40.0')){
        throw 'Current Latest is not an older canonical version. No change to Latest.'
    }
    $incoming=@(Find-ExactRelease)
    $refs=@(Find-TagRef)
    $description=if($LegacyLatest){'Signed migration for the legacy WPF updater.'}else{'Manual download; does not change the legacy update channel.'}
    $matrixBinding=if($final){" matrix:$($final.MatrixSHA256)"}else{''}
    $body="Wither 0.40.0 ($profile). $description"+[char]10+[char]10+"<!-- Wither0400: $manifestHash $TargetCommit $profile $publication$matrixBinding -->"
    if($Mode -eq 'Draft'){
        if($BrowserDraft -and $incoming.Count -eq 1){
            if($refs.Count -gt 1 -or ($refs.Count -eq 1 -and ($refs[0].ref -cne "refs/tags/$tag" -or
                $refs[0].object.type -cne 'commit' -or $refs[0].object.sha -cne $TargetCommit))){
                throw 'Существующий тег не совпадает с проверенным коммитом.'
            }
        }else{
            if($incoming.Count -ne 0 -or $refs.Count -ne 0){throw 'The v0.40.0 tag or release already exists. No upload/resume.'}
        # CLI creates a new draft and uploads to that new release; never use upload --clobber.
        $create=@('release','create',$tag,'--repo',"github.com/$repo",'--draft','--latest=false',
                  '--target',$TargetCommit,'--title','Wither 0.40.0','--notes',$body)
        $create+=@($files.Values | ForEach-Object {$_.Path})
        if($final){$null=Assert-WitherFinalMatrix0400 $root $ReleaseRoot $ExpectedMatrixHash -AllowLegacyPair:$LegacyLatest}
        $null=Invoke-Gh $create
        $incoming=@(Find-ExactRelease)
        if($incoming.Count -ne 1){throw 'Could not verify the new draft. No other changes attempted.'}
        }
        Assert-Draft $incoming[0] $TargetCommit $body
        Assert-RemoteAssets $incoming[0].id $files
        $check=Read-GitHub "repos/$repo/releases/latest"
        if($check.id -ne $previous.id){throw 'Latest changed independently during upload; the new release is not published by this command.'}
        if($BrowserDraft){
            Write-Host ("Загрузка: 100% · GitHub подтвердил все $($files.Count) файлов и их SHA‑256.")
            $url=$incoming[0].html_url
            if($url -cnotmatch '\Ahttps://github\.com/WitherOffic/Wither/releases/tag/(v0\.40\.0|untagged-[0-9A-Fa-f]+)\z'){
                throw 'GitHub не вернул ожидаемый адрес черновика. Ничего не опубликовано.'
            }
            $page=$Matches[1]
            "VERIFIED_BROWSER_DRAFT=https://github.com/WitherOffic/Wither/releases/edit/$page"
        }else{"Draft $($incoming[0].id) verified; nothing published."}
        return
    }
    if($incoming.Count -ne 1){throw 'Publish requires a single complete existing draft. Run Draft first.'}
    Assert-Draft $incoming[0] $TargetCommit $body
    if($refs.Count -gt 1 -or ($refs.Count -eq 1 -and ($refs[0].ref -cne "refs/tags/$tag" -or
       $refs[0].object.type -cne 'commit' -or $refs[0].object.sha -cne $TargetCommit))){
        throw 'The target tag already points elsewhere. No tag will be replaced.'
    }
    [long]$id=$incoming[0].id
    Assert-RemoteAssets $id $files
    $current=Read-GitHub "repos/$repo/releases/$id"
    Assert-Draft $current $TargetCommit $body
    $check=Read-GitHub "repos/$repo/releases/latest"
    if($check.id -ne $previous.id){throw 'Latest changed independently; stopped before publication.'}
    # Exact release id: REST make_latest is equivalent to gh release edit --latest.
    # true is reachable only after the pinned WPF signature, matching payload and explicit confirmation.
    if($final){$null=Assert-WitherFinalMatrix0400 $root $ReleaseRoot $ExpectedMatrixHash -AllowLegacyPair:$LegacyLatest}
    $latestFlag=if($LegacyLatest){'make_latest=true'}else{'make_latest=false'}
    $out=(Invoke-Gh @('api','--hostname','github.com','--method','PATCH',"repos/$repo/releases/$id",
                      '-F','draft=false','-f',$latestFlag)) | ConvertFrom-Json -AsHashtable
    if($out.id -ne $id -or $out.tag_name -cne $tag -or $out.draft -ne $false){
        throw 'Server publication result not verified; inspect the exact release before any further action.'
    }
    Assert-RemoteAssets $id $files
    $check=Read-GitHub "repos/$repo/releases/latest"
    if($LegacyLatest){
        if($check.id -ne $id -or $check.tag_name -cne $tag){
            throw 'Publication reported, but signed v0.40.0 is not verified as Latest. Inspect the release before continuing.'
        }
        "Published signed $tag as Latest for compatible WPF clients."
    }else{
        if($check.id -ne $previous.id){throw 'Publication reported, but prior Latest did not verify; inspect GitHub before proceeding.'}
        "Published $tag without changing Latest ($($check.tag_name))."
    }
}finally{
    foreach($handle in $handles){$handle.Dispose()}
}
