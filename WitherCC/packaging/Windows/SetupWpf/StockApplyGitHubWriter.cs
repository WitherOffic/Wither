#if WITHER_WINDOWS_GITHUB_UPDATER
using System.IO;
using System.Diagnostics;
using System.IO.Compression;
using System.Reflection.Metadata;
using System.Reflection.PortableExecutable;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Security.Principal;
using System.Text;
using System.Text.Json;
using Microsoft.Win32;

namespace WitherSetup;

internal static partial class SetupEngine
{
    sealed record BridgePending(int Schema,string Transaction,string Owner,string Target,string Before,string After,string BeforeVersion,string AfterVersion);
    static readonly byte[] BridgeSealPurpose=Encoding.ASCII.GetBytes("Wither signed bridge rollback v1");
    internal const string SwitchLane=".wither-bridge-switch-v1";
    [DllImport("kernel32.dll",EntryPoint="MoveFileExW",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern bool SwitchFile(string oldPath,string newPath,uint flags);
    static string Bytes(string path) {
        using var s=File.Open(path,FileMode.Open,FileAccess.Read,FileShare.Read);
        return Convert.ToHexString(SHA256.HashData(s));
    }
    static string LauncherMutexName(SetupPaths f) {
        using var user=WindowsIdentity.GetCurrent();
        var sid=user.User?.Value??Environment.UserName;
        var scope=f.RegistryKey==SetupPaths.Current().RegistryKey?sid:f.RegistryKey;
        return @"Local\Wither.Desktop."+Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(scope)))[..24];
    }

