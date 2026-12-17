using System.IO;
using System.Runtime.InteropServices;
using System.Security.AccessControl;
using System.Security.Cryptography;
using System.Security.Principal;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;
using Microsoft.Win32.SafeHandles;
using WitherServerManager;

namespace WitherSetup;

/// <summary>Local per-user ownership for an isolated GitHub updater review.</summary>
/// <remarks>
/// This seals a fresh per-user install only in the non-publishable review. It does not accept a caller, launch, apply or restore an update.
/// A current-user DPAPI receipt is context, not authority to execute an update.
/// </remarks>
internal static class SetupRetailUpdateEnrollment
{
    internal enum Status { Disabled, Unavailable, Refused, Bound }
    internal const string ReceiptName="retail-enrollment-github-v3.dpapi";

    static readonly byte[] Purpose=Encoding.ASCII.GetBytes("Wither retail per-user GitHub ownership v3");
    static readonly Regex Id=new(@"\A[0-9a-f]{32}\z",RegexOptions.CultureInvariant);
    static readonly Regex VersionText=new(@"\A(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})\z",RegexOptions.CultureInvariant);

    internal sealed record Policy(Uri Feed,string Version,string BootstrapSha256,string UninstallerSha256);
    internal sealed record Receipt(int Schema,string Owner,string Sid,string Home,string Profile,string Slot,
        string HomeIdentity,string ProfileIdentity,string SlotIdentity,string Version,string BootstrapSha256,
        string UninstallerSha256,string PolicyIdentity,bool Enrolled);
    internal sealed record Scope(string Home,string Profile,string Slot);
    internal sealed class Lease : IDisposable
    {
        readonly List<SafeFileHandle> handles;
        internal Receipt Binding {get;}
        internal Lease(Receipt binding,List<SafeFileHandle> held){Binding=binding;handles=held;}
        public void Dispose(){for(var i=handles.Count-1;i>=0;--i)handles[i].Dispose();}
    }

    // No compile option, environment override, registry value, or nonempty
    // external manifest can turn this into a trust root. Missing owner-approved
    // release pins explicitly disable before any real registry/profile read.
    static Policy? LoadApprovedBuildPolicy() {
#if WITHER_GITHUB_LOCAL_OWNERSHIP_REVIEW || WITHER_WINDOWS_GITHUB_UPDATER
        // Bootstrap/uninstaller hashes are embedded by the initial Setup packaging step.
        // Never learn identities from existing installed state or a future downloaded offer.
        var pinned=SetupPayload.Hashes();
        return new Policy(new Uri("https://api.github.com/repos/WitherOffic/Wither/releases/latest",UriKind.Absolute),
            SetupPayload.Version.ToString(3),pinned.Launcher,pinned.Uninstaller);
#else
        return null;
#endif
    }


    internal static Status EnrollFreshInstall(SetupPaths paths, string target, string owner, string version)
    {
        if(!OperatingSystem.IsWindows())return Status.Disabled;
        var policy=LoadApprovedBuildPolicy();
        var identity=PolicyIdentity(policy);
        if(policy is null || identity is null)return Status.Disabled;
        // Never allow an imported/portable/test registration to become a retail authority.
#if WITHER_GITHUB_LOCAL_OWNERSHIP_REVIEW
        if(paths!=ReviewPaths())return Status.Refused;
#else
        if(paths!=SetupPaths.Current())return Status.Refused;
#endif
        try { return SealFreshRegistration(paths,target,owner,version,policy,identity); }
        catch(Exception e) when(e is IOException or UnauthorizedAccessException or
               CryptographicException or JsonException or ArgumentException or
               System.ComponentModel.Win32Exception or System.Security.SecurityException) { return Status.Refused; }
    }

