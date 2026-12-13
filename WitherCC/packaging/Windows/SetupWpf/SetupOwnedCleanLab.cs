#if WITHER_OWNED_INSTALL_REHEARSAL
using Microsoft.Win32.SafeHandles;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace WitherSetup;

internal static partial class SetupEngine
{
    const string OwnedAnchor = "WitherRecovery.exe";
    const string OwnedWorker = "WitherRecoveryWorker.exe";
    const string OwnedProvision = "WitherRecoveryProvision.exe";
    const string OwnedReceipt = "WitherOwnedCleanLab.receipt.json";
    const string OwnedLock = ".owned-setup-lab.lock";
    const long OwnedMediaLimit = 512L * 1024 * 1024;

    [DllImport("kernel32.dll", EntryPoint="CreateFileW", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern SafeFileHandle PinOwnedDirectory(string path, uint access, uint share, IntPtr security,
                                                    uint creation, uint flags, IntPtr template);

    // In the actual WPF Setup application, but distinct from its registered install path:
    // no SetupPaths.Current, InspectInstalled, profile import, shortcuts, registry, or uninstaller.
    internal static int InstallOwnedCleanRehearsal(string proposed,string layout,string? existingProfile=null,bool pinRuntimeVersion=false)
    {
        if (layout is not ("native" or "lab")) return 60;
        string target;
        try {
            target = Normalize(proposed);
            var temp = Normalize(Path.GetTempPath());
            if (!Equal(Path.GetDirectoryName(target) ?? "", temp) ||
                !Regex.IsMatch(Path.GetFileName(target), @"\AWither-recovery-drill-[A-Za-z0-9]{6}\z",
                    RegexOptions.CultureInvariant) ||
                !Directory.Exists(target) || Directory.EnumerateFileSystemEntries(target).Any()) return 61;
        } catch { return 61; }
        using var rootLease = PinOwnedDirectory(target, 0x80, 3, IntPtr.Zero, 3, 0x02200000, IntPtr.Zero);
        if (rootLease.IsInvalid) return 61;
        string? profilePath=null;
        if(existingProfile is not null) {
            try {
                profilePath=Normalize(existingProfile);
                if(!Equal(Path.GetDirectoryName(profilePath) ?? "",Normalize(Path.GetTempPath())) ||
                   !Regex.IsMatch(Path.GetFileName(profilePath),@"\AWither-profile-drill-[A-Za-z0-9]{6}\z",
                        RegexOptions.CultureInvariant) || !Directory.Exists(profilePath)) return 61;
            } catch { return 61; }
        }
        using var profileLease=profilePath is null?null:
            PinOwnedDirectory(profilePath,0x80,3,IntPtr.Zero,3,0x02200000,IntPtr.Zero);
        if(profileLease?.IsInvalid==true) return 61;

        var media = Path.Combine(AppContext.BaseDirectory, "media");
        string runtimeName=layout + ".zip";
        FileStream? runtime=null, anchor=null, worker=null, provision=null;
        string key, anchorHash, workerHash, provisionHash;
        try {
            using var receipt = JsonDocument.Parse(SetupPayload.Resource(OwnedReceipt));
            var pins=receipt.RootElement;
            if(pins.GetProperty("schema").GetInt32()!=1) return 62;
            key=pins.GetProperty("TestPublicSpki").GetString() ?? "";
            if(!Regex.IsMatch(key, @"\A[0-9a-f]{182}\z", RegexOptions.CultureInvariant)) return 62;
            anchorHash=OwnedHash(pins,OwnedAnchor);
            workerHash=OwnedHash(pins,OwnedWorker);
            provisionHash=OwnedHash(pins,OwnedProvision);
            runtime=OpenPinnedOwnedMedia(media,runtimeName,OwnedHash(pins,runtimeName));
            anchor=OpenPinnedOwnedMedia(media,OwnedAnchor,anchorHash);
            worker=OpenPinnedOwnedMedia(media,OwnedWorker,workerHash);
            provision=OpenPinnedOwnedMedia(media,OwnedProvision,provisionHash);
        } catch {
            runtime?.Dispose(); anchor?.Dispose(); worker?.Dispose(); provision?.Dispose();
            return 62;
        }
        using (runtime) using (anchor) using (worker) using (provision)
        {
            RejectLinks(target);
            if(Directory.EnumerateFileSystemEntries(target).Any()) return 61;
            var lockFile=Path.Combine(target,OwnedLock);
            using(var ownerLock=new FileStream(lockFile,FileMode.CreateNew,FileAccess.ReadWrite,FileShare.None))
            {
                if(Directory.EnumerateFileSystemEntries(target).Any(x=>!Equal(x,lockFile))) return 61;
                var stage=Path.Combine(target,".setup-runtime-stage");
                RejectLinks(stage);
                Directory.CreateDirectory(stage);
                ExtractOwnedRuntime(runtime!,stage);
                var main=Path.Combine(stage,"bin","Wither.exe");
                RejectLinks(main);
                if(!File.Exists(main) || FileVersionInfo.GetVersionInfo(main).ProductName!="Wither")
                    throw new IOException("The fixture payload is not the Wither launcher runtime.");
                Directory.Move(stage,Path.Combine(target,"active"));
                if(profilePath is null) Directory.CreateDirectory(Path.Combine(target,"data"));
                else RejectLinks(profilePath); // Existing profile stays in its own directory.

                var boot=Path.Combine(target,OwnedAnchor);
                var helper=Path.Combine(target,OwnedWorker);
                var init=Path.Combine(target,OwnedProvision);
                SetupPayload.WriteVerified(anchor!,boot,anchorHash);
                SetupPayload.WriteVerified(worker!,helper,workerHash);
                SetupPayload.WriteVerified(provision!,init,provisionHash);
                foreach(var (file,expected) in new[]{(boot,anchorHash),(helper,workerHash),(init,provisionHash)})
                {
                    RejectLinks(file);
                    using var written=File.OpenRead(file);
                    if(!Equal(Convert.ToHexString(SHA256.HashData(written)),expected)) return 63;
                }
                var si=new ProcessStartInfo(init) { UseShellExecute=false, CreateNoWindow=true, WorkingDirectory=target };
                si.ArgumentList.Add(key);
                if(profilePath is not null) {
                    si.ArgumentList.Add("--existing-disposable-profile");
                    si.ArgumentList.Add(profilePath);
                    if(pinRuntimeVersion){
                        var release=FileVersionInfo.GetVersionInfo(Path.Combine(target,"active","bin","Wither.exe"));
                        if(release.FilePrivatePart!=0) return 64;
                        si.ArgumentList.Add("--expected-native-baseline");
                        si.ArgumentList.Add($"{release.FileMajorPart}.{release.FileMinorPart}.{release.FileBuildPart}");
                    }
                }
                using var process=Process.Start(si);
                if(process is null || !process.WaitForExit(15000) || process.ExitCode!=0 ||
                   !File.Exists(Path.Combine(target,".wither-recovery-owner"))) return 64;
                // This helper can only seal a disposable receipt; it is not installed as a reusable command.
                File.Delete(init);
            }
            File.Delete(lockFile);
            return 0;
        }
    }

    // Explicit lab-only registration adapter. All registry-shaped state and .lnk files
    // are published together beneath a randomly scoped scratch directory, never HKCU.
    internal static int InstallOwnedRegisteredRehearsal(string proposed,string existingProfile,string registration,string layout)
    {
        if(layout!="native") return 60; // The arrow-only lab binary is deliberately not bootable normally.
        string register;
        try {
            register=Normalize(registration);
            if(!Equal(Path.GetDirectoryName(register) ?? "",Normalize(Path.GetTempPath())) ||
               !Regex.IsMatch(Path.GetFileName(register),@"\AWither-registration-drill-[A-Za-z0-9]{6}\z",
                    RegexOptions.CultureInvariant) || !Directory.Exists(register)) return 66;
            RejectLinks(register);
            if(Directory.EnumerateFileSystemEntries(register).Any()) return 66;
        } catch { return 66; }
        using var regLease=PinOwnedDirectory(register,0x80,3,IntPtr.Zero,3,0x02200000,IntPtr.Zero);
        if(regLease.IsInvalid) return 66;
        var lockPath=Path.Combine(register,"registration.lock");
        using(var lease=new FileStream(lockPath,FileMode.CreateNew,FileAccess.ReadWrite,FileShare.None))
        {
            RejectLinks(register);
            if(Directory.EnumerateFileSystemEntries(register).Any(x=>!Equal(x,lockPath))) return 66;
            int installed=InstallOwnedCleanRehearsal(proposed,layout,existingProfile,pinRuntimeVersion:true);
            if(installed!=0) return installed;

            var target=Normalize(proposed);
            var profile=Normalize(existingProfile);
            using var targetLease=PinOwnedDirectory(target,0x80,3,IntPtr.Zero,3,0x02200000,IntPtr.Zero);
            using var profileLease=PinOwnedDirectory(profile,0x80,3,IntPtr.Zero,3,0x02200000,IntPtr.Zero);
            if(targetLease.IsInvalid || profileLease.IsInvalid) return 67;
            var stable=Path.Combine(target,OwnedAnchor);
            var marker=Path.Combine(target,".wither-recovery-owner");
            var image=Path.Combine(target,"active","bin","Wither.exe");
            RejectLinks(stable);
            RejectLinks(marker);
            RejectLinks(image);
            if(!File.Exists(stable) || !File.Exists(marker) || !ProveRegistrationFrame(image,target)) return 67;

            var stage=Path.Combine(register,".registration-stage-"+Guid.NewGuid().ToString("N"));
            RejectLinks(stage);
            Directory.CreateDirectory(stage);
            try {
                var menu=Path.Combine(stage,"Programs","Wither.lnk");
                var desktop=Path.Combine(stage,"Desktop","Wither.lnk");
                if(!PublishLink(CreateLinkStage(menu,stable,target),menu,stable) ||
                   !PublishLink(CreateLinkStage(desktop,stable,target),desktop,stable) ||
                   !OwnedLink(menu,stable) || !OwnedLink(desktop,stable)) return 68;
                string hash;
                using(var owned=File.OpenRead(marker)) hash=Convert.ToHexString(SHA256.HashData(owned));
                var state=new {
                    Schema=1, Layout="registered-qt-disposable", DisplayName="Wither",
                    DisplayVersion=FileVersionInfo.GetVersionInfo(image).FileVersion,
                    InstallLocation=target, DataRoot=profile, Executable=stable, OwnerSHA256=hash
                };
                using(var output=new FileStream(Path.Combine(stage,"registration.json"),FileMode.CreateNew,
                                                FileAccess.Write,FileShare.None)){
                    JsonSerializer.Serialize(output,state);
                    output.Flush(flushToDisk:true);
                }
                Directory.Move(stage,Path.Combine(register,"registered"));
            } finally {
                // Remove only the uniquely named unpublished local stage on failure.
                if(Directory.Exists(stage)){RejectLinks(stage); Directory.Delete(stage,recursive:true);}
            }
        }
        File.Delete(lockPath);
        return 0;
    }

    static bool ProveRegistrationFrame(string image,string target)
    {
        var proof=Path.Combine(target,".registration-probe-"+Guid.NewGuid().ToString("N"));
        RejectLinks(proof);
        Directory.CreateDirectory(proof);
        var nonce=Guid.NewGuid().ToString("D");
        var si=new ProcessStartInfo(image) {
            UseShellExecute=false, CreateNoWindow=true, WorkingDirectory=Path.GetDirectoryName(image)!,
            RedirectStandardOutput=true
        };
        si.ArgumentList.Add("--portable-data"); si.ArgumentList.Add(proof);
        si.ArgumentList.Add("--legacy-migration-frame"); si.ArgumentList.Add(nonce);
        using var process=Process.Start(si);
        if(process is null) return false;
        try {
            var line=process.StandardOutput.ReadLineAsync().WaitAsync(TimeSpan.FromSeconds(25)).GetAwaiter().GetResult();
            return !process.HasExited && line==$"WITHER_QT_FRAME {nonce} {process.Id}";
        } catch (TimeoutException) {
            return false;
        } finally {
            if(!process.HasExited) {process.Kill(); process.WaitForExit(7000);}
            RejectLinks(proof);
            Directory.Delete(proof,recursive:true);
        }
    }

    static string OwnedHash(JsonElement pins,string member)
    {
        var hash=pins.GetProperty("Sha256").GetProperty(member).GetString() ?? "";
        if(hash.Length!=64 || hash.Any(c=>!Uri.IsHexDigit(c))) throw new IOException("Bad lab pin.");
        return hash;
    }

    static FileStream OpenPinnedOwnedMedia(string media,string name,string expected)
    {
        var path=Path.Combine(media,name);
        RejectLinks(path);
        var stream=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.Read);
        try {
            if(stream.Length==0 || stream.Length>OwnedMediaLimit ||
               !Equal(Convert.ToHexString(SHA256.HashData(stream)),expected))
                throw new IOException("Pinned lab media changed: "+name);
            stream.Position=0;
            return stream;
        } catch { stream.Dispose(); throw; }
    }

    static void ExtractOwnedRuntime(Stream input,string stage)
    {
        using var zip=new ZipArchive(input,ZipArchiveMode.Read,leaveOpen:true);
        if(zip.Entries.Count is <1 or >4096) throw new IOException("Bad fixture ZIP entry count.");
        var paths=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var roots=new HashSet<string>(StringComparer.Ordinal){"bin","plugins","qml","translations","demo"};
        long remaining=OwnedMediaLimit;
        foreach(var entry in zip.Entries)
        {
            var name=entry.FullName;
            bool folder=name.EndsWith('/');
            var plain=folder?name[..^1]:name;
            var parts=plain.Split('/');
            if(plain.Length>240 || parts.Length==0 || !roots.Contains(parts[0]) ||
               !paths.Add(plain) || plain.Any(c=>c<' ' || c is ':' or '\\' or '*' or '?' or '<' or '>' or '|' or '"') ||
               parts.Any(p=>p.Length==0 || p is "." or ".." || p.EndsWith('.') || p.EndsWith(' ')) ||
               (entry.ExternalAttributes & (int)FileAttributes.ReparsePoint)!=0 ||
               ((entry.ExternalAttributes>>16)&0xf000)==0xa000 || entry.Length<0 || entry.Length>remaining)
                throw new IOException("Unsafe fixture ZIP entry.");
            remaining-=entry.Length;
            var target=Path.GetFullPath(Path.Combine(stage,plain.Replace('/',Path.DirectorySeparatorChar)));
            if(!Inside(target,stage) || Equal(target,stage)) throw new IOException("Fixture ZIP path escaped.");
            RejectLinks(target);
            if(folder) {Directory.CreateDirectory(target); continue;}
            Directory.CreateDirectory(Path.GetDirectoryName(target)!);
            using var entryStream=entry.Open();
            using var output=new FileStream(target,FileMode.CreateNew,FileAccess.Write,FileShare.None);
            // Bound actual output too; don't trust a decompressor's advertised length alone.
            var buffer=new byte[128*1024];
            long left=entry.Length;
            while(left>0) {
                int n=entryStream.Read(buffer,0,(int)Math.Min(left,buffer.Length));
                if(n<=0) throw new IOException("Fixture ZIP truncated.");
                output.Write(buffer,0,n);left-=n;
            }
            if(entryStream.ReadByte()!=-1) throw new IOException("Fixture ZIP oversized.");
            output.Flush(flushToDisk:true);
        }
    }
}
#endif

