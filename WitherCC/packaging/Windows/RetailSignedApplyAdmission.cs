// Separate signed Apply admission, review only; never use the Recovery lease.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Security.Cryptography;
using System.Text;
using System.Threading;

internal static partial class RetailInstalledStartupProvider
{
    internal enum ApplyResult { Disabled, PendingExists, Refused, Busy, AwaitingOwnedQtClose, Authorized }
    internal sealed class SignedApplyPermit : IDisposable {
        internal const string Purpose="WITHER_SIGNED_APPLY_V1";
        internal readonly string Owner,Transaction,Nonce,Before,Home,BeforeSha256,UninstallerSha256,ClosedQtSha256;
        internal readonly BootstrapInstallerAuthority.Release Offer;
        internal readonly int ClosedQtPid;
        internal readonly long ClosedQtBirth;
        internal readonly byte[] SignedEnvelope;
        readonly BootstrapInstallerAuthority.InstallerLease exactSetup;
        internal string InstallerPath { get { return exactSetup.Path; } }
        bool disposed;
        internal bool IsHeld { get { return !disposed; } }
        internal SignedApplyPermit(StableClosedChildChannel.Witness stopped,string before,string home,
                                   string beforeHash,string uninstallerHash,string qtHash,
                                   BootstrapInstallerAuthority.InstallerLease setup) {
            Owner=stopped.Owner;Nonce=stopped.Nonce;Transaction=Nonce.Substring(0,32);Before=before;
            Home=home;BeforeSha256=beforeHash;UninstallerSha256=uninstallerHash;ClosedQtSha256=qtHash;
            Offer=stopped.Offer;SignedEnvelope=(byte[])stopped.Envelope.Clone();
            ClosedQtPid=stopped.ProcessId;ClosedQtBirth=stopped.Birth;exactSetup=setup;
        }
        // No API launches Setup or mutates a registered file in this review patch.
        public void Dispose(){if(disposed)return;disposed=true;exactSetup.Dispose();}
    }

    // Factory remains unset even if an old inbox/Registry is populated.
    internal static ApplyResult PrepareRetailApply(out PreparedApply prepared) {
        prepared=null;return ApplyResult.Disabled;
    }

