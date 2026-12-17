// Setup authority for the legacy .NET Framework bootstrap. Nothing in this
// file registers an installer, starts Setup or enables publication.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;

internal static class BootstrapInstallerAuthority
{
    const int ManifestLimit=65536;
    const long MaxAsset=512L*1024*1024;
    const string StablePath="/updates/windows-x64/stable.json";
    const string CanonicalVersion=@"(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})";
    static readonly byte[] SpkiPrefix=FromHex("3059301306072a8648ce3d020106082a8648ce3d03010703420004");
    static readonly UTF8Encoding StrictUtf8=new UTF8Encoding(false,true);
    static readonly Regex Atom=new Regex(@"""(?<k>[A-Za-z0-9]+)""\s*:\s*(?:""(?<s>[0-9A-Za-z:/._+=-]+)""|(?<n>[0-9]+))",RegexOptions.CultureInvariant);
    static readonly Regex Winner=new Regex(@"\A"+CanonicalVersion+@"\z",RegexOptions.CultureInvariant);
    internal sealed class Release {
        internal readonly string Version,Hash;
        internal readonly long Size;
        internal Release(string ver,string hash,long size){Version=ver;Hash=hash;Size=size;}
    }
    static byte[] FromHex(string raw) {
        if(raw.Length%2!=0)return new byte[0];
        var b=new byte[raw.Length/2];
        for(int i=0;i<b.Length;++i) b[i]=Byte.Parse(raw.Substring(i*2,2),NumberStyles.AllowHexSpecifier,CultureInfo.InvariantCulture);
        return b;
    }
    static bool EqualsFixed(byte[] a,byte[] b) {
        if(a.Length!=b.Length)return false;
        int x=0;for(int i=0;i<a.Length;++i)x|=a[i]^b[i];return x==0;
    }
    static byte[] Resource(string name,int max) {
        using(var s=typeof(BootstrapInstallerAuthority).Assembly.GetManifestResourceStream(name)) {
            if(s==null || s.Length<1 || s.Length>max)return new byte[0];
            var bytes=new byte[(int)s.Length];
            int i=0,n;
            while(i<bytes.Length && (n=s.Read(bytes,i,bytes.Length-i))>0)i+=n;
            return i==bytes.Length?bytes:new byte[0];
        }
    }
    static Dictionary<string,string> Fields(byte[] raw, params string[] exact) {
        var input=StrictUtf8.GetString(raw).Trim();
        if(input.Length<2 || input[0]!='{' || input[input.Length-1]!='}')return null;
        input=input.Substring(1,input.Length-2).Trim();
        var rows=new Dictionary<string,string>(StringComparer.Ordinal);
        // Deliberately narrow wire format: only the unescaped ASCII strings and
        // integer fields emitted by the official signer are accepted, in any order.
        while(input.Length>0) {
            var a=Atom.Match(input);
            if(!a.Success || a.Index!=0)return null;
            var k=a.Groups["k"].Value;
            if(Array.IndexOf(exact,k)<0 || rows.ContainsKey(k) || (k=="Size")!=a.Groups["n"].Success)return null;
            rows.Add(k,a.Groups["n"].Success?a.Groups["n"].Value:a.Groups["s"].Value);
            input=input.Substring(a.Length).TrimStart();
            if(input.Length==0)break;
            if(input[0]!=',')return null;
            input=input.Substring(1).TrimStart();
            if(input.Length==0)return null;
        }
        return rows.Count==exact.Length?rows:null;
    }
    static byte[] Base64(string s,int max) {
        if(s.Length<1 || s.Length>ManifestLimit)return new byte[0];
        var b=Convert.FromBase64String(s);
        return b.Length<=max && Convert.ToBase64String(b)==s?b:new byte[0];
    }
    static byte[] DerRaw(byte[] d) {
        if(d.Length<8 || d.Length>72 || d[0]!=0x30 || d[1]!=d.Length-2)return null;
        var raw=new byte[64];int at=2;
        for(int field=0;field<2;++field) {
            if(at+2>d.Length || d[at++]!=0x02)return null;
            int n=d[at++];
            if(n<1 || n>33 || at+n>d.Length || (d[at]&128)!=0)return null;
            int pad=d[at]==0?1:0;
            if((pad!=0 && (n<2 || (d[at+1]&128)==0)) || n-pad>32)return null;
            Buffer.BlockCopy(d,at+pad,raw,field*32+32-n+pad,n-pad);
            at+=n;
        }
        return at==d.Length?raw:null;
    }
    internal static Release VerifyPinnedOffer(byte[] wire,string currentVersion) {
        try {
            if(wire==null || wire.Length<1 || wire.Length>ManifestLimit || !Winner.IsMatch(currentVersion))return null;
            var spki=Resource("WitherInstalledUpdate.p256.spki",91);
            var expectedFeed=StrictUtf8.GetString(Resource("WitherInstalledUpdate.feed",512)).Trim();
            Uri feed;
            if(spki.Length!=91 || !EqualsFixed(new ArraySegment<byte>(spki,0,SpkiPrefix.Length).ArrayPrefix(SpkiPrefix.Length),SpkiPrefix) ||
               !Uri.TryCreate(expectedFeed,UriKind.Absolute,out feed) || feed.Scheme!="https" ||
               feed.AbsolutePath!=StablePath || feed.Query.Length!=0 || feed.UserInfo.Length!=0 || feed.Fragment.Length!=0) return null;
            var outer=Fields(wire,"Payload","Signature");
            if(outer==null)return null;
            var body=Base64(outer["Payload"],ManifestLimit);
            var sig=DerRaw(Base64(outer["Signature"],72));
            if(sig==null || body.Length==0)return null;
            var publicBlob=new byte[72];Buffer.BlockCopy(new byte[]{69,67,83,49,32,0,0,0},0,publicBlob,0,8);
            Buffer.BlockCopy(spki,SpkiPrefix.Length,publicBlob,8,64);
            using(var key=CngKey.Import(publicBlob,CngKeyBlobFormat.EccPublicBlob))
            using(var verify=new ECDsaCng(key)){
                verify.HashAlgorithm=CngAlgorithm.Sha256;
                if(!verify.VerifyData(body,sig))return null;
            }
            var p=Fields(body,"Product","Channel","Platform","Package","Version","Url","Size","Sha256");
            if(p==null || p["Product"]!="WitherCC" || p["Channel"]!="stable" ||
               p["Platform"]!="windows-x64" || p["Package"]!="full-installer-exe")return null;
            Version version,current;
            long bytes;
            if(!Winner.IsMatch(p["Version"]) || !Version.TryParse(p["Version"],out version) ||
               !Version.TryParse(currentVersion,out current) || version<=current ||
               !Int64.TryParse(p["Size"],NumberStyles.None,CultureInfo.InvariantCulture,out bytes) || bytes<128 || bytes>MaxAsset ||
               !Regex.IsMatch(p["Sha256"],@"\A[A-Fa-f0-9]{64}\z",RegexOptions.CultureInvariant) ||
               p["Url"]!=new Uri(feed,p["Version"]+"/WitherInstaller.exe").AbsoluteUri)return null;
            return new Release(p["Version"],p["Sha256"],bytes);
        } catch(Exception e) {
            if(e is FormatException || e is ArgumentException || e is CryptographicException || e is DecoderFallbackException)return null;
            throw;
        }
    }
    static byte[] ArrayPrefix(this ArraySegment<byte> s,int size) {
        var result=new byte[size];Buffer.BlockCopy(s.Array,s.Offset,result,0,size);return result;
    }
    internal sealed class InstallerLease : IDisposable {
        internal readonly string Path;
        readonly FileStream file;
        readonly List<SafeFileHandle> directories;
        internal InstallerLease(string path,FileStream stream,List<SafeFileHandle> pins) {
            Path=path;file=stream;directories=pins;
        }
        public void Dispose() {
            file.Dispose();foreach(var h in directories)h.Dispose();
        }
    }
    [DllImport("kernel32.dll",EntryPoint="CreateFileW",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern SafeFileHandle OpenExact(string path,uint access,uint share,IntPtr security,uint creation,uint flags,IntPtr template);
    [StructLayout(LayoutKind.Sequential)]
    struct Identity {public uint Attr;public System.Runtime.InteropServices.ComTypes.FILETIME Created,Access,Write;
        public uint Volume,HighSize,LowSize,Links,IndexHigh,IndexLow;}
    [DllImport("kernel32.dll",SetLastError=true)]
    static extern bool GetFileInformationByHandle(SafeFileHandle h,out Identity info);
    static SafeFileHandle Pin(string path,bool directory) {
        var h=OpenExact(path,directory?0x80u:0x80000000u,directory?3u:1u,
            IntPtr.Zero,3,directory?0x02200000u:0x00200000u,IntPtr.Zero);
        Identity info;
        if(h.IsInvalid || !GetFileInformationByHandle(h,out info) || (info.Attr&0x400)!=0 ||
            ((info.Attr&0x10)!=0)!=directory || (!directory && info.Links!=1)){
            h.Dispose();throw new IOException("Installer lease refused a redirected or replaced path.");
        }
        return h;
    }
    internal static InstallerLease RetainVerifiedInstaller(string exactFile,Release offer) {
        return Retain(exactFile,offer,"Wither Setup","WitherInstaller.dll");
    }
#if WITHER_BRIDGE_CAPSULE_DISPATCH_FIXTURE
    internal static InstallerLease RetainVerifiedCapsuleFixture(string exactFile,Release offer) {
        return Retain(exactFile,offer,"Wither Signed Setup Bridge Capsule","WitherInstaller-Capsule.dll");
    }
#endif
    static InstallerLease Retain(string exactFile,Release offer,string product,string original) {
        if(offer==null || Path.GetFileName(exactFile)!="WitherInstaller.exe" || !Path.IsPathRooted(exactFile) ||
           exactFile.StartsWith(@"\\",StringComparison.Ordinal) ||
           new DriveInfo(Path.GetPathRoot(exactFile)).DriveType!=DriveType.Fixed)return null;
        FileStream file=null;
        List<SafeFileHandle> pins=new List<SafeFileHandle>();
        try {
            if(!String.Equals(Path.GetFullPath(exactFile),exactFile,StringComparison.OrdinalIgnoreCase))return null;
            var parents=new Stack<string>();
            for(var p=Path.GetDirectoryName(exactFile);p!=null && p!=Path.GetPathRoot(p);p=Path.GetDirectoryName(p))
                parents.Push(p);
            foreach(var p in parents)pins.Add(Pin(p,true));
            file=new FileStream(Pin(exactFile,false),FileAccess.Read);
            using(var sha=SHA256.Create()){
                if(file.Length!=offer.Size || !EqualsFixed(sha.ComputeHash(file),FromHex(offer.Hash)))return null;
            }
            file.Position=0;
            using(var b=new BinaryReader(file,Encoding.ASCII,true)) {
                if(b.ReadUInt16()!=0x5a4d)return null;
                file.Position=60;int offset=b.ReadInt32();
                if(offset<64 || offset>65536)return null;
                file.Position=offset;
                if(b.ReadUInt32()!=0x00004550 || b.ReadUInt16()!=0x8664)return null;
                file.Position=offset+22;
                if((b.ReadUInt16()&0x2002)!=0x0002 || b.ReadUInt16()!=0x020b)return null;
            }
            var version=FileVersionInfo.GetVersionInfo(exactFile);
            if(version.ProductName!=product || version.OriginalFilename!=original ||
               version.ProductVersion!=offer.Version || version.FileVersion!=offer.Version+".0")return null;
            file.Position=0;var lease=new InstallerLease(exactFile,file,pins);file=null;pins=null;return lease;
        } catch(Exception e) {
            if(e is IOException || e is UnauthorizedAccessException || e is System.ComponentModel.Win32Exception ||
               e is CryptographicException || e is ArgumentException)return null;
            throw;
        } finally {if(file!=null)file.Dispose();if(pins!=null)foreach(var h in pins)h.Dispose();}
    }
}
