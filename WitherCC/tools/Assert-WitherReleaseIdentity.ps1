# Dot-sourced by every Windows packaging/publication entry point.
function Assert-WitherReleaseIdentity([System.Diagnostics.FileVersionInfo]$Info, [string]$Version) {
    $prefix = 'Wither C++ release:'
    if (!$Info.Comments -or !$Info.Comments.StartsWith($prefix, [StringComparison]::Ordinal)) { return }
    $pattern = '\AWither C\+\+ release: ((?:0|[1-9][0-9]{0,3})(?:\.(?:0|[1-9][0-9]{0,3})){2})\z'
    if ($Info.Comments -cnotmatch $pattern) { throw 'Malformed staged Wither C++ release identity.' }
    $embedded = $Matches[1]
    $productVersion = if ([version]$embedded -ge [version]"0.40.0") { $embedded } else { "$embedded Preview" }
    if ($embedded -cne $Version -or $Info.FileVersion -cne $embedded -or
        $Info.ProductVersion -cne $productVersion -or
        "$($Info.FileMajorPart).$($Info.FileMinorPart).$($Info.FileBuildPart)" -cne $embedded -or
        $Info.FilePrivatePart -ne 0) {
        throw "Staged Wither C++ release identity $embedded does not match package version $Version or EXE metadata."
    }
}
