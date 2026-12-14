#requires -Version 7.4
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FeedUrl,
    [Parameter(Mandatory)][string]$AssetUrl,
    [Parameter(Mandatory)][string]$PrivateKeyPath,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [ValidatePattern('\A[0-9]+\.[0-9]+\.[0-9]+\z')][string]$Version,
    [ValidateLength(0,1200)][string]$Notes = '',
    [string]$ExpectedPublicKeyPath,
    [string]$RestoreSource,
    [string]$ExistingExecutable,
    [ValidatePattern('\A[0-9A-Fa-f]{64}\z')][string]$ExpectedExecutableHash,
    [Security.SecureString]$Passphrase,
    [switch]$RememberPassphrase
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if (-not $IsWindows) { throw 'Подготовка Windows EXE требует Windows.' }

$name = 'Wither.exe'
$builtName = 'WitherServerManager.exe'
function Read-HttpsUrl([string]$value) {
    $u = $null
    if (-not [Uri]::TryCreate($value, [UriKind]::Absolute, [ref]$u) -or
        $u.Scheme -cne 'https' -or -not $u.Host -or $u.UserInfo -or $u.Fragment -or
        $u.Query -or $value -match '[\r\n;,"<>]' ) {
        throw 'Нужен постоянный HTTPS-адрес без логина, токена, параметров и фрагмента.'
    }
    return $u
}

