#requires -Version 7.4
# Local packaging checks: never run the production Main, use a signing key or create an installer.
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if(!$IsWindows){throw 'Windows required.'}
$repo=Split-Path -Parent $PSScriptRoot
. (Join-Path $repo 'tools/Assert-WitherRuntime.ps1')
function Assert-WitherFixtureRefused([scriptblock]$Action,[string]$Case) {
    try { & $Action | Out-Null }
    catch { Write-Output "PASS $Case"; return }
    throw "Expected refusal: $Case"
}
$lab=[IO.Directory]::CreateTempSubdirectory('Wither-package-checks-').FullName
try {
    $preview='windows-x64-ui-preview-999998'
    $source=Get-WitherDeploymentTarget $lab $preview
    $stage=Join-Path $lab 'stage'
    foreach($part in 'bin','qml/QtQuick','plugins/platforms'){
        [void][IO.Directory]::CreateDirectory((Join-Path $source $part))
    }
    foreach($part in 'bin/Wither.exe','bin/Qt6Core.dll','plugins/platforms/qwindows.dll','qml/QtQuick/qmldir'){
        [IO.File]::WriteAllText((Join-Path $source $part),"fixture-$part")
    }
    $digest=Get-WitherRuntimeDigest $source
    [void][IO.Directory]::CreateDirectory($stage)
    Copy-WitherRuntime $source $stage $digest
    if($digest -cnotmatch '^[A-F0-9]{64}$' -or (Get-WitherRuntimeDigest $stage) -cne $digest){throw 'Digest mismatch'}
    'PASS complete tree copy'
    Assert-WitherFixtureRefused {Get-WitherDeploymentTarget $lab $preview} 'existing Preview'
    Assert-WitherFixtureRefused {Get-WitherDeploymentTarget $lab 'preview'} 'invalid Preview name'
    Assert-WitherFixtureRefused {Copy-WitherRuntime $source $stage $digest} 'merge'
    $plugin=Join-Path $source 'plugins/platforms/qwindows.dll'
    $pin=Get-WitherCheckedDigest $plugin
    if((Get-WitherCheckedDigest $plugin $pin) -cne $pin){throw 'Unexpected file digest.'}
    'PASS file pinned before packaging'
    [IO.File]::WriteAllText($plugin,'changed-plugins/platforms/qwindows.dll')
    Assert-WitherFixtureRefused {Get-WitherCheckedDigest $plugin $pin} 'changed package input'
    if((Get-WitherRuntimeDigest $source) -ceq $digest){throw 'Changed plugin unnoticed'}
    $fresh=[IO.Directory]::CreateDirectory((Join-Path $lab 'fresh')).FullName
    Assert-WitherFixtureRefused {Copy-WitherRuntime $source $fresh $digest} 'plugin changed before staging'
    if([IO.Directory]::GetFileSystemEntries($fresh).Length){throw 'Unexpected partial copy'}
    $junction=Join-Path $source 'qml/redirected'
    [void](New-Item -Path $junction -ItemType Junction -Target $fresh)
    try {
        Assert-WitherFixtureRefused {Get-WitherRuntimeDigest $source} 'redirected subtree'
        Assert-WitherFixtureRefused {Assert-WitherDirectoryChain (Join-Path $junction 'child')} 'redirected output parent'
    } finally { [IO.Directory]::Delete($junction,$false) }
    $zip=Join-Path $lab 'fixture.zip'
    [IO.Compression.ZipFile]::CreateFromDirectory($stage,$zip)
    $hash=Join-Path $lab 'fixture.sha256'
    [IO.File]::WriteAllText($hash,(Get-FileHash -LiteralPath $zip).Hash)
    $csc=Join-Path $env:WINDIR 'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
    foreach($mode in 'PORTABLE','LEGACY_BRIDGE'){
        $exe=Join-Path $lab "$mode-guard-tests.exe"
        & $csc '/nologo' '/target:exe' '/platform:x64' '/codepage:65001' '/main:PackageGuardTests' "/define:$mode" "/out:$exe" `
            '/r:System.Windows.Forms.dll' '/r:System.Drawing.dll' '/r:System.IO.Compression.dll' '/r:System.IO.Compression.FileSystem.dll' `
            "/resource:$zip,bundle.zip" "/resource:$hash,bundle.sha256" (Join-Path $repo 'packaging/Windows/Bootstrap.cs') `
            (Join-Path $repo 'packaging/Windows/DiscordProtocol.cs') (Join-Path $PSScriptRoot 'windows-package-guards.cs')
        if($LASTEXITCODE){throw "Compiler failed: $mode"}
        Write-Output $mode
        & $exe
        if($LASTEXITCODE){throw "Fixture checks failed: $mode"}
    }
} finally {
    $prefix=[IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd('\')+'\Wither-package-checks-'
    if([IO.Path]::GetFullPath($lab).StartsWith($prefix,[StringComparison]::OrdinalIgnoreCase)){
        [IO.Directory]::Delete($lab,$true)
    }
}