    // Candidate seam for RunLegacyBridge's registered owned branch only. Its
    // arguments are the embedded bundle digest and Qt image digest this Bootstrap
    // has just verified against its embedded runtime, never the command line.
    // Preparation leases bytes only; the retail runtime gate remains closed
    // until the ordinary Qt channel+Setup exchange are wired together.
    internal static ApplyResult PrepareGitHubInstalledApply(string runtimeZipPin,string qtPin,
        out PreparedApply prepared) {
        prepared=null;
        if(!HashText.IsMatch(runtimeZipPin) || !HashText.IsMatch(qtPin))return ApplyResult.Refused;
        var held=new List<IDisposable>();
        try {
            string key=@"Software\Microsoft\Windows\CurrentVersion\Uninstall\Wither";
            string local=Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            string image;
            using(var running=Process.GetCurrentProcess())image=running.MainModule.FileName;
            string home=Path.GetDirectoryName(image);
            if(!String.Equals(Path.GetFileName(image),"Wither.exe",StringComparison.Ordinal) ||
               !String.Equals(home,Path.GetFullPath(home),StringComparison.OrdinalIgnoreCase) ||
               new DriveInfo(Path.GetPathRoot(home)).DriveType!=DriveType.Fixed)return ApplyResult.Refused;
            var enrolled=ReadOwner(key,home);
            if(enrolled==null)return ApplyResult.Disabled;
            var profile=Path.Combine(local,"Wither","WitherCCData");
            var slot=Path.Combine(local,"Wither","UpdateSlot-v1");
            if(!Directory.Exists(slot) || !Absent(Path.Combine(home,"WitherCCData")))return ApplyResult.Disabled;
            using(var identity=System.Security.Principal.WindowsIdentity.GetCurrent()) {
                var sid=identity.User;
                if(sid==null||new System.Security.Principal.WindowsPrincipal(identity).IsInRole(System.Security.Principal.WindowsBuiltInRole.Administrator))return ApplyResult.Refused;
                string homeId=GitHubPhysicalDirectory(home,held,sid),profileId=GitHubPhysicalDirectory(profile,held,sid),slotId=GitHubPhysicalDirectory(slot,held,sid);
                var enrollment=ReadOrdinary(Path.Combine(slot,"retail-enrollment-github-v3.dpapi"),held);
                var receiptBytes=ProtectedData.Unprotect(ReadBounded(enrollment,8192),Encoding.ASCII.GetBytes("Wither retail per-user GitHub ownership v3"),DataProtectionScope.CurrentUser);
                var receipt=new System.Web.Script.Serialization.JavaScriptSerializer().Deserialize<Dictionary<string,object>>(Utf8.GetString(receiptBytes));
                var before=receipt["Version"] as string;
                var beforePin=receipt["BootstrapSha256"] as string;
                var uninstallerPin=receipt["UninstallerSha256"] as string;
                // DisplayVersion is descriptive; atomic updater deliberately
                // does not mutate registration. Bind version to exact live EXE.
                string selected=FileVersionInfo.GetVersionInfo(image).ProductVersion;
                if(before==null||!VersionText.IsMatch(before)||before!=selected||beforePin==null||!HashText.IsMatch(beforePin)||
                   uninstallerPin==null||!HashText.IsMatch(uninstallerPin))return ApplyResult.Refused;
                string policy;
                using(var sha=SHA256.Create())policy=Hex(sha.ComputeHash(Utf8.GetBytes(string.Join("\n",new[]{
                    "WITHER-RETAIL-GITHUB-OWNERSHIP-V3","https://api.github.com/repos/WitherOffic/Wither/releases/latest",before,beforePin,uninstallerPin}))));
                if(receipt["Schema"].ToString()!="3" || !object.Equals(receipt["Enrolled"],true) || !object.Equals(receipt["Sid"],sid.Value) ||
                   !object.Equals(receipt["Owner"],enrolled.Owner) || !object.Equals(receipt["PolicyIdentity"],policy) ||
                   !string.Equals(receipt["Home"] as string,home,StringComparison.OrdinalIgnoreCase) ||
                   !string.Equals(receipt["Profile"] as string,profile,StringComparison.OrdinalIgnoreCase) ||
                   !string.Equals(receipt["Slot"] as string,slot,StringComparison.OrdinalIgnoreCase) ||
                   !object.Equals(receipt["HomeIdentity"],homeId) || !object.Equals(receipt["ProfileIdentity"],profileId) ||
                   !object.Equals(receipt["SlotIdentity"],slotId))return ApplyResult.Refused;
                var installed=ReadOrdinary(image,held);
                var uninstall=ReadOrdinary(Path.Combine(home,"WitherUninstall.exe"),held);
                var marker=ReadOrdinary(Path.Combine(home,".wither-install-v1"),held);
                if(Utf8.GetString(ReadBounded(marker,128))!="Wither.Install.v1:"+enrolled.Owner ||
                   !Hash(installed,beforePin)||!Hash(uninstall,uninstallerPin)||
                   !CompatibleBridge(FileVersionInfo.GetVersionInfo(image),before))return ApplyResult.Refused;
                var lane=Path.Combine(home,".wither-bridge-switch-v1");
                if(!Absent(lane))return ApplyResult.PendingExists;
                var handoff=Path.Combine(slot,"handoff");
                if(!Directory.Exists(handoff))return ApplyResult.Disabled;
                GitHubPhysicalDirectory(handoff,held,sid);
                PruneBootedGitHubArtifacts(home,handoff,local,enrolled.Owner,beforePin,before);
                if(!ArchiveSettledGitHubMedia(home,handoff,enrolled.Owner,beforePin,before))return ApplyResult.Disabled; // uncertain media never blocks the regular launcher
                var qt=Path.Combine(local,"Wither","QtRuntime",before+"-"+runtimeZipPin,"bin","Wither.exe");
                PinChain(Path.GetDirectoryName(qt),held);
                var runtime=ReadOrdinary(qt,held);
                if(!Hash(runtime,qtPin))return ApplyResult.Refused;
                // The caller already owns and retains the standard per-SID lifecycle
                // mutex; taking it here a second time would complicate transfer.
                prepared=new PreparedApply(key,home,enrolled.Owner,before,Path.Combine(slot,"handoff"),qt,qtPin,beforePin,uninstallerPin,held);
                held=null;
                return ApplyResult.AwaitingOwnedQtClose;
            }
        } catch(Exception e) {
            if(e is IOException||e is UnauthorizedAccessException||e is ArgumentException||e is CryptographicException||
               e is InvalidOperationException||e is KeyNotFoundException||e is System.ComponentModel.Win32Exception||
               e is System.Security.SecurityException)return ApplyResult.Refused;
            throw;
        } finally {if(held!=null)for(int j=held.Count-1;j>=0;--j)held[j].Dispose();}
    }