    static Status SealFreshRegistration(SetupPaths paths,string target,string owner,string version,Policy policy,string identity)
    {
        var scope=ScopeFor(paths.Local,SetupEngine.ValidateTarget(paths,target));
        if(scope is null || !Same(target,scope.Home) ||
           !Id.IsMatch(owner) || version!=policy.Version)return Status.Refused;
        using var token=WindowsIdentity.GetCurrent();
        var sid=token.User;
        if(sid is null || new WindowsPrincipal(token).IsInRole(WindowsBuiltInRole.Administrator))return Status.Refused;
        var registration=SetupEngine.InspectInstalled(paths);
        if(registration is null || !Same(registration.Folder,scope.Home) ||
           registration.Version.ToString(3)!=version || registration.Id!=owner)return Status.Refused;
        var held=new List<SafeFileHandle>();
        try {
            var parent=Path.GetDirectoryName(scope.Slot)!;
            PinTree(parent,held);
            var installed=PinTree(scope.Home,held);
            if(!OwnedAcl(new DirectoryInfo(parent).GetAccessControl(),sid) ||
               !OwnedAcl(new DirectoryInfo(scope.Home).GetAccessControl(),sid))return Status.Refused;
            var sidecar=Path.Combine(scope.Home,"WitherCCData");
            SetupEngine.RejectLinks(sidecar);
            SetupEngine.RejectLinks(scope.Profile);
            SetupEngine.RejectLinks(scope.Slot);
            if(Directory.Exists(sidecar)||File.Exists(sidecar)||Directory.Exists(scope.Slot)||File.Exists(scope.Slot))return Status.Refused;

            // Both executable hashes come from the approved immutable build policy,
            // not from the installed bytes or the attempted update.
            using(var marker=new FileStream(Pin(Path.Combine(scope.Home,LauncherInstallLocation.Marker),false),FileAccess.Read)) {
                if(marker.Length!=50)return Status.Refused;
                var text=new byte[50];marker.ReadExactly(text);
                if(Encoding.ASCII.GetString(text)!=LauncherInstallLocation.MarkerPrefix+owner)return Status.Refused;
            }
            foreach(var pair in new[]{(SetupEngine.Exe,policy.BootstrapSha256),(SetupEngine.RemoveExe,policy.UninstallerSha256)}) {
                var image=Path.Combine(scope.Home,pair.Item1);
                held.Add(Pin(image,false));
                if(!OwnedAcl(new FileInfo(image).GetAccessControl(),sid))return Status.Refused;
                using var f=new FileStream(Pin(image,false),FileAccess.Read);
                if(Convert.ToHexString(SHA256.HashData(f))!=pair.Item2)return Status.Refused;
            }
            // Normal non-portable Bootstrap uses this path on its first launch.
            // Never replace, move or remove an existing profile.
            if(!Directory.Exists(scope.Profile) && !CreateDirectory(scope.Profile,IntPtr.Zero))return Status.Refused;
            var profile=PinTree(scope.Profile,held);
            if(!OwnedAcl(new DirectoryInfo(scope.Profile).GetAccessControl(),sid))return Status.Refused;
            var stage=Path.Combine(parent,".wither-enrollment-stage-"+Guid.NewGuid().ToString("N"));
            if(!CreateDirectory(stage,IntPtr.Zero))return Status.Refused;
            try {
                using(var staged=Pin(stage,true)) {
                    if(!OwnedAcl(new DirectoryInfo(stage).GetAccessControl(),sid))return Status.Refused;
                    var handoff=Path.Combine(stage,"handoff");
                    if(!CreateDirectory(handoff,IntPtr.Zero))return Status.Refused;
                    using(var handoffPin=Pin(handoff,true))
                        if(!OwnedAcl(new DirectoryInfo(handoff).GetAccessControl(),sid))return Status.Refused;
                    var record=new Receipt(3,owner,sid.Value,scope.Home,scope.Profile,scope.Slot,
                        Identity(Stat(installed)),Identity(Stat(profile)),Identity(Stat(staged)),
                        version,policy.BootstrapSha256,policy.UninstallerSha256,identity,true);
                    var cipher=ProtectedData.Protect(JsonSerializer.SerializeToUtf8Bytes(record),Purpose,DataProtectionScope.CurrentUser);
                    if(cipher.Length<64 || cipher.Length>8192)return Status.Refused;
                    using var file=new FileStream(Path.Combine(stage,ReceiptName),FileMode.CreateNew,FileAccess.Write,FileShare.None,
                        4096,FileOptions.WriteThrough);
                    file.Write(cipher);file.Flush(flushToDisk:true);
                }
                if(SetupEngine.InspectInstalled(paths)!=registration)return Status.Refused;
                Directory.Move(stage,scope.Slot); // Same parent and volume; never adopts or replaces a slot.
                return Status.Bound;
            } finally {
                // A failed attempt can leave its private stage for diagnosis.
                // Never delete an unpinned path or the profile from this installer transaction.
            }
        }finally{for(var i=held.Count-1;i>=0;--i)held[i].Dispose();}
    }

