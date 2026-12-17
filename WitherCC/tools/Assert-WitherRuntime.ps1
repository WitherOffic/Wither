# Windows staging only. No signing material, network or global configuration.
function Assert-WitherDirectoryChain([string]$Path) {
    $chain=[Collections.Generic.Stack[IO.DirectoryInfo]]::new()
    for($p=[IO.DirectoryInfo]::new([IO.Path]::GetFullPath($Path));$p;$p=$p.Parent){$chain.Push($p)}
    foreach($p in $chain){
        if($p.Attributes -eq -1){
            if($p.LinkTarget -or [IO.File]::Exists($p.FullName)){throw "Not a normal directory: $p"}
            continue
        }
        if(!$p.Exists -or ($p.Attributes -band [IO.FileAttributes]::ReparsePoint)){
            throw "Redirected runtime directory: $p"
        }
    }
}

function Get-WitherDeploymentTarget([string]$Dist,[string]$Name) {
    if($Name -cnotmatch '\Awindows-x64-ui-preview-[1-9][0-9]{0,5}\z'){throw 'Invalid Preview name.'}
    Assert-WitherDirectoryChain $Dist
    $target=Join-Path $Dist $Name
    if(Test-Path -LiteralPath $target){throw "Preview already exists. Choose a new -StageName. $target"}
    return $target
}

function Get-WitherCheckedDigest([string]$File,[string]$Expected) {
    Assert-WitherDirectoryChain ([IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($File)))
    $item=Get-Item -LiteralPath $File -Force -ErrorAction Stop
    if($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -or $item.Length -le 0){
        throw 'Expected an ordinary, non-empty package file.'
    }
    $hash=(Get-FileHash -LiteralPath $item.FullName -Algorithm SHA256 -ErrorAction Stop).Hash
    if($Expected -and $hash -ine $Expected){throw 'Package file changed since preflight.'}
    return $hash
}

