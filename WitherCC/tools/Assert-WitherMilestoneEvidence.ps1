# Strict local release recording for numbered cross-platform milestones.
# This verifies consistency and bytes, not the truth of a manually entered run.
function Assert-WitherMilestoneEvidence(
    [IO.FileInfo]$Evidence,
    [int]$PreviewNumber,
    [string]$ReleaseVersion,
    [IO.FileInfo]$WindowsRuntime,
    [IO.FileInfo[]]$PlatformArchives
){
    if($Evidence.Length -gt 16384){throw 'Слишком большой файл native-smoke.json.'}
    $bytes=[IO.File]::ReadAllBytes($Evidence.FullName)
    $j=[Text.Encoding]::UTF8.GetString($bytes).TrimStart([char]0xFEFF) | ConvertFrom-Json -AsHashtable -Depth 10
    if($j -isnot [System.Collections.IDictionary] -or $j.Schema -isnot [long] -or
       $j.Schema -ne 1 -or $j.Preview -isnot [long] -or $j.Preview -ne $PreviewNumber -or
       $j.Version -isnot [string] -or $j.Version -cne $ReleaseVersion -or
       $j.SourceSHA256 -isnot [string] -or $j.SourceSHA256 -cnotmatch '\A[A-Fa-f0-9]{64}\z' -or
       $j.Runs -isnot [System.Collections.IList] -or $j.Runs.Count -ne 3){
        throw "Некорректный native-smoke.json для Preview $PreviewNumber."
    }
    $expected=@{
        'windows-x64'=$WindowsRuntime
        'macos-arm64'=($PlatformArchives | Where-Object Name -CEQ 'Wither-macos-arm64.zip' | Select-Object -First 1)
        'linux-x64'=($PlatformArchives | Where-Object Name -CEQ 'Wither-linux-x64.tar.gz' | Select-Object -First 1)
    }
    $seen=[Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    $digests=@{}
    foreach($row in $j.Runs){
        if($row -isnot [System.Collections.IDictionary] -or $row.Platform -isnot [string] -or
           $row.Platform -cnotin @('windows-x64','macos-arm64','linux-x64') -or !$seen.Add($row.Platform)){
            throw 'В native-smoke.json нужен один запуск для каждой из трёх платформ.'
        }
        $file=$expected[$row.Platform]
        if(!$file -or $row.Artifact -isnot [string] -or $row.Artifact -cne $file.Name -or
           $row.ArtifactSHA256 -isnot [string] -or $row.ArtifactSHA256 -cnotmatch '\A[A-Fa-f0-9]{64}\z' -or
           $row.SourceSHA256 -isnot [string] -or $row.SourceSHA256 -ine $j.SourceSHA256 -or
           $row.NativeSmoke -isnot [string] -or $row.NativeSmoke -cne 'passed' -or
           $row.Evidence -isnot [string] -or [string]::IsNullOrWhiteSpace($row.Evidence) -or $row.Evidence.Length -gt 300){
            throw "Нет согласованного результата нативного запуска $($row.Platform)."
        }
        if($row.Platform -ceq 'macos-arm64' -and (
           $row.MacSigning -isnot [string] -or $row.MacSigning -cnotin @('unsigned','signed','notarized'))){
            throw 'Укажи подпись macOS: unsigned, signed или notarized.'
        }
        $actual=(Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash
        if($actual -ine $row.ArtifactSHA256){throw "SHA-256 нативного пакета не совпадает с протоколом: $($file.Name)"}
        $digests[$file.Name]=$actual
    }
    [pscustomobject]@{
        SourceSHA256=$j.SourceSHA256.ToUpperInvariant()
        RecordSHA256=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes))
        Digests=$digests
    }
}