    [DllImport("kernel32.dll", EntryPoint="CreateDirectoryW", CharSet=CharSet.Unicode, SetLastError=true)]
    [return:MarshalAs(UnmanagedType.Bool)]
    static extern bool CreateDirectory(string path,IntPtr security);

    internal static Status OpenCurrent(out Lease? lease)
    {
        lease=null;
        if(!OperatingSystem.IsWindows())return Status.Disabled;
        var policy=LoadApprovedBuildPolicy();
        var identity=PolicyIdentity(policy);
        if(policy is null || identity is null)return Status.Disabled;
        try { return OpenRegistered(SetupPaths.Current(),policy,identity,out lease); }
        catch(Exception e) when(e is IOException or UnauthorizedAccessException or
               CryptographicException or JsonException or ArgumentException or
               System.ComponentModel.Win32Exception or System.Security.SecurityException) { return Status.Refused; }
    }

    // Read the strictly ordinary previous-generation record, not this new
    // Setup's embedded pins. Validate all current evidence in OpenRegistered
    // before lending inherited-channel authority to the receiver.
    internal static Status OpenPreviousForGitHubHandoff(SetupPaths paths,out Lease? lease)
    {
        lease=null;
        if(!OperatingSystem.IsWindows()||paths!=SetupPaths.Current())return Status.Refused;
        var actual=SetupEngine.InspectInstalled(paths);
        if(actual is null)return Status.Unavailable;
        var scope=ScopeFor(paths.Local,actual.Folder);
        if(scope is null)return Status.Refused;
        try {
            var held=new List<SafeFileHandle>();
            try {
                using var owner=WindowsIdentity.GetCurrent();
                var sid=owner.User;
                if(sid is null||new WindowsPrincipal(owner).IsInRole(WindowsBuiltInRole.Administrator))return Status.Refused;
                var slot=PinTree(scope.Slot,held);
                var path=Path.Combine(scope.Slot,ReceiptName);
                Receipt? binding;
                using(var stream=new FileStream(Pin(path,false),FileAccess.Read)) {
                    if(stream.Length<64||stream.Length>8192||!OwnedAcl(new FileInfo(path).GetAccessControl(),sid))return Status.Refused;
                    var buffer=new byte[(int)stream.Length];stream.ReadExactly(buffer);
                    binding=JsonSerializer.Deserialize<Receipt>(ProtectedData.Unprotect(buffer,Purpose,DataProtectionScope.CurrentUser));
                }
                if(binding is null||binding.Owner!=actual.Id||binding.Version!=actual.Version.ToString(3)||binding.Sid!=sid.Value||
                   binding.SlotIdentity!=Identity(Stat(slot)))return Status.Refused;
                var previous=new Policy(new Uri("https://api.github.com/repos/WitherOffic/Wither/releases/latest"),binding.Version,
                    binding.BootstrapSha256,binding.UninstallerSha256);
                var policy=PolicyIdentity(previous);
                if(policy is null||policy!=binding.PolicyIdentity)return Status.Refused;
                return OpenRegistered(paths,previous,policy,out lease);
            } finally{for(var i=held.Count-1;i>=0;--i)held[i].Dispose();}
        } catch(Exception e) when(e is IOException or UnauthorizedAccessException or CryptographicException or JsonException or ArgumentException or
                                  System.ComponentModel.Win32Exception or System.Security.SecurityException) { return Status.Refused; }
    }
    internal static string? PolicyIdentity(Policy? policy)
    {
        if(policy is null || !policy.Feed.IsAbsoluteUri ||
           policy.Feed.AbsoluteUri!="https://api.github.com/repos/WitherOffic/Wither/releases/latest" ||
           !VersionText.IsMatch(policy.Version) || !DigestText(policy.BootstrapSha256) || !DigestText(policy.UninstallerSha256))return null;
        var bytes=Encoding.UTF8.GetBytes(string.Join('\n',"WITHER-RETAIL-GITHUB-OWNERSHIP-V3",policy.Feed.AbsoluteUri,
            policy.Version,policy.BootstrapSha256,policy.UninstallerSha256));
        return Convert.ToHexString(SHA256.HashData(bytes));
    }

