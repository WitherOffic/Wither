[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$dist = Join-Path $root 'dist'
$build = Join-Path $dist ('publish-' + [Guid]::NewGuid().ToString('N'))
$name = 'WitherServerManager.exe'
$output = Join-Path $dist $name

if (Test-Path -LiteralPath $dist) {
    if ((Get-Item -LiteralPath $dist -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) {
        throw 'Каталог dist должен быть обычной папкой.'
    }
}
if ($existing = Get-Item -LiteralPath $output -Force -ErrorAction SilentlyContinue) {
    if ($existing.PSIsContainer -or ($existing.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'Путь готового EXE должен указывать на обычный файл.'
    }
}

New-Item -ItemType Directory -Path $build -Force | Out-Null
try {
    $project = Join-Path $root 'src/WitherServerManager/WitherServerManager.csproj'
    & dotnet publish $project -c Release -o $build
    if ($LASTEXITCODE -ne 0) { throw 'dotnet publish завершился с ошибкой.' }

    $files = @(Get-ChildItem -LiteralPath $build -Force)
    if ($files.Count -ne 1 -or $files[0].Name -cne $name -or $files[0].PSIsContainer) {
        throw "Публикация должна содержать только $name. Получено: $($files.Name -join ', ')."
    }
    try {
        [IO.File]::Move($files[0].FullName, $output, $true)
    }
    catch {
        $cause = $_.Exception.GetBaseException()
        if ($cause -isnot [UnauthorizedAccessException] -and $cause -isnot [IO.IOException]) { throw }
        if (-not (Get-Process -Name 'WitherServerManager' -ErrorAction SilentlyContinue | Where-Object Path -EQ $output)) { throw }
        $version = $files[0].VersionInfo.ProductVersion
        if ($version -notmatch '\A\d+(?:\.\d+){1,3}\z') { throw }
        $output = Join-Path $dist "WitherServerManager-$version.exe"
        if (Test-Path -LiteralPath $output) {
            $output = Join-Path $dist "WitherServerManager-$version-$([Guid]::NewGuid().ToString('N').Substring(0,8)).exe"
        }
        [IO.File]::Move($files[0].FullName, $output)
    }
    Write-Host $output
    $hash = (Get-FileHash -LiteralPath $output -Algorithm SHA256).Hash.ToLowerInvariant()
    Write-Host "SHA-256 $hash"
}
finally {
    if ((Test-Path -LiteralPath $build) -and -not (Get-ChildItem -LiteralPath $build -Force | Select-Object -First 1)) {
        Remove-Item -LiteralPath $build
    }
}