function Get-WitherRuntimeDigest([string]$Root) {
    Assert-WitherDirectoryChain $Root
    $base=[IO.DirectoryInfo]::new([IO.Path]::GetFullPath($Root))
    if(!$base.Exists){throw 'Missing runtime directory.'}
    $rows=[Collections.Generic.SortedDictionary[string,string]]::new([StringComparer]::Ordinal)
    $pending=[Collections.Generic.Queue[IO.FileSystemInfo]]::new()
    foreach($node in $base.EnumerateFileSystemInfos()){
        if($node.Name -in 'bin','demo','plugins','qml','translations'){
            if($node -isnot [IO.DirectoryInfo] -or $node.Name -cne $node.Name.ToLowerInvariant()){throw 'Invalid runtime root.'}
            $pending.Enqueue($node)
        }
    }
    while($pending.Count){
        $node=$pending.Dequeue()
        if($node.Attributes -band [IO.FileAttributes]::ReparsePoint){throw "Redirected runtime entry: $node"}
        $path=$node.FullName.Substring($base.FullName.TrimEnd('\').Length+1).Replace('\','/')
        if($node -is [IO.DirectoryInfo]){
            $rows.Add($path,'dir')
            foreach($child in $node.EnumerateFileSystemInfos()){$pending.Enqueue($child)}
        } else {
            $rows.Add($path,(Get-FileHash -LiteralPath $node.FullName -Algorithm SHA256 -ErrorAction Stop).Hash)
        }
    }
    if($rows.ContainsKey('bin/Wither.exe') -eq $rows.ContainsKey('bin/Wither-UI.exe')){
        throw 'Expected exactly one Wither executable.'
    }
    if($rows['bin/Wither.exe'] -eq 'dir' -or $rows['bin/Wither-UI.exe'] -eq 'dir'){throw 'Expected a file.'}
    $text=[Text.StringBuilder]::new()
    foreach($pair in $rows.GetEnumerator()){
        [void]$text.Append($pair.Key).Append([char]0).Append($pair.Value).Append([char]0)
    }
    $sha=[Security.Cryptography.SHA256]::Create()
    try {return [BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($text.ToString()))).Replace('-','')}
    finally {$sha.Dispose()}
}

function Copy-WitherRuntime([string]$Source,[string]$Destination,[string]$ExpectedDigest) {
    $before=Get-WitherRuntimeDigest $Source
    if($ExpectedDigest -and $before -cne $ExpectedDigest){throw 'Runtime changed since preflight.'}
    Assert-WitherDirectoryChain $Destination
    if(![IO.Directory]::Exists($Destination)){throw 'Missing runtime staging area.'}
    foreach($name in 'bin','demo','plugins','qml','translations'){
        $at=Join-Path $Source $name
        if(Test-Path -LiteralPath (Join-Path $Destination $name)){throw 'Refusing to merge staged runtimes.'}
        if([IO.Directory]::Exists($at)){
            Copy-Item -LiteralPath $at -Destination $Destination -Recurse -Force -ErrorAction Stop
        }
    }
    if((Get-WitherRuntimeDigest $Destination) -cne $before -or (Get-WitherRuntimeDigest $Source) -cne $before){
        throw 'Staged runtime tree does not match the preflight digest.'
    }
}

# Inspect the managed bundle as PE metadata. Never load or execute it to check provenance.
function Get-WitherEmbeddedLauncherDigest([string]$File,[switch]$VerifyRetail) {
    $ordinary=Get-Item -LiteralPath $File -Force -ErrorAction Stop
    Assert-WitherDirectoryChain $ordinary.DirectoryName
    if($ordinary.PSIsContainer -or ($ordinary.Attributes -band [IO.FileAttributes]::ReparsePoint)){
        throw 'Expected an ordinary embedded Wither bundle.'
    }
    $stream=[IO.File]::OpenRead($ordinary.FullName)
    try{
        $pe=[Reflection.PortableExecutable.PEReader]::new($stream)
        try{
            $md=[Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($pe)
            $base=$pe.PEHeaders.CorHeader.ResourcesDirectory
            $resource=@(foreach($row in $md.ManifestResources){
                $item=$md.GetManifestResource($row)
                if($md.GetString($item.Name) -ceq 'bundle.zip'){$item}
            })
            if($resource.Count -ne 1 -or !$resource[0].Implementation.IsNil){
                throw 'Expected one local Wither bundle resource.'
            }
            $offset=[long]$resource[0].Offset
            if($offset -lt 0 -or $offset -gt ([long]$base.Size-4)){throw 'Invalid Wither bundle resource offset.'}
            $reader=$pe.GetSectionData([int]([long]$base.RelativeVirtualAddress+$offset)).GetReader()
            $size=$reader.ReadInt32()
            if($size -le 0 -or $size -gt 512MB -or $size -gt ([long]$base.Size-$offset-4) -or $size -gt $reader.RemainingBytes){
                throw 'Invalid Wither bundle size.'
            }
            $payload=[IO.MemoryStream]::new($reader.ReadBytes($size),$false)
            try{
                $zip=[IO.Compression.ZipArchive]::new($payload,[IO.Compression.ZipArchiveMode]::Read,$true)
                try{
                    $entries=@($zip.Entries | Where-Object FullName -ieq 'bin/Wither.exe')
                    if($entries.Count -ne 1 -or $entries[0].FullName -cne 'bin/Wither.exe' -or
                       $entries[0].Length -le 0 -or $entries[0].Length -gt 128MB){
                        throw 'Expected one canonical Wither.exe inside the bundle.'
                    }
                    $inner=$entries[0].Open()
                    try{
                        if(!$VerifyRetail){return [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($inner))}
                        $bytes=[byte[]]::new([int]$entries[0].Length)
                        $inner.ReadExactly($bytes)
                        if($inner.ReadByte() -ne -1){throw 'Oversized inner Qt image.'}
                        Assert-WitherNoFixtureQtMarker $bytes
                        return [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes))
                    }
                    finally{$inner.Dispose()}
                }finally{$zip.Dispose()}
            }finally{$payload.Dispose()}
        }finally{$pe.Dispose()}
    }finally{$stream.Dispose()}
}

# Refuse known compiled fixture-only entry points even if the image has been renamed.
# This is a containment check, not a substitute for audited binary provenance.
function Assert-WitherNoFixtureQtMarker([byte[]]$Bytes) {
    $text=[Text.Encoding]::Latin1.GetString($Bytes)
    foreach($marker in 'registered-capsule-arrow','owned-update-ui-lab'){
        $wide=[Text.Encoding]::Latin1.GetString([Text.Encoding]::Unicode.GetBytes($marker))
        if($text.Contains($marker,[StringComparison]::Ordinal) -or $text.Contains($wide,[StringComparison]::Ordinal)){
            throw 'A compiled isolated updater fixture cannot be embedded in the current retail Qt runtime.'
        }
    }
}

# This review fence applies to the current ordinary Windows installer contract,
# not a future explicitly approved signed-atomic updater. Inspect managed PE
# metadata before a supplied bridge can be used or executed by packaging.
function Assert-WitherRetailBridgeMetadata([string]$File) {
    $ordinary=Get-Item -LiteralPath $File -Force -ErrorAction Stop
    Assert-WitherDirectoryChain $ordinary.DirectoryName
    if($ordinary.PSIsContainer -or ($ordinary.Attributes -band [IO.FileAttributes]::ReparsePoint)){
        throw 'Expected an ordinary retail Wither bridge.'
    }
    $stream=[IO.File]::OpenRead($ordinary.FullName)
    try{
        $pe=[Reflection.PortableExecutable.PEReader]::new($stream)
        try{
            if(!$pe.HasMetadata -or !$pe.PEHeaders.CorHeader){throw 'Expected retail bridge managed metadata.'}
            $md=[Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($pe)
            $names=@(foreach($row in $md.ManifestResources){
                $item=$md.GetManifestResource($row)
                if(!$item.Implementation.IsNil){throw 'Retail Wither bridge resources must be embedded.'}
                $md.GetString($item.Name)
            })
            if($names.Count -ne 2 -or @($names|Where-Object {$_ -ceq 'bundle.zip'}).Count -ne 1 -or
                @($names|Where-Object {$_ -ceq 'bundle.sha256'}).Count -ne 1){
                throw 'Private-registration or pre-production installer channel cannot be packaged as a retail bridge.'
            }
            foreach($row in $md.TypeDefinitions){
                $type=$md.GetString($md.GetTypeDefinition($row).Name)
                if($type -cin 'RegisteredBridgeFixture','BootDiscoveryFixture','BootstrapInstallerAuthority','StableClosedChildChannel'){
                    throw 'Installer fixture or unapproved signed-atomic bridge cannot be packaged as retail.'
                }
            }
        }finally{$pe.Dispose()}
    }finally{$stream.Dispose()}
}
