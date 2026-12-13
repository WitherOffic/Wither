[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Wpf,
    [Parameter(Mandatory)][Alias('WitherCC')][string]$Wither,
    [int]$Left=0, [int]$Top=0, [int]$Right=-1, [int]$Bottom=-1,
    [ValidateRange(1,32)][int]$Step=2,
    [ValidateRange(0,255)][int]$ChannelTolerance=12
)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$w=[Drawing.Bitmap]::new((Resolve-Path -LiteralPath $Wpf).Path)
try {
    $q=[Drawing.Bitmap]::new((Resolve-Path -LiteralPath $Wither).Path)
    try {
        if($w.Width -ne $q.Width -or $w.Height -ne $q.Height){throw 'Use captures with the same pixel dimensions.'}
        if($Right -eq -1){$Right=$w.Width}
        if($Bottom -eq -1){$Bottom=$w.Height}
        if($Top -lt 0 -or $Left -lt 0 -or $Bottom -le $Top -or $Right -le $Left -or $Right -gt $w.Width -or $Bottom -gt $w.Height){throw 'Comparison rectangle lies outside the captures.'}
        $all=0L;$exact=0L;$near=0L;$sum=0L
        for($y=$Top;$y -lt $Bottom;$y+=$Step){
            for($x=$Left;$x -lt $Right;$x+=$Step){
                $a=$w.GetPixel($x,$y); $b=$q.GetPixel($x,$y)
                $r=[math]::Abs([int]$a.R-[int]$b.R); $g=[math]::Abs([int]$a.G-[int]$b.G); $blue=[math]::Abs([int]$a.B-[int]$b.B)
                $delta=$r+$g+$blue; $sum+=$delta; ++$all
                if($delta -eq 0){++$exact}
                if([math]::Max($r,[math]::Max($g,$blue)) -le $ChannelTolerance){++$near}
            }
        }
        [pscustomobject]@{
            Width=$w.Width; Height=$w.Height; Region=($Left,$Top,$Right,$Bottom -join ','); Step=$Step; Samples=$all
            ExactPct=[math]::Round(100.0*$exact/$all,2); NearPct=[math]::Round(100.0*$near/$all,2); ChannelTolerance=$ChannelTolerance
            MeanRgbError=[math]::Round($sum/(3.0*$all),2)
        }
    } finally { $q.Dispose() }
} finally { $w.Dispose() }
