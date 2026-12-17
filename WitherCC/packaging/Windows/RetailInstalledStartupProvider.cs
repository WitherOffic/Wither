// Review-only Windows native Bootstrap provider. Does not launch installers.
// No release factory, feed configuration switch, or fixture capsule identity here.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using Microsoft.Win32.SafeHandles;
using Microsoft.Win32;

internal static partial class RetailInstalledStartupProvider
{
    static readonly byte[] Purpose=Encoding.ASCII.GetBytes("Wither retail provider v1");
    static readonly UTF8Encoding Utf8=new UTF8Encoding(false,true);
    static readonly Regex Id=new Regex(@"\A[0-9a-f]{32}\z",RegexOptions.CultureInvariant);
    static readonly Regex VersionText=new Regex(@"\A(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})\z",RegexOptions.CultureInvariant);
    static readonly Regex HashText=new Regex(@"\A[0-9A-F]{64}\z",RegexOptions.CultureInvariant);
    internal enum Code { Disabled, PendingUnknown, Refused, Busy, Verified }

    internal sealed class RecoveryLease : IDisposable {
        internal readonly string Installer,Owner,Transaction;
        internal readonly BootstrapInstallerAuthority.Release Offer;
        readonly BootstrapInstallerAuthority.InstallerLease exactSetup;
        readonly List<IDisposable> pins;
        internal RecoveryLease(BootstrapInstallerAuthority.InstallerLease exact, string owner,string tx,
                               BootstrapInstallerAuthority.Release offer,List<IDisposable> held){
            exactSetup=exact;Installer=exact.Path;Owner=owner;Transaction=tx;Offer=offer;pins=held;
        }
        public void Dispose(){
            exactSetup.Dispose();
            for(var i=pins.Count-1;i>=0;--i)pins[i].Dispose();
        }
    }

    // Intentional default factory behavior. No public setting, environment value or
    // partial pin tuple can arm it. A reviewed enrollment/dispatcher is not yet present.
    internal static Code OpenForRetail(out RecoveryLease lease) {
        lease=null;
        return Code.Disabled;
    }

#if WITHER_RETAIL_PROVIDER_REHEARSAL
    // Separate scratch-only constructor. Nothing here can read the real uninstall key.
    internal static Code OpenDisposable(out RecoveryLease lease) {
        lease=null;
        try {
            string root,key;
            using(var src=typeof(RetailInstalledStartupProvider).Assembly.GetManifestResourceStream("WitherProviderRehearsal.scope")){
                if(src==null || src.Length<30 || src.Length>192)return Code.Disabled;
                using(var sr=new StreamReader(src,Utf8,false)){root=sr.ReadLine();key=sr.ReadLine();if(sr.ReadLine()!=null)return Code.Disabled;}
            }
            if(root==null || !Regex.IsMatch(root,@"\AD:\\wrp-[a-f0-9]{10}\z",RegexOptions.CultureInvariant) ||
               key==null || !Regex.IsMatch(key,@"\ASoftware\\Wither\.Setup\.Tests\\retail-provider-[a-f0-9]{32}\z",RegexOptions.CultureInvariant))
                return Code.Disabled;
            return Probe(root,key,out lease);
        } catch(Exception e) {
            if(e is IOException || e is UnauthorizedAccessException || e is CryptographicException ||
               e is ArgumentException || e is FormatException || e is System.ComponentModel.Win32Exception ||
               e is System.Security.SecurityException)return Code.Refused;
            throw;
        }
    }

    internal static byte[] SealDisposable(byte[] plain) {
        return ProtectedData.Protect(plain,Purpose,DataProtectionScope.CurrentUser);
    }
#endif

