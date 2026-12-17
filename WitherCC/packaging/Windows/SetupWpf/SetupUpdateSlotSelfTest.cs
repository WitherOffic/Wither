#if WITHER_UPDATE_SLOT_PROVISIONING
using System.IO;
using System.Security.Cryptography;
using System.Security.Principal;
using Microsoft.Win32;

namespace WitherSetup;

internal static class SetupUpdateSlotSelfTest {
    static void Check(bool ok,string detail) { if (!ok) throw new IOException(detail); }
    internal static string Run() {
        using var id = WindowsIdentity.GetCurrent();
        Check(!new WindowsPrincipal(id).IsInRole(WindowsBuiltInRole.Administrator),"Run without elevation.");
        string root=Path.Combine(Path.GetTempPath(),"Wither-Update-Slot-"+Guid.NewGuid().ToString("N"));
        string key=@"Software\Wither.Setup.Tests\update-slot-"+Guid.NewGuid().ToString("N");
        var paths=new SetupPaths(Path.Combine(root,"Local"),Path.Combine(root,"Menu"),Path.Combine(root,"Desktop"),key);
        string app=Path.Combine(paths.Local,"Wither");
        string profile=Path.Combine(app,"WitherCCData");
        string world=Path.Combine(profile,"instances","fixture","game","saves","world","level.dat");
        Directory.CreateDirectory(Path.GetDirectoryName(world)!);
        File.WriteAllText(world,"synthetic profile sentinel");
        string hash=Sha(world);
        try {
            var install=SetupEngine.Install(paths,new SetupOptions(paths.DefaultInstall,false,null),null,CancellationToken.None);
            Check(File.Exists(install.Exe) && Sha(world)==hash,"Installer modified the external game data.");
            var slot=Path.Combine(app,SetupUpdateSlot.Name);
            Check(Directory.Exists(slot),"Ordinary per-user SetupEngine transaction did not reserve the update slot.");
            var receipt=SetupUpdateSlot.ReadReservation(slot);
            using var reg=Registry.CurrentUser.OpenSubKey(key);
            Check(receipt is not null && receipt.Schema==1 && !receipt.Armed &&
                receipt.InstallId==(reg?.GetValue("WitherId") as string) && receipt.Bootstrap==install.Exe &&
                receipt.Profile==profile && receipt.Slot==slot && receipt.BootstrapSha256==Sha(install.Exe).ToLowerInvariant(),
                "Reserved slot does not match registered install/bootstrap and separate profile.");
            string receiptPath=Path.Combine(slot,SetupUpdateSlot.Receipt);
            string before=Sha(receiptPath);
            Check(!SetupUpdateSlot.TryReserve(paths,paths.DefaultInstall,receipt!.InstallId,receipt.ProductVersion,
                    receipt.BootstrapSha256) && Sha(receiptPath)==before && Sha(world)==hash,
                "Setup adopted/replaced an occupied slot or altered game data.");
            Check(Directory.EnumerateFileSystemEntries(slot).Count()==1,"Reservation incorrectly armed native media or helper.");
            var parked=slot+"-fixture-before-copy";
            Directory.Move(slot,parked);
            Directory.CreateDirectory(slot);
            File.Copy(Path.Combine(parked,SetupUpdateSlot.Receipt),receiptPath);
            Check(SetupUpdateSlot.ReadReservation(slot) is null && Sha(world)==hash,
                "A copied marker from an old directory authorized a replaced slot.");
            return "PASS per-user actual SetupEngine registration/reservation; non-elevated, pinned bootstrap, occupied slot refused, world unchanged, not armed.";
        } finally {
            Registry.CurrentUser.DeleteSubKeyTree(key,throwOnMissingSubKey:false);
            // The test intentionally keeps isolated proof files. It does not recursively remove any path.
        }
    }
    static string Sha(string path) {
        using var f=File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(f));
    }
}
#endif
