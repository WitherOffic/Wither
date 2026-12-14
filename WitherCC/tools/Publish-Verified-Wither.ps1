#requires -Version 7.4
[CmdletBinding()]
param([switch]$DryRun,[switch]$LegacyLatest,[switch]$NonLatest,[switch]$FromReviewedQueue,
    [ValidatePattern('\A[0-9A-Fa-f]{40}\z')][string]$TargetCommit,
    [ValidatePattern('\A[0-9A-Fa-f]{64}\z')][string]$SignedIndexSHA256)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$repo='WitherOffic/Wither'
$tag='v0.40.0'
$root=Split-Path -Parent $PSScriptRoot
$release=Join-Path $root 'build/Wither-0.40.0-Windows-Revision-r4-20261214'
$pinnedMatrix='2E83677F2541958919475E4F9650E559847095EEA6E54E534CA020E5FF4695E1'
$pinnedIndex='276EB0EE7E762A986A712A264C016380E82AA2DDC0905AB226025113742BD36A'
$publisher=Join-Path $PSScriptRoot 'Publish-Wither-0400.ps1'
$logDir=Join-Path $root 'build/verified-publish-logs'
. (Join-Path $PSScriptRoot 'Assert-WitherRuntime.ps1')
Assert-WitherDirectoryChain $logDir
$null=[IO.Directory]::CreateDirectory($logDir)
$log=Join-Path $logDir ("{0}-{1}.log" -f (Get-Date -Format 'yyyyMMdd-HHmmss'),([guid]::NewGuid().ToString('N').Substring(0,8)))
$utf8=[Text.UTF8Encoding]::new($false)
function Say([string]$Message){
    Write-Host $Message
    [IO.File]::AppendAllText($log,$Message+[Environment]::NewLine,$utf8)
}
function Assert-RemoteSource([string]$GitHubCli,[string]$Commit,[switch]$ThroughGcm){
    $proof=[ordered]@{
        'CMakeLists.txt'='3052F1B46BBA55F59F64B679FFAA031886FFA6EC49DE73BBDE161843E8C8DBC5'
        'src/main.cpp'='F07DBF64C2851E42A44BAF49E809C89DDCD2AA69B973F71163109FEBDDF8EECE'
        'ServerEntry.qml'='9DB8590DC3FF13BDFA4146F826B8549C3E97B20A23C592749B82C4AEB2C23166'
    }
    function ReadSourceBlob([string]$RepositoryPath){
        $query="repos/$repo/contents/"+$RepositoryPath+"?ref=$Commit"
        if($ThroughGcm){
            try{$data=Invoke-WitherGitReleaseTransport @('api','--hostname','github.com','--method','GET',$query)}
            catch{return $null}
        }else{
            $data=& $GitHubCli api --hostname github.com --method GET $query 2>$null
            if($LASTEXITCODE -ne 0){return $null}
        }
        $object=($data -join [Environment]::NewLine) | ConvertFrom-Json -AsHashtable
        if($object.type -cne 'file' -or $object.encoding -cne 'base64' -or $object.path -cne $RepositoryPath){return $null}
        return [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Convert]::FromBase64String($object.content)))
    }
    foreach($prefix in @('', 'WitherCC/')){
        $matched=$true
        foreach($file in $proof.Keys){
            if((ReadSourceBlob ($prefix+$file)) -cne $proof[$file]){$matched=$false;break}
        }
        if($matched){Say "Три проверенных файла исходного кода совпали в коммите $Commit.";return}
    }
    throw 'Три эталонных файла C++ не совпали либо GitHub не дал доступ на чтение. Ничего не загружено.'
}

