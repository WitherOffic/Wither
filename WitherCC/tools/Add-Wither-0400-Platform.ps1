#requires -Version 7.4
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$File,
    [Parameter(Mandatory)][ValidatePattern('\A[0-9A-Fa-f]{64}\z')][string]$ExpectedSHA256
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$publish=Join-Path $root 'build/Wither-0.40.0-Release-20261214/publish'
. (Join-Path $PSScriptRoot 'Assert-WitherRuntime.ps1')
Assert-WitherDirectoryChain $publish
$src=(Get-Item -LiteralPath $File).FullName
$name=[IO.Path]::GetFileName($src)
$allowed=@('Wither-linux-x64.tar.gz','Wither-linux-arm64.tar.gz',
    'Wither-macos-arm64.zip','Wither-macos-arm64.dmg','Wither-macos-x64.zip','Wither-macos-x64.dmg')
if($name -cnotin $allowed){throw 'Expected one canonical native platform archive name.'}
$hash=Get-WitherCheckedDigest $src $ExpectedSHA256
$sum=Join-Path $publish 'SHA256SUMS.txt'
$oldHash=Get-WitherCheckedDigest $sum
$rows=@(Get-Content -LiteralPath $sum)
$listed=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
foreach($row in $rows){
    if($row -notmatch '\A([A-Fa-f0-9]{64})[ \t]+\*?([A-Za-z0-9._-]+)\z'){throw 'Invalid manifest row.'}
    $prior=$Matches[2];$priorHash=$Matches[1]
    if(!$listed.Add($prior)){throw 'Duplicate manifest row.'}
    $null=Get-WitherCheckedDigest (Join-Path $publish $prior) $priorHash
}
$dest=Join-Path $publish $name
if(!$listed.Add($name) -or (Test-Path -LiteralPath $dest)){throw 'Existing artifact will not be overwritten.'}
$draft=Join-Path $publish ('.native-'+[guid]::NewGuid().ToString('N'))
$index=Join-Path $publish ('.index-'+[guid]::NewGuid().ToString('N'))
$added=$false
try {
    [IO.File]::Copy($src,$draft,$false)
    $null=Get-WitherCheckedDigest $draft $hash
    [IO.File]::WriteAllLines($index,[string[]]($rows+"$hash  $name"),[Text.Encoding]::ASCII)
    $null=Get-WitherCheckedDigest $sum $oldHash
    [IO.File]::Move($draft,$dest,$false)
    $added=$true
    [IO.File]::Move($index,$sum,$true)
}catch{
    if($added){[IO.File]::Delete($dest)}
    throw
}finally{
    foreach($tmp in $draft,$index){if([IO.File]::Exists($tmp)){[IO.File]::Delete($tmp)}}
}
[pscustomobject]@{Version='0.40.0';Package=$dest;PackageSHA256=$hash;ManifestSHA256=(Get-FileHash -LiteralPath $sum).Hash}