$feed = Read-HttpsUrl $FeedUrl
$asset = Read-HttpsUrl $AssetUrl
if ($feed.Segments[-1] -cne 'release.json' -or $asset.Segments[-1] -cne $name -or
    $feed.AbsoluteUri -ceq $asset.AbsoluteUri) {
    throw "Ссылка на манифест должна оканчиваться на release.json, ссылка на сборку — на $name."
}
$source = Split-Path -Parent $PSScriptRoot
$project = Join-Path $source 'src/WitherServerManager/WitherServerManager.csproj'
$keyPath = (Resolve-Path -LiteralPath $PrivateKeyPath).ProviderPath
$keyInfo = Get-Item -LiteralPath $keyPath
if ($keyInfo.PSIsContainer -or $keyInfo.Length -gt 16384) { throw 'Нужен файл зашифрованного ключа PEM.' }
$sourceRoot = [IO.Path]::TrimEndingDirectorySeparator($source) + [IO.Path]::DirectorySeparatorChar
if ($keyPath.StartsWith($sourceRoot, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Закрытый ключ нельзя хранить в репозитории.'
}
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if (Test-Path -LiteralPath $out) { throw 'Укажи новый пустой путь для релиза. Существующую папку я не перезаписываю.' }

if (-not ('WitherReleaseSigner' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Security;
using System.Security.Cryptography;

public static class WitherReleaseSigner
{
    public static ECDsa Open(string path, SecureString password)
    {
        string pem = File.ReadAllText(path);
        if (!pem.Contains("-----BEGIN ENCRYPTED PRIVATE KEY-----", StringComparison.Ordinal))
            throw new InvalidDataException("Expected encrypted PKCS#8 PEM.");
        var handle = Marshal.SecureStringToBSTR(password);
        var key = ECDsa.Create();
        try
        {
            key.ImportFromEncryptedPem(pem, Marshal.PtrToStringBSTR(handle));
            if (key.ExportParameters(false).Curve.Oid.Value != "1.2.840.10045.3.1.7")
                throw new CryptographicException("Expected ECDSA P-256.");
            return key;
        }
        catch
        {
            key.Dispose();
            throw;
        }
        finally { Marshal.ZeroFreeBSTR(handle); }
    }

    public static byte[] Sign(ECDsa key, byte[] payload)
    {
        var signature = key.SignData(payload, HashAlgorithmName.SHA256, DSASignatureFormat.Rfc3279DerSequence);
        if (!key.VerifyData(payload, signature, HashAlgorithmName.SHA256, DSASignatureFormat.Rfc3279DerSequence))
            throw new CryptographicException("Signature check failed.");
        return signature;
    }
}
'@
}
# Optional local convenience; never write a password or key to the release directory.
$cachePath = $null
if ($RememberPassphrase) {
    if (!$ExpectedPublicKeyPath -or !$env:LOCALAPPDATA) {
        throw 'Remembering the signing password requires a pinned public key and a Windows user profile.'
    }
    $cachePath = Join-Path $env:LOCALAPPDATA 'WitherReleaseSigning/release-passphrase.dpapi'
}
$key = $null
$ownPass = $null -eq $Passphrase
$savePassphrase = $false
try {
    if ($ownPass -and $cachePath -and (Test-Path -LiteralPath $cachePath -PathType Leaf)) {
        try {
            if ((Get-Item -LiteralPath $cachePath).Length -gt 32768) {
                throw 'Invalid cached password.'
            }
            $Passphrase = ConvertTo-SecureString -String ([IO.File]::ReadAllText($cachePath)) -ErrorAction Stop
            $key = [WitherReleaseSigner]::Open($keyPath, $Passphrase)
        } catch {
            if ($Passphrase) { $Passphrase.Dispose(); $Passphrase = $null }
            Write-Warning 'Сохранённый пароль подписи не подошёл. Введи действующий пароль.'
        }
    }
    if ($null -eq $key) {
        if ($ownPass) {
            $prompt = 'Пароль ключа подписи Wither'
            if ($cachePath) { $prompt += ' (сохранится для этого профиля Windows)' }
            $Passphrase = Read-Host $prompt -AsSecureString
        }
        try {
            $key = [WitherReleaseSigner]::Open($keyPath, $Passphrase)
        } catch {
            if ($_.Exception.GetBaseException() -is [Security.Cryptography.CryptographicException]) {
                throw 'Не удалось открыть ключ подписи. Проверь пароль и запусти скрипт ещё раз.'
            }
            throw
        }
        $savePassphrase = $ownPass -and ($null -ne $cachePath)
    }
    $public = [Convert]::ToBase64String($key.ExportSubjectPublicKeyInfo())
    if ($ExpectedPublicKeyPath) {
        $pin = (Resolve-Path -LiteralPath $ExpectedPublicKeyPath).ProviderPath
        $expected = [IO.File]::ReadAllText($pin).Trim()
        if ($public -cne $expected) { throw 'Signing key differs from the pinned public key. Do not publish.' }
    }
    New-Item -ItemType Directory -Path $out | Out-Null
    if ($ExistingExecutable) {
        if (!$Version -or !$ExpectedPublicKeyPath -or !$ExpectedExecutableHash) { throw 'Для готового EXE укажите версию, закреплённый публичный ключ и ожидаемый SHA-256.' }
        $inputExe = Get-Item -LiteralPath $ExistingExecutable
        if ($inputExe.PSIsContainer -or $inputExe.VersionInfo.ProductName -cne 'Wither' -or $inputExe.VersionInfo.ProductVersion -cne $Version -or
            (Get-FileHash -LiteralPath $inputExe.FullName).Hash -ine $ExpectedExecutableHash) {
            throw 'Готовый EXE не совпадает с заявленной версией или контрольной суммой.'
        }
        [IO.File]::Copy($inputExe.FullName, (Join-Path $out $name), $false)
        if ((Get-FileHash -LiteralPath (Join-Path $out $name)).Hash -ine $ExpectedExecutableHash) { throw 'Копия EXE не совпадает. Релиз не подписан.' }
    } else {
        $publish = @('publish', $project, '-c', 'Release', '-r', 'win-x64', '--self-contained', 'true', '-o', $out,
            ('-p:WitherUpdateFeed=' + $feed.AbsoluteUri), ('-p:WitherUpdatePublicKey=' + $public))
        if ($Version) { $publish += '-p:Version=' + $Version }
        if ($RestoreSource) { $publish += @('--source', $RestoreSource) }
        & dotnet @publish
        if ($LASTEXITCODE -ne 0) { throw 'Сборка не удалась. Релиз не подписан.' }
        $files = @(Get-ChildItem -LiteralPath $out -Force)
        if ($files.Count -ne 1 -or $files[0].Name -cne $builtName -or $files[0].PSIsContainer) {
            throw 'Ожидался один переносимый Windows EXE. Релиз не подписан.'
        }
        [IO.File]::Move($files[0].FullName, (Join-Path $out $name))
    }
    $file = Get-Item -LiteralPath (Join-Path $out $name)
    $versionInfo = $file.VersionInfo
    if ($versionInfo.ProductName -cne 'Wither' -or $versionInfo.ProductVersion -notmatch '\A[0-9]+\.[0-9]+\.[0-9]+\z' -or
        ($Version -and $versionInfo.ProductVersion -cne $Version) -or $file.Length -lt 128 -or $file.Length -gt 512MB) {
        throw 'Размер, версия или имя продукта EXE не соответствует Wither.'
    }
    $payload = [ordered]@{
        Version = $versionInfo.ProductVersion
        Url = $asset.AbsoluteUri
        Size = $file.Length
        Sha256 = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash
        Notes = $Notes
    }
    $utf8 = [Text.UTF8Encoding]::new($false)
    $bytes = $utf8.GetBytes(($payload | ConvertTo-Json -Compress))
    $envelope = [ordered]@{
        Payload = [Convert]::ToBase64String($bytes)
        Signature = [Convert]::ToBase64String([WitherReleaseSigner]::Sign($key, $bytes))
    }
    [IO.File]::WriteAllText((Join-Path $out 'release.json'), ($envelope | ConvertTo-Json -Compress), $utf8)
    if ($savePassphrase) {
        $tmp = $cachePath + '.' + [Guid]::NewGuid().ToString('N') + '.tmp'
        try {
            [IO.Directory]::CreateDirectory((Split-Path -Parent $cachePath)) | Out-Null
            $protected = ConvertFrom-SecureString -SecureString $Passphrase -ErrorAction Stop
            [IO.File]::WriteAllText($tmp, $protected, $utf8)
            [IO.File]::Move($tmp, $cachePath, $true)
            Write-Host 'Пароль подписи сохранён для этого профиля Windows.'
        } catch {
            Write-Warning 'Релиз подписан, но Windows не сохранила пароль. При следующей сборке он потребуется снова.'
        } finally {
            if ([IO.File]::Exists($tmp)) {
                Remove-Item -LiteralPath $tmp -Force -ErrorAction SilentlyContinue
            }
        }
    }
    Write-Host "Wither $($payload.Version) подготовлен: $out"
    Write-Host "SHA-256 $($payload.Sha256)"
    Write-Host 'Ничего не отправлено. Для нового релиза добавьте Wither.exe и release.json в один черновик. Назначайте Latest только после загрузки обоих файлов.'
}
finally {
    if ($key) { $key.Dispose() }
    if ($ownPass -and $Passphrase) { $Passphrase.Dispose() }
}
