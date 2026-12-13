#requires -Version 7.4
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$RuntimeDirectory,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [Parameter(Mandatory)][string]$Version,
    [string]$ExpectedRuntimeDigest
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if(!$IsWindows -or $Version -notmatch '\A[0-9]{1,4}\.[0-9]{1,4}\.[0-9]{1,4}\z' -or
   [version]$Version -le [version]'0.30.138'){throw 'Migration version must be newer than the existing WPF release.'}
if($Version -ceq '0.40.0' -and $ExpectedRuntimeDigest -notmatch '\A[0-9A-Fa-f]{64}\z'){throw 'Version 0.40.0 requires an audited runtime tree.'}
$repo=Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'Assert-WitherRuntime.ps1')
Assert-WitherDirectoryChain $RuntimeDirectory
Assert-WitherDirectoryChain $OutputDirectory
$runtime=(Resolve-Path -LiteralPath $RuntimeDirectory).ProviderPath
$out=[IO.Path]::GetFullPath($OutputDirectory)
if(Test-Path -LiteralPath $out){throw 'Choose a new output directory.'}
$exe=Join-Path $runtime 'bin\Wither.exe'
if(![IO.File]::Exists($exe)){$exe=Join-Path $runtime 'bin\Wither-UI.exe'}
if(!(Test-Path -LiteralPath $exe -PathType Leaf) -or (Get-Item -LiteralPath $exe).VersionInfo.ProductName -cne 'Wither'){throw 'Expected staged Qt runtime.'}
. (Join-Path $PSScriptRoot 'Assert-WitherReleaseIdentity.ps1')
Assert-WitherReleaseIdentity (Get-Item -LiteralPath $exe).VersionInfo $Version
$stage=Join-Path $repo ('build\migration-package-'+[Guid]::NewGuid().ToString('N'))
$payload=Join-Path $stage 'runtime'
[IO.Directory]::CreateDirectory($payload)|Out-Null
Copy-WitherRuntime $runtime $payload $ExpectedRuntimeDigest
$staged=Join-Path $payload 'bin\Wither.exe'
$historical=Join-Path $payload 'bin\Wither-UI.exe'
if([IO.File]::Exists($historical)){
    if([IO.File]::Exists($staged)){throw 'Ambiguous staged launcher names.'}
    [IO.File]::Move($historical,$staged)
}
if((Get-FileHash -LiteralPath $staged).Hash -cne (Get-FileHash -LiteralPath $exe).Hash){throw 'Staged runtime changed.'}
$zip=Join-Path $stage 'bundle.zip'
$hash=Join-Path $stage 'bundle.sha256'
[IO.Compression.ZipFile]::CreateFromDirectory($payload,$zip,[IO.Compression.CompressionLevel]::Optimal,$false)
(Get-FileHash -LiteralPath $zip).Hash | Set-Content -LiteralPath $hash -Encoding ascii
$versionInfo=Join-Path $stage 'Version.cs'
@"
using System.Reflection;
[assembly: AssemblyVersion("$Version.0")]
[assembly: AssemblyFileVersion("$Version.0")]
[assembly: AssemblyInformationalVersion("$Version")]
"@ | Set-Content -LiteralPath $versionInfo -Encoding utf8
$source=Join-Path $repo 'packaging\Windows\Bootstrap.cs'
$protocol=Join-Path $repo 'packaging\Windows\DiscordProtocol.cs'
$manifest=Join-Path $repo 'packaging\Windows\MigrationBridgeManifest.xml'
$icon=Join-Path $repo 'assets\Wither.ico'
$binary=Join-Path $stage 'Wither.exe'
$csc=Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
$flags=@('/nologo','/target:winexe','/platform:x64','/optimize+','/codepage:65001','/define:LEGACY_BRIDGE',
    "/out:$binary","/win32icon:$icon","/win32manifest:$manifest",
    '/r:System.Windows.Forms.dll','/r:System.Drawing.dll','/r:System.IO.Compression.dll','/r:System.IO.Compression.FileSystem.dll',
    "/resource:$zip,bundle.zip","/resource:$hash,bundle.sha256",$source,$protocol,$versionInfo)
& $csc @flags
if($LASTEXITCODE){throw 'Migration bridge compilation failed.'}
$info=(Get-Item -LiteralPath $binary).VersionInfo
if($info.ProductName -cne 'Wither' -or $info.ProductVersion -cne $Version){throw 'Legacy WPF would reject the bridge version.'}
$p=Start-Process -FilePath $binary -ArgumentList '--verify-bundle' -WindowStyle Hidden -PassThru
if(!$p.WaitForExit(30000) -or $p.ExitCode){throw 'Embedded package verification failed.'}
[IO.Directory]::CreateDirectory($out)|Out-Null
[IO.File]::Copy($binary,(Join-Path $out 'Wither.exe'),$false)
(Get-FileHash -LiteralPath (Join-Path $out 'Wither.exe')).Hash | Set-Content -LiteralPath (Join-Path $out 'Wither.sha256') -Encoding ascii
Get-Item -LiteralPath (Join-Path $out 'Wither.exe') | Select-Object FullName,Length,@{Name='ReleaseVersion';Expression={$_.VersionInfo.ProductVersion}}
