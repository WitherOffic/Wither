#requires -Version 7.4
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$RuntimeDirectory,
    [Parameter(Mandatory)][version]$Version,
    [Parameter(Mandatory)][string]$OutputFile,
    [string]$ExistingBridge,
    [string]$VerifyUpgradeFrom,
    [string]$CaptureDirectory,
    [string]$ExpectedBridgeDigest,
    [string]$ExpectedRuntimeDigest,
    [ValidatePattern('\A[0-9A-Fa-f]{64}\z')][string]$ExpectedExecutableHash
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if(!$IsWindows -or $Version.Build -lt 0 -or $Version.Revision -ge 0 -or $Version -lt [version]'0.31.0'){
    throw 'The Windows installer version must be 0.31.0 or later.'
}
$repo=Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'Assert-WitherRuntime.ps1')
if($Version -eq [version]'0.40.0' -and (!$ExpectedExecutableHash -or !$ExpectedRuntimeDigest)){throw 'Version 0.40.0 requires audited runtime hashes.'}
$project=Join-Path $repo 'packaging/Windows/SetupWpf'
$output=[IO.Path]::GetFullPath($OutputFile)
Assert-WitherDirectoryChain ([IO.Path]::GetDirectoryName($output))
if([IO.Path]::GetFileName($output) -cne 'WitherInstaller.exe' -or (Test-Path -LiteralPath $output)){
    throw 'Choose a new WitherInstaller.exe output.'
}
$build=Join-Path $repo ('build\wpf-installer-'+[guid]::NewGuid().ToString('N'))
[IO.Directory]::CreateDirectory($build)|Out-Null
if(!$ExistingBridge){
    $bridgeRoot=Join-Path $build 'bridge'
    & (Join-Path $PSScriptRoot 'Build-WpfMigrationBridge.ps1') -RuntimeDirectory $RuntimeDirectory -OutputDirectory $bridgeRoot -Version $Version.ToString(3) -ExpectedRuntimeDigest $ExpectedRuntimeDigest | Out-Host
    $ExistingBridge=Join-Path $bridgeRoot 'Wither.exe'
}
$bridgeHash=Get-WitherCheckedDigest $ExistingBridge $ExpectedBridgeDigest
$bridge=(Get-Item -LiteralPath $ExistingBridge).FullName
Assert-WitherRetailBridgeMetadata $bridge
$embeddedQt=Get-WitherEmbeddedLauncherDigest $bridge -VerifyRetail
if($ExpectedExecutableHash -and $embeddedQt -ine $ExpectedExecutableHash){
    throw 'The verified installer payload bridge does not carry the audited launcher EXE.'
}
$info=[Diagnostics.FileVersionInfo]::GetVersionInfo($bridge)
if($info.ProductName -cne 'Wither' -or $info.OriginalFilename -cne 'Wither.exe' -or $info.InternalName -cne 'Wither.exe' -or $info.ProductVersion -cne $Version.ToString(3)){
    throw 'Bootstrapped launcher version or identity is wrong.'
}
$uninstall=Join-Path $build 'WitherUninstall.exe'
$v=$Version.ToString(3)
$uninstallVersion=Join-Path $build 'UninstallVersion.cs'
@"
using System.Reflection;
[assembly: AssemblyVersion("$v.0")]
[assembly: AssemblyFileVersion("$v.0")]
[assembly: AssemblyInformationalVersion("$v")]
"@ | Set-Content -LiteralPath $uninstallVersion -Encoding ascii
$icon=Join-Path $project 'Assets/Wither.ico'
$manifest=Join-Path $project 'app.manifest'
$csc=Join-Path $env:WINDIR 'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
& $csc '/nologo' '/target:winexe' '/platform:x64' '/optimize+' '/codepage:65001' "/out:$uninstall" "/win32icon:$icon" "/win32manifest:$manifest" '/reference:System.Windows.Forms.dll' '/reference:System.Drawing.dll' (Join-Path $project 'UninstallProgram.cs') $uninstallVersion
if($LASTEXITCODE){throw 'Could not compile the original Wither uninstaller.'}
function Check([string]$File,[string]$Arguments){
    $x=Start-Process -FilePath $File -ArgumentList $Arguments -WindowStyle Hidden -PassThru
    if(!$x.WaitForExit(180000) -or $x.ExitCode){throw "Installer verification failed: $Arguments ($($x.ExitCode))."}
}
Check $uninstall '--self-test'
$hashes=Join-Path $build 'bundle.sha256'
@((Get-WitherCheckedDigest $bridge $bridgeHash),(Get-WitherCheckedDigest $uninstall))|Set-Content -LiteralPath $hashes -Encoding ascii
$pub=Join-Path $build 'out'
& dotnet publish (Join-Path $project 'WitherSetup.csproj') -c Release -r win-x64 --self-contained true "-p:Version=$($Version.ToString(3))" "-p:WitherBundleExe=$bridge" "-p:WitherUninstallExe=$uninstall" "-p:WitherBundleHashes=$hashes" -p:WitherRetailPackage=true -p:RuntimeFrameworkVersion=10.0.11 -p:NuGetAudit=false -p:DebugType=none --ignore-failed-sources -o $pub
if($LASTEXITCODE){throw 'Could not publish the WPF installer.'}
$setup=Join-Path $pub 'WitherInstaller.exe'
Check $setup ('--verify-bundle-for '+(Get-WitherCheckedDigest $bridge $bridgeHash))
$old=if($VerifyUpgradeFrom){(Get-Item -LiteralPath $VerifyUpgradeFrom).FullName}else{''}
$original=$env:WITHER_WPF_SETUP_CAPTURE_DIR
try{
    if($CaptureDirectory){$env:WITHER_WPF_SETUP_CAPTURE_DIR=[IO.Path]::GetFullPath($CaptureDirectory)}
    Check $setup $(if($old){'--self-test "'+$old+'"'}else{'--self-test'})
} catch {
    $log=Join-Path ([IO.Path]::GetTempPath()) 'WitherSetupSelfTestError.txt'
    if(Test-Path -LiteralPath $log){Get-Content -LiteralPath $log}
    throw
} finally {$env:WITHER_WPF_SETUP_CAPTURE_DIR=$original}
[IO.Directory]::CreateDirectory((Split-Path -Parent $output))|Out-Null
[IO.File]::Copy($setup,$output,$false)
Get-FileHash -LiteralPath $output
