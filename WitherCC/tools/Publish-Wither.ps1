#requires -Version 7.4
[CmdletBinding()]
param(
    [ValidateRange(161,999999)][int]$Preview,
    [ValidatePattern('\A[0-9]{1,4}\.[0-9]{1,4}\.[0-9]{1,4}\z')][string]$Version,
    [ValidateSet('Interactive','Plan','Prepare')][string]$Mode='Interactive',
    [string]$RuntimeDirectory,
    [ValidatePattern('\A[0-9A-Fa-f]{64}\z')][string]$ExpectedExecutableHash,
    [ValidatePattern('\A[0-9A-Fa-f]{64}\z')][string]$ExpectedRuntimeDigest,
    [ValidateLength(0,1200)][string]$Notes=''
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
[Console]::OutputEncoding=[Text.Encoding]::UTF8
if(!$IsWindows){throw 'Запусти этот CMD на Windows.'}
$root=Split-Path -Parent $PSScriptRoot
$dist=Join-Path $root 'dist'
$repo='WitherOffic/Wither'
$repoUrl="https://github.com/$repo"
$api="https://api.github.com/repos/$repo"
$headers=@{Accept='application/vnd.github+json';'X-GitHub-Api-Version'='2022-11-28';'User-Agent'='Wither-Release'}
$keyHome=Join-Path $env:LOCALAPPDATA 'WitherReleaseSigning'
$public=Join-Path $keyHome 'release-public.spki'
$private=Join-Path $keyHome 'release-private.pem'
$signer=Join-Path $PSScriptRoot 'legacy-release\New-WitherRelease.ps1'
$verify=Join-Path $PSScriptRoot 'legacy-release\Test-WitherGitHubRelease.ps1'
$milestones=@('Wither-macos-arm64.zip','Wither-linux-x64.tar.gz')
$optional=@('Wither-macos-arm64.zip','Wither-macos-x64.zip','Wither-linux-x64.tar.gz','Wither-linux-arm64.tar.gz')

function PlainFile([string]$path){
    $f=Get-Item -LiteralPath $path -Force
    if($f.PSIsContainer -or ($f.Attributes -band [IO.FileAttributes]::ReparsePoint) -or $f.Length -le 0){
        throw "Ожидался обычный непустой файл: $path"
    }
    for($p=$f.Directory;$p;$p=$p.Parent){
        if($p.Attributes -band [IO.FileAttributes]::ReparsePoint){throw "Папка перенаправлена: $($p.FullName)"}
    }
    $f
}
function FileDigest([IO.FileInfo]$file){ (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash }
function AssertPlatformArchive([IO.FileInfo]$archive){
    if($archive.Name -like 'Wither-macos-*'){
        $zip=[IO.Compression.ZipFile]::OpenRead($archive.FullName)
        try {
            if(!$zip.GetEntry('Wither.app/Contents/MacOS/Wither') -or !$zip.GetEntry('Wither.app/Contents/Info.plist')){
                throw "Пакет macOS не содержит Wither.app: $($archive.Name)"
            }
        } finally {$zip.Dispose()}
    } else {
        $tar=Get-Command 'tar.exe' -ErrorAction Stop
        $listing=@(& $tar.Source -tf $archive.FullName)
        if($LASTEXITCODE -or !@($listing | Where-Object {$_ -cmatch '^(./)?(?:Wither/)?bin/Wither$'}).Count){
            throw "В архиве Linux нет bin/Wither: $($archive.Name)"
        }
    }
}
function PlatformAssets([string]$inputDir){
    foreach($name in $optional){
        $path=Join-Path $inputDir $name
        if(![IO.File]::Exists($path)){continue}
        $archive=PlainFile $path
        $side=PlainFile ($path+'.sha256')
        if($side.Length -gt 1024){throw "Слишком длинная контрольная сумма: $name"}
        $line=[IO.File]::ReadAllText($side.FullName).Trim()
        if($line -cnotmatch '\A(?<hash>[A-Fa-f0-9]{64})(?:[ \t]+\*?(?<file>[A-Za-z0-9._-]+))?\z' -or
           ($Matches['file'] -and $Matches['file'] -cne $name) -or (FileDigest $archive) -ine $Matches['hash']){
            throw "Контрольная сумма пакета не сходится: $name"
        }
        AssertPlatformArchive $archive
        $archive
    }
}
function ReadToken(){
    $oldPrompt=$env:GIT_TERMINAL_PROMPT; $oldInteractive=$env:GCM_INTERACTIVE
    $env:GIT_TERMINAL_PROMPT='0'; $env:GCM_INTERACTIVE='Never'
    try {
        $request="protocol=https"+[char]10+"host=github.com"+[char]10+"path=WitherOffic/Wither.git"+[char]10+[char]10
        $response=$request | & git.exe -c credential.useHttpPath=false credential fill 2>$null
        if($LASTEXITCODE){return $null}
        $entry=$response | Where-Object {$_ -clike 'password=*'} | Select-Object -First 1
        if($entry -and $entry.Length -gt 9){ConvertTo-SecureString $entry.Substring(9) -AsPlainText -Force}
    } finally { $env:GIT_TERMINAL_PROMPT=$oldPrompt; $env:GCM_INTERACTIVE=$oldInteractive }
}
if(!$Preview -or !$Version -or !$RuntimeDirectory -or !$ExpectedExecutableHash -or !$ExpectedRuntimeDigest){
    throw 'Provide -Preview, -Version, an audited -RuntimeDirectory, -ExpectedExecutableHash and -ExpectedRuntimeDigest. No staged Preview is selected automatically.'
}
if($Preview -lt 161 -or [version]$Version -lt [version]'0.31.0'){
    throw 'Choose Preview 161 or later and release version 0.31.0 or later.'
}
$tag="v$Version"
. (Join-Path $PSScriptRoot 'Assert-WitherReleaseIdentity.ps1')
. (Join-Path $PSScriptRoot 'Assert-WitherRuntime.ps1')
$runtime=[IO.Path]::TrimEndingDirectorySeparator($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($RuntimeDirectory))
Assert-WitherDirectoryChain $runtime
$canonical=Join-Path $runtime 'bin\Wither.exe'
$historical=Join-Path $runtime 'bin\Wither-UI.exe'
if(Test-Path -LiteralPath $historical){throw 'Historical or ambiguous Wither-UI.exe is not an audited release runtime.'}
$runtimeExe=PlainFile $canonical
if($runtimeExe.VersionInfo.ProductName -cne 'Wither' -or
   $runtimeExe.VersionInfo.Comments -cne "Wither C++ release: $Version"){
    throw 'The audited runtime must have the exact release-bound Wither C++ version resource.'
}
Assert-WitherReleaseIdentity $runtimeExe.VersionInfo $Version
$sourceHash=FileDigest $runtimeExe
if($sourceHash -ine $ExpectedExecutableHash){throw 'The candidate EXE SHA-256 differs from the verified release evidence.'}
$treeHash=Get-WitherRuntimeDigest $runtime
if($treeHash -ine $ExpectedRuntimeDigest){throw 'The candidate runtime tree SHA-256 differs from the verified release evidence.'}
$drop=Join-Path $dist "release-inputs\preview-$Preview"
$platform=@(PlatformAssets $drop)
$milestoneProof=$null
if($Preview%10 -eq 0){
    foreach($name in $milestones){
        if($name -cnotin @($platform | Select-Object -ExpandProperty Name)){
            throw "Preview ${Preview}: не хватает проверенного $name в $drop. Неполный мультиплатформенный релиз не будет опубликован."
        }
    }
}
if($Preview%10 -eq 0){
    $recordPath=Join-Path $drop 'native-smoke.json'
    if(![IO.File]::Exists($recordPath)){throw "Preview ${Preview}: нужен протокол нативных запусков native-smoke.json в $drop."}
    . (Join-Path $PSScriptRoot 'Assert-WitherMilestoneEvidence.ps1')
    $milestoneProof=Assert-WitherMilestoneEvidence (PlainFile $recordPath) $Preview $Version $runtimeExe $platform
    if($milestoneProof.Digests[$runtimeExe.Name] -cne $sourceHash){throw 'Windows EXE изменился после проверки.'}
}
$names=@('Wither.exe','WitherInstaller.exe','WitherPortable.exe','Wither-windows-x64.zip','release.json','SHA256SUMS.txt')+@($platform|Select-Object -ExpandProperty Name)
$releases=Join-Path $dist 'git-releases'
$release=Join-Path $releases $tag
Write-Host "Wither $Version · Preview $Preview · $repo"
Write-Host "Исходный Preview: $($runtimeExe.FullName)"
Write-Host "Издаваемые файлы: $($names -join ', ')"
Write-Host "Готовые файлы: $release"
if($Mode -eq 'Plan'){
    [pscustomobject]@{Version=$Version;Preview=$Preview;Tag=$tag;Directory=$release;Archives=@($names);RuntimeSHA256=$sourceHash;RuntimeTreeSHA256=$treeHash;RuntimeDirectory=$runtime}
    return
}
if($Mode -eq 'Interactive'){
    $answer=Read-Host "Подготовить новые файлы и опубликовать $tag как Latest? Напечатай PUBLISH $tag"
    if($answer -cne "PUBLISH $tag"){Write-Host 'Отменено. GitHub не изменён.';return}
}
$null=PlainFile $public
[IO.Directory]::CreateDirectory($releases)|Out-Null
if((Get-Item -LiteralPath $releases -Force).Attributes -band [IO.FileAttributes]::ReparsePoint){
    throw 'Каталог выпусков перенаправлен.'
}
if(![IO.Directory]::Exists($release)){
    $null=PlainFile $private
    $stage=Join-Path $releases ('.preparing-'+[guid]::NewGuid().ToString('N'))
    [IO.Directory]::CreateDirectory($stage)|Out-Null
    $bridge=Join-Path $stage 'bridge'
    $signed=Join-Path $stage 'signed'
    & (Join-Path $PSScriptRoot 'Build-WpfMigrationBridge.ps1') -RuntimeDirectory $runtime -OutputDirectory $bridge -Version $Version -ExpectedRuntimeDigest $treeHash
    $exe=PlainFile (Join-Path $bridge 'Wither.exe')
    $sign=@{
        Version=$Version; ExistingExecutable=$exe.FullName; ExpectedExecutableHash=(FileDigest $exe)
        PrivateKeyPath=$private; ExpectedPublicKeyPath=$public; OutputDirectory=$signed
        FeedUrl="$repoUrl/releases/latest/download/release.json"
        AssetUrl="$repoUrl/releases/download/$tag/Wither.exe"; Notes=$Notes
    }
    if(Test-Path -LiteralPath (Join-Path $keyHome 'release-passphrase.dpapi') -PathType Leaf){$sign.RememberPassphrase=$true}
    & $signer @sign
    & $verify -ReleaseDirectory $signed -PublicKeyFile $public -Repository $repo
    $windows=Join-Path $stage 'Windows'
    & (Join-Path $PSScriptRoot 'Package-Windows.ps1') -RuntimeDirectory $runtime -Version $Version -RuntimeVersion $runtimeExe.VersionInfo.FileVersion -OutputDirectory $windows -ExistingBridge $exe.FullName -ExpectedRuntimeDigest $treeHash -ExpectedBridgeDigest $sign.ExpectedExecutableHash -ExpectedExecutableHash $sourceHash | Out-Host
    foreach($name in 'Installer\WitherInstaller.exe','Portable\WitherPortable.exe','Wither-windows-x64.zip'){
        $asset=PlainFile (Join-Path $windows $name)
        [IO.File]::Copy($asset.FullName,(Join-Path $signed $asset.Name),$false)
    }
    foreach($asset in $platform){[IO.File]::Copy($asset.FullName,(Join-Path $signed $asset.Name),$false)}
    $index=@(foreach($name in $names | Where-Object {$_ -cne 'SHA256SUMS.txt'}){
        '{0}  {1}' -f (FileDigest (PlainFile (Join-Path $signed $name))),$name
    })
    $index | Set-Content -LiteralPath (Join-Path $signed 'SHA256SUMS.txt') -Encoding ascii
    if((Get-WitherRuntimeDigest $runtime) -cne $treeHash -or (FileDigest $runtimeExe) -cne $sourceHash){throw 'Runtime changed during preparation.'}
    $releaseRecord=@{Schema=5;Preview=$Preview;Version=$Version;RuntimeDirectory=$runtime;RuntimeSHA256=$sourceHash;RuntimeTreeSHA256=$treeHash}
    if($milestoneProof){
        foreach($file in $platform | Where-Object { $milestoneProof.Digests.ContainsKey($_.Name) }){
            if((FileDigest (PlainFile (Join-Path $signed $file.Name))) -cne $milestoneProof.Digests[$file.Name]){
                throw "Пакет изменился после проверки: $($file.Name)"
            }
        }
        if((FileDigest $runtimeExe) -cne $sourceHash){throw 'Windows EXE изменился после подготовки.'}
        $releaseRecord.NativeSmokeSHA256=$milestoneProof.RecordSHA256
    }
    [IO.File]::WriteAllText((Join-Path $signed '.preview.json'),($releaseRecord|ConvertTo-Json -Compress))
    $resolvedSigned=(Resolve-Path -LiteralPath $signed).ProviderPath
    if(!$resolvedSigned.StartsWith(([IO.Path]::GetFullPath($stage)+[IO.Path]::DirectorySeparatorChar),[StringComparison]::OrdinalIgnoreCase) -or
       ![IO.Path]::GetFullPath($release).StartsWith(([IO.Path]::GetFullPath($releases)+[IO.Path]::DirectorySeparatorChar),[StringComparison]::OrdinalIgnoreCase)){
        throw 'Каталог выпуска находится за пределами рабочей папки.'
    }
    [IO.Directory]::Move($resolvedSigned,$release)
}
& $verify -ReleaseDirectory $release -PublicKeyFile $public -Repository $repo
$lockPath=(PlainFile (Join-Path $release '.preview.json')).FullName
$saved=Get-Content -LiteralPath $lockPath -Raw | ConvertFrom-Json
if($saved.PSObject.Properties['Schema']?.Value -ne 5 -or $saved.Preview -ne $Preview -or
   $saved.Version -cne $Version -or $saved.RuntimeDirectory -ine $runtime -or
   $saved.RuntimeSHA256 -cne $sourceHash -or $saved.RuntimeTreeSHA256 -cne $treeHash -or
   (Get-WitherRuntimeDigest $runtime) -cne $treeHash){throw 'Состав Preview изменился или нет полного отпечатка файлов. Не перезаписываю выпуск.'}
if($milestoneProof -and $saved.PSObject.Properties['NativeSmokeSHA256']?.Value -cne $milestoneProof.RecordSHA256){
    throw 'Протокол нативных запусков изменился после подготовки. Не перезаписываю выпуск.'
}
$files=@(foreach($name in $names){PlainFile (Join-Path $release $name)})
$map=@{}
foreach($file in $files){$map[$file.Name]=FileDigest $file}
foreach($exe in @('WitherInstaller.exe','WitherPortable.exe')){
    $info=(PlainFile (Join-Path $release $exe)).VersionInfo
    if($exe -ceq 'WitherInstaller.exe'){
        if($info.ProductName -cne 'Wither Setup' -or $info.ProductVersion -cne $Version){throw 'Wrong WPF installer version.'}
    } elseif($info.ProductName -cne 'Wither' -or $info.ProductVersion -cne "$Version Preview"){
        throw "Wrong Wither Portable version."
    }
}
foreach($asset in $platform){if($map[$asset.Name] -cne (FileDigest $asset)){throw "Platform archive changed: $($asset.Name)"}}
$expectedIndex=@(foreach($name in $names | Where-Object {$_ -cne 'SHA256SUMS.txt'}){'{0}  {1}' -f $map[$name],$name})
$realIndex=@(Get-Content -LiteralPath (Join-Path $release 'SHA256SUMS.txt'))
if(($expectedIndex -join [char]10) -cne ($realIndex -join [char]10)){throw 'Файлы релиза изменились после подготовки.'}
if($Mode -eq 'Prepare'){Write-Host "Проверено локально: $release. GitHub не изменён.";return}

if((FileDigest (PlainFile $canonical)) -cne $sourceHash -or (Get-WitherRuntimeDigest $runtime) -cne $treeHash){
    throw 'Audited runtime changed before publication.'
}
$token=ReadToken
if(!$token){throw "Нет сессии Git Credential Manager. Готовые файлы сохранены: $release"}
try {
    $auth=@{Headers=$headers;Authentication='Bearer';Token=$token;MaximumRedirection=0;ErrorAction='Stop';TimeoutSec=120}
    function ReadReleases(){ @((Invoke-RestMethod "$api/releases?per_page=100" @auth) | ForEach-Object {$_}) }
    function CheckMonotonic($rows){
        foreach($row in $rows){
            if(!$row.draft -and !$row.prerelease -and $row.tag_name -cmatch '^v([0-9]+\.[0-9]+\.[0-9]+)$' -and
               [version]$Matches[1] -ge [version]$Version){throw "Релиз $($row.tag_name) уже не старее $tag. Его не трогаю."}
        }
    }
    $repository=Invoke-RestMethod $api @auth
    if($repository.full_name -cne $repo -or !$repository.permissions.push){throw 'У этой сессии нет прав публикации в нужный репозиторий.'}
    $list=ReadReleases
    CheckMonotonic $list
    $same=@($list | Where-Object tag_name -CEQ $tag)
    if($same.Count -gt 1 -or ($same.Count -and !$same[0].draft)){throw 'Тег уже опубликован или найдено несколько релизов. Ничего не перезаписываю.'}
    $draft=if($same.Count){$same[0]}else{
        $data=@{tag_name=$tag;name="Wither $Version";draft=$true;prerelease=$false;body=$Notes}|ConvertTo-Json -Compress
        Invoke-RestMethod "$api/releases" @auth -Method Post -ContentType 'application/json' -Body $data
    }
    $id=[long]$draft.id
    if($id -le 0 -or !$draft.draft -or $draft.tag_name -cne $tag){throw 'Не удалось создать безопасный черновик.'}
    function ViewAssets(){ @((Invoke-RestMethod "$api/releases/$id/assets?per_page=100" @auth) | ForEach-Object {$_}) }
    function CheckAsset($item,$file){
        if($item.state -cne 'uploaded' -or $item.name -cne $file.Name -or $item.size -ne $file.Length -or
           $item.PSObject.Properties['digest']?.Value -ine ('sha256:'+$map[$file.Name])){
            throw "GitHub не подтвердил SHA-256 для $($file.Name). Оставляю черновик."
        }
    }
    foreach($item in ViewAssets){if($item.name -cnotin $names){throw "В черновике есть неожиданный файл $($item.name); не публикую."}}
    foreach($file in $files){
        if((FileDigest $file) -cne $map[$file.Name]){throw "Файл изменился после проверки: $($file.Name)"}
        $name=$file.Name
        $matching=@(ViewAssets | Where-Object name -CEQ $name)
        if($matching.Count -gt 1){throw "Дублирующий файл: $name"}
        $item=if($matching.Count){$matching[0]}else{
            Write-Host "Загружаю $name"
            $encoded=[Uri]::EscapeDataString($name)
            $content=if($name -eq 'release.json'){'application/json'}else{'application/octet-stream'}
            Invoke-RestMethod "https://uploads.github.com/repos/$repo/releases/$id/assets?name=$encoded" @auth -Method Post -ContentType $content -InFile $file.FullName
        }
        CheckAsset $item $file
    }
    $fresh=ReadReleases
    CheckMonotonic $fresh
    $publicLatest=Invoke-RestMethod "$api/releases/latest" @auth -SkipHttpErrorCheck -StatusCodeVariable latestStatus
    if($latestStatus -eq 200){CheckMonotonic @($publicLatest)}
    elseif($latestStatus -ne 404){throw "Нельзя подтвердить текущий Latest: GitHub HTTP $latestStatus."}
    $current=Invoke-RestMethod "$api/releases/$id" @auth
    if(!$current.draft -or $current.tag_name -cne $tag){throw 'Черновик изменился параллельно.'}
    $checked=@(ViewAssets)
    if($checked.Count -ne $files.Count){throw 'В релизе найден лишний или отсутствующий файл.'}
    foreach($file in $files){
        $matches=@($checked | Where-Object name -CEQ $file.Name)
        if($matches.Count -ne 1){throw 'Неполный список файлов черновика.'}
        CheckAsset $matches[0] $file
    }
    $payload=@{draft=$false;prerelease=$false;make_latest='true'}|ConvertTo-Json -Compress
    $published=Invoke-RestMethod "$api/releases/$id" @auth -Method Patch -ContentType 'application/json' -Body $payload
    if($published.draft -or $published.prerelease -or $published.tag_name -cne $tag){throw 'Публикация не подтверждена.'}
    $latest=Invoke-RestMethod "$api/releases/latest" @auth
    if($latest.tag_name -cne $tag){throw 'Релиз опубликован, но ещё не подтверждён как Latest. Не повторяй загрузку вслепую.'}
    & $verify -Live -PublicKeyFile $public -Repository $repo
    Write-Output "$repoUrl/releases/tag/$tag"
} finally {$token.Dispose()}
