# GitHub draft-only transport for releaseGitWitherC++.cmd.
# Uses Git Credential Manager already configured for the current Windows user.
# No password/token is printed, written to disk, passed on a command line or sent to other hosts.
function Initialize-WitherGitReleaseTransport([string]$Repo) {
    $script:witherGitReleaseToken=$null
    if($Repo -cne 'WitherOffic/Wither'){return $false}
    $g=Get-Command git.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if(!$g){return $false}
    $oldPrompt=[Environment]::GetEnvironmentVariable('GIT_TERMINAL_PROMPT','Process')
    $oldGcm=[Environment]::GetEnvironmentVariable('GCM_INTERACTIVE','Process')
    try{
        $env:GIT_TERMINAL_PROMPT='0';$env:GCM_INTERACTIVE='Never'
        $result=@(('protocol=https'+[char]10+'host=github.com'+[char]10+[char]10) | & $g.Source -c credential.interactive=never credential fill 2>$null)
        if($LASTEXITCODE -ne 0){return $false}
        foreach($line in $result){
            if($line -cmatch '^password=([a-zA-Z0-9_]{12,768})$'){$script:witherGitReleaseToken=$Matches[1];break}
        }
        return [bool]$script:witherGitReleaseToken
    }catch{return $false}
    finally{
        [Environment]::SetEnvironmentVariable('GIT_TERMINAL_PROMPT',$oldPrompt,'Process')
        [Environment]::SetEnvironmentVariable('GCM_INTERACTIVE',$oldGcm,'Process')
    }
}
function Invoke-WitherGitReleaseRequest([string]$Method,[string]$Uri,[string]$Body,[string]$File){
    if(!$script:witherGitReleaseToken){throw 'Открой GitHub и подтверди вход: доступ Git к этому репозиторию пока не найден.'}
    if($Uri -cnotmatch '\Ahttps://api\.github\.com/repos/WitherOffic/Wither(?:[/?]|\z)' -and
       $Uri -cnotmatch '\Ahttps://uploads\.github\.com/repos/WitherOffic/Wither/releases/[0-9]+/assets\?name=[A-Za-z0-9._-]+\z'){
        throw 'Отклонён неизвестный адрес GitHub.'
    }
    $params=@{
        Uri=$Uri;Method=$Method;ErrorAction='Stop';MaximumRedirection=0;UseBasicParsing=$true;TimeoutSec=600
        Headers=@{Authorization='Bearer '+$script:witherGitReleaseToken;Accept='application/vnd.github+json';'X-GitHub-Api-Version'='2022-11-28';'User-Agent'='WitherRelease'}
    }
    if($File){$params.InFile=$File;$params.ContentType='application/octet-stream'}
    elseif($Body){$params.Body=[Text.Encoding]::UTF8.GetBytes($Body);$params.ContentType='application/json; charset=utf-8'}
    try{ return ((Invoke-WebRequest @params).Content) }
    catch {
        $st=$null;$rp=$_.Exception.PSObject.Properties['Response']
        if($rp -and $rp.Value){$st=[int]$rp.Value.StatusCode}
        if($st){throw "GitHub вернул HTTP $st. Ничего не публиковалось автоматически. Проверь доступ или черновик."}
        throw 'Запрос к GitHub не завершился. Проверь соединение и список черновиков перед повтором.'
    }
}
function Invoke-WitherGitReleaseTransport([string[]]$Arguments){
    if(!$Arguments -or $Arguments.Count -lt 3){throw 'Неизвестная команда подготовки релиза.'}
    if($Arguments[0] -ceq 'api'){
        $ep=$null;$pg=$false;$slurp=$false
        for($i=1;$i -lt $Arguments.Count;$i++){
            $a=$Arguments[$i]
            switch -CaseSensitive ($a){
                '--hostname' { $i++;if($i -ge $Arguments.Count -or $Arguments[$i] -cne 'github.com'){throw 'Неизвестный сервер GitHub.'} }
                '--method' { $i++;if($i -ge $Arguments.Count -or $Arguments[$i] -cne 'GET'){throw 'Разрешено только чтение данных GitHub.'} }
                '--paginate' {$pg=$true}
                '--slurp' {$slurp=$true}
                default {
                    if($ep -or $a -cnotmatch '\Arepos/WitherOffic/Wither(?:[/?]|\z)' -or $a -match '[\r\n#\\]' -or $a.Contains('..') -and $a -cnotmatch '\Arepos/WitherOffic/Wither/compare/[0-9a-f]{40}\.\.\.main\z'){throw 'Неизвестный запрос к GitHub.'}
                    $ep=$a
                }
            }
        }
        if(!$ep -or $pg -ne $slurp){throw 'Некорректный запрос GitHub.'}
        $uri='https://api.github.com/'+$ep
        if(!$pg){return (Invoke-WitherGitReleaseRequest 'GET' $uri)}
        if($ep -cnotmatch '\Arepos/WitherOffic/Wither/releases(?:/[0-9]+/assets)?\?per_page=100\z'){throw 'Неизвестный запрос списка релизов.'}
        $pages=[Collections.Generic.List[object]]::new()
        for($page=1;$page -le 50;$page++){
            $v=Invoke-WitherGitReleaseRequest 'GET' ($uri+'&page='+$page)
            $data=ConvertFrom-Json -AsHashtable -NoEnumerate -InputObject $v
            if($data -isnot [System.Collections.IList]){throw 'GitHub не вернул ожидаемый список.'}
            $pages.Add($data)
            if($data.Count -lt 100){return (ConvertTo-Json -Depth 100 -Compress -InputObject $pages.ToArray())}
        }
        throw 'Не удалось проверить весь список релизов.'
    }
    if($Arguments[0] -cne 'release' -or $Arguments[1] -cne 'create' -or $Arguments[2] -cne 'v0.40.0'){
        throw 'Скрипт умеет только создавать черновик Wither 0.40.0.'
    }
    if($Arguments.Count -lt 13 -or $Arguments[3] -cne '--repo' -or $Arguments[4] -cne 'github.com/WitherOffic/Wither' -or
       $Arguments[5] -cne '--draft' -or $Arguments[6] -cne '--latest=false' -or $Arguments[7] -cne '--target' -or
       $Arguments[8] -cnotmatch '\A[0-9a-f]{40}\z' -or $Arguments[9] -cne '--title' -or
       $Arguments[10] -cne 'Wither 0.40.0' -or $Arguments[11] -cne '--notes'){throw 'Параметры черновика не совпадают с проверенным релизом.'}
    $expected=@('WitherInstaller.exe','WitherPortable.exe','Wither-windows-x64.zip','Wither-macos-arm64.dmg','Wither-macos-arm64.zip','Wither-macos-x64.dmg','Wither-macos-x64.zip','Wither-linux-x64.tar.gz','Wither.exe','release.json','SHA256SUMS.txt')
    $paths=@($Arguments|Select-Object -Skip 13)
    $names=@($paths|ForEach-Object {[IO.Path]::GetFileName($_)})
    if($paths.Count -notin @($expected.Count,($expected.Count+1)) -or @($expected | Where-Object {$_ -cnotin $names}).Count -or
        @($names | Where-Object {$_ -cnotin ($expected+@('Wither-linux-arm64.tar.gz'))}).Count -or
        @($names|Sort-Object -Unique).Count -ne $paths.Count){throw 'Не совпадает список файлов черновика.'}
    $targetRoot=Join-Path (Split-Path -Parent $PSScriptRoot) 'build/Wither-0.40.0-Windows-Revision-r4-20261214/publish'
    $items=@(foreach($path in $paths){
        $file=Get-Item -LiteralPath $path -ErrorAction Stop
        if($file.DirectoryName -ine $targetRoot.Replace('/','\') -or $file.PSIsContainer -or ($file.Attributes -band [IO.FileAttributes]::ReparsePoint)){
            throw 'В черновик можно добавить только проверенные файлы текущего выпуска.'
        }
        if($file.Length -le 0){throw 'Нельзя загрузить пустой файл.'}
        $file
    })
    [long]$total=0
    foreach($file in $items){$total+=$file.Length}
    [long]$confirmed=0
    $payload=[ordered]@{tag_name=$Arguments[2];target_commitish=$Arguments[8];name=$Arguments[10];body=$Arguments[12];draft=$true;prerelease=$false;make_latest='false'}|ConvertTo-Json -Compress
    $draftJson=Invoke-WitherGitReleaseRequest 'POST' 'https://api.github.com/repos/WitherOffic/Wither/releases' $payload
    $draft=ConvertFrom-Json -AsHashtable -InputObject $draftJson
    if(!$draft.draft -or $draft.tag_name -cne $Arguments[2] -or [string]$draft.id -cnotmatch '\A[0-9]+\z'){throw 'GitHub не подтвердил точный черновик.'}
    $up='https://uploads.github.com/repos/WitherOffic/Wither/releases/'+$draft.id+'/assets?name='
    for($i=0;$i -lt $items.Count;$i++){
        $file=$items[$i]
        $leaf=$file.Name
        $n=$i+1
        $percent=[int][Math]::Min(99,[Math]::Floor(100.0*$confirmed/$total))
        Write-Host ("Загрузка: {0}% · файл {1}/{2} · {3} ({4:N1} МиБ подтверждено из {5:N1})" -f
            $percent,$n,$items.Count,$leaf,($confirmed/1MB),($total/1MB))
        $uploaded=ConvertFrom-Json -AsHashtable -InputObject (Invoke-WitherGitReleaseRequest 'POST' ($up+$leaf) $null $file.FullName)
        if($uploaded.name -cne $leaf -or $uploaded.state -cne 'uploaded' -or
           $uploaded.size -isnot [ValueType] -or $uploaded.size -ne $file.Length){
            throw "GitHub не подтвердил имя, размер или статус файла $leaf. Публикация не выполнена."
        }
        $confirmed+=$file.Length
    }
    Write-Host 'Загрузка: 99% · GitHub принял все файлы. Сверяем размеры и SHA‑256 черновика.'
    return $draftJson
}