    internal static Scope? ScopeFor(string local,string? trackedInstall=null)
    {
        // Canonical Windows drive syntax; reject UNC, device paths, alternate
        // filename streams, and normalization that silently changes a component.
        if(!Regex.IsMatch(local,@"\A[A-Za-z]:\\(?:[^\\/:*?""<>|\r\n]+\\)*[^\\/:*?""<>|\r\n]+\z") ||
           !string.Equals(Path.GetFullPath(local),local,StringComparison.OrdinalIgnoreCase) ||
           local[3..].Split('\\').Any(x=>x is "." or ".." || x.EndsWith('.') || x.EndsWith(' ')))return null;
        var data=Path.Combine(local,"Wither");
        return new Scope(trackedInstall??Path.Combine(local,"Programs","Wither"),Path.Combine(data,"WitherCCData"),Path.Combine(data,"UpdateSlot-v1"));
    }

    internal static bool Matches(Receipt? receipt,Scope scope,Policy policy,string policyIdentity,
        string sid,string owner,string homeIdentity,string profileIdentity,string slotIdentity)
    {
        if(receipt is null || receipt.Schema!=3 || !receipt.Enrolled || !Id.IsMatch(owner) ||
           receipt.Owner!=owner || receipt.Sid!=sid || receipt.PolicyIdentity!=policyIdentity ||
           receipt.Version!=policy.Version || receipt.BootstrapSha256!=policy.BootstrapSha256 ||
           receipt.UninstallerSha256!=policy.UninstallerSha256 ||
           receipt.HomeIdentity!=homeIdentity || receipt.ProfileIdentity!=profileIdentity ||
           receipt.SlotIdentity!=slotIdentity)return false;
        return Same(receipt.Home,scope.Home) && Same(receipt.Profile,scope.Profile) && Same(receipt.Slot,scope.Slot);
    }

    static bool Same(string? a,string b)=>string.Equals(a,b,StringComparison.OrdinalIgnoreCase);
    static bool DigestText(string value)=>value.Length==64 && value.All(c=>c is >= '0' and <= '9' or >= 'A' and <= 'F');
    static Status OpenRegistered(SetupPaths paths,Policy policy,string policyIdentity,out Lease? lease)
    {
        lease=null;
        using var token=WindowsIdentity.GetCurrent();
        var sid=token.User;
        if(sid is null || new WindowsPrincipal(token).IsInRole(WindowsBuiltInRole.Administrator))
            return Status.Refused;
        var actual=SetupEngine.InspectInstalled(paths);
        if(actual is null || actual.Version.ToString(3)!=policy.Version)return Status.Unavailable;
        var scope=ScopeFor(paths.Local,actual.Folder);
        if(scope is null)return Status.Refused;
        // Never reinterpret a portable sidecar or the inert v1 reservation as enrollment.
        var sidecar=Path.Combine(scope.Home,"WitherCCData");
        SetupEngine.RejectLinks(sidecar);
        var record=Path.Combine(scope.Slot,ReceiptName);
        if(Directory.Exists(sidecar)||File.Exists(sidecar)||!File.Exists(record))return Status.Unavailable;
        var held=new List<SafeFileHandle>();
        var loaded=false;
        try {
            var h=PinTree(scope.Home,held);
            var p=PinTree(scope.Profile,held);
            var s=PinTree(scope.Slot,held);
            foreach(var dir in new[]{scope.Home,scope.Profile,scope.Slot})
                if(!OwnedAcl(new DirectoryInfo(dir).GetAccessControl(),sid))return Status.Refused;
            var marker=Path.Combine(scope.Home,LauncherInstallLocation.Marker);
            using(var f=new FileStream(Pin(marker,false),FileAccess.Read)) {
                if(f.Length!=50)return Status.Refused;
                var text=new byte[50];f.ReadExactly(text);
                if(Encoding.ASCII.GetString(text)!=LauncherInstallLocation.MarkerPrefix+actual.Id)return Status.Refused;
            }
            foreach(var pair in new[]{(SetupEngine.Exe,policy.BootstrapSha256),(SetupEngine.RemoveExe,policy.UninstallerSha256)}) {
                var image=Path.Combine(scope.Home,pair.Item1);
                var pin=Pin(image,false);held.Add(pin);
                if(!OwnedAcl(new FileInfo(image).GetAccessControl(),sid))return Status.Refused;
                // Keep the source lease through the hypothetical caller-auth boundary.
                // Use a duplicate read handle to leave the retained pin open.
                using var f=new FileStream(Pin(image,false),FileAccess.Read);
                if(Convert.ToHexString(SHA256.HashData(f))!=pair.Item2)return Status.Refused;
            }
            using var receipt=new FileStream(Pin(record,false),FileAccess.Read);
            if(!OwnedAcl(new FileInfo(record).GetAccessControl(),sid) ||
               receipt.Length<64 || receipt.Length>8192)return Status.Refused;
            var seal=new byte[(int)receipt.Length];receipt.ReadExactly(seal);
            var data=JsonSerializer.Deserialize<Receipt>(ProtectedData.Unprotect(seal,Purpose,DataProtectionScope.CurrentUser));
            if(!Matches(data,scope,policy,policyIdentity,sid.Value,actual.Id,Identity(Stat(h)),Identity(Stat(p)),Identity(Stat(s)))||
               SetupEngine.InspectInstalled(paths)!=actual)return Status.Refused;
            lease=new Lease(data!,held);loaded=true;
            return Status.Bound;
        } finally{
            if(!loaded)for(var j=held.Count-1;j>=0;--j)held[j].Dispose();
        }
    }

