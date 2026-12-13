[CmdletBinding()]
param([switch]$Prepare, [switch]$UiBuild, [string]$JavaHome)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root 'build\windows-release\Wither.exe'
if ($UiBuild -and !(Test-Path -LiteralPath $exe -PathType Leaf)) { $exe = Join-Path $root 'build\windows-release\Wither-UI.exe' }
$qt = Join-Path $root '.tools\Qt\6.8.3\mingw_64\bin'
$compiler = Join-Path $root '.tools\Qt\Tools\mingw1310_64\bin'
$data = Join-Path $root 'build\local-smoke-vanilla-1201'
if (!$JavaHome) { $JavaHome = Join-Path $root 'build\wither-fixtures\java17\runtime\jdk-17.0.21.1+2-jre' }
$java = (Resolve-Path -LiteralPath $JavaHome).Path
if (!(Test-Path -LiteralPath (Join-Path $java 'bin\java.exe') -PathType Leaf)) { throw "Java 17 not found: $java" }
if (!(Test-Path -LiteralPath $exe -PathType Leaf) -or !(Test-Path -LiteralPath (Join-Path $qt 'Qt6Core.dll') -PathType Leaf)) { throw 'Build Wither and make its local Qt SDK available first.' }
$oldPath = $env:PATH
$oldJava = $env:JAVA_HOME
$oldPlatform = $env:QT_QPA_PLATFORM
$oldQuick = $env:QT_QUICK_BACKEND
try {
    $env:PATH = "$qt;$compiler;$oldPath"
    $env:JAVA_HOME = $java
    if ($Prepare) {
        $env:QT_QPA_PLATFORM = 'offscreen'
        $env:QT_QUICK_BACKEND = 'software'
        if (Test-Path -LiteralPath $data) { throw "Preparation refuses to replace an existing folder: $data" }
        $reports = Join-Path $root 'evidence\LocalVanillaAcceptance-01'
        New-Item -ItemType Directory -Force -Path $reports | Out-Null
        $stderr = Join-Path $reports 'prepare.stderr.log'
        $stdout = Join-Path $reports 'prepare.stdout.log'
        $process = Start-Process -FilePath $exe -ArgumentList @('--portable-data', ('"' + $data + '"'), '--prepare-local-smoke', '--test-java-home', ('"' + $java + '"')) -WindowStyle Hidden -PassThru -Wait -RedirectStandardError $stderr -RedirectStandardOutput $stdout
        Get-Content -LiteralPath $stderr
        exit $process.ExitCode
    }
    if (!(Test-Path -LiteralPath (Join-Path $data 'local-smoke-ready.txt') -PathType Leaf)) { throw "Prepare the isolated profile first: $data" }
    if (Get-NetTCPConnection -LocalPort 25577 -State Listen -ErrorAction SilentlyContinue) { throw 'Local port 25577 is already in use.' }
    Remove-Item Env:\QT_QPA_PLATFORM -ErrorAction SilentlyContinue
    Remove-Item Env:\QT_QUICK_BACKEND -ErrorAction SilentlyContinue
    $process = Start-Process -FilePath $exe -ArgumentList @('--portable-data', ('"' + $data + '"'), '--local-smoke') -PassThru
    Write-Output "Wither opened with isolated data: $data (PID $($process.Id))"
} finally {
    $env:PATH = $oldPath
    $env:JAVA_HOME = $oldJava
    $env:QT_QPA_PLATFORM = $oldPlatform
    $env:QT_QUICK_BACKEND = $oldQuick
}