function Ask-InDialog([string]$Message){
    Add-Type -AssemblyName System.Windows.Forms
    [System.Windows.Forms.MessageBox]::Show($Message,'Wither — выпуск',
        [System.Windows.Forms.MessageBoxButtons]::YesNo,[System.Windows.Forms.MessageBoxIcon]::Question,
        [System.Windows.Forms.MessageBoxDefaultButton]::Button2) -eq [System.Windows.Forms.DialogResult]::Yes
}
function Get-ApprovedIndex {
    $index=Join-Path $release 'publish/SHA256SUMS.txt'
    if(!$LegacyLatest){return (Get-WitherCheckedDigest $index $pinnedIndex)}
    $null=Get-WitherCheckedDigest $index
    if((Get-Item -LiteralPath $index).Length -gt 65536){throw 'Checksum index is too large.'}
    $read=[IO.File]::Open($index,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    try{
        $hash=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($read))
        if($SignedIndexSHA256 -and $hash -ine $SignedIndexSHA256){throw 'Signed checksum index does not match the explicitly approved SHA-256.'}
        $read.Position=0
        $reader=[IO.StreamReader]::new($read,[Text.Encoding]::ASCII,$false,4096,$true)
        try{$rows=@($reader.ReadToEnd() -split '\r?\n' | Where-Object {$_})}finally{$reader.Dispose()}
        if($rows.Count -ne 10 -or $rows[8] -cnotmatch '\A[0-9A-Fa-f]{64}  Wither\.exe\z' -or
           $rows[9] -cnotmatch '\A[0-9A-Fa-f]{64}  release\.json\z'){
            throw 'Для обновления WPF нет подписанных файлов Wither.exe и release.json. При обычном запуске CMD предложит подписать их.'
        }
        $crlf=[string][char]13+[char]10
        $base=[Text.Encoding]::ASCII.GetBytes(($rows[0..7] -join $crlf)+$crlf)
        if([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($base)) -cne $pinnedIndex){
            throw 'Legacy assets were not appended to the exact approved r4 checksum index.'
        }
        return $hash
    }finally{$read.Dispose()}
}
function RunVerified([string]$Mode,[string]$Commit='', [string]$Confirmation=''){
    # Keep a read handle to the exact index open throughout each validation/write call.
    $index=Join-Path $release 'publish/SHA256SUMS.txt'
    $null=Get-WitherCheckedDigest $index $activeIndex
    $stream=[IO.File]::Open($index,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    try{
        if([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($stream)) -cne $activeIndex){throw 'Reviewed checksum index changed.'}
        $argsForTool=@{Mode=$Mode;ReleaseRoot=$release;ExpectedMatrixHash=$pinnedMatrix;NonLatest=!$LegacyLatest;LegacyLatest=$LegacyLatest}
        if($FromReviewedQueue -and $Mode -eq 'Publish'){throw 'Публикация возможна только через браузер.'}
        if($FromReviewedQueue -and $Mode -eq 'Draft'){
            $argsForTool.BrowserDraft=$true
            if($script:gcmReady){$argsForTool.UseGitCredentialTransport=$true}
        }
        if($Mode -ne 'DryRun'){
            $argsForTool.TargetCommit=$Commit
            $argsForTool.ExpectedManifestHash=$activeIndex
            $argsForTool.ConfirmAction=$Confirmation
        }
        & $publisher @argsForTool 3>&1 | Out-String -Stream -Width 280 | ForEach-Object {
            if($FromReviewedQueue -and $_ -cmatch '^VERIFIED_BROWSER_DRAFT=(https://github\.com/WitherOffic/Wither/releases/edit/(?:v0\.40\.0|untagged-[0-9A-Fa-f]+))$'){
                $script:verifiedBrowserDraft=$Matches[1]
            }
            Say $_
        }
    }finally{$stream.Dispose()}
}
try{
    Say "Журнал: $log"
    if($LegacyLatest -and $NonLatest){throw 'Choose either -LegacyLatest or -NonLatest.'}
    if($SignedIndexSHA256 -and !$LegacyLatest){throw 'SignedIndexSHA256 requires -LegacyLatest.'}
    if($FromReviewedQueue -and (!$LegacyLatest -or !$TargetCommit)){throw 'Invalid reviewed queue invocation.'}
    if($FromReviewedQueue -and !$DryRun -and ![Console]::IsInputRedirected){
        $index=Join-Path $release 'publish/SHA256SUMS.txt'
        if((Get-WitherCheckedDigest $index) -ceq $pinnedIndex){
            $signer=Join-Path $PSScriptRoot 'Sign-Wither-0400-CacheOptIn.ps1'
            & $signer -Plan -ReleaseRoot $release -ExpectedMatrixHash $pinnedMatrix | Out-Host
            Say 'Пакеты проверены. Для обновления WPF нужна локальная подпись.'
            if(!(Ask-InDialog 'Подготовить подписанное обновление для пользователей WPF? Если потребуется пароль ключа, появится защищённый запрос. Ничего не будет опубликовано.')){
                Say 'Отменено. Ничего не подписано и не загружено.'
                return
            }
            & $signer -ReleaseRoot $release -ExpectedMatrixHash $pinnedMatrix -OwnerApprovedInDialog -OfferCache | Out-Host
        }
    }
    $activeIndex=Get-ApprovedIndex
    $channel=if($LegacyLatest){'Latest, с обновлением совместимых WPF'}else{'без изменения Latest и канала обновления WPF'}
    Say "Проверка Wither $tag (r4), $repo ($channel)."
    Say "SHA-256 списка файлов: $activeIndex"
    RunVerified 'DryRun'
    if($DryRun){Say 'Проверка завершена. GitHub не вызывался.';return}
    if([Console]::IsInputRedirected){throw 'Запустите CMD двойным щелчком. Через перенаправленный ввод загрузка не допускается.'}
    if(!$TargetCommit){Say 'Paste the full SHA of the reviewed C++ source commit already pushed to WitherOffic/Wither; do not use the older WPF commit.'}
    $commit=if($TargetCommit){$TargetCommit}else{(Read-Host 'Reviewed commit SHA (empty cancels)').Trim()}
    if(!$commit){Say 'Cancelled; nothing uploaded.';return}
    if($commit -notmatch '\A[0-9A-Fa-f]{40}\z'){throw 'Full 40-character commit SHA required. Nothing uploaded.'}
    $mode='NEW'
    if(!$FromReviewedQueue){
        $mode=(Read-Host 'Введите NEW для создания черновика или RESUME для проверки существующего').Trim()
        if(!$mode){Say 'Отменено. Ничего не загружено.';return}
        if($mode -cnotin @('NEW','RESUME')){throw 'Неизвестный режим. Ничего не загружено.'}
    }
    $script:gcmReady=$false
    $gcmAdapter=Join-Path $PSScriptRoot 'Wither-GitCredentialReleaseTransport.ps1'
    if($FromReviewedQueue -and (Test-Path -LiteralPath $gcmAdapter -PathType Leaf)){
        . $gcmAdapter
        $script:gcmReady=Initialize-WitherGitReleaseTransport $repo
    }
    $gh=Get-Command gh.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if(!$script:gcmReady -and !$gh){
        $winget=Get-Command winget.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
        if(!$winget){throw 'Install GitHub CLI from https://cli.github.com/, reopen this CMD, then sign in with gh auth login --hostname github.com.'}
        if(!(Ask-InDialog 'Для загрузки черновика нужен официальный GitHub CLI. Установить его через winget?')){
            Say 'Cancelled; nothing installed or uploaded.'
            return
        }
        & $winget.Source install --id GitHub.cli -e --source winget
        if($LASTEXITCODE -ne 0){throw 'GitHub CLI installation did not complete. Nothing uploaded.'}
        Say 'GitHub CLI установлен. Закройте это окно и снова запустите releaseGitWitherC++.cmd.'
        $null=Ask-InDialog 'GitHub CLI установлен. Закрыть это окно?'
        return

    }
    Say 'Подключение GitHub CLI. Не вводите пароли или токены в этом окне.'
    if(!$script:gcmReady){ & $gh.Source auth status --hostname github.com *> $null }
    if(!$script:gcmReady -and $LASTEXITCODE){
        if(!$FromReviewedQueue -or !(Ask-InDialog 'Войти в GitHub через браузер? Доступ к публикации вы подтверждаете на GitHub.')){
            throw 'Вход в GitHub не выполнен. Ничего не загружено.'
        }
        & $gh.Source auth login --hostname github.com --git-protocol https --web
        if($LASTEXITCODE){throw 'Вход в GitHub не завершён. Ничего не загружено.'}
        & $gh.Source auth status --hostname github.com *> $null
        if($LASTEXITCODE){throw 'GitHub CLI не подтвердил вход. Ничего не загружено.'}
    }
    if($FromReviewedQueue){
        if($script:gcmReady){
            $info=(Invoke-WitherGitReleaseTransport @('api','--hostname','github.com','--method','GET',"repos/$repo")) | ConvertFrom-Json -AsHashtable
            if($info.permissions.push -ne $true){throw 'У аккаунта GitHub нет прав записи в репозиторий. Ничего не загружено.'}
            $comparison=(Invoke-WitherGitReleaseTransport @('api','--hostname','github.com','--method','GET',"repos/$repo/compare/$($commit.ToLowerInvariant())...main")) | ConvertFrom-Json -AsHashtable
            $mainStatus=$comparison.status
        }else{
            $permission=& $gh.Source api --hostname github.com --method GET "repos/$repo" --jq '.permissions.push' 2>$null
            if($LASTEXITCODE -or ($permission -join '') -cne 'true'){throw 'У аккаунта GitHub нет прав записи в репозиторий. Ничего не загружено.'}
            $mainStatus=& $gh.Source api --hostname github.com --method GET "repos/$repo/compare/$($commit.ToLowerInvariant())...main" --jq '.status' 2>$null
            if($LASTEXITCODE){throw 'Не удалось проверить точный коммит в main. Ничего не загружено.'}
        }
        if(($mainStatus -join '') -cnotin @('ahead','identical')){
            throw 'Проверенного коммита C++ нет в main. Ничего не загружено.'
        }
    }
    if($script:gcmReady){Assert-RemoteSource '' ($commit.ToLowerInvariant()) -ThroughGcm}
    else{Assert-RemoteSource $gh.Source ($commit.ToLowerInvariant())}
    $intent=if($LegacyLatest){'PUBLISH-LATEST'}else{'PUBLISH'}
    $makePublic="$intent $repo $tag"
    if($FromReviewedQueue){
        $script:verifiedBrowserDraft=$null
        RunVerified 'Draft' $commit "UPLOAD $repo $tag"
        if(!$script:verifiedBrowserDraft){throw 'Не удалось подтвердить адрес проверенного черновика. Автоматической публикации нет.'}
        Say 'Черновик проверен. В браузере убедитесь, что включено «Set as the latest release», затем нажмите «Publish release».'
        Start-Process $script:verifiedBrowserDraft
        return
    }
    if($mode -ceq 'NEW'){
        $upload="UPLOAD $repo $tag"
        if(!$FromReviewedQueue -and (Read-Host "Type $upload to create a private draft") -cne $upload){Say 'Cancelled; nothing uploaded.';return}
        RunVerified 'Draft' $commit $upload
        Say 'Draft verified. Nothing is public yet.'
    }
    if(!$FromReviewedQueue -and (Read-Host "Type $makePublic to make the verified release public ($channel)") -cne $makePublic){Say 'Cancelled; an existing draft is left unchanged.';return}
    RunVerified 'Publish' $commit $makePublic
    Say "Release: https://github.com/$repo/releases/tag/$tag"
    $null=Read-Host 'Press Enter to close'
}catch{
    Say ('Остановлено: '+$_.Exception.Message)
    exit 1
}