    // Call only inside the guarded transaction, after a live exact candidate's first frame.
    // The independently approved predecessor policy and installed candidate receipt still bind all on-disk identities.
    internal static void RotateAfterProvenFrame(SetupPaths paths, string owner, string transaction,
        Policy previous, Policy candidate)
    {
        if(!Id.IsMatch(owner)||!Id.IsMatch(transaction)||previous.UninstallerSha256!=candidate.UninstallerSha256||
           PolicyIdentity(previous) is not string oldPolicy||PolicyIdentity(candidate) is not string newPolicy||
           Version.Parse(candidate.Version)<=Version.Parse(previous.Version))
            throw new IOException("Invalid enrolled update receipt transition.");
        using var token=WindowsIdentity.GetCurrent();
        var sid=token.User??throw new IOException("Missing Windows owner identity.");
        if(new WindowsPrincipal(token).IsInRole(WindowsBuiltInRole.Administrator))
            throw new IOException("No elevated enrollment rotation.");
        var actual=SetupEngine.InspectInstalled(paths);
        var scope=actual is null?null:ScopeFor(paths.Local,actual.Folder);
        if(scope is null || actual is null || actual.Id!=owner || actual.Version.ToString(3)!=candidate.Version ||
           !Same(actual.Folder,scope.Home))throw new IOException("Updated owner registration changed.");
        var held=new List<SafeFileHandle>();
        try {
            var h=PinTree(scope.Home,held);var p=PinTree(scope.Profile,held);var s=PinTree(scope.Slot,held);
            foreach(var dir in new[]{scope.Home,scope.Profile,scope.Slot})
                if(!OwnedAcl(new DirectoryInfo(dir).GetAccessControl(),sid))throw new IOException("Enrollment location is not owner-writable only.");
            foreach(var pair in new[]{(SetupEngine.Exe,candidate.BootstrapSha256),(SetupEngine.RemoveExe,candidate.UninstallerSha256)}) {
                using var f=new FileStream(Pin(Path.Combine(scope.Home,pair.Item1),false),FileAccess.Read);
                if(Convert.ToHexString(SHA256.HashData(f))!=pair.Item2)throw new IOException("New installer executable changed.");
            }
            var record=Path.Combine(scope.Slot,ReceiptName);
            Receipt? data;
            using(var f=new FileStream(Pin(record,false),FileAccess.Read)) {
                if(!OwnedAcl(new FileInfo(record).GetAccessControl(),sid) || f.Length<64 || f.Length>8192)
                    throw new IOException("Invalid previous receipt storage.");
                var bytes=new byte[(int)f.Length];f.ReadExactly(bytes);
                data=JsonSerializer.Deserialize<Receipt>(ProtectedData.Unprotect(bytes,Purpose,DataProtectionScope.CurrentUser));
            }
            var homeId=Identity(Stat(h));var profileId=Identity(Stat(p));var slotId=Identity(Stat(s));
            if(Matches(data,scope,candidate,newPolicy,sid.Value,owner,homeId,profileId,slotId))return; // retry after completed swap
            if(!Matches(data,scope,previous,oldPolicy,sid.Value,owner,homeId,profileId,slotId))
                throw new IOException("Previous enrollment changed.");
            var next=data! with {Version=candidate.Version,BootstrapSha256=candidate.BootstrapSha256,PolicyIdentity=newPolicy};
            var sealedNext=ProtectedData.Protect(JsonSerializer.SerializeToUtf8Bytes(next),Purpose,DataProtectionScope.CurrentUser);
            var stage=Path.Combine(scope.Slot,".candidate-"+transaction+".dpapi");
            var backup=Path.Combine(scope.Slot,".previous-"+transaction+".dpapi");
            SetupEngine.RejectLinks(stage);SetupEngine.RejectLinks(backup);
            if(File.Exists(backup)||Directory.Exists(backup))throw new IOException("An ambiguous previous enrollment backup exists.");
            using(var f=new FileStream(stage,FileMode.CreateNew,FileAccess.Write,FileShare.None)){f.Write(sealedNext);f.Flush(true);}
            if(SetupEngine.InspectInstalled(paths)!=actual)throw new IOException("Owner registration changed during rotation.");
            File.Replace(stage,record,backup); // Same pinned directory; preserve previous encrypted receipt for recovery.
        } finally {for(var i=held.Count-1;i>=0;--i)held[i].Dispose();}
    }
    internal static bool HasRecoveryDirectoryIdentity(Receipt previous) {
        var held=new List<SafeFileHandle>();
        try{
            using var token=WindowsIdentity.GetCurrent();
            var sid=token.User;
            if(sid is null||previous.Sid!=sid.Value||
               new WindowsPrincipal(token).IsInRole(WindowsBuiltInRole.Administrator))return false;
            var h=PinTree(previous.Home,held);
            var p=PinTree(previous.Profile,held);
            var slot=PinTree(previous.Slot,held);
            return Identity(Stat(h))==previous.HomeIdentity&&Identity(Stat(p))==previous.ProfileIdentity&&
                   Identity(Stat(slot))==previous.SlotIdentity&&OwnedAcl(new DirectoryInfo(previous.Home).GetAccessControl(),sid)&&
                   OwnedAcl(new DirectoryInfo(previous.Profile).GetAccessControl(),sid)&&OwnedAcl(new DirectoryInfo(previous.Slot).GetAccessControl(),sid);
        }catch(Exception e) when(e is IOException or UnauthorizedAccessException or ArgumentException or
            System.ComponentModel.Win32Exception or System.Security.SecurityException){return false;}
        finally{for(var i=held.Count-1;i>=0;--i)held[i].Dispose();}
    }