    sealed class Install { internal string Folder,Owner; internal Install(string folder,string owner){Folder=folder;Owner=owner;} }
    static Install ReadOwner(string key,string target) {
        using(var registered=Registry.CurrentUser.OpenSubKey(key,false)){
            if(registered==null || !Object.Equals(registered.GetValue("DisplayName"),"Wither"))return null;
            var folder=registered.GetValue("InstallLocation") as string;
            var owner=registered.GetValue("WitherId") as string;
            return String.Equals(folder,target,StringComparison.OrdinalIgnoreCase) && owner!=null && Id.IsMatch(owner)?
                new Install(folder,owner):null;
        }
    }
    static bool Absent(string path) {
        try{File.GetAttributes(path);return false;}
        catch(FileNotFoundException){return true;}
    }

    // This rounds out the provider's read/lease boundary, not the updater dispatcher:
    // no mutation or process start can occur from a return code.
    static Code Probe(string root,string key,out RecoveryLease lease) {
        lease=null;
        string local=Path.Combine(root,"Local"),home=Path.Combine(local,"Programs","Wither");
        string active=Path.Combine(home,"Wither.exe"),remove=Path.Combine(home,"WitherUninstall.exe");
        string lane=Path.Combine(home,".wither-bridge-switch-v1"),previous=Path.Combine(lane,"previous-bridge.exe");
        string stage=Path.Combine(local,"Wither","UpdateSlot-v1","handoff");
        string seal=Path.Combine(lane,"startup-provider.dpapi");
        if(root!=Path.GetFullPath(root) || new DriveInfo(Path.GetPathRoot(root)).DriveType!=DriveType.Fixed)
            return Code.Refused;
        var enrollment=ReadOwner(key,home);
        if(enrollment==null)return Code.Refused;
        var held=new List<IDisposable>();
        try {
            PinChain(lane,held);
            string mutexName;
            using(var sha=SHA256.Create())
                mutexName=@"Local\Wither.Desktop."+Hex(sha.ComputeHash(Utf8.GetBytes(key))).Substring(0,24);
            var gate=new Mutex(false,mutexName);
            bool acquired;
            try{acquired=gate.WaitOne(0);}
            catch(AbandonedMutexException){gate.ReleaseMutex();gate.Dispose();return Code.PendingUnknown;}
            if(!acquired){gate.Dispose();return Code.Busy;}
            held.Add(new Gate(gate));
            if(!Absent(Path.Combine(lane,"probe-started")) || !Absent(Path.Combine(lane,"startup-dispatch")))
                return Code.PendingUnknown;
            var marker=ReadOrdinary(Path.Combine(home,".wither-install-v1"),held);
            if(marker.Length!=50 || Utf8.GetString(ReadBounded(marker,128))!="Wither.Install.v1:"+enrollment.Owner)
                return Code.Refused;
            var receipt=ReadOrdinary(seal,held);
            var record=Utf8.GetString(ProtectedData.Unprotect(ReadBounded(receipt,100000),Purpose,DataProtectionScope.CurrentUser)).Split('\n');
            // No path or signer is configurable in the seal; all paths derived from enrollment.
            if(record.Length!=10 || record[0]!="WITHER-RETAIL-REOPEN-V1" || record[1]!=enrollment.Owner || !Id.IsMatch(record[2]) ||
               !VersionText.IsMatch(record[3]) || !VersionText.IsMatch(record[4]))return Code.Refused;
            var activeImage=ReadOrdinary(active,held);
            var previousImage=ReadOrdinary(previous,held);
            var removerImage=ReadOrdinary(remove,held);
            var activeInfo=FileVersionInfo.GetVersionInfo(active);
            var previousInfo=FileVersionInfo.GetVersionInfo(previous);
            var removeInfo=FileVersionInfo.GetVersionInfo(remove);
            if(!CompatibleBridge(activeInfo,record[4]) || !CompatibleBridge(previousInfo,record[3]) ||
               removeInfo.OriginalFilename!="WitherUninstall.exe" || removeInfo.InternalName!="WitherUninstall.exe" ||
               !Hash(activeImage,record[6]) || !Hash(previousImage,record[5]) || !Hash(removerImage,record[7]))return Code.Refused;
            var pending=ReadOrdinary(Path.Combine(lane,"pending.dpapi"),held);
            if(!Hash(pending,record[8]))return Code.Refused;
            var envelope=Convert.FromBase64String(record[9]);
            if(Convert.ToBase64String(envelope)!=record[9])return Code.Refused;
            var offer=BootstrapInstallerAuthority.VerifyPinnedOffer(envelope,record[3]);
            if(offer==null || offer.Version!=record[4])return Code.Refused;
            var asset=BootstrapInstallerAuthority.RetainVerifiedInstaller(Path.Combine(stage,"WitherInstaller.exe"),offer);
            if(asset==null)return Code.Refused;
            var current=ReadOwner(key,home);
            if(current==null || current.Owner!=enrollment.Owner || !Absent(Path.Combine(lane,"probe-started")) ||
               !Absent(Path.Combine(lane,"startup-dispatch"))){asset.Dispose();return Code.PendingUnknown;}
            lease=new RecoveryLease(asset,enrollment.Owner,record[2],offer,held);held=null;
            return Code.Verified;
        } finally{
            if(held!=null)for(var i=held.Count-1;i>=0;--i)held[i].Dispose();
        }
    }

