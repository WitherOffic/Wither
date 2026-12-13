[CmdletBinding()]
param([string]$DataPath,[string]$MrpackSmoke,[string]$JavaHome)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$exe=Join-Path $root 'build\windows-release\Wither.exe'
$qt=Join-Path $root '.tools\Qt\6.8.3\mingw_64\bin'
$compiler=Join-Path $root '.tools\Qt\Tools\mingw1310_64\bin'
if(!(Test-Path -LiteralPath $exe -PathType Leaf)){throw "Build Wither first: $exe"}
if(!(Test-Path -LiteralPath (Join-Path $qt 'Qt6Core.dll') -PathType Leaf)){throw "Qt SDK not found: $qt"}
$oldPath=$env:PATH
$oldJavaHome=$env:JAVA_HOME
try {
    $env:PATH="$qt;$compiler;$oldPath"
    if($JavaHome) {
        $chosenJava=(Resolve-Path -LiteralPath $JavaHome).Path
        if(!(Test-Path -LiteralPath (Join-Path $chosenJava 'bin\java.exe') -PathType Leaf)){
            throw "Java executable not found under: $chosenJava"
        }
        $env:JAVA_HOME=$chosenJava
    }
    if($MrpackSmoke) {
        $archive=(Resolve-Path -LiteralPath $MrpackSmoke).Path
        & $exe --mrpack-ui-live-test $archive
    } else {
        if(!$DataPath){$DataPath=Join-Path $root 'build\wither-dev-data'}
        $absolute=[IO.Path]::GetFullPath($DataPath)
        & $exe --portable-data $absolute
    }
    exit $LASTEXITCODE
} finally {
    $env:PATH=$oldPath
    $env:JAVA_HOME=$oldJavaHome
}