    static bool OwnedAcl(FileSystemSecurity acl,SecurityIdentifier owner)
    {
        if(!owner.Equals(acl.GetOwner(typeof(SecurityIdentifier))))return false;
        const FileSystemRights change=FileSystemRights.WriteData|FileSystemRights.AppendData|
            FileSystemRights.WriteAttributes|FileSystemRights.WriteExtendedAttributes|FileSystemRights.Delete|
            FileSystemRights.DeleteSubdirectoriesAndFiles|FileSystemRights.ChangePermissions|FileSystemRights.TakeOwnership;
        foreach(FileSystemAccessRule rule in acl.GetAccessRules(true,true,typeof(SecurityIdentifier))) {
            if(rule.AccessControlType!=AccessControlType.Allow || (rule.FileSystemRights&change)==0 ||
               (rule.PropagationFlags&PropagationFlags.InheritOnly)!=0)continue;
            var id=(SecurityIdentifier)rule.IdentityReference;
            if(!id.Equals(owner) && !id.IsWellKnown(WellKnownSidType.LocalSystemSid) &&
               !id.IsWellKnown(WellKnownSidType.BuiltinAdministratorsSid))return false;
        }
        return true;
    }

    static SafeFileHandle PinTree(string path,List<SafeFileHandle> held) {
        var root=Path.GetPathRoot(path)!;
        if(new DriveInfo(root).DriveType!=DriveType.Fixed)throw new IOException("Enrollment volume is not local fixed.");
        var here=root;
        foreach(var part in path[root.Length..].Split('\\')){
            here=Path.Combine(here,part);held.Add(Pin(here,true));
        }
        return held[^1];
    }
    static string Identity(Info i)=>FormattableString.Invariant($"{i.Volume}:{i.IndexHigh}:{i.IndexLow}");
    static Info Stat(SafeFileHandle h) =>
        !h.IsInvalid && GetFileInformationByHandle(h,out var i) && (i.Attributes&0x400)==0 ? i:
        throw new IOException("Enrollment object was redirected or unavailable.");
    static SafeFileHandle Pin(string path,bool directory) {
        var h=CreateFile(path,directory?0x80u:0x80000000u,directory?3u:1u,
            IntPtr.Zero,3,directory?0x02200000u:0x00200000u,IntPtr.Zero);
        try{
            var info=Stat(h);
            if(((info.Attributes&0x10)!=0)!=directory || (!directory&&info.Links!=1))
                throw new IOException("Enrollment object not the expected single physical type.");
            var final=new StringBuilder(32768);
            var count=GetFinalPathNameByHandle(h,final,(uint)final.Capacity,0);
            if(count==0 || count>=final.Capacity || !Same(final.ToString(),@"\\?\"+path))
                throw new IOException("Enrollment object has a different physical name.");
            return h;
        }catch{h.Dispose();throw;}
    }

    [StructLayout(LayoutKind.Sequential)]
    struct Info { public uint Attributes; public System.Runtime.InteropServices.ComTypes.FILETIME Created,Access,Write;
        public uint Volume,SizeHigh,SizeLow,Links,IndexHigh,IndexLow; }
    [DllImport("kernel32.dll",EntryPoint="CreateFileW",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern SafeFileHandle CreateFile(string path,uint access,uint share,IntPtr security,uint creation,uint flags,IntPtr template);
    [DllImport("kernel32.dll",SetLastError=true)]
    static extern bool GetFileInformationByHandle(SafeFileHandle handle,out Info info);
    [DllImport("kernel32.dll",EntryPoint="GetFinalPathNameByHandleW",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern uint GetFinalPathNameByHandle(SafeFileHandle handle,StringBuilder result,uint length,uint flags);
#if WITHER_GITHUB_LOCAL_OWNERSHIP_REVIEW
    static SetupPaths ReviewPaths()
    {
        using var s=typeof(SetupRetailUpdateEnrollment).Assembly.GetManifestResourceStream("WitherGitHubOwnershipReview.scope")
            ?? throw new IOException("Missing reviewed private scope.");
        if(s.Length<80 || s.Length>256)throw new IOException("Invalid scope resource.");
        using var sr=new StreamReader(s,Encoding.ASCII,false);
        var parts=sr.ReadToEnd().Split('\n');
        if(parts.Length!=2 || !Regex.IsMatch(parts[0],@"\AD:\\wrp-[a-f0-9]{10}\z") ||
           !Regex.IsMatch(parts[1],@"\ASoftware\\Wither\.Setup\.Tests\\retail-provider-[a-f0-9]{32}\z"))
            throw new IOException("Invalid review root.");
        SetupEngine.RejectLinks(parts[0]);
        return new SetupPaths(Path.Combine(parts[0],"Local"),Path.Combine(parts[0],"Menu"),Path.Combine(parts[0],"Desktop"),parts[1]);
    }
    internal static void TestFreshGithubOwnership()
    {
        var paths=ReviewPaths();
        var root=Path.GetDirectoryName(paths.Local)!;
        if(!Directory.Exists(root) || Directory.Exists(paths.DefaultInstall) || SetupEngine.InspectInstalled(paths)!=null)
            throw new IOException("Expected pristine local installation and registration.");
        foreach(var p in new[]{paths.Local,paths.Programs,paths.Desktop})Directory.CreateDirectory(p);
        var policy=LoadApprovedBuildPolicy()??throw new IOException("No review policy.");
        var identity=PolicyIdentity(policy)??throw new IOException("No canonical GitHub identity.");
        try {
            var install=SetupEngine.Install(paths,new SetupOptions(paths.DefaultInstall,false,null),null,CancellationToken.None);
            var active=SetupEngine.InspectInstalled(paths)??throw new IOException("No normal transaction registration.");
            if(active.Folder!=paths.DefaultInstall||install.Exe!=Path.Combine(paths.DefaultInstall,SetupEngine.Exe)||
               OpenRegistered(paths,policy,identity,out var lease)!=Status.Bound||lease is null)
                throw new IOException("Normal install did not seal a local GitHub ownership receipt.");
            lease.Dispose();
            File.WriteAllText(Path.Combine(root,"fresh-setup-proof.log"),"PASS real fresh per-user transaction and unsigned GitHub DPAPI receipt; exact compiled Bootstrap/uninstaller; registration retained for owned handoff.\n");
        }catch(Exception e){File.WriteAllText(Path.Combine(root,"fresh-setup-proof.log"),e.ToString());throw;}
    }
#endif
}
