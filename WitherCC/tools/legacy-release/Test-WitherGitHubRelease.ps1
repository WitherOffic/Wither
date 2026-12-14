#requires -Version 7.4
[CmdletBinding(DefaultParameterSetName='Local')]
param(
    [Parameter(Mandatory,ParameterSetName='Local')][string]$ReleaseDirectory,
    [Parameter(Mandatory,ParameterSetName='Live')][switch]$Live,
    [Parameter(Mandatory)][string]$PublicKeyFile,
    [string]$Repository = 'WitherOffic/Wither'
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if($Repository -notmatch '\A[A-Za-z0-9][A-Za-z0-9-]{0,38}/[A-Za-z0-9_.-]{1,100}\z'){throw 'Invalid GitHub repository.'}
$keyFile=Get-Item -LiteralPath $PublicKeyFile
if($keyFile.PSIsContainer -or $keyFile.Length -gt 1024){throw 'Expected pinned public key (base64 SPKI).'}
$key=[Convert]::FromBase64String([IO.File]::ReadAllText($keyFile.FullName).Trim())
$handler=[System.Net.Http.SocketsHttpHandler]::new()
$handler.AllowAutoRedirect=$false
$handler.UseCookies=$false
$client=[System.Net.Http.HttpClient]::new($handler)
$client.Timeout=[TimeSpan]::FromMinutes(3)
$client.DefaultRequestHeaders.UserAgent.ParseAdd('WitherReleaseVerifier/1')
$deadline=[Threading.CancellationTokenSource]::new([TimeSpan]::FromMinutes(3))
$token=$deadline.Token
$hosts=@('github.com','release-assets.githubusercontent.com','objects.githubusercontent.com')
function Fetch([Uri]$url,[long]$limit,[string]$file=''){
    for($i=0;$i -lt 6;$i++){
        if($url.Scheme -cne 'https' -or !$url.IsDefaultPort -or $url.UserInfo -or $url.Host -notin $hosts){throw 'Untrusted release URL or redirect.'}
        $r=$client.GetAsync($url,[System.Net.Http.HttpCompletionOption]::ResponseHeadersRead,$token).GetAwaiter().GetResult()
        try{
            if([int]$r.StatusCode -in 301,302,303,307,308){
                if(!$r.Headers.Location){throw 'Missing redirect location.'}
                $url=[Uri]::new($url,$r.Headers.Location)
                continue
            }
            $null=$r.EnsureSuccessStatusCode()
            if($null -ne $r.Content.Headers.ContentLength -and $r.Content.Headers.ContentLength -gt $limit){throw 'Response is too large.'}
            $in=$r.Content.ReadAsStream($token)
            $out=if($file){[IO.File]::Open($file,[IO.FileMode]::CreateNew)}else{[IO.MemoryStream]::new()}
            try{
                $buf=[byte[]]::new(65536)
                $count=0L
                while(($n=$in.ReadAsync($buf,0,$buf.Length,$token).GetAwaiter().GetResult()) -gt 0){
                    $count+=$n
                    if($count -gt $limit){throw 'Response exceeded size limit.'}
                    $out.Write($buf,0,$n)
                }
                if(!$file){return ,$out.ToArray()}
                return
            }finally{$out.Dispose();$in.Dispose()}
        }finally{$r.Dispose()}
    }
    throw 'Too many release redirects.'
}
if(-not ('WitherReleaseVerifier' -as [type])){
    Add-Type -TypeDefinition @"
using System;
using System.Security.Cryptography;

public static class WitherReleaseVerifier
{
    public static bool Verify(byte[] key, byte[] payload, byte[] signature)
    {
        using var ecdsa = ECDsa.Create();
        ecdsa.ImportSubjectPublicKeyInfo(key, out int used);
        return used == key.Length &&
            ecdsa.ExportParameters(false).Curve.Oid.Value == "1.2.840.10045.3.1.7" &&
            ecdsa.VerifyData(payload, signature, HashAlgorithmName.SHA256, DSASignatureFormat.Rfc3279DerSequence);
    }
}
"@
}
$tmp=$null
try{
    $assetName='Wither.exe'
    if($Live){
        $bytes=Fetch "https://github.com/$Repository/releases/latest/download/release.json" 64KB
    }else{
        $manifest=Get-Item -LiteralPath (Join-Path $ReleaseDirectory 'release.json')
        if($manifest.Length -lt 1 -or $manifest.Length -gt 64KB){throw 'Manifest outside size limit.'}
        $bytes=[IO.File]::ReadAllBytes($manifest.FullName)
    }
    $utf=[Text.UTF8Encoding]::new($false,$true)
    $envelope=$utf.GetString($bytes) | ConvertFrom-Json
    $payload=[Convert]::FromBase64String($envelope.Payload)
    $signature=[Convert]::FromBase64String($envelope.Signature)
    if(![WitherReleaseVerifier]::Verify($key,$payload,$signature)){
        throw 'Release signature invalid.'
    }
    $meta=$utf.GetString($payload) | ConvertFrom-Json
    $expected='https://github.com/{0}/releases/download/v{1}/{2}' -f $Repository,$meta.Version,$assetName
    # Existing signed v0.27.22 contains the original immutable asset URL; Github redirects it.
    $legacy = $Live -and $Repository -ceq 'WitherOffic/Wither' -and $meta.Version -ceq '0.27.22' -and
        $meta.Url -ceq 'https://github.com/WitherOffic/WithMineManager/releases/download/v0.27.22/Wither.exe'
    if($meta.Version -notmatch '\A[0-9]+\.[0-9]+\.[0-9]+\z' -or (!$legacy -and $meta.Url -cne $expected) -or
       $meta.Size -isnot [long] -or $meta.Size -lt 128 -or $meta.Size -gt 512MB -or $meta.Sha256 -notmatch '\A[0-9a-f]{64}\z' -or
       ($meta.PSObject.Properties['Notes'] -and $meta.Notes.Length -gt 1200)){
        throw 'Signed metadata does not match the Wither release channel.'
    }
    if($Live){
        $tmp=[IO.Path]::Combine([IO.Path]::GetTempPath(),'wither-release-'+[Guid]::NewGuid().ToString('N')+'.exe')
        Fetch "https://github.com/$Repository/releases/latest/download/$assetName" $meta.Size $tmp
        $exe=Get-Item -LiteralPath $tmp
    }else{
        $exe=Get-Item -LiteralPath (Join-Path $ReleaseDirectory $assetName)
    }
    if($exe.PSIsContainer -or $exe.Length -ne $meta.Size -or
       (Get-FileHash -LiteralPath $exe.FullName).Hash -ine $meta.Sha256 -or
       $exe.VersionInfo.ProductName -cne 'Wither' -or $exe.VersionInfo.ProductVersion -cne $meta.Version){
        throw 'Executable metadata, length, or SHA-256 does not match the manifest.'
    }
    Write-Output "Wither $($meta.Version): fixed public key, signed manifest and exact EXE verified."
}finally{

    $deadline.Dispose()
    $client.Dispose()
    if($tmp -and [IO.File]::Exists($tmp)){[IO.File]::Delete($tmp)}
}
