[CmdletBinding()]
param([string]$Build = 'build/windows-release/Wither.exe',
      [string]$Evidence = 'evidence/WpfFormsSnow-01')
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$exe=Join-Path $root $Build
$out=Join-Path $root $Evidence
$targets=Join-Path $out 'qt-reference'
New-Item -ItemType Directory -Force $targets | Out-Null
$env:PATH="$(Join-Path $root '.tools\Qt\6.8.3\mingw_64\bin');$(Join-Path $root '.tools\Qt\Tools\mingw1310_64\bin');$env:PATH"
$env:QT_QPA_PLATFORM='offscreen'
$env:QT_QUICK_BACKEND='software'
$themes=@('Twilight','Glacier','Pine','Tide','Obsidian')
$comparisons=foreach($i in 0..4) {
    $theme=$themes[$i]
    foreach($screen in @(
        @{Page='server-catalogue'; Key="Catalogue-$theme"; Size='800x530'},
        @{Page='server-overview'; Key="ServerStatus-$theme"; Size='800x530'},
        @{Page='server-console'; Key="ServerConsole-$theme"; Size='800x530'},
        @{Page='server-world'; Key="WorldPassport-$theme"; Size='800x530'},
        @{Page='server-mods'; Key="ServerMods-$theme"; Size='800x530'},
        @{Page="launcher-settings-$i"; Key="Theme-$theme-Settings"; Size='1180x730'}
    )) {
       [pscustomobject]@{ThemeIndex=$i; Theme=$theme; Page=$screen.Page; Size=$screen.Size; Key=$screen.Key}
    }
}
foreach($chunk in 0..4) {
    $batch=foreach($item in $comparisons.Where({$_.ThemeIndex -eq $chunk})) {
        $png=Join-Path $targets ($item.Key+'.png')
        $log=Join-Path $targets ($item.Key+'.log')
        $arg=@('--page',$item.Page,'--capture',('"'+$png+'"'),'--shot-theme',"$($item.ThemeIndex)",'--shot-size',$item.Size)
        $p=Start-Process -FilePath $exe -ArgumentList $arg -WindowStyle Hidden -PassThru -RedirectStandardError $log
        [pscustomobject]@{Process=$p; File=$png; Log=$log}
    }
    foreach($job in $batch) {
        if(!$job.Process.WaitForExit(20000)){Stop-Process -InputObject $job.Process;throw "Screenshot timed out: $($job.File)"}
        if($job.Process.ExitCode -or !(Test-Path -LiteralPath $job.File)){Get-Content $job.Log;throw "Screenshot failed: $($job.File)"}
        if(Select-String -Path $job.Log -Pattern 'TypeError|ReferenceError|Binding loop|Cannot assign'){throw "QML warning: $($job.Log)"}
    }
}
$comparisons | ForEach-Object {
    $item=$_
    $wpf=Join-Path (Join-Path $out 'wpf-reference') ($item.Key+'.png')
    $qt=Join-Path $targets ($item.Key+'.png')
    $match=& (Join-Path $PSScriptRoot 'Compare-WpfQt.ps1') -Wpf $wpf -Wither $qt -Step 4
    $rail=& (Join-Path $PSScriptRoot 'Compare-WpfQt.ps1') -Wpf $wpf -Wither $qt -Top 48 -Right 224 -Bottom ($match.Height - 36) -Step 4
    [pscustomobject]@{Theme=$item.Theme;Screen=$item.Page;Size=$item.Size;Exact=$match.ExactPct;Near=$match.NearPct;MeanRgb=$match.MeanRgbError;RailNear=$rail.NearPct;RailMeanRgb=$rail.MeanRgbError}
} | Export-Csv -NoTypeInformation -Encoding utf8 -LiteralPath (Join-Path $out 'pixel-comparison.csv')