    static byte[] EmbeddedBridgeData(PEReader pe,MetadataReader md,string name,int bound) {
        var record=md.ManifestResources.Select(md.GetManifestResource).SingleOrDefault(x=>md.GetString(x.Name)==name);
        if(record.Name.IsNil || !record.Implementation.IsNil || pe.PEHeaders.CorHeader is not {} clr)
            throw new IOException("Missing embedded native runtime receipt.");
        var resources=pe.GetSectionData(clr.ResourcesDirectory.RelativeVirtualAddress);
        int start=checked((int)record.Offset),size=clr.ResourcesDirectory.Size;
        if(start<0 || size<4 || start>size-4 || resources.Length<size)
            throw new IOException("Invalid managed resource bounds.");
        var read=resources.GetReader(start,size-start);
        int n=read.ReadInt32();
        if(n<1 || n>bound || n>read.RemainingBytes)
            throw new IOException("Invalid embedded runtime size.");
        return read.ReadBytes(n);
    }
    // Predict the exact stock registered Bootstrap path and its staging sibling;
    // no System-wide MAX_PATH setting, portable relocation or disk writes.
    static int CheckRegisteredRuntimeBudget(string local) {
        using var bridge=SetupPayload.Resource("WitherBundle.exe");
        using var pe=new PEReader(bridge);
        var md=pe.GetMetadataReader();
        var bundle=EmbeddedBridgeData(pe,md,"bundle.zip",512*1024*1024);
        var hash=Convert.ToHexString(SHA256.HashData(bundle));
        var declared=Encoding.ASCII.GetString(EmbeddedBridgeData(pe,md,"bundle.sha256",128)).Trim();
        if(!hash.Equals(declared,StringComparison.OrdinalIgnoreCase))throw new IOException("Invalid bootstrap bundle checksum.");
        using var zip=new ZipArchive(new MemoryStream(bundle,writable:false),ZipArchiveMode.Read,false);
        if(zip.Entries.Count is 0 or >20000)throw new IOException("Invalid bootstrap runtime layout.");
        var parent=Path.Combine(Normalize(local),"Wither","QtRuntime");
        var root=Path.Combine(parent,SetupPayload.Version.ToString(3)+"-"+hash);
        var stage=Path.Combine(parent,".wither-stage-"+new string('x',32));
        var previous=Path.Combine(parent,".wither-previous-"+new string('x',32));
        int max=0;
        foreach(var prefix in new[]{root,stage,previous}) {
            if(prefix.Length>=248)throw new IOException("Registered runtime exceeds the legacy bootstrap path budget.");
            foreach(var entry in zip.Entries) {
                var name=entry.FullName;
                bool dir=name.EndsWith('/');
                var rows=name.TrimEnd('/').Split('/');
                if(rows.Length>64 || rows.Any(x=>x.Length==0 || x is "." or ".." || x.EndsWith('.') ||
                   x.EndsWith(' ') || x.IndexOfAny(Path.GetInvalidFileNameChars())>=0))
                    throw new IOException("Invalid packaged runtime path.");
                var dst=Path.GetFullPath(Path.Combine(prefix,Path.Combine(rows)));
                if(!dst.StartsWith(prefix+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase) ||
                   (dir?dst.Length>=248:dst.Length>=260 || (Path.GetDirectoryName(dst)?.Length??0)>=248))
                    throw new IOException("Registered runtime exceeds the legacy bootstrap path budget.");
                max=Math.Max(max,dst.Length);
            }
        }
        return max;
    }
    // Private caller only: the exact offered Setup was independently admitted,
    // the prior exact Bootstrap acknowledged while alive and then exited zero.
    static BridgePending SwitchAdmittedGitHubBridge(SetupPaths f, InstalledWither expected,
        SetupGitHubInstalledAdmission.Authorized authorization)
    {
        if(f!=SetupPaths.Current() || !Equal(ValidateTarget(f,expected.Folder),expected.Folder) ||
           authorization.Previous.Owner!=expected.Id ||
           !Equal(authorization.Previous.Home,expected.Folder) ||
           authorization.Previous.Version!=expected.Version.ToString(3) ||
           authorization.Offer.Version!=SetupPayload.Version ||
           !authorization.ExactSetup.CanRead ||
           !Guid.TryParseExact(authorization.Nonce[..32],"N",out var clickTransaction))
            throw new IOException("Registered bridge swap requires the owned verified GitHub session.");
        string[] oldPins={authorization.Previous.BootstrapSha256,authorization.Previous.UninstallerSha256};
        // Bridge-only update never consumes the new Setup uninstaller;
        // the pinned installed version is preserved across generations.
                using var gate=new Mutex(false,LauncherMutexName(f));
        bool obtained;
        try {obtained=gate.WaitOne(0);} catch(AbandonedMutexException) {obtained=true;}
        if(!obtained)throw new IOException("The launcher is still open; bridge swap never requests a forced or graceful close.");
        try {
            var current=InspectInstalled(f);
            CheckInstallIntent(current,new SetupOptions(expected.Folder,false,null,expected));
            RequireStoppedServers(f.Data);
            string home=ValidateTarget(f,expected.Folder), launcher=Path.Combine(home,Exe), remover=Path.Combine(home,RemoveExe);
            string lane=Path.Combine(home,SwitchLane);
            RejectLinks(lane);
            if(Directory.Exists(lane)||File.Exists(lane))throw new IOException("Unsettled prior bridge switch; no writes.");
            SetupPayload.Verify();
            CheckRegisteredRuntimeBudget(f.Local);
            if(oldPins.Length!=2 || Bytes(launcher)!=oldPins[0] || Bytes(remover)!=oldPins[1])
                throw new IOException("This installation bridges or uninstallers are not explicitly verified for handoff.");
            Directory.CreateDirectory(lane);
            RejectLinks(lane);
            string saved=Path.Combine(lane,"previous-bridge.exe"),incoming=Path.Combine(lane,"candidate-bridge.exe");
            using(var src=File.Open(launcher,FileMode.Open,FileAccess.Read,FileShare.Read))
                SetupPayload.WriteVerified(src,saved,oldPins[0]);
            using(var src=SetupPayload.Resource("WitherBundle.exe"))
                SetupPayload.WriteVerified(src,incoming,SetupPayload.Hashes().Launcher);
            var nextInfo=FileVersionInfo.GetVersionInfo(incoming);
            if(!IsBridgeImage(nextInfo) || nextInfo.ProductVersion!=SetupPayload.Version.ToString(3) ||
                Bytes(incoming)!=SetupPayload.Hashes().Launcher)
                throw new IOException("Signed candidate is not the expected stock-shaped bridge.");
            if(InspectInstalled(f)!=expected || Bytes(launcher)!=oldPins[0] || Bytes(remover)!=oldPins[1])
                throw new IOException("Launcher or uninstaller changed before commit; no replacement.");
            var next=SetupPayload.Hashes().Launcher;
            var pending=new BridgePending(1,clickTransaction.ToString("N"),expected.Id,launcher,oldPins[0],next,
                expected.Version.ToString(3),SetupPayload.Version.ToString(3));
            var metadata=JsonSerializer.SerializeToUtf8Bytes(pending);
            var seal=ProtectedData.Protect(metadata,BridgeSealPurpose,DataProtectionScope.CurrentUser);
            using(var savedReceipt=new FileStream(Path.Combine(lane,"pending.dpapi"),FileMode.CreateNew,FileAccess.Write,FileShare.None)) {
                savedReceipt.Write(seal);
                savedReceipt.Flush(true);
            }
            // Same-volume overwrite of exactly one known launcher path. Prior bridge and intent
            // are durable before the move, and remain preserved until a future verifier can recover.
            ArmSupervisedGitHubRestart(lane,pending,Convert.ToHexString(authorization.Offer.Digest),authorization.Previous);
            if(!SwitchFile(incoming,launcher,0x1|0x8)) throw new IOException("Atomic bridge commit refused; backup preserved.");
            if(Bytes(launcher)!=next || Bytes(remover)!=oldPins[1]) throw new IOException("Bridge commit could not be verified; backup preserved.");
            return pending;
        } finally { gate.ReleaseMutex(); }
    }

