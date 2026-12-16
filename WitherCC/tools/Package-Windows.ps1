#requires -Version 7.4
[CmdletBinding()]
param([string]$Version="0.1.98", [string]$StageName="windows-x64-ui-preview-98", [string]$RuntimeVersion, [string]$RuntimeDirectory, [string]$OutputDirectory, [string]$ExistingBridge, [string]$VerifyUpgradeFrom, [string]$SetupCaptureDirectory, [string]$ExpectedRuntimeDigest, [string]$ExpectedBridgeDigest, [ValidatePattern('\A[0-9A-Fa-f]{64}\z')][string]$ExpectedExecutableHash)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if(!$IsWindows -or $Version -notmatch '\A[0-9]{1,4}\.[0-9]{1,4}\.[0-9]{1,4}\z' -or $StageName -notmatch '\Awindows-x64-ui-preview-[1-9][0-9]{0,5}\z'){throw 'Нужна Windows и действительная версия.'}
$repo=Split-Path -Parent $PSScriptRoot
if($RuntimeDirectory){
    if($PSBoundParameters.ContainsKey('StageName') -or !$OutputDirectory -or [version]$Version -lt [version]'0.31.0'){
        throw 'An explicit runtime needs an independent output directory and release version, with no Preview stage selector.'
    }
    $dist=[IO.Path]::GetFullPath($RuntimeDirectory)
    $outRoot=[IO.Path]::GetFullPath($OutputDirectory)
    $distPrefix=$dist.TrimEnd([IO.Path]::DirectorySeparatorChar,[IO.Path]::AltDirectorySeparatorChar)+[IO.Path]::DirectorySeparatorChar
    if($outRoot -ieq $dist -or $outRoot.StartsWith($distPrefix,[StringComparison]::OrdinalIgnoreCase)){
        throw 'The output directory must be outside the input runtime.'
    }
}else{
    $dist=Join-Path $repo "dist/$StageName"
}
. (Join-Path $PSScriptRoot 'Assert-WitherRuntime.ps1')
Assert-WitherDirectoryChain $dist
if(!$ExpectedRuntimeDigest){$ExpectedRuntimeDigest=Get-WitherRuntimeDigest $dist}
$launcher=Join-Path $dist 'bin/Wither.exe'
if(!(Test-Path -LiteralPath $launcher -PathType Leaf)){$launcher=Join-Path $dist 'bin/Wither-UI.exe'}
$packages=if($OutputDirectory){[IO.Path]::TrimEndingDirectorySeparator([IO.Path]::GetFullPath($OutputDirectory))}else{Join-Path $dist 'packages'}
Assert-WitherDirectoryChain $packages
if(!$RuntimeVersion){$RuntimeVersion=$Version}
if(!(Test-Path -LiteralPath $launcher -PathType Leaf)){throw 'Сначала собери Release с -Deploy.'}
$launcherHash=Get-WitherCheckedDigest $launcher $ExpectedExecutableHash
$appInfo=(Get-Item -LiteralPath $launcher).VersionInfo
if($ExpectedExecutableHash -and (!$RuntimeDirectory -or !$PSBoundParameters.ContainsKey('ExpectedRuntimeDigest') -or
   $ExpectedRuntimeDigest -notmatch '\A[0-9A-Fa-f]{64}\z' -or
   [IO.Path]::GetFileName($launcher) -cne 'Wither.exe' -or
   $appInfo.Comments -cne "Wither C++ release: $Version")){
    throw 'Audited packaging requires an explicit runtime, canonical release-stamped Wither.exe, and a pinned tree SHA-256.'
}
if($ExpectedExecutableHash -and (Get-WitherRuntimeDigest $dist) -ine $ExpectedRuntimeDigest){throw 'Audited runtime tree SHA-256 differs before packaging.'}
. (Join-Path $PSScriptRoot 'Assert-WitherReleaseIdentity.ps1')
Assert-WitherReleaseIdentity $appInfo $Version
if($ExpectedExecutableHash -and $ExistingBridge -and
   (Get-WitherEmbeddedLauncherDigest $ExistingBridge) -cne $launcherHash){
    throw 'The supplied installer bridge does not embed the audited EXE.'
}
if($appInfo.ProductName -cne 'Wither' -or $appInfo.FileVersion -cne $RuntimeVersion){throw 'Версия Wither.exe не совпала.'}
if(Test-Path -LiteralPath $packages){throw 'Комплекты этой сборки уже существуют. Ничего не перезаписываю.'}
$compiler=Join-Path $env:WINDIR 'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
$source=Join-Path $repo 'packaging/Windows/Bootstrap.cs'
$protocol=Join-Path $repo 'packaging/Windows/DiscordProtocol.cs'
$manifest=Join-Path $repo 'packaging/Windows/PreviewManifest.xml'
$icon=Join-Path $repo 'assets/Wither.ico'
$stage=Join-Path $repo ('build/package-'+[Guid]::NewGuid().ToString('N'))
$payload=Join-Path $stage 'runtime'
$output=Join-Path $stage 'packages'
[IO.Directory]::CreateDirectory((Join-Path $payload 'support'))|Out-Null
[IO.Directory]::CreateDirectory((Join-Path $output 'Installer'))|Out-Null
[IO.Directory]::CreateDirectory((Join-Path $output 'Portable'))|Out-Null
$versionFile=Join-Path $stage 'Version.cs'
$productVersion=if([version]$Version -ge [version]'0.40.0'){$Version}else{"$Version Preview"}
@"
using System.Reflection;
[assembly: AssemblyVersion("$Version.0")]
[assembly: AssemblyFileVersion("$Version.0")]
[assembly: AssemblyInformationalVersion("$productVersion")]
"@ | Set-Content -LiteralPath $versionFile -Encoding utf8
$common=@('/nologo','/target:winexe','/platform:x64','/optimize+','/codepage:65001',"/win32icon:$icon","/win32manifest:$manifest",
    '/r:System.Windows.Forms.dll','/r:System.Drawing.dll','/r:System.IO.Compression.dll','/r:System.IO.Compression.FileSystem.dll')
