# Explicit final Windows r4 assembly gate. Dot-source only; no network or signer.
. (Join-Path $PSScriptRoot 'Assert-WitherRuntime.ps1')

function Assert-WitherMatrixFields($Object,[string[]]$Fields,[string]$Label) {
    if($Object -isnot [System.Collections.IDictionary]){throw "Not a matrix object: $Label"}
    $actual=@($Object.Keys)
    if($actual.Count -ne $Fields.Count -or @($actual | Where-Object {$_ -cnotin $Fields}).Count){
        throw "Unexpected or missing matrix fields: $Label"
    }
}
function Assert-WitherMatrixHashText($Hash,[string]$Label) {
    if($Hash -isnot [string] -or $Hash -cnotmatch '\A[0-9A-Fa-f]{64}\z'){
        throw "Expected SHA-256 for $Label"
    }
}
function Read-WitherCheckedMatrix([string]$File,[string]$Expected) {
    $null=Get-WitherCheckedDigest $File $Expected
    $stream=[IO.File]::Open($File,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    try{
        if($stream.Length -gt 65536){throw 'Final release matrix exceeds allowed size.'}
        $hash=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($stream))
        if($hash -ine $Expected){throw 'Final release matrix changed during read.'}
        $stream.Position=0
        $reader=[IO.StreamReader]::new($stream,[Text.UTF8Encoding]::new($false,$true),$true,4096,$true)
        try{return ($reader.ReadToEnd() | ConvertFrom-Json -AsHashtable -NoEnumerate)}
        finally{$reader.Dispose()}
    }finally{$stream.Dispose()}
}
function Assert-WitherFinalMatrix0400([string]$ProjectRoot,[string]$RequestedRoot,[string]$ExpectedMatrixHash,[switch]$AllowLegacyPair){
    Assert-WitherMatrixHashText $ExpectedMatrixHash 'ExpectedMatrixHash'
    $expectedRoot=[IO.Path]::GetFullPath((Join-Path $ProjectRoot 'build/Wither-0.40.0-Windows-Revision-r4-20261214'))
    $requested=[IO.Path]::TrimEndingDirectorySeparator($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($RequestedRoot))
    if(!$requested -or $requested.StartsWith('\\') -or $requested -ine $expectedRoot){
        throw 'ReleaseRoot must be the exact final r4 direct child of this project build directory.'
    }
    Assert-WitherDirectoryChain $expectedRoot
    if(![IO.Directory]::Exists($expectedRoot)){throw 'Final r4 release root does not exist.'}
    $publish=Join-Path $expectedRoot 'publish'
    $runtime=Join-Path $expectedRoot 'runtime'
    $bridge=Join-Path $expectedRoot 'bridge/Wither.exe'
    $evidencePath=Join-Path $expectedRoot 'evidence'
    foreach($d in @($publish,$runtime,$evidencePath)){
        Assert-WitherDirectoryChain $d
        if(![IO.Directory]::Exists($d)){throw "Missing final r4 input directory: $d"}
    }
    $matrixPath=Join-Path $expectedRoot 'final-release-matrix.json'
    $m=Read-WitherCheckedMatrix $matrixPath $ExpectedMatrixHash
    Assert-WitherMatrixFields $m @('Schema','Version','Revision','BaseSourceSHA256','OverlaySourceSHA256','FinalDeltaSHA256','Windows','Targets') 'root'
    $sources=[ordered]@{
        BaseSourceSHA256='43E213F179103B04C948FCB265BA401BE48C6E2C5E5D07B7559F4209F620F00B'
        OverlaySourceSHA256='C60B4237506DAFF7C67208667727F4C687D00947E8276650A39716FFFB1A8298'
        FinalDeltaSHA256='74BA4C0F6B4BB500F7D24796343D1BA384D893B3EB796640BF43E3651DADF376'
    }
    if($m.Schema -ne 1 -or $m.Version -cne '0.40.0' -or $m.Revision -cne 'r4'){throw 'Not the official candidate revision matrix.'}
    foreach($key in $sources.Keys){if($m[$key] -ine $sources[$key]){throw "Unapproved Windows r4 source identity: $key"}}
    Assert-WitherMatrixFields $m.Windows @('ExecutableSHA256','RuntimeSHA256','BridgeSHA256') 'Windows'
    foreach($key in $m.Windows.Keys){Assert-WitherMatrixHashText $m.Windows[$key] $key}
    $candidatePath=Join-Path $expectedRoot 'candidate.json'
    $candidate=(Get-Item -LiteralPath $candidatePath -Force)
    $null=Get-WitherCheckedDigest $candidatePath
    if($candidate.Length -gt 65536){throw 'Candidate record is too large.'}
    $c=[IO.File]::ReadAllText($candidatePath) | ConvertFrom-Json -AsHashtable -NoEnumerate
    if($c.Version -cne '0.40.0' -or $c.RuntimeRelativePath -cne 'runtime' -or
       ($c.RuntimeDirectory -and ($c.RuntimeDirectory.Replace('/','\') -ine $runtime)) -or
       $c.ExecutableSHA256 -ine $m.Windows.ExecutableSHA256 -or $c.RuntimeSHA256 -ine $m.Windows.RuntimeSHA256){
        throw 'Candidate record does not identify this exact rooted Windows runtime.'
    }
    foreach($key in $sources.Keys){if($c[$key] -ine $sources[$key]){throw "Wrong candidate source identity: $key"}}
    $native=Join-Path $runtime 'bin/Wither.exe'
    $null=Get-WitherCheckedDigest $native $m.Windows.ExecutableSHA256
    if((Get-WitherRuntimeDigest $runtime) -ine $m.Windows.RuntimeSHA256){throw 'Final r4 runtime tree differs from the reviewed matrix.'}
    $null=Get-WitherCheckedDigest $bridge $m.Windows.BridgeSHA256
    $bridgeInfo=(Get-Item -LiteralPath $bridge).VersionInfo
    if($bridgeInfo.ProductName -cne 'Wither' -or $bridgeInfo.ProductVersion -cne '0.40.0' -or
       (Get-WitherEmbeddedLauncherDigest $bridge) -ine $m.Windows.ExecutableSHA256){
        throw 'Final legacy bridge does not carry the same native r4 Windows EXE.'
    }

    $targets=[ordered]@{
        'windows-x64'=@('WitherInstaller.exe','WitherPortable.exe','Wither-windows-x64.zip')
        'macos-arm64'=@('Wither-macos-arm64.dmg','Wither-macos-arm64.zip')
        'macos-x64'=@('Wither-macos-x64.dmg','Wither-macos-x64.zip')
        'linux-x64'=@('Wither-linux-x64.tar.gz')
    }
    if($m.Targets -isnot [System.Collections.IDictionary]){throw 'Missing platform targets.'}
    if(@($m.Targets.Keys) -ccontains 'linux-arm64'){$targets['linux-arm64']=@('Wither-linux-arm64.tar.gz')}
    Assert-WitherMatrixFields $m.Targets ([string[]]$targets.Keys) 'platform targets'
    $proofs=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $expected=[Collections.Generic.Dictionary[string,string]]::new([StringComparer]::Ordinal)
    foreach($target in $targets.Keys){
        $section=$m.Targets[$target]
        Assert-WitherMatrixFields $section @('EvidenceFile','EvidenceSHA256','Assets') $target
        if($section.EvidenceFile -isnot [string] -or $section.EvidenceFile -cnotmatch '\A[A-Za-z0-9][A-Za-z0-9_.-]{0,90}\.(?:md|txt|json)\z' -or
           !$proofs.Add($section.EvidenceFile)){
            throw "Expected a unique ordinary evidence basename: $target"
        }
        Assert-WitherMatrixHashText $section.EvidenceSHA256 "$target evidence"
        $null=Get-WitherCheckedDigest (Join-Path $evidencePath $section.EvidenceFile) $section.EvidenceSHA256
        Assert-WitherMatrixFields $section.Assets $targets[$target] "$target assets"
        foreach($name in $targets[$target]){
            $hash=$section.Assets[$name]
            Assert-WitherMatrixHashText $hash $name
            $expected.Add($name,$hash)
        }
    }

    $indexPath=Join-Path $publish 'SHA256SUMS.txt'
    $null=Get-WitherCheckedDigest $indexPath
    if((Get-Item -LiteralPath $indexPath).Length -gt 65536){throw 'Checksum index is too large.'}
    $seen=[Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach($line in Get-Content -LiteralPath $indexPath){
        if($line -cnotmatch '\A([0-9A-Fa-f]{64})[ \t]+\*?([A-Za-z0-9_.-]+)\z'){throw 'Malformed final r4 checksum entry.'}
        $h=$Matches[1];$name=$Matches[2]
        if(!$seen.Add($name)){throw "Duplicate final checksum row: $name"}
        if($expected.ContainsKey($name)){
            if($expected[$name] -ine $h){throw "Final checksum row differs from the pinned matrix: $name"}
        }elseif(!$AllowLegacyPair -or $name -cnotin @('Wither.exe','release.json')){
            throw "Asset not part of reviewed final platform matrix: $name"
        }
        $null=Get-WitherCheckedDigest (Join-Path $publish $name) $h
    }
    foreach($name in $expected.Keys){if(!$seen.Contains($name)){throw "Missing final matrix asset: $name"}}
    if($AllowLegacyPair -and (!$seen.Contains('Wither.exe') -or !$seen.Contains('release.json'))){
        throw 'Final LegacyLatest requires both indexed signed updater assets.'
    }
    if($AllowLegacyPair){
        $null=Get-WitherCheckedDigest (Join-Path $publish 'Wither.exe') $m.Windows.BridgeSHA256
    }
    foreach($file in Get-ChildItem -LiteralPath $publish -Force){
        if($file.Name -cne 'SHA256SUMS.txt' -and !$seen.Contains($file.Name)){throw "Unexpected file in final publish tree: $($file.Name)"}
    }
    if((Get-WitherEmbeddedLauncherDigest (Join-Path $publish 'WitherPortable.exe')) -ine $m.Windows.ExecutableSHA256){
        throw 'Final Portable runtime differs from the reviewed Windows EXE.'
    }
    $zip=[IO.Compression.ZipFile]::OpenRead((Join-Path $publish 'Wither-windows-x64.zip'))
    try{
        $inner=@($zip.Entries | Where-Object FullName -ieq 'bin/Wither.exe')
        if($inner.Count -ne 1 -or $inner[0].FullName -cne 'bin/Wither.exe' -or $inner[0].Length -lt 1 -or $inner[0].Length -gt 128MB){
            throw 'Invalid native EXE member in the final Windows ZIP.'
        }
        $entry=$inner[0].Open()
        try{$z=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($entry))}
        finally{$entry.Dispose()}
        if($z -ine $m.Windows.ExecutableSHA256){throw 'Final ZIP runtime differs from the reviewed Windows EXE.'}
    }finally{$zip.Dispose()}
    $missing=if(!$targets.Contains('linux-arm64')){'linux-arm64'}else{$null}
    [pscustomobject]@{Root=$expectedRoot;Publish=$publish;Runtime=$runtime;Bridge=$bridge;Candidate=$c;
        MatrixPath=$matrixPath;MatrixSHA256=$ExpectedMatrixHash.ToUpperInvariant();MissingOptionalTarget=$missing}
}