    static string GitHubPhysicalDirectory(string path,List<IDisposable> held,System.Security.Principal.SecurityIdentifier sid) {
        PinChain(path,held);
        using(var handle=Pin(path,true)){
            Identity id;
            if(!GetFileInformationByHandle(handle,out id) || (id.Attr&0x410)!=0x10)throw new IOException("Owner directory identity is no longer ordinary.");
            var acl=new DirectoryInfo(path).GetAccessControl();
            var sidType=typeof(System.Security.Principal.SecurityIdentifier);
            if(!sid.Equals(acl.GetOwner(sidType)))throw new IOException("Owner directory ACL changed.");
            const System.Security.AccessControl.FileSystemRights write=
               System.Security.AccessControl.FileSystemRights.Write|System.Security.AccessControl.FileSystemRights.Delete|
               System.Security.AccessControl.FileSystemRights.DeleteSubdirectoriesAndFiles|
               System.Security.AccessControl.FileSystemRights.ChangePermissions|System.Security.AccessControl.FileSystemRights.TakeOwnership;
            foreach(System.Security.AccessControl.FileSystemAccessRule rule in acl.GetAccessRules(true,true,sidType)){
                if(rule.AccessControlType!=System.Security.AccessControl.AccessControlType.Allow||
                   (rule.PropagationFlags&System.Security.AccessControl.PropagationFlags.InheritOnly)!=0||
                   (rule.FileSystemRights&write)==0)continue;
                var id0=(System.Security.Principal.SecurityIdentifier)rule.IdentityReference;
                if(!sid.Equals(id0)&&!id0.IsWellKnown(System.Security.Principal.WellKnownSidType.LocalSystemSid)&&
                   !id0.IsWellKnown(System.Security.Principal.WellKnownSidType.BuiltinAdministratorsSid))
                    throw new IOException("Owner directory allows other writers.");
            }
            return string.Format(System.Globalization.CultureInfo.InvariantCulture,"{0}:{1}:{2}",id.Volume,id.IndexHigh,id.IndexLow);
        }
    }
    internal sealed partial class PreparedApply : IDisposable {
        readonly string key,home,lane,owner,before,stage;
        readonly string qtImage,qtHash,oldHash,removerHash;
        readonly List<IDisposable> held;
        SignedApplyPermit issued;
        bool attempted,disposed;
        internal bool HadAuthenticatedUpdateIntent { get; private set; }
        internal PreparedApply(string reg,string registered,string identity,string current,string staged,
                               string runtimeImage,string runtimeSha,string priorSha,string uninstallSha,List<IDisposable> leases){
            key=reg;home=registered;owner=identity;before=current;stage=staged;
            lane=Path.Combine(home,".wither-bridge-switch-v1");qtImage=runtimeImage;qtHash=runtimeSha;
            oldHash=priorSha;removerHash=uninstallSha;held=leases;
        }
        bool StillBefore(){
            var current=ReadOwner(key,home);
            return current!=null && current.Owner==owner && Absent(lane);
        }
        // Intended only for the existing verified Bootstrap Process.Start site.
        // Pass the newly owned, redirected child while live, not a PID, a
        // manufactured receipt, a process attachment, or a marker read from disk.
        // Runtime path+digest are compiled enrollment input, not a CLI argument.
        internal ApplyResult ObserveOwnedQtClose(Process exactOwnedChild,out SignedApplyPermit permit){
            permit=null;
            if(disposed || attempted)return ApplyResult.Refused;
            if(!StillBefore())return ApplyResult.PendingExists;
            if(exactOwnedChild==null)return ApplyResult.AwaitingOwnedQtClose;
            attempted=true;
            try {
                PinChain(Path.GetDirectoryName(qtImage),held);
                var qt=ReadOrdinary(qtImage,held);
                if(!Hash(qt,qtHash))return ApplyResult.Refused;
#if WITHER_STOCK_APPLY_PIPE_REHEARSAL
                var closed=StableClosedChildChannel.WaitForFixtureOffer(exactOwnedChild,qtImage,owner,before,Path.Combine(Path.GetDirectoryName(Path.GetDirectoryName(Path.GetDirectoryName(home))),"apply-feed","known-unsigned-offer.txt"));
#else
                bool requested;
                var closed=StableClosedChildChannel.WaitForGithubOffer(exactOwnedChild,qtImage,owner,before,out requested);
                HadAuthenticatedUpdateIntent=requested;
#endif
                if(closed==null || closed.ProcessId<=0 || closed.Birth<=0 || closed.Owner!=owner ||
                   closed.Nonce.Length!=64 || !StillBefore())return ApplyResult.Refused;
                // WaitForOffer independently verifies the rediscovered signed manifest,
                // Process.SafeHandle image, pipe challenge, exact PID+birth and clean exit.
                var setup=BootstrapInstallerAuthority.RetainVerifiedInstaller(Path.Combine(stage,"WitherInstaller.exe"),closed.Offer);
                if(setup==null)return ApplyResult.Refused;
                if(!StillBefore()){setup.Dispose();return ApplyResult.PendingExists;}
                issued=new SignedApplyPermit(closed,before,home,oldHash,removerHash,qtHash,setup);
                permit=issued;return ApplyResult.Authorized;
            } catch(Exception e) {
                if(e is IOException || e is UnauthorizedAccessException || e is CryptographicException ||
                   e is ArgumentException || e is InvalidOperationException || e is System.ComponentModel.Win32Exception)
                    return ApplyResult.Refused;
                throw;
            }
        }

#if WITHER_RETAIL_APPLY_ADMISSION_REVIEW
        // Helps rehearsal demonstrate that a fully authentic candidate, without a
        // closed owned child, cannot become permission. No synthetic child input.
        internal ApplyResult RehearseSignedOfferWithoutChild(byte[] envelope) {
            if(disposed || !StillBefore())return ApplyResult.Refused;
            var signed=BootstrapInstallerAuthority.VerifyPinnedOffer(envelope,before);
            if(signed==null)return ApplyResult.Refused;
            using(var target=BootstrapInstallerAuthority.RetainVerifiedInstaller(Path.Combine(stage,"WitherInstaller.exe"),signed)){
                if(target==null)return ApplyResult.Refused;
                SignedApplyPermit permit;
                return ObserveOwnedQtClose(null,out permit);
            }
        }
#endif
        internal bool OwnsAuthorizedPermit(SignedApplyPermit permit) {
            return !disposed && permit!=null && permit.IsHeld && Object.ReferenceEquals(issued,permit);
        }
        public void Dispose(){
            if(disposed)return;disposed=true;
            if(issued!=null)issued.Dispose();
            for(var i=held.Count-1;i>=0;--i)held[i].Dispose();
        }
    }