    sealed class Gate : IDisposable{
        readonly Mutex value;
        internal Gate(Mutex mutex){value=mutex;}
        public void Dispose(){value.ReleaseMutex();value.Dispose();}
    }

    static bool CompatibleBridge(FileVersionInfo info,string version) { return
        info.ProductName=="Wither" && info.OriginalFilename=="Wither.exe" && info.InternalName=="Wither.exe" &&
        info.ProductVersion==version && info.FileVersion==version+".0"; }

    static byte[] ReadBounded(FileStream file,int max) {
        if(file.Length<1 || file.Length>max)throw new IOException("Malformed provider receipt length.");
        using(var read=new BinaryReader(file,Utf8,true)){
            var bytes=read.ReadBytes((int)file.Length);
            if(bytes.Length!=file.Length)throw new IOException("Truncated provider receipt.");
            return bytes;
        }
    }

    static string Hex(byte[] bytes) {return BitConverter.ToString(bytes).Replace("-","");}
    static bool Hash(FileStream file,string pin){
        if(!HashText.IsMatch(pin))return false;
        using(var sha=SHA256.Create())return Hex(sha.ComputeHash(file))==pin;
    }

    static void PinChain(string last,List<IDisposable> held){
        var all=new Stack<string>();
        for(var path=last;path!=null && path!=Path.GetPathRoot(path);path=Path.GetDirectoryName(path))all.Push(path);
        foreach(var component in all)held.Add(Pin(component,true));
    }

    static FileStream ReadOrdinary(string path,List<IDisposable> held){
        var stream=new FileStream(Pin(path,false),FileAccess.Read);
        held.Add(stream);
        return stream;
    }

    [DllImport("kernel32.dll",EntryPoint="CreateFileW",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern SafeFileHandle OpenExact(string path,uint access,uint share,IntPtr security,uint creation,uint flags,IntPtr template);
    [StructLayout(LayoutKind.Sequential)]
    struct Identity {public uint Attr; public System.Runtime.InteropServices.ComTypes.FILETIME Created,Access,Write;
        public uint Volume,HighSize,LowSize,Links,IndexHigh,IndexLow;}
    [DllImport("kernel32.dll",SetLastError=true)]
    static extern bool GetFileInformationByHandle(SafeFileHandle h,out Identity info);
    static SafeFileHandle Pin(string path,bool directory) {
        var handle=OpenExact(path,directory?0x80u:0x80000000u,directory?3u:1u,
            IntPtr.Zero,3,directory?0x02200000u:0x00200000u,IntPtr.Zero);
        Identity info;
        if(handle.IsInvalid || !GetFileInformationByHandle(handle,out info) || (info.Attr&0x400)!=0 ||
           ((info.Attr&0x10)!=0)!=directory || (!directory && info.Links!=1)){
            handle.Dispose();throw new IOException("Provider path is not a single ordinary physical object.");
        }
        return handle;
    }
}
