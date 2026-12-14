#requires -Version 7.4
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateRange(170,999999)][int]$Preview,
    [Parameter(Mandatory)][ValidatePattern('\A(?:0|[1-9][0-9]{0,3})\.(?:0|[1-9][0-9]{0,3})\.(?:0|[1-9][0-9]{0,3})\z')][string]$Version,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [string]$SourceRoot=(Split-Path -Parent $PSScriptRoot)
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if([version]$Version -lt [version]'0.31.0'){throw 'Expected a C++ release version.'}
$source=(Get-Item -LiteralPath $SourceRoot -Force)
$out=(Get-Item -LiteralPath $OutputDirectory -Force)
function AssertPlainDirectory([IO.DirectoryInfo]$dir){
    if(!$dir){throw 'Expected an existing directory.'}
    for($p=$dir;$p;$p=$p.Parent){
        if($p.Attributes -band [IO.FileAttributes]::ReparsePoint){throw "Linked path is not a source or output directory: $p"}
    }
}
AssertPlainDirectory $source
AssertPlainDirectory $out
$layout=[ordered]@{
    'src'=@('.c','.cpp','.h','.hpp','.in')
    'assets'=@('.html','.ico','.jpg','.md','.png','.svg','.ttf','.txt','.wav')
    'tests'=@('.bin','.cpp','.cs','.csproj','.h','.java','.json','.mrpack','.ps1','.qml','.spki')
    'packaging/Windows'=@('.cs','.csproj','.ico','.jpg','.manifest','.png','.xaml','.xml')
    'tools'=@('.ps1','.sh')
}
$rootNames=@('CMakeLists.txt','README.md','Release-Wither.cmd')
$archiveName=if([version]$Version -ge [version]"0.40.0"){"Wither-source-$Version.zip"}else{"Wither-source-preview-$Preview.zip"}
$archive=Join-Path $out.FullName $archiveName
$side=$archive+'.sha256'
if(Test-Path -LiteralPath $archive){throw 'Source snapshot already exists.'}
if(Test-Path -LiteralPath $side){throw 'Source checksum already exists.'}
foreach($branch in $layout.Keys){
    $prefix=[IO.Path]::GetFullPath((Join-Path $source.FullName $branch))
    if($out.FullName.Equals($prefix,[StringComparison]::OrdinalIgnoreCase) -or
       $out.FullName.StartsWith($prefix+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)){
        throw 'Write the snapshot outside the source file branches.'
    }
}
function GetInputs {
    $items=[Collections.Generic.SortedDictionary[string,IO.FileInfo]]::new([StringComparer]::Ordinal)
    $portable=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    function AddInput([IO.FileInfo]$f){
        if($f.Attributes -band [IO.FileAttributes]::ReparsePoint){throw "Source file is a link: $($f.Name)"}
        $rel=[IO.Path]::GetRelativePath($source.FullName,$f.FullName).Replace('\','/')
        if($rel -match '\A\.{1,2}/|(?:\A|/)\.(?:\.|/|\z)|[<>:"|?*\\]' -or !$portable.Add($rel)){
            throw "Ambiguous archive path: $rel"
        }
        $items.Add($rel,$f)
    }
    foreach($f in Get-ChildItem -LiteralPath $source.FullName -File -Force){
        if($f.Name -cin $rootNames -or $f.Extension -cin @('.qml','.js')){AddInput $f}
    }
    foreach($row in $layout.GetEnumerator()){
        $branch=$row.Key
        $queue=[Collections.Generic.Queue[IO.DirectoryInfo]]::new()
        $queue.Enqueue((Get-Item -LiteralPath (Join-Path $source.FullName $branch) -Force))
        while($queue.Count){
            $dir=$queue.Dequeue()
            AssertPlainDirectory $dir
            foreach($item in Get-ChildItem -LiteralPath $dir.FullName -Force){
                if($item.Name.StartsWith('.') -or $item.Name -iin @('bin','obj','build','dist','evidence','SetupParityLab')){continue}
                if($item.PSIsContainer){
                    if($branch -eq 'tools' -and $item.Name -cne 'legacy-release'){continue}
                    $queue.Enqueue($item)
                } elseif($item.Extension -iin $row.Value -or
                    ($branch -ceq 'src' -and $item.Name -ceq 'WitherOfflineNameBridge.java' -and
                     $dir.FullName -ceq (Join-Path $source.FullName 'src'))){
                    AddInput $item
                }
            }
        }
    }
    foreach($required in 'CMakeLists.txt','Main.qml','src/main.cpp','tests/fixtures/instances.json'){
        if(!$items.ContainsKey($required)){throw "Missing source: $required"}
    }
    return ,$items
}
function Hex([byte[]]$bytes){ [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)) }
$inputs=GetInputs
if($inputs.Count -gt 10000){throw 'Too many input files.'}
$entries=[Collections.Generic.List[object]]::new()
$stamp=[DateTimeOffset]::new(2000,1,1,0,0,0,[TimeSpan]::Zero)
$tmp=Join-Path $out.FullName ('.source-'+[guid]::NewGuid().ToString('N')+'.zip')
$tmpSide=$tmp+'.sha256'
try {
    $fs=[IO.File]::Open($tmp,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
    try{
        $zip=[IO.Compression.ZipArchive]::new($fs,[IO.Compression.ZipArchiveMode]::Create,$true)
        try{
            [long]$total=0
            foreach($rel in $inputs.Keys){
                $f=$inputs[$rel]
                if($f.Length -gt 16MB){throw "Unexpectedly large source file: $rel"}
                $bytes=[IO.File]::ReadAllBytes($f.FullName)
                $total+=$bytes.Length
                if($total -gt 150MB){throw 'Source snapshot exceeds the size limit.'}
                if($f.Extension -in @('.ps1','.h','.cpp','.in','.json','.txt','.sh','.js','.qml','.cs','.java') -and
                   [Text.Encoding]::UTF8.GetString($bytes) -match '(?m)^[ \t]*-----BEGIN (?:OPENSSH |RSA |EC |ENCRYPTED )?PRIVATE KEY-----[ \t]*\r?$'){
                    throw "Private key marker in source input: $rel"
                }
                $entry=$zip.CreateEntry($rel,[IO.Compression.CompressionLevel]::Optimal)
                $entry.LastWriteTime=$stamp
                $stream=$entry.Open()
                try{$stream.Write($bytes,0,$bytes.Length)}finally{$stream.Dispose()}
                $entries.Add([ordered]@{path=$rel;length=$bytes.Length;sha256=(Hex $bytes)})
            }
            $again=GetInputs
            if($again.Count -ne $inputs.Count){throw 'The source set changed during capture.'}
            foreach($row in $entries){
                if(!$again.ContainsKey($row.path) -or
                  (Get-FileHash -LiteralPath $again[$row.path].FullName -Algorithm SHA256).Hash -cne $row.sha256){
                    throw "Source changed during capture: $($row.path)"
                }
            }
            $manifest=[ordered]@{schema=1;preview=$Preview;version=$Version;files=$entries.ToArray()}
            $meta=[Text.Encoding]::UTF8.GetBytes(($manifest|ConvertTo-Json -Depth 4 -Compress))
            $entry=$zip.CreateEntry('.wither-source.json',[IO.Compression.CompressionLevel]::Optimal)
            $entry.LastWriteTime=$stamp
            $stream=$entry.Open()
            try{$stream.Write($meta,0,$meta.Length)}finally{$stream.Dispose()}
        }finally{$zip.Dispose()}
    }finally{$fs.Dispose()}
    $digest=(Get-FileHash -LiteralPath $tmp -Algorithm SHA256).Hash
    [IO.File]::WriteAllText($tmpSide,("$digest  "+[IO.Path]::GetFileName($archive)+"`n"),[Text.Encoding]::ASCII)
    [IO.File]::Move($tmp,$archive,$false)
    try{[IO.File]::Move($tmpSide,$side,$false)}catch{[IO.File]::Delete($archive);throw}
    [pscustomobject]@{Preview=$Preview;Version=$Version;Files=$entries.Count;Archive=$archive;SourceSHA256=$digest;Checksum=$side}
} finally {
    foreach($file in $tmp,$tmpSide){if([IO.File]::Exists($file)){[IO.File]::Delete($file)}}
}
