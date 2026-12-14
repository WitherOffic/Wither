#requires -Version 7.4
[CmdletBinding()]
param([switch]$DryRun,[switch]$ForgetSigningPassword)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'Assert-WitherRuntime.ps1')
$logs=Join-Path $root 'build/verified-publish-logs'
Assert-WitherDirectoryChain $logs
$null=[IO.Directory]::CreateDirectory($logs)
$log=Join-Path $logs ("queue-"+(Get-Date -Format yyyyMMdd-HHmmss)+'-'+[guid]::NewGuid().ToString('N').Substring(0,8)+'.log')
function Say([string]$Message){
    Write-Host $Message
    [IO.File]::AppendAllText($log,$Message+[Environment]::NewLine)
}
function Select-ReviewedRelease([string]$Directory) {
    Assert-WitherDirectoryChain $Directory
    $records=@(Get-ChildItem -LiteralPath $Directory -Filter '*.json' -Force)
    if(!$records.Count){throw 'No reviewed release receipts. Do not select builds by date or filename.'}
    $list=@(foreach($file in $records){
        $null=Get-WitherCheckedDigest $file.FullName
        if($file.Length -gt 16384){throw "Oversized release receipt: $($file.Name)"}
        $r=Get-Content -LiteralPath $file.FullName -Raw | ConvertFrom-Json -AsHashtable
        $expected=@('Schema','Version','State','TargetCommit','Channel','Handler','MatrixSHA256','UnsignedIndexSHA256')
        if($r -isnot [System.Collections.IDictionary] -or $r.Keys.Count -ne $expected.Count -or
           @($r.Keys|Where-Object {$_ -cnotin $expected}).Count -or
           $r.Schema -ne 1 -or $r.Version -cnotmatch '\A(0|[1-9]\d{0,3})\.(0|[1-9]\d{0,3})\.(0|[1-9]\d{0,3})\z' -or
           $file.Name -cne "v$($r.Version).json" -or $r.State -cne 'Reviewed' -or $r.Channel -cne 'LegacyLatest' -or
           $r.TargetCommit -cnotmatch '\A[0-9a-f]{40}\z' -or
           $r.MatrixSHA256 -cnotmatch '\A[0-9A-F]{64}\z' -or $r.UnsignedIndexSHA256 -cnotmatch '\A[0-9A-F]{64}\z'){
            throw "Malformed reviewed release receipt: $($file.Name)"
        }
        [pscustomobject]@{Version=[version]$r.Version;Receipt=$r}
    })
    ($list | Sort-Object Version -Descending | Select-Object -First 1).Receipt
}
try{
    Say "Журнал: $log"
    if($ForgetSigningPassword){
        if($DryRun){throw 'Нельзя одновременно проверить выпуск и удалить сохранённый пароль.'}
        $keyHome=[Environment]::GetFolderPath('LocalApplicationData')
        . (Join-Path $PSScriptRoot 'Wither-SigningCache.ps1')
        $cache=New-WitherSigningCache $keyHome (Join-Path $keyHome 'WitherReleaseSigning/release-public.spki')
        if(Remove-WitherSigningCache $cache){Say 'Сохранённый пароль подписи удалён. Ключ и подписанные выпуски не затронуты.'}
        else{Say 'Для этого ключа нет сохранённого пароля.'}
        return
    }
    $r=Select-ReviewedRelease (Join-Path $PSScriptRoot 'release-queue')
    Say "Проверенный выпуск: v$($r.Version); коммит в main: $($r.TargetCommit); режим: Latest с подписанным обновлением WPF."
    switch -CaseSensitive ($r.Handler){
        'ReviewedR4WindowsCrossPlatform' {
            if($r.Version -cne '0.40.0' -or $r.TargetCommit -cne '97582be4eefafe82135073f1240ce38057913a98' -or
               $r.MatrixSHA256 -cne '2E83677F2541958919475E4F9650E559847095EEA6E54E534CA020E5FF4695E1' -or
               $r.UnsignedIndexSHA256 -cne '276EB0EE7E762A986A712A264C016380E82AA2DDC0905AB226025113742BD36A'){
                throw 'Receipt differs from exact approved r4 inputs. Nothing uploaded.'
            }
            & (Join-Path $PSScriptRoot 'Publish-Verified-Wither.ps1') -DryRun:$DryRun -LegacyLatest -TargetCommit $r.TargetCommit -FromReviewedQueue
            if(!$?){exit 1}
        }
        default{throw "The newest reviewed release (v$($r.Version)) has no installed release verifier. Not falling back to an older build."}
    }
}catch{Say ('Остановлено: '+$_.Exception.Message);exit 1}
