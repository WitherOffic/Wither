using System.Diagnostics;
using System.IO;
using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace WitherSetup;

internal static class ManagedInstallerAuthority
{
    internal const int ManifestLimit=65536;
    const long MaxAsset=512L*1024*1024;
    const string StablePath="/updates/windows-x64/stable.json";
    static readonly byte[] P256Prefix=Convert.FromHexString("3059301306072a8648ce3d020106082a8648ce3d03010703420004");
    static readonly Regex Semver=new(@"\A(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})\z",RegexOptions.CultureInvariant);
    internal sealed record Offer(Version Version,long Length,byte[] Digest);
    static bool ExactFields(JsonElement obj,params string[] fields) {
        if(obj.ValueKind!=JsonValueKind.Object)return false;
        var known=new HashSet<string>(fields,StringComparer.Ordinal);
        return obj.EnumerateObject().All(p=>known.Remove(p.Name)) && known.Count==0;
    }
    static bool TrustedUrl(Uri? u) => u is not null && u.IsAbsoluteUri && u.Scheme==Uri.UriSchemeHttps &&
        !String.IsNullOrEmpty(u.Host) && String.IsNullOrEmpty(u.UserInfo) &&
        String.IsNullOrEmpty(u.Fragment) && String.IsNullOrEmpty(u.Query);
    static byte[] Base64(JsonElement e) {
        var raw=e.GetString()??"";
        if(raw.Length==0 || raw.Length>ManifestLimit)return Array.Empty<byte>();
        var bytes=Convert.FromBase64String(raw);
        return Convert.ToBase64String(bytes)==raw?bytes:Array.Empty<byte>();
    }
    // Passed only build-pinned public key/feed; not a user-selected trust configuration.
    // This parser never runs or mutates a file.
    internal static Offer? Check(byte[] signedEnvelope,byte[] buildPinnedSpki,Uri feed,Version installed) {
        if(!OperatingSystem.IsWindows() || signedEnvelope.Length==0 || signedEnvelope.Length>ManifestLimit ||
           buildPinnedSpki.Length!=91 || !buildPinnedSpki.AsSpan().StartsWith(P256Prefix) ||
           !TrustedUrl(feed) || feed.AbsolutePath!=StablePath || installed.Build<0 || installed.Revision>0)return null;
        try {
            using var doc=JsonDocument.Parse(signedEnvelope);
            var e=doc.RootElement;
            if(!ExactFields(e,"Payload","Signature"))return null;
            var raw=Base64(e.GetProperty("Payload"));var signature=Base64(e.GetProperty("Signature"));
            if(raw.Length==0 || raw.Length>ManifestLimit || signature.Length<8 || signature.Length>72) return null;
            using var pub=ECDsa.Create();
            pub.ImportSubjectPublicKeyInfo(buildPinnedSpki,out int used);
            if(used!=buildPinnedSpki.Length || !pub.VerifyData(raw,signature,HashAlgorithmName.SHA256,DSASignatureFormat.Rfc3279DerSequence))return null;
            using var body=JsonDocument.Parse(raw);
            var p=body.RootElement;
            if(!ExactFields(p,"Product","Channel","Platform","Package","Version","Url","Size","Sha256") ||
               p.GetProperty("Product").GetString()!="WitherCC" || p.GetProperty("Channel").GetString()!="stable" ||
               p.GetProperty("Platform").GetString()!="windows-x64" || p.GetProperty("Package").GetString()!="full-installer-exe")return null;
            string text=p.GetProperty("Version").GetString()??"";
            if(!Semver.IsMatch(text) || !Version.TryParse(text,out var version) || version<=installed)return null;
            var expected=new Uri(feed,text+"/WitherInstaller.exe");
            string url=p.GetProperty("Url").GetString()??"";
            if(!Uri.TryCreate(url,UriKind.Absolute,out var remote) || !TrustedUrl(remote) ||
               !String.Equals(url,expected.AbsoluteUri,StringComparison.Ordinal))return null;
            if(!p.GetProperty("Size").TryGetInt64(out long size) || size<128 || size>MaxAsset)return null;
            string hex=p.GetProperty("Sha256").GetString()??"";
            if(!Regex.IsMatch(hex,@"\A[0-9a-fA-F]{64}\z",RegexOptions.CultureInvariant))return null;
            return new Offer(version,size,Convert.FromHexString(hex));
        } catch(Exception e) when(e is JsonException or ArgumentException or FormatException or InvalidOperationException or CryptographicException) {
            return null;
        }
    }

    // Use the canonical executable in a caller-pinned, private handoff directory.
    // Returned stream prevents replacement until the admitted process start/copy boundary.
    internal static FileStream? Retain(Offer offer,string pinnedStage)
        => RetainNamed(offer,pinnedStage,"Wither Setup","WitherInstaller.dll");
#if WITHER_SIGNED_SETUP_CAPSULE && WITHER_REGISTERED_BRIDGE_FIXTURE
    internal static FileStream? RetainCapsuleFixture(Offer offer,string pinnedStage)
        => RetainNamed(offer,pinnedStage,"Wither Signed Setup Bridge Capsule","WitherInstaller-Capsule.dll");
#endif
    static FileStream? RetainNamed(Offer offer,string pinnedStage,string product,string original) {
        if(!OperatingSystem.IsWindows() || !Path.IsPathFullyQualified(pinnedStage) ||
           pinnedStage.StartsWith(@"\\",StringComparison.Ordinal) || !Path.GetFullPath(pinnedStage).Equals(pinnedStage,StringComparison.OrdinalIgnoreCase))
            return null;
        var file=Path.Combine(pinnedStage,"WitherInstaller.exe");
        FileStream? handle=null;
        try {
            for(string? p=file;p is not null;p=Path.GetDirectoryName(p))
                if((File.GetAttributes(p)&FileAttributes.ReparsePoint)!=0)return null;
            handle=File.Open(file,FileMode.Open,FileAccess.Read,FileShare.Read);
            if(handle.Length!=offer.Length || !CryptographicOperations.FixedTimeEquals(SHA256.HashData(handle),offer.Digest))return null;
            Span<byte> dos=stackalloc byte[64];handle.Position=0;handle.ReadExactly(dos);
            int header=BinaryPrimitives.ReadInt32LittleEndian(dos[60..]);
            if(dos[0]!=(byte)'M' || dos[1]!=(byte)'Z' || header<64 || header>65536)return null;
            Span<byte> pe=stackalloc byte[26];handle.Position=header;handle.ReadExactly(pe);
            if(BinaryPrimitives.ReadUInt32LittleEndian(pe)!=0x00004550 ||
               BinaryPrimitives.ReadUInt16LittleEndian(pe[4..])!=0x8664 ||
               BinaryPrimitives.ReadUInt16LittleEndian(pe[24..])!=0x020b ||
               (BinaryPrimitives.ReadUInt16LittleEndian(pe[22..])&0x2002)!=0x0002)return null;
            var meta=FileVersionInfo.GetVersionInfo(file);
            if(meta.ProductName!=product || meta.OriginalFilename!=original ||
               meta.ProductVersion!=offer.Version.ToString(3) ||
               meta.FileMajorPart!=offer.Version.Major || meta.FileMinorPart!=offer.Version.Minor ||
               meta.FileBuildPart!=offer.Version.Build || meta.FilePrivatePart!=0)return null;
            handle.Position=0;var admitted=handle;handle=null;return admitted;
        } catch(Exception e) when(e is IOException or UnauthorizedAccessException or CryptographicException or System.ComponentModel.Win32Exception) {
            return null;
        } finally {handle?.Dispose();}
    }
}