    static void RestoreAdmittedGitHubBridge(SetupPaths f,InstalledWither prior,BridgePending expected,
        SetupRetailUpdateEnrollment.Receipt predecessor) {
        if(f!=SetupPaths.Current() || !Equal(ValidateTarget(f,prior.Folder),prior.Folder) ||
           !Guid.TryParseExact(expected.Transaction,"N",out _) || expected.Owner!=prior.Id ||
           predecessor.Owner!=expected.Owner || predecessor.BootstrapSha256!=expected.Before ||
           predecessor.Version!=expected.BeforeVersion)
            throw new IOException("Rollback requires the exact authenticated owned transaction.");
        string[] old={predecessor.BootstrapSha256,predecessor.UninstallerSha256};
                using var gate=new Mutex(false,LauncherMutexName(f));
        bool obtained;
        try {obtained=gate.WaitOne(0);} catch(AbandonedMutexException) {obtained=true;}
        if(!obtained)throw new IOException("Rollback refused while launcher is still open.");
        try {
            var current=InspectInstalled(f);
            if(current is null || current.Id!=prior.Id || !Equal(current.Folder,prior.Folder) || current.Version!=SetupPayload.Version)
                throw new IOException("Registered candidate is not the committed bridge.");
            string home=ValidateTarget(f,prior.Folder), target=Path.Combine(home,Exe), remover=Path.Combine(home,RemoveExe);
            string lane=Path.Combine(home,SwitchLane), file=Path.Combine(lane,"pending.dpapi");
            RejectLinks(file);
            if(old.Length!=2 || Bytes(remover)!=old[1] || Bytes(target)!=SetupPayload.Hashes().Launcher)
                throw new IOException("Runtime or uninstall hash changed before rollback.");
            using var marker=File.Open(file,FileMode.Open,FileAccess.Read,FileShare.Read);
            if(marker.Length<64 || marker.Length>8192)throw new IOException("Unexpected prior intent.");
            byte[] cipher=new byte[(int)marker.Length];marker.ReadExactly(cipher);
            BridgePending? request;
            try{request=JsonSerializer.Deserialize<BridgePending>(ProtectedData.Unprotect(cipher,BridgeSealPurpose,DataProtectionScope.CurrentUser));}
            catch(Exception e) when(e is CryptographicException or JsonException){throw new IOException("Altered rollback intent.");}
            if(request!=expected)throw new IOException("Rollback generation, owner or transaction changed.");
            string backup=Path.Combine(lane,"previous-bridge.exe"),restore=Path.Combine(lane,"restore-bridge.exe");
            RejectLinks(backup);RejectLinks(restore);
            using(var src=File.Open(backup,FileMode.Open,FileAccess.Read,FileShare.Read))
                SetupPayload.WriteVerified(src,restore,old[0]);
            if(InspectInstalled(f)!=current || Bytes(target)!=expected.After || Bytes(remover)!=old[1])
                throw new IOException("Runtime changed after preparing rollback.");
            if(!SwitchFile(restore,target,0x1|0x8))throw new IOException("Atomic bridge rollback refused.");
            if(InspectInstalled(f)!=prior || Bytes(target)!=old[0])throw new IOException("Old bridge did not restore.");
        } finally {gate.ReleaseMutex();}
    }

    // Keep a distinct purpose and backup for interrupted recovery. This is
    // written before the swap; it is not a successful-boot marker.
    static void ArmSupervisedGitHubRestart(string lane,BridgePending pending,string sha,SetupRetailUpdateEnrollment.Receipt previous) {
        if(sha.Length!=64)throw new IOException("Missing verified GitHub Setup digest.");
        var payload=JsonSerializer.SerializeToUtf8Bytes(new GitHubRestartIntent(1,pending,sha,previous));
        var seal=ProtectedData.Protect(payload,Encoding.ASCII.GetBytes("Wither supervised GitHub restart v1"),DataProtectionScope.CurrentUser);
        using var stream=new FileStream(Path.Combine(lane,"supervision-resume.dpapi"),FileMode.CreateNew,FileAccess.Write,FileShare.None);
        stream.Write(seal);
        stream.Flush(true);
    }
}
#endif
