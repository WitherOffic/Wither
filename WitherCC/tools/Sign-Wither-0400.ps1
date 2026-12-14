#requires -Version 7.4
[CmdletBinding()]
param([switch]$Plan,[switch]$OwnerApprovedInDialog,[string]$ReleaseRoot,
      [ValidatePattern('\A[0-9A-Fa-f]{64}\z')][string]$ExpectedMatrixHash)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if(!$IsWindows){throw 'Use PowerShell 7 on WitherPC.'}
$root=Split-Path -Parent $PSScriptRoot
$release=Join-Path $root 'build/Wither-0.40.0-Release-20261214'
$final=$null
if([bool]$ReleaseRoot -ne [bool]$ExpectedMatrixHash){throw 'Use ReleaseRoot with an independently reviewed ExpectedMatrixHash.'}
if($ReleaseRoot){
    . (Join-Path $PSScriptRoot 'Assert-WitherFinalMatrix-0400.ps1')
    $final=Assert-WitherFinalMatrix0400 $root $ReleaseRoot $ExpectedMatrixHash
    $release=$final.Root
    if($final.MissingOptionalTarget){Write-Warning "$($final.MissingOptionalTarget) is not in this verified matrix."}
}
$publish=Join-Path $release 'publish'
$bridge=Join-Path $release 'bridge/Wither.exe'
$shaPath=Join-Path $publish 'SHA256SUMS.txt'
$keyHome=Join-Path $env:LOCALAPPDATA 'WitherReleaseSigning'
$public=Join-Path $keyHome 'release-public.spki'
$private=Join-Path $keyHome 'release-private.pem'
. (Join-Path $PSScriptRoot 'Assert-WitherRuntime.ps1')
Assert-WitherDirectoryChain $publish
Assert-WitherDirectoryChain $keyHome
$m=if($final){$final.Candidate}else{Get-Content -LiteralPath (Join-Path $release 'candidate.json') -Raw | ConvertFrom-Json}
$boundRuntime=if($final){$final.Runtime}else{$m.RuntimeDirectory}
if($m.Version -cne '0.40.0' -or ![IO.Directory]::Exists($publish)){throw 'Build Wither 0.40.0 first.'}
$null=Get-WitherCheckedDigest (Join-Path $boundRuntime 'bin/Wither.exe') $m.ExecutableSHA256
if((Get-WitherRuntimeDigest $boundRuntime) -ine $m.RuntimeSHA256){throw 'Runtime changed after audit.'}
$bridgeHash=Get-WitherCheckedDigest $bridge
if((Get-WitherEmbeddedLauncherDigest $bridge) -ine $m.ExecutableSHA256){throw 'Bridge embeds a different launcher.'}
$info=(Get-Item -LiteralPath $bridge).VersionInfo
if($info.ProductName -cne 'Wither' -or $info.ProductVersion -cne '0.40.0'){throw 'Incorrect bridge version.'}
$null=Get-WitherCheckedDigest $public
$manifestHash=(Get-FileHash -LiteralPath $shaPath -Algorithm SHA256).Hash
$rows=@(Get-Content -LiteralPath $shaPath)
$seen=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
foreach($row in $rows){
    if($row -notmatch '\A([A-Fa-f0-9]{64})[ \t]+\*?([A-Za-z0-9._-]+)\z'){throw 'Invalid SHA256SUMS.txt row.'}
    $name=$Matches[2];$hash=$Matches[1]
    if(!$seen.Add($name) -or $name -in @('Wither.exe','release.json')){throw 'Duplicate or already signed asset.'}
    $null=Get-WitherCheckedDigest (Join-Path $publish $name) $hash
}
foreach($name in 'WitherInstaller.exe','WitherPortable.exe','Wither-windows-x64.zip'){
    if(!$seen.Contains($name)){throw "Missing audited Windows package $name"}
}
foreach($name in 'Wither.exe','release.json'){
    if(Test-Path -LiteralPath (Join-Path $publish $name)){throw "Not replacing existing $name"}
}
if($Plan){
    [pscustomobject]@{Version='0.40.0';Directory=$publish;BridgeSHA256=$bridgeHash;ManifestSHA256=$manifestHash;Changes='None; this is a local plan'}
    return
}
if(!$Host.UI -or [Console]::IsInputRedirected){throw 'Run in a local interactive terminal, not a redirected session.'}
if(!$OwnerApprovedInDialog -and (Read-Host 'Type SIGN v0.40.0 to create the local signed legacy updater assets (does not publish)') -cne 'SIGN v0.40.0'){return}
if($final){$null=Assert-WitherFinalMatrix0400 $root $ReleaseRoot $ExpectedMatrixHash}
$null=Get-WitherCheckedDigest $private
$stage=Join-Path $release ('.signing-'+[guid]::NewGuid().ToString('N'))
$origin='https://github.com/WitherOffic/Wither'
& (Join-Path $PSScriptRoot 'legacy-release/New-WitherRelease.ps1') -ExistingExecutable $bridge -ExpectedExecutableHash $bridgeHash -Version '0.40.0' -PrivateKeyPath $private -ExpectedPublicKeyPath $public -OutputDirectory $stage -FeedUrl "$origin/releases/latest/download/release.json" -AssetUrl "$origin/releases/download/v0.40.0/Wither.exe" -Notes 'Wither 0.40.0'
& (Join-Path $PSScriptRoot 'legacy-release/Test-WitherGitHubRelease.ps1') -ReleaseDirectory $stage -PublicKeyFile $public -Repository WitherOffic/Wither
if((Get-FileHash -LiteralPath $shaPath -Algorithm SHA256).Hash -cne $manifestHash){throw 'Package manifest changed during signing.'}
if($final){$null=Assert-WitherFinalMatrix0400 $root $ReleaseRoot $ExpectedMatrixHash}
$added=[Collections.Generic.List[string]]::new()
$temporary=Join-Path $publish ('.signed-index-'+[guid]::NewGuid().ToString('N'))
try{
    $newRows=@(foreach($name in 'Wither.exe','release.json'){
        $src=Join-Path $stage $name; $dest=Join-Path $publish $name
        $expected=Get-WitherCheckedDigest $src
        [IO.File]::Copy($src,$dest,$false)
        $added.Add($dest)
        $null=Get-WitherCheckedDigest $dest $expected
        "$expected  $name"
    })
    [IO.File]::WriteAllLines($temporary,[string[]]($rows+$newRows),[Text.Encoding]::ASCII)
    [IO.File]::Move($temporary,$shaPath,$true)
}catch{
    foreach($path in $added){[IO.File]::Delete($path)}
    throw
}finally{
    if([IO.File]::Exists($temporary)){[IO.File]::Delete($temporary)}
}
Write-Host 'Signed updater assets staged locally; nothing was uploaded.'
Get-FileHash -LiteralPath $shaPath -Algorithm SHA256