$uninstall=Join-Path $payload 'support/WitherUninstall.exe'
& $compiler @common '/define:UNINSTALL' "/out:$uninstall" $source $protocol $versionFile
if($LASTEXITCODE){throw 'Не удалось собрать удаление Wither.'}
Copy-WitherRuntime $dist $payload $ExpectedRuntimeDigest
$stagedBin=Join-Path $payload 'bin'
$stagedUi=Join-Path $stagedBin 'Wither-UI.exe'
$stagedInstalled=Join-Path $stagedBin 'Wither.exe'
if ([IO.File]::Exists($stagedUi)) {
    if ([IO.File]::Exists($stagedInstalled)) { throw 'Both launcher executable names are present in the stage.' }
    [IO.File]::Move($stagedUi,$stagedInstalled)
}
if ((Get-FileHash -LiteralPath $stagedInstalled).Hash -cne $launcherHash) { throw 'Staged launcher differs from original.' }
$zip=Join-Path $stage 'bundle.zip'
$hash=Join-Path $stage 'bundle.sha256'
[IO.Compression.ZipFile]::CreateFromDirectory($payload,$zip,[IO.Compression.CompressionLevel]::Optimal,$false)
(Get-FileHash -LiteralPath $zip).Hash | Set-Content -LiteralPath $hash -Encoding ascii
$setup=Join-Path $output 'Installer/WitherInstaller.exe'
$portable=Join-Path $output 'Portable/WitherPortable.exe'
$setupVersion=[version]$Version
if($setupVersion -lt [version]'0.31.0'){
    $previewNumber=[int]($StageName -replace '^windows-x64-ui-preview-','')
    $setupVersion=[version]("0.31.$previewNumber")
}
$makeSetup=@{RuntimeDirectory=$dist;Version=$setupVersion;OutputFile=$setup;ExpectedBridgeDigest=$ExpectedBridgeDigest;ExpectedRuntimeDigest=$ExpectedRuntimeDigest}
if($ExistingBridge){$makeSetup.ExistingBridge=$ExistingBridge}
if($ExpectedExecutableHash){$makeSetup.ExpectedExecutableHash=$launcherHash}
if($VerifyUpgradeFrom){$makeSetup.VerifyUpgradeFrom=$VerifyUpgradeFrom}
if($SetupCaptureDirectory){$makeSetup.CaptureDirectory=$SetupCaptureDirectory}
& (Join-Path $PSScriptRoot 'Build-WitherWpfInstaller.ps1') @makeSetup | Out-Host
& $compiler @common '/define:PORTABLE' "/out:$portable" "/resource:$zip,bundle.zip" "/resource:$hash,bundle.sha256" $source $protocol $versionFile
if($LASTEXITCODE){throw 'Не удалось собрать WitherPortable.'}
if($ExpectedExecutableHash -and (Get-WitherEmbeddedLauncherDigest $portable) -cne $launcherHash){
    throw 'The Portable executable does not embed the audited EXE.'
}
function Invoke-PackageTest([string]$Executable,[string]$Test){
    $proc=Start-Process -FilePath $Executable -ArgumentList $Test -WindowStyle Hidden -PassThru -Environment @{QT_QPA_PLATFORM='windows';QT_QPA_PLATFORM_PLUGIN_PATH=$null;QT_QUICK_BACKEND='software';QT_PLUGIN_PATH=$null}
    if(!$proc.WaitForExit(90000)){Stop-Process -Id $proc.Id; throw "Тайм-аут $Test для $Executable"}
    if($proc.ExitCode){
        $log=Join-Path ([IO.Path]::GetTempPath()) 'WitherPreview-PackageError.txt'
        if(Test-Path -LiteralPath $log){Get-Content -LiteralPath $log}
        throw "$Test для ${Executable}: код $($proc.ExitCode)"
    }
    "OK: $([IO.Path]::GetFileName($Executable)) $Test"
}
Invoke-PackageTest $uninstall '--self-test'
foreach($exe in @($portable)){
    if((Get-Item -LiteralPath $exe).VersionInfo.ProductName -cne 'Wither'){throw 'Неверное имя продукта.'}
    Invoke-PackageTest $exe '--verify-bundle'
    Invoke-PackageTest $exe '--self-test'
}
$packageZip=Join-Path $output 'Wither-windows-x64.zip'
[IO.File]::Copy($zip,$packageZip,$false)
if($ExpectedExecutableHash){
    $archive=[IO.Compression.ZipFile]::OpenRead($packageZip)
    try{
        $entries=@($archive.Entries | Where-Object FullName -ieq 'bin/Wither.exe')
        if($entries.Count -ne 1 -or $entries[0].FullName -cne 'bin/Wither.exe'){
            throw 'Audited package ZIP does not contain exactly one canonical launcher.'
        }
        $entryStream=$entries[0].Open()
        try{
            if([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($entryStream)) -cne $launcherHash){
                throw 'Packaged ZIP launcher does not match the audited EXE.'
            }
        }finally{$entryStream.Dispose()}
    }finally{$archive.Dispose()}
}
$checks=@()
foreach($exe in @($setup,$portable,(Join-Path $output 'Wither-windows-x64.zip'))){
    $file=Get-Item -LiteralPath $exe
    $relative=[IO.Path]::GetRelativePath($output,$file.FullName).Replace('\','/')
    $checks+= ('{0}  {1}' -f (Get-FileHash -LiteralPath $file.FullName).Hash,$relative)
}
$checks | Set-Content -LiteralPath (Join-Path $output 'SHA256SUMS.txt') -Encoding ascii
if((Get-WitherRuntimeDigest $dist) -cne $ExpectedRuntimeDigest){throw 'Runtime changed during packaging.'}
$packageParent=[IO.Path]::GetDirectoryName($packages)
Assert-WitherDirectoryChain $packageParent
[IO.Directory]::CreateDirectory($packageParent)|Out-Null
Assert-WitherDirectoryChain $packageParent
[IO.Directory]::Move($output,$packages)
Get-ChildItem -LiteralPath $packages -Filter '*.exe' -Recurse | Select-Object FullName,Length
