#if WITHER_UPDATE_SLOT_PROVISIONING
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Security.Principal;
using System.Text;
using System.Text.Json;
using Microsoft.Win32.SafeHandles;
using WitherServerManager;

namespace WitherSetup;

internal static class SetupUpdateSlot
{
    internal const string Name = "UpdateSlot-v1", Receipt = "installer-reservation.dpapi";
    static readonly byte[] Purpose = Encoding.ASCII.GetBytes("Wither registered update slot reservation v1");
    internal sealed record Reservation(int Schema, string InstallId, string Bootstrap, string BootstrapSha256,
        string ProductVersion, string Slot, string SlotId, string Profile, bool Armed);

    [DllImport("kernel32.dll", EntryPoint="CreateFileW", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern SafeFileHandle Open(string path, uint access, uint share, IntPtr security, uint creation, uint flags, IntPtr template);
    [DllImport("kernel32.dll", SetLastError=true)]
    static extern bool GetFileInformationByHandle(SafeFileHandle h, out Info i);
    [DllImport("kernel32.dll", EntryPoint="CreateDirectoryW", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern bool Create(string path, IntPtr security);
    [StructLayout(LayoutKind.Sequential)]
    struct Info { public uint Attributes; public System.Runtime.InteropServices.ComTypes.FILETIME Created, Access, Write;
                  public uint Volume, SizeHigh, SizeLow, Links, IndexHigh, IndexLow; }

    static Info Stat(SafeFileHandle handle)
        => !handle.IsInvalid && GetFileInformationByHandle(handle, out var i) && (i.Attributes & 0x400) == 0 ? i :
            throw new IOException("Unusable update slot handle.");
    static SafeFileHandle Pin(string path, bool directory)
    {
        var handle = Open(path, directory ? 0x80u : 0x80000000u, directory ? 3u : 1u,
            IntPtr.Zero, 3, directory ? 0x02200000u : 0x00200000u, IntPtr.Zero);
        try {
            var i = Stat(handle);
            if (((i.Attributes & 0x10) != 0) != directory || (!directory && i.Links != 1))
                throw new IOException("Unexpected update slot path type.");
            return handle;
        } catch { handle.Dispose(); throw; }
    }

    static void PinPath(string path, List<SafeFileHandle> leases)
    {
        var current = Path.GetPathRoot(path)!;
        if (new DriveInfo(current).DriveType != DriveType.Fixed)
            throw new IOException("Update slot must use a fixed local disk.");
        foreach (var piece in path[current.Length..].Split(Path.DirectorySeparatorChar)) {
            if (piece.Length == 0 || piece.EndsWith('.') || piece.EndsWith(' ') || piece.Contains(':'))
                throw new IOException("Ambiguous update slot component.");
            current = Path.Combine(current, piece);
            leases.Add(Pin(current, true));
        }
    }

    static string Identity(Info i) => FormattableString.Invariant($"{i.Volume}:{i.IndexHigh}:{i.IndexLow}");
    static bool Same(string a, string b) => string.Equals(a,b,StringComparison.OrdinalIgnoreCase);
    internal static Reservation? ReadReservation(string slot)
    {
        using var pin=Pin(slot,true);
        using var receipt = new FileStream(Pin(Path.Combine(slot,Receipt), false), FileAccess.Read);
        if (receipt.Length < 64 || receipt.Length > 8192) return null;
        byte[] cipher = new byte[(int)receipt.Length];
        receipt.ReadExactly(cipher);
        var r=JsonSerializer.Deserialize<Reservation>(ProtectedData.Unprotect(cipher,Purpose,DataProtectionScope.CurrentUser));
        return r is not null && r.Schema==1 && Same(r.Slot,slot) && r.SlotId==Identity(Stat(pin)) ? r : null;
    }

    // Only the fresh default per-user installer calls this after its authenticated registration commits.
    // This reserves scope but deliberately does not install a worker or arm updates.
    internal static bool TryReserve(SetupPaths paths, string target, string installId, string version, string expectedBootstrapHash)
    {
        var leases = new List<SafeFileHandle>();
        string? staged = null;
        try {
            if (!Same(SetupEngine.Normalize(target), SetupEngine.Normalize(paths.DefaultInstall)) ||
                !Guid.TryParseExact(installId,"N",out _) || expectedBootstrapHash.Length != 64) return false;
            using var user = WindowsIdentity.GetCurrent();
            if (new WindowsPrincipal(user).IsInRole(WindowsBuiltInRole.Administrator)) return false;
            var basePath = SetupEngine.Normalize(Path.Combine(paths.Local,"Wither"));
            var slot = Path.Combine(basePath,Name);
            var profile = Path.Combine(basePath,"WitherCCData");
            PinPath(target,leases);
            PinPath(basePath,leases);
            // Preserve existing, separate profile and never migrate a portable install.
            var legacy = Path.Combine(target,"WitherCCData");
            SetupEngine.RejectLinks(legacy);
            if (Directory.Exists(legacy) || File.Exists(legacy)) return false;
            SetupEngine.RejectLinks(profile);
            if (Directory.Exists(profile)) PinPath(profile,leases);
            else if (File.Exists(profile)) return false;
            using var marker = new FileStream(Pin(Path.Combine(target,LauncherInstallLocation.Marker),false),FileAccess.Read);
            byte[] markerBytes = new byte[50];
            if (marker.Length != markerBytes.Length) return false;
            marker.ReadExactly(markerBytes);
            if (Encoding.ASCII.GetString(markerBytes) != LauncherInstallLocation.MarkerPrefix+installId) return false;
            var bootstrap = Path.Combine(target,SetupEngine.Exe);
            using var launcher = new FileStream(Pin(bootstrap,false),FileAccess.Read);
            if (!Same(Convert.ToHexString(SHA256.HashData(launcher)),expectedBootstrapHash)) return false;
            SetupEngine.RejectLinks(slot);
            if (Directory.Exists(slot) || File.Exists(slot)) return false;
            var temp = Path.Combine(basePath,".update-slot-reservation-"+Guid.NewGuid().ToString("N"));
            if (!Create(temp,IntPtr.Zero)) return false;
            staged=temp;
            using (var h=Pin(temp,true))
            {
                var physicalId=Identity(Stat(h));
                var record=new Reservation(1,installId,bootstrap,expectedBootstrapHash.ToLowerInvariant(),version,slot,physicalId,profile,false);
                var receipt=ProtectedData.Protect(JsonSerializer.SerializeToUtf8Bytes(record),Purpose,DataProtectionScope.CurrentUser);
                using var fs=new FileStream(Path.Combine(temp,Receipt),FileMode.CreateNew,FileAccess.Write,FileShare.None);
                fs.Write(receipt);
                fs.Flush(flushToDisk:true);
            }
            Directory.Move(temp,slot); // Atomic, same destination volume; never adopts or replaces an existing slot.
            staged=null;
            return true;
        } catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or CryptographicException or System.Security.SecurityException) {
            return false;
        } finally {
            // Clean only the exact empty reservation on failure; never recursively delete or enter a replaced path.
            if (staged is not null) {
                try { SetupEngine.RejectLinks(staged); Directory.Delete(staged,recursive:false); }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
            }
            foreach (var lease in leases) lease.Dispose();
        }
    }
}
#endif
