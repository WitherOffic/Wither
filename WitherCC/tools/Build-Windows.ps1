[CmdletBinding()]
param([string]$QtPath,[string]$CompilerBin,[int]$Jobs=4,[switch]$Deploy,
      [ValidatePattern('\Awindows-x64-ui-preview-[1-9][0-9]{0,5}\z')][string]$StageName='windows-x64-ui-preview-98')
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
if($Deploy){
    . (Join-Path $PSScriptRoot 'Assert-WitherRuntime.ps1')
    $dist=Join-Path $root 'dist'
    $target=Get-WitherDeploymentTarget $dist $StageName
}
$venv=Join-Path $root '.tools\venv\Scripts'
$cmake=Join-Path $venv 'cmake.exe'
$ctest=Join-Path $venv 'ctest.exe'
if(!(Test-Path -LiteralPath $cmake)){$cmake='cmake';$ctest='ctest'}
if(!$QtPath){$QtPath=Join-Path $root '.tools\Qt\6.8.3\mingw_64'}
if(!$CompilerBin){$CompilerBin=Join-Path $root '.tools\Qt\Tools\mingw1310_64\bin'}
$cpp=Join-Path $CompilerBin 'g++.exe'
if(!(Test-Path -LiteralPath $cpp)){throw "MinGW compiler not found: $cpp"}
if(!(Test-Path -LiteralPath (Join-Path $QtPath 'bin\Qt6Core.dll'))){throw "Qt SDK not found: $QtPath"}
$env:PATH="$venv;$CompilerBin;$(Join-Path $QtPath 'bin');$env:PATH"
$build=Join-Path $root 'build\windows-release'
$zlibArgs=@()
$zlibRoot=Join-Path (Split-Path -Parent $CompilerBin) 'x86_64-w64-mingw32'
if((Test-Path -LiteralPath (Join-Path $zlibRoot 'include\zlib.h')) -and (Test-Path -LiteralPath (Join-Path $zlibRoot 'lib\libz.a'))){
    $zlibArgs+=@("-DZLIB_INCLUDE_DIR=$(Join-Path $zlibRoot 'include')","-DZLIB_LIBRARY=$(Join-Path $zlibRoot 'lib\libz.a')")
}
& $cmake @zlibArgs -S $root -B $build -G Ninja '-DCMAKE_BUILD_TYPE=Release' "-DCMAKE_PREFIX_PATH=$QtPath" "-DCMAKE_CXX_COMPILER=$cpp"
if($LASTEXITCODE){exit $LASTEXITCODE}
& $cmake --build $build --parallel ([Math]::Max(1,$Jobs))
if($LASTEXITCODE){exit $LASTEXITCODE}
& $ctest --test-dir $build --output-on-failure
if($LASTEXITCODE){exit $LASTEXITCODE}
if($Deploy){
    Assert-WitherDirectoryChain $dist
    $stage=Join-Path $dist ('.wither-stage-'+[guid]::NewGuid().ToString('N'))
    & $cmake --install $build --prefix $stage
    if($LASTEXITCODE){exit $LASTEXITCODE}
    [void](Get-WitherRuntimeDigest $stage)
    [IO.Directory]::Move($stage,$target)
}








