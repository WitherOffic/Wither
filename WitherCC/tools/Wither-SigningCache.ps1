# Windows DPAPI CurrentUser. Secret values never travel through a native command or output.
function New-WitherSigningCache([string]$Root,[string]$PublicKeyFile) {
    $id=[Security.Principal.WindowsIdentity]::GetCurrent()
    try{$sid=$id.User}finally{$id.Dispose()}
    $hash=Get-WitherCheckedDigest $PublicKeyFile
    $dir=Join-Path $Root 'WitherReleaseSigning/OptInCache-v1'
    [pscustomobject]@{Directory=$dir;File=(Join-Path $dir "$hash.dpapi.json");KeyHash=$hash;Sid=$sid;Machine=[Environment]::MachineName}
}
function Assert-WitherPrivateSigningCache($Context,[switch]$Create) {
    Assert-WitherDirectoryChain $Context.Directory
    if(![IO.Directory]::Exists($Context.Directory)){
        if(!$Create){return $false}
        $acl=[Security.AccessControl.DirectorySecurity]::new()
        $acl.SetOwner($Context.Sid)
        $acl.SetAccessRuleProtection($true,$false)
        $acl.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new($Context.Sid,'FullControl','ContainerInherit,ObjectInherit','None','Allow'))
        [IO.FileSystemAclExtensions]::Create([IO.DirectoryInfo]::new($Context.Directory),$acl)
    }
    foreach($path in @($Context.Directory,$Context.File)){
        if(!(Test-Path -LiteralPath $path)){continue}
        $item=Get-Item -LiteralPath $path -Force
        if($item.Attributes -band [IO.FileAttributes]::ReparsePoint -or ($path -eq $Context.File -and $item.PSIsContainer)){throw 'Кэш пароля находится в небезопасном месте.'}
        $acl=Get-Acl -LiteralPath $path
        if($acl.GetOwner([Security.Principal.SecurityIdentifier]) -ne $Context.Sid -or
           @($acl.GetAccessRules($true,$true,[Security.Principal.SecurityIdentifier]) | Where-Object IdentityReference -ne $Context.Sid).Count){
            throw 'Кэш доступен не только текущему пользователю Windows. Он не будет использован.'
        }
    }
    return $true
}
function Read-WitherSigningCache($Context) {
    if(!(Assert-WitherPrivateSigningCache $Context) -or ![IO.File]::Exists($Context.File)){return $null}
    if((Get-Item -LiteralPath $Context.File).Length -gt 32768){throw 'Неверный формат локального кэша.'}
    $m=[IO.File]::ReadAllText($Context.File) | ConvertFrom-Json -AsHashtable
    if($m.Schema -ne 1 -or $m.KeyHash -cne $Context.KeyHash -or $m.Sid -cne $Context.Sid.Value -or
       $m.Machine -cne $Context.Machine -or $m.Dpapi -cnotmatch '\A[0-9a-f]{32,32000}\z'){
        throw 'Кэш относится к другому ключу или профилю Windows. Он не будет использован.'
    }
    ConvertTo-SecureString -String $m.Dpapi -ErrorAction Stop
}
function Save-WitherSigningCache($Context,[Security.SecureString]$Passphrase) {
    $null=Assert-WitherPrivateSigningCache $Context -Create
    $tmp=Join-Path $Context.Directory ([guid]::NewGuid().ToString('N')+'.tmp')
    try{
        $data=@{Schema=1;KeyHash=$Context.KeyHash;Sid=$Context.Sid.Value;Machine=$Context.Machine;
                Dpapi=(ConvertFrom-SecureString -SecureString $Passphrase)} | ConvertTo-Json -Compress
        [IO.File]::WriteAllText($tmp,$data)
        [IO.File]::Move($tmp,$Context.File,$true)
    }finally{if([IO.File]::Exists($tmp)){[IO.File]::Delete($tmp)}}
}
function Remove-WitherSigningCache($Context) {
    if(!(Assert-WitherPrivateSigningCache $Context) -or ![IO.File]::Exists($Context.File)){return $false}
    [IO.File]::Delete($Context.File)
    return $true
}