    static ApplyResult PreparePinnedApply(string root,string key,string before,string launcherPin,
                                          string removerPin,string runtimeZipPin,string qtPin,
                                          out PreparedApply prepared) {
        prepared=null;
        if(!VersionText.IsMatch(before) || !HashText.IsMatch(runtimeZipPin) || !HashText.IsMatch(qtPin) ||
            root!=Path.GetFullPath(root) || new DriveInfo(Path.GetPathRoot(root)).DriveType!=DriveType.Fixed)
            return ApplyResult.Refused;
        string local=Path.Combine(root,"Local"),home=Path.Combine(local,"Programs","Wither");
        string lane=Path.Combine(home,".wither-bridge-switch-v1");
        string stage=Path.Combine(local,"Wither","UpdateSlot-v1","handoff");
        string qt=Path.Combine(local,"Wither","QtRuntime",before+"-"+runtimeZipPin,"bin","Wither.exe");
        var enrollment=ReadOwner(key,home);
        if(enrollment==null)return ApplyResult.Refused;
        var held=new List<IDisposable>();
        try {
            PinChain(home,held);
            string mutexName;
            using(var sha=SHA256.Create())
                mutexName=@"Local\Wither.Desktop."+Hex(sha.ComputeHash(Utf8.GetBytes(key))).Substring(0,24);
            var gate=new Mutex(false,mutexName);
            bool acquired;
            try{acquired=gate.WaitOne(0);}
            catch(AbandonedMutexException){gate.ReleaseMutex();gate.Dispose();return ApplyResult.PendingExists;}
            if(!acquired){gate.Dispose();return ApplyResult.Busy;}
            held.Add(new Gate(gate));
            // No pending or probe claim of any kind is authority to enter Apply.
            // If another lease owns this install, don't reach any mutable stage.
            if(!Absent(lane))return ApplyResult.PendingExists;
            var marker=ReadOrdinary(Path.Combine(home,".wither-install-v1"),held);
            if(marker.Length!=50 || Utf8.GetString(ReadBounded(marker,128))!="Wither.Install.v1:"+enrollment.Owner)
                return ApplyResult.Refused;
            string active=Path.Combine(home,"Wither.exe"),remover=Path.Combine(home,"WitherUninstall.exe");
            var activeImage=ReadOrdinary(active,held);
            var removerImage=ReadOrdinary(remover,held);
            var info=FileVersionInfo.GetVersionInfo(remover);
            if(!CompatibleBridge(FileVersionInfo.GetVersionInfo(active),before) ||
               info.InternalName!="WitherUninstall.exe" || info.OriginalFilename!="WitherUninstall.exe" ||
               !Hash(activeImage,launcherPin) || !Hash(removerImage,removerPin))return ApplyResult.Refused;
            prepared=new PreparedApply(key,home,enrollment.Owner,before,stage,qt,qtPin,launcherPin,removerPin,held);
            held=null;return ApplyResult.AwaitingOwnedQtClose;
        } finally{
            if(held!=null)for(var i=held.Count-1;i>=0;--i)held[i].Dispose();
        }
    }

#if WITHER_STOCK_APPLY_QT_PREVIEW_OWNER
    // Compile-scoped private enrollment review only. The pin comes from the
    // running registered bridge, not an externally supplied marker or path.
    static string ReviewOwnerDirectoryIdentity(string path){
        using(var handle=Pin(path,true)){
            Identity id;
            if(!GetFileInformationByHandle(handle,out id) || (id.Attr&0x410)!=0x10)throw new IOException("Owner directory identity is no longer ordinary.");
            return string.Format(System.Globalization.CultureInfo.InvariantCulture,"{0}:{1}:{2}",id.Volume,id.IndexHigh,id.IndexLow);
        }
    }
    static string ReadLocalPreviewOwner(string root,string key,string before,string remove,string bundle,string qt){
        var held=new List<IDisposable>();
        try {
            PinChain(root,held);
            string home=Path.Combine(root,"Local","Programs","Wither");
            string expected=Path.Combine(home,"Wither.exe");
            using(var running=Process.GetCurrentProcess()) {
                if(!String.Equals(running.MainModule.FileName,expected,StringComparison.OrdinalIgnoreCase))return null;
            }
            PinChain(home,held);
            var active=ReadOrdinary(expected,held);
            string live;
            using(var sha=SHA256.Create()) live=Hex(sha.ComputeHash(active));
            string profile=Path.Combine(root,"Local","Wither","WitherCCData");
            string slot=Path.Combine(root,"Local","Wither","UpdateSlot-v1");
            PinChain(profile,held);PinChain(slot,held);
            byte[] encrypted=ReadBounded(ReadOrdinary(Path.Combine(slot,"retail-enrollment-github-v3.dpapi"),held),8192);
            var purpose=Encoding.ASCII.GetBytes("Wither retail per-user GitHub ownership v3");
            var dpapi=ProtectedData.Unprotect(encrypted,purpose,DataProtectionScope.CurrentUser);
            var record=new System.Web.Script.Serialization.JavaScriptSerializer().Deserialize<Dictionary<string,object>>(Utf8.GetString(dpapi));
            string sid=System.Security.Principal.WindowsIdentity.GetCurrent().User.Value;
            string policy;
            using(var sha=SHA256.Create()) policy=Hex(sha.ComputeHash(Utf8.GetBytes(string.Join("\n",new[]{
                "WITHER-RETAIL-GITHUB-OWNERSHIP-V3","https://api.github.com/repos/WitherOffic/Wither/releases/latest",before,live,remove}))));
            var enrollment=ReadOwner(key,home);
            if(enrollment==null || record["Schema"].ToString()!="3" || !object.Equals(record["Enrolled"],true) ||
               !object.Equals(record["Owner"],enrollment.Owner) || !object.Equals(record["Sid"],sid) ||
               !object.Equals(record["Home"],home) || !object.Equals(record["Slot"],slot) || !object.Equals(record["Profile"],profile) ||
               !object.Equals(record["HomeIdentity"],ReviewOwnerDirectoryIdentity(home)) ||
               !object.Equals(record["ProfileIdentity"],ReviewOwnerDirectoryIdentity(profile)) ||
               !object.Equals(record["SlotIdentity"],ReviewOwnerDirectoryIdentity(slot)) ||
               !object.Equals(record["Version"],before) || !object.Equals(record["BootstrapSha256"],live) ||
               !object.Equals(record["UninstallerSha256"],remove) || !object.Equals(record["PolicyIdentity"],policy))return null;
            byte[] data=ReadBounded(ReadOrdinary(Path.Combine(root,"apply-enrollment.bin"),held),2048);
            var fields=Utf8.GetString(data).Split('\n');
            return fields.Length==8 && fields[0]=="WITHER_APPLY_PREVIEW_OWNER_V1" && fields[1]==root && fields[2]==key &&
                   fields[3]==before && HashText.IsMatch(fields[4]) && fields[4]==live && fields[5]==remove &&
                   fields[6]==bundle && fields[7]==qt ? live : null;
        } finally{
            for(var i=held.Count-1;i>=0;--i)held[i].Dispose();
        }
    }
#endif

#if WITHER_RETAIL_APPLY_ADMISSION_REVIEW
    internal static ApplyResult PrepareRehearsalApply(out PreparedApply prepared) {
        prepared=null;
        try {
            using(var f=typeof(RetailInstalledStartupProvider).Assembly.GetManifestResourceStream("WitherApplyAdmission.scope")){
                if(f==null || f.Length<100 || f.Length>1024)return ApplyResult.Disabled;
                using(var sr=new StreamReader(f,Utf8,false)){
                    var root=sr.ReadLine();var key=sr.ReadLine();var before=sr.ReadLine();
                    var old=sr.ReadLine();var remove=sr.ReadLine();var bundle=sr.ReadLine();var qt=sr.ReadLine();
                    if(sr.ReadLine()!=null || root==null || key==null || before==null || old==null || remove==null || bundle==null || qt==null ||
                       !System.Text.RegularExpressions.Regex.IsMatch(root,@"\AD:\\wrp-[a-f0-9]{10}\z") ||
                       !System.Text.RegularExpressions.Regex.IsMatch(key,@"\ASoftware\\Wither\.Setup\.Tests\\retail-provider-[a-f0-9]{32}\z"))
                        return ApplyResult.Disabled;
#if WITHER_STOCK_APPLY_QT_PREVIEW_OWNER
                    if(old!="SIGNED_PREVIEW_OWNER")return ApplyResult.Refused;
                    old=ReadLocalPreviewOwner(root,key,before,remove,bundle,qt);
                    if(old==null)return ApplyResult.Refused;
#endif
                    return PreparePinnedApply(root,key,before,old,remove,bundle,qt,out prepared);
                }
            }
        } catch(Exception e) {
            if(e is IOException || e is UnauthorizedAccessException || e is CryptographicException ||
               e is ArgumentException || e is System.ComponentModel.Win32Exception)return ApplyResult.Refused;
            throw;
        }
    }
#endif
}
