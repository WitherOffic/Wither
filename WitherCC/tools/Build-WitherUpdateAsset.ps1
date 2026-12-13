#requires -Version 7.4
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$RuntimeDirectory,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [Parameter(Mandatory)][string]$Version,
    [Parameter(Mandatory)][uri]$AssetUrl,
    [ValidatePattern("\A[0-9A-Fa-f]{64}\z")][string]$ExpectedRuntimeDigest
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if(!$IsWindows -or !$AssetUrl.IsAbsoluteUri -or $AssetUrl.Scheme -cne 'https' -or
   $AssetUrl.UserInfo -or $AssetUrl.Query -or $AssetUrl.Fragment -or !$AssetUrl.IsDefaultPort -or
   !$AssetUrl.AbsolutePath.EndsWith('.zip',[StringComparison]::OrdinalIgnoreCase)){
    throw 'Windows C++ update preparation requires an exact HTTPS ZIP asset URL.'
}
. (Join-Path $PSScriptRoot 'Assert-WitherReleaseIdentity.ps1')
. (Join-Path $PSScriptRoot 'Assert-WitherRuntime.ps1')
function Assert-PlainPath([string]$path){
    $full=[IO.Path]::GetFullPath($path)
    if($full.StartsWith('\\')){throw 'UNC media paths are not supported.'}
    for($p=$full;$p;$p=[IO.Path]::GetDirectoryName($p)){
        if((Test-Path -LiteralPath $p) -and
           ((Get-Item -LiteralPath $p -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)){
            throw "Media path has a reparse point: $p"
        }
    }
    $full
}
$source=Assert-PlainPath $RuntimeDirectory
$out=Assert-PlainPath $OutputDirectory
if(!(Test-Path -LiteralPath $source -PathType Container) -or (Test-Path -LiteralPath $out)){
    throw 'Choose an existing Qt runtime and a new output directory.'
}
$before=Get-WitherRuntimeDigest $source
if($ExpectedRuntimeDigest -and $ExpectedRuntimeDigest -ine $before){throw 'Runtime changed since preflight.'}
$media=(Get-Item -LiteralPath (Assert-PlainPath (Join-Path $source 'bin/Wither.exe'))).VersionInfo
if($media.ProductName -cne 'Wither' -or $media.Comments -cne "Wither C++ release: $Version"){
    throw 'Online update assets require a release-bound Wither runtime.'
}
Assert-WitherReleaseIdentity $media $Version
$allowed=@('bin','demo','plugins','qml','translations')
$required=@('bin/Wither.exe','bin/qt.conf','bin/Qt6Core.dll','bin/Qt6Gui.dll','bin/Qt6Network.dll',
            'bin/Qt6Qml.dll','bin/Qt6Quick.dll','bin/Qt6QuickControls2.dll','plugins/platforms/qwindows.dll',
            'qml/QtQuick/qmldir','qml/QtQuick/Controls/Basic/qmldir')
$rows=[Collections.Generic.SortedDictionary[string,IO.FileInfo]]::new([StringComparer]::Ordinal)
$names=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
$dirs=[Collections.Generic.Queue[IO.DirectoryInfo]]::new()
foreach($item in Get-ChildItem -LiteralPath $source -Force){
    if($item.Name -cnotin $allowed -or $item -isnot [IO.DirectoryInfo] -or
       ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)){
        throw "Unexpected runtime top-level entry: $($item.Name). Use the runtime directory, not the portable archive."
    }
    $dirs.Enqueue($item)
}
[long]$bytes=0
while($dirs.Count){
    foreach($part in Get-ChildItem -LiteralPath ($dirs.Dequeue().FullName) -Force){
        if($part.Attributes -band [IO.FileAttributes]::ReparsePoint){throw "Unexpected link: $($part.Name)"}
        $rel=[IO.Path]::GetRelativePath($source,$part.FullName).Replace('\','/')
        if($rel.Length -gt 240 -or $rel -match '[\x00-\x1f:*?<>|"]' -or
           !$names.Add($rel.Normalize([Text.NormalizationForm]::FormC)) -or $names.Count -gt 4096){
            throw "Unexpected runtime entry: $rel"
        }
        if($part -is [IO.DirectoryInfo]){$dirs.Enqueue($part);continue}
        $sections=$rel.Split('/')
        $leaf=$sections[-1]
        $ext=[IO.Path]::GetExtension($leaf).ToLowerInvariant()
        $accept=switch -CaseSensitive ($sections[0]){
            'bin' {$sections.Count -eq 2 -and ($leaf -cin 'Wither.exe','qt.conf' -or $ext -ceq '.dll')}
            'plugins' {$sections.Count -ge 3 -and $ext -ceq '.dll'}
            'qml' {$sections.Count -ge 3 -and ($leaf -ceq 'qmldir' -or $ext -cin '.dll','.qml','.qmltypes','.js','.mjs','.json')}
            'translations' {$sections.Count -eq 2 -and $ext -ceq '.qm'}
            'demo' {$sections.Count -eq 2 -and $leaf -cin 'instances.json','library-reference.json'}
        }
        $bytes+=$part.Length
        if(!$accept -or $part -isnot [IO.FileInfo] -or $part.Length -gt 192MB -or $bytes -gt 512MB){
            throw "Entry is not allowed in an online update: $rel"
        }
        $rows.Add($rel,$part)
    }
}
foreach($need in $required){if(!$rows.ContainsKey($need) -or $rows[$need].Length -eq 0){throw "Incomplete runtime: $need"}}
[IO.Directory]::CreateDirectory($out)|Out-Null
$zipPath=Join-Path $out 'Wither-update-windows-x64.zip'
$target=[IO.File]::Open($zipPath,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
try {
    $zip=[IO.Compression.ZipArchive]::new($target,[IO.Compression.ZipArchiveMode]::Create,$true)
    try{
        foreach($row in $rows.GetEnumerator()){
            $actual=Assert-PlainPath $row.Value.FullName
            $stream=[IO.File]::Open($actual,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
            try {
                if($stream.Length -ne $row.Value.Length){throw "Runtime changed: $($row.Key)"}
                $entry=$zip.CreateEntry($row.Key,[IO.Compression.CompressionLevel]::Fastest)
                $entry.LastWriteTime=[DateTimeOffset]::new(2000,1,1,0,0,0,[TimeSpan]::Zero)
                $entryStream=$entry.Open()
                try {$stream.CopyTo($entryStream)} finally {$entryStream.Dispose()}
            } finally {$stream.Dispose()}
        }
    } finally {$zip.Dispose()}
    $target.Flush($true)
} finally {$target.Dispose()}
if((Get-WitherRuntimeDigest $source) -cne $before){throw 'Runtime changed while creating the update ZIP; no signable payload was prepared.'}
$result=[ordered]@{
    Product='WitherCC';Platform='windows-x64';Channel='stable';Package='portable-zip'
    Version=$Version;Url=$AssetUrl.AbsoluteUri;Size=(Get-Item -LiteralPath $zipPath).Length
    Sha256=(Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash
}
# This is not a feed or a signature. The release key must never be supplied to this tool.
$result | ConvertTo-Json -Compress | Set-Content -LiteralPath (Join-Path $out 'payload.unsigned.json') -NoNewline -Encoding utf8NoBOM
Get-Item -LiteralPath $zipPath

