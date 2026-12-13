using System.IO;
using System.Diagnostics;
using Microsoft.Win32;
using WitherServerManager;

namespace WitherSetup;

internal static class SetupSelfTest
{
    internal static void Run(string? olderLauncher)
    {
        SetupPayload.Verify();
        var mailbox = new SetupProgressMailbox();
        for (int i = 0; i <= 100; i++) mailbox.Report(new(i, $"Phase {i}"));
        Must(mailbox.Take() == new SetupProgress(100, "Phase 100") && mailbox.Take() is null,
            "Fast extraction can leave a dispatcher queue of obsolete progress updates.");
        string id = Guid.NewGuid().ToString("N");
        string root = Path.Combine(Path.GetTempPath(), "WitherSetupFixture-" + id);
        Directory.CreateDirectory(root);
        var context = new SetupPaths(Path.Combine(root, "profile"), Path.Combine(root, "menu"), Path.Combine(root, "desktop"),
            @"Software\Wither.Setup.Tests\" + id);
        string portable = Path.Combine(root, "portable");
        string configs = Path.Combine(portable, "data", "config");
        string world = Path.Combine(portable, "data", "servers", "test", "world", "level.dat");
        try
        {
            Directory.CreateDirectory(configs);
            Directory.CreateDirectory(Path.GetDirectoryName(world)!);
            string portableExe = Path.Combine(portable, SetupEngine.Exe);
            using (var bundle = SetupPayload.Resource("WitherBundle.exe"))
            using (var file = File.Create(portableExe))
                bundle.CopyTo(file);
            File.WriteAllText(Path.Combine(configs, "servers.json"), "[]");
            File.WriteAllText(Path.Combine(configs, "manager.lock"), "");
            File.WriteAllText(world, "world-fixture");
            Must(LauncherInstallLocation.Resolve(portable, context.Local) == portable, "Portable path changed");
            string target = Path.Combine(root, "Custom install", "Wither");
            Must(SetupEngine.InspectInstalled(context) is null, "Portable was identified as installed");
            var detected = SetupEngine.InspectPortable(context, portable, target);
            Must(detected.Version == SetupPayload.Version.ToString(3) && detected.Folder == portable, "Real portable not recognized");
            var auto = SetupEngine.FindPortable(context, target, portable, root, portable);
            Must(auto.Count == 1 && auto[0] == detected, "Auto-discovery failed or produced duplicates");
            string alternate = Path.Combine(root, "Wither Legacy Name");
            Directory.CreateDirectory(Path.Combine(alternate, "data", "config"));
            File.Copy(portableExe, Path.Combine(alternate, "WitherServerManager.exe"));
            File.WriteAllText(Path.Combine(alternate, "data", "config", "ui.json"), "{}");
            var choices = SetupEngine.FindPortable(context, target, portable, root);
            Must(choices.Count == 2 && choices.Any(x => x.Folder == alternate), "Auto-discovery failed to distinguish two copies");

            string fake = Path.Combine(root, "Wither unrelated");
            Directory.CreateDirectory(Path.Combine(fake, "data", "config"));
            File.WriteAllText(Path.Combine(fake, "data", "config", "servers.json"), "[]");
            string fakeExe = Path.Combine(fake, SetupEngine.Exe);
            File.WriteAllText(fakeExe, "not a Windows executable");
            Reject(() => SetupEngine.InspectPortable(context, fake, target), "не распознала");
            File.Copy(Environment.ProcessPath!, fakeExe, true);
            Reject(() => SetupEngine.InspectPortable(context, fake, target), "не распознала");
            Must(SetupEngine.FindPortable(context, target, fake, root).Count == 1, "Unrelated renamed EXE discovered");

            string missingData = Path.Combine(root, "Wither without data");
            Directory.CreateDirectory(Path.Combine(missingData, "data", "config"));
            File.Copy(portableExe, Path.Combine(missingData, SetupEngine.Exe));
            File.WriteAllText(Path.Combine(missingData, "data", "config", "servers.json"), "invalid json");
            Reject(() => SetupEngine.InspectPortable(context, missingData, target), "нет распознанных данных");
            File.WriteAllText(Path.Combine(alternate, LauncherInstallLocation.Marker), "installed");
            Reject(() => SetupEngine.InspectPortable(context, alternate, target), "это установленный Wither");
            System.Windows.Application.Current.Dispatcher.InvokeAsync(() =>
                SetupWindow.VerifyPortableScreenAsync(context, portable, fake)).Task.Unwrap().GetAwaiter().GetResult();
            var options = new SetupOptions(target, true, portable);
            string large = Path.Combine(portable, "data", "large-fixture.bin");
            using (var file = File.Create(large))
            {
                file.SetLength(32 * 1024 * 1024 + 17);
                file.Position = file.Length - 1;
                file.WriteByte(137);
            }
            string managerLock = Path.Combine(configs, "manager.lock");
            using (var locked = File.Open(managerLock, FileMode.Open, FileAccess.Read, FileShare.None))
                Reject(() => SetupEngine.Install(context, options, null, CancellationToken.None), "выйди из portable");
            Must(!Directory.Exists(target) && !Directory.Exists(context.Data), "Refused migration touched the destination.");

            using (var stop = new CancellationTokenSource())
            {
                var cancelling = new CaptureProgress(p => { if (p.Percent >= 52) stop.Cancel(); });
                try
                {
                    SetupEngine.Install(context, options, cancelling, stop.Token);
                    throw new InvalidOperationException("Cancelled migration unexpectedly finished.");
                }
                catch (OperationCanceledException) when (stop.IsCancellationRequested) { }
                Must(cancelling.Updates.Count != 0 && cancelling.Updates[^1].Percent is >= 52 and < 86 &&
                    File.ReadAllText(world) == "world-fixture" && !Directory.Exists(target) && !Directory.Exists(context.Data) &&
                    SetupEngine.InspectInstalled(context) is null && !Directory.Exists(context.Programs) && !Directory.Exists(context.Desktop) &&
                    !Directory.EnumerateDirectories(Path.GetDirectoryName(target)!, ".wither-setup-*").Any() &&
                    !Directory.EnumerateDirectories(Path.GetDirectoryName(context.Data)!, ".wither-migrate-*").Any(),
                    "A cancelled migration published files, modified the portable source, or abandoned its temporary stage.");
            }

            // Force a real filesystem error at the second shortcut publication, after both
            // staged directories were moved. The first shortcut must retain its prior bytes.
            Directory.CreateDirectory(target);
            Directory.CreateDirectory(context.Data);
            Directory.CreateDirectory(context.Programs);
            Directory.CreateDirectory(context.Desktop);
            string preservedMenu = Path.Combine(context.Programs, "Wither.lnk");
            string blockedDesktop = Path.Combine(context.Desktop, "Wither.lnk");
            string existingLauncher = Path.Combine(target, SetupEngine.Exe);
            object shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell", throwOnError: true)!)!;
            object? linkObject = null;
            try
            {
                linkObject = ((dynamic)shell).CreateShortcut(preservedMenu);
                dynamic link = linkObject;
                link.TargetPath = existingLauncher;
                link.Description = "Existing user-selected description";
                link.Save();
            }
            finally
            {
                if (linkObject is not null) System.Runtime.InteropServices.Marshal.FinalReleaseComObject(linkObject);
                System.Runtime.InteropServices.Marshal.FinalReleaseComObject(shell);
            }
            byte[] menuOriginal = File.ReadAllBytes(preservedMenu);
            var conflict = new CaptureProgress(p => { if (p.Percent == 86) Directory.CreateDirectory(blockedDesktop); });
            bool publishFailed = false;
            try { SetupEngine.Install(context, options, conflict, CancellationToken.None); }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { publishFailed = true; }
            Must(publishFailed && conflict.Updates[^1].Percent == 86 &&
                Directory.Exists(blockedDesktop) && menuOriginal.SequenceEqual(File.ReadAllBytes(preservedMenu)) &&
                Directory.Exists(target) && !Directory.EnumerateFileSystemEntries(target).Any() &&
                Directory.Exists(context.Data) && !Directory.EnumerateFileSystemEntries(context.Data).Any() &&
                SetupEngine.InspectInstalled(context) is null && File.ReadAllText(world) == "world-fixture" &&
                !Directory.EnumerateFileSystemEntries(Path.GetDirectoryName(target)!, ".wither-setup-*").Any() &&
                !Directory.EnumerateFileSystemEntries(Path.GetDirectoryName(context.Data)!, ".wither-migrate-*").Any() &&
                !Directory.EnumerateFileSystemEntries(context.Programs, ".wither-link-*").Any() &&
                !Directory.EnumerateFileSystemEntries(context.Desktop, ".wither-link-*").Any(),
                "Failed shortcut publication did not preserve the prior state or left migration scratch files.");
            Directory.Delete(blockedDesktop);
            var stages = new CaptureProgress(p =>
            {
                if (p.Percent == 100) throw new IOException("Synthetic final progress observer failure.");
            });
            var outcome = SetupEngine.Install(context, options, stages, CancellationToken.None);
            Must(menuOriginal.SequenceEqual(File.ReadAllBytes(preservedMenu)), "Retry overwrote the pre-existing shortcut.");
            Must(stages.Updates.Zip(stages.Updates.Skip(1)).All(pair => pair.First.Percent <= pair.Second.Percent &&
                pair.First != pair.Second) && stages.Updates.Count(step => step.Percent is > 47 and < 82) >= 20 &&
                stages.Updates[^1].Percent == 100, "Single large file stalled progress, duplicated entries, or went backwards.");
            using (var original = File.OpenRead(large))
            using (var imported = File.OpenRead(Path.Combine(context.Data, "large-fixture.bin")))
                Must(System.Security.Cryptography.SHA256.HashData(original).SequenceEqual(
                    System.Security.Cryptography.SHA256.HashData(imported)), "Large file changed during copy.");
            Must(outcome.Imported && File.Exists(outcome.Exe), "No application or migration");
            Must(File.ReadAllText(world) == "world-fixture", "Portable source was modified");
            string copy = Path.Combine(context.Data, "servers", "test", "world", "level.dat");
            Must(File.ReadAllText(copy) == "world-fixture", "World missing after migration");
            Must(!File.Exists(Path.Combine(context.Data, "config", "manager.lock")), "Runtime lock was copied");
            Must(LauncherInstallLocation.Resolve(target, context.Local) == Path.GetDirectoryName(context.Data), "Installed data not separate");
            Must(File.Exists(Path.Combine(context.Programs, "Wither.lnk")) &&
                File.Exists(Path.Combine(context.Desktop, "Wither.lnk")), "Shortcuts missing");
            using (var reg = Registry.CurrentUser.OpenSubKey(context.RegistryKey))
                Must((string?)reg?.GetValue("DisplayVersion") == SetupPayload.Version.ToString(3) &&
                    (string?)reg.GetValue("InstallLocation") == target, "Registration missing or version mismatch");
            var same = SetupEngine.InspectInstalled(context)!;
            Must(same.Version == SetupPayload.Version && same.Folder == target, "Installed identity is incorrect");
            var upgrade = new SetupOptions(target, false, null, same);
            VerifyTargetedClose(root, context, "legacy");
            VerifyTargetedClose(root, context, "graceful");
            VerifyTargetedClose(root, context, "retry");
            VerifyTargetedClose(root, context, "stubborn");
            VerifyOrphanReinstall(root, portable);
            System.Windows.Application.Current.Dispatcher.Invoke(() => SetupWindow.VerifyInstalledScreen(context, canUpgrade: false));
            Reject(() => SetupEngine.Install(context, options, null, CancellationToken.None), "Состояние установки изменилось");
            Reject(() => SetupEngine.Install(context, upgrade, null, CancellationToken.None), "уже установлена");
            Must(SetupEngine.Install(context, upgrade with { Force = true }, null, CancellationToken.None).Exe == outcome.Exe &&
                File.ReadAllText(copy) == "world-fixture", "Forced repair lost data or failed.");
            var newer = same with { Version = new Version(same.Version.Major + 1, 0, 0) };
            Reject(() => SetupEngine.CheckInstallIntent(newer, upgrade with { Upgrade = newer }), "новее");
            Reject(() => SetupEngine.CheckInstallIntent(newer, upgrade with { Upgrade = newer, Force = true }), "новее");
            var wrongFolder = upgrade with { Install = portable };
            Reject(() => SetupEngine.CheckInstallIntent(same, wrongFolder), "зарегистрированной папке");
            File.Copy(fakeExe, outcome.Exe, overwrite: true);
            Reject(() => SetupEngine.InspectInstalled(context), "версию установленного");
            System.Windows.Application.Current.Dispatcher.Invoke(() => SetupWindow.VerifyInstalledScreen(context, canUpgrade: false));
            File.Copy(portableExe, outcome.Exe, overwrite: true);
            File.WriteAllText(Path.Combine(target, "untouched.txt"), "keep");
            Must(SetupEngine.ValidateTarget(context, target) == target, "Safe repair validation did not recognize the installation");
            var nonOwned = new SetupPaths(context.Local, context.Programs, context.Desktop, context.RegistryKey + "-missing");
            try
            {
                SetupEngine.ValidateTarget(nonOwned, target);
                throw new InvalidOperationException("Nonempty unregistered installation allowed");
            }
            catch (IOException ex) when (ex.Message.Contains("пустую папку", StringComparison.Ordinal)) { }
            if (olderLauncher is not null)
            {
                File.Copy(olderLauncher, outcome.Exe, overwrite: true);
                var older = SetupEngine.InspectInstalled(context)!;
                Must(older.Version < SetupPayload.Version, "Fixture must be older than embedded launcher");
                using (var reg = Registry.CurrentUser.OpenSubKey(context.RegistryKey, writable: true)!)
                    reg.SetValue("DisplayVersion", older.Version.ToString(3));
                var menuLink = Path.Combine(context.Programs, "Wither.lnk");
                var desktopLink = Path.Combine(context.Desktop, "Wither.lnk");
                byte[] menuBefore = File.ReadAllBytes(menuLink), desktopBefore = File.ReadAllBytes(desktopLink);
                System.Windows.Application.Current.Dispatcher.Invoke(() => SetupWindow.VerifyInstalledScreen(context, canUpgrade: true));
                Must(SetupEngine.InspectInstalled(context) == older, "Decline modified installed version");
                var installedUpdate = upgrade with { Upgrade = older };
                string uninstaller = Path.Combine(target, SetupEngine.RemoveExe);
                using (var blockReplacement = new FileStream(uninstaller, FileMode.Open, FileAccess.Read, FileShare.Read))
                {
                    bool blocked = false;
                    try { SetupEngine.Install(context, installedUpdate, null, CancellationToken.None); }
                    catch (IOException) { blocked = true; }
                    Must(blocked, "Locked uninstaller was unexpectedly replaced");
                }
                Must(SetupEngine.InspectInstalled(context) == older, "Failed update did not restore old launcher");
                var updated = SetupEngine.Install(context, installedUpdate, null, CancellationToken.None);
                Must(!updated.Imported && updated.Exe == outcome.Exe && SetupEngine.InspectInstalled(context) == same,
                    "Unsuccessful in-place upgrade");
                Must(File.ReadAllText(copy) == "world-fixture" && File.ReadAllText(Path.Combine(target, "untouched.txt")) == "keep" &&
                    File.ReadAllText(world) == "world-fixture", "Upgrade modified existing files or data");
                Must(menuBefore.SequenceEqual(File.ReadAllBytes(menuLink)) && desktopBefore.SequenceEqual(File.ReadAllBytes(desktopLink)),
                    "Upgrade modified the shortcuts");
                using var regAfter = Registry.CurrentUser.OpenSubKey(context.RegistryKey);
                Must((string?)regAfter?.GetValue("DisplayVersion") == SetupPayload.Version.ToString(3) &&
                    (int?)regAfter.GetValue("WitherDesktop") == 1, "Version or saved shortcut choice not preserved");
            }
        }
        finally
        {
            Registry.CurrentUser.DeleteSubKey(context.RegistryKey, false);
            var leaf = Path.GetFileName(root);
            if (leaf == "WitherSetupFixture-" + id) Directory.Delete(root, true);
        }
    }

    internal static void HoldFixtureLock(string file, string token, string mode)
    {
        if (!Guid.TryParseExact(token, "N", out _) ||
            !Path.GetFullPath(file).StartsWith(Path.Combine(Path.GetTempPath(), "WitherSetupFixture-"), StringComparison.OrdinalIgnoreCase) ||
            Path.GetFileName(file) != "manager.lock") throw new IOException("Invalid test lock.");
        using var holder = new FileStream(file, FileMode.Open, FileAccess.ReadWrite, FileShare.None);
        using var ready = EventWaitHandle.OpenExisting(@"Local\Wither.Setup.Tests." + token);
        using var request = mode != "legacy"
            ? new EventWaitHandle(false, EventResetMode.AutoReset, LauncherInstallLocation.MaintenanceEvent(token))
            : null;
        ready.Set();
        if (request is not null)
        {
            int attempts = mode switch { "retry" => 3, "stubborn" => 30, _ => 1 };
            for (int attempt = 0; attempt < attempts; attempt++)
                if (!request.WaitOne(TimeSpan.FromSeconds(20))) throw new IOException("Fixture did not get a graceful request.");
        }
        else Thread.Sleep(TimeSpan.FromSeconds(30));
    }

    static void VerifyTargetedClose(string root, SetupPaths context, string mode)
    {
        string file = Path.Combine(context.Data, "config", "manager.lock");
        File.WriteAllText(file, "");
        string fixture = Path.Combine(root, "close-" + mode);
        Directory.CreateDirectory(fixture);
        string launcher = Path.Combine(fixture, SetupEngine.Exe);
        File.Copy(Environment.ProcessPath!, launcher);
        var token = Guid.NewGuid().ToString("N");
        using var ready = new EventWaitHandle(false, EventResetMode.AutoReset, @"Local\Wither.Setup.Tests." + token);
        var start = new ProcessStartInfo(launcher) { UseShellExecute = false, CreateNoWindow = true };
        start.ArgumentList.Add("--self-test-hold-lock");
        start.ArgumentList.Add(file);
        start.ArgumentList.Add(token);
        start.ArgumentList.Add(mode);
        using var child = Process.Start(start) ?? throw new IOException("Fixture process failed.");
        try
        {
            Must(ready.WaitOne(TimeSpan.FromSeconds(10)), "Fixture did not take the lock.");
            using var refused = SetupRunningLauncher.FindOwner(file, Path.Combine(root, SetupEngine.Exe));
            Must(refused is null && !child.HasExited, "Maintenance identified a process with the wrong executable.");
            var installed = new InstalledWither(fixture, token, SetupPayload.Version);
            int guards = 0;
            void Guard() => guards++;
            if (mode == "legacy")
            {
                Reject(() => SetupRunningLauncher.Close(context, installed, false, Guard, null, CancellationToken.None),
                    "не поддерживает безопасное закрытие");
                Must(!child.HasExited && guards == 0, "A normal update terminated an older launcher.");
                // Repeat the live-server safety check immediately before force; a refused guard must leave the process alone.
                Reject(() => SetupRunningLauncher.Close(context, installed, true,
                    () => throw new IOException("Test live-server guard."), null, CancellationToken.None), "live-server guard");
                Must(!child.HasExited, "Force ignored a guard failure.");
            }
            if (mode == "stubborn")
            {
                Reject(() => SetupRunningLauncher.Close(context, installed, false, Guard, null, CancellationToken.None),
                    "не ответил на безопасное закрытие");
                Must(!child.HasExited && guards == 0, "A normal update terminated a nonresponsive launcher.");
            }
            bool force = mode is "legacy" or "stubborn";
            SetupRunningLauncher.Close(context, installed, force, Guard, null, CancellationToken.None);
            Must(child.WaitForExit(3000) && (child.ExitCode == 0) == !force && guards == (force ? 1 : 0),
                "Launcher did not use the expected close method.");
        }
        finally
        {
            if (!child.HasExited) { child.Kill(entireProcessTree: false); child.WaitForExit(3000); }
            File.Delete(file);
        }
    }

    static void VerifyOrphanReinstall(string root, string portable)
    {
        var tag = Guid.NewGuid().ToString("N");
        var context = new SetupPaths(Path.Combine(root, "orphans"), Path.Combine(root, "orphans-menu"),
            Path.Combine(root, "orphans-desktop"), @"Software\Wither.Setup.Tests\" + tag);
        var stage = Path.Combine(context.DefaultInstall, ".wither-update-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(stage);
        var marker = Path.Combine(stage, "target.name");
        var log = Path.Combine(stage, "update.log");
        File.WriteAllText(marker, SetupEngine.Exe);
        File.WriteAllText(log, "inert-update-fixture");
        var options = new SetupOptions(context.DefaultInstall, false, portable);
        try
        {
            Must(SetupEngine.ValidateTarget(context, context.DefaultInstall) == context.DefaultInstall,
                "An orphan containing only target.name and update.log blocks reinstall.");
            string foreign = Path.Combine(stage, "unknown.txt");
            File.WriteAllText(foreign, "keep");
            Reject(() => SetupEngine.ValidateTarget(context, context.DefaultInstall), "пустую папку");
            Must(File.ReadAllText(foreign) == "keep", "Validation changed a user file.");
            File.Delete(foreign);
            string activeWorker = Path.Combine(stage, "worker.exe");
            File.WriteAllText(activeWorker, "");
            Reject(() => SetupEngine.ValidateTarget(context, context.DefaultInstall), "пустую папку");
            File.Delete(activeWorker);
            string custom = Path.Combine(context.Local, "custom-Wither");
            Directory.CreateDirectory(custom);
            string customStage = Path.Combine(custom, Path.GetFileName(stage));
            Directory.CreateDirectory(customStage);
            File.Copy(marker, Path.Combine(customStage, "target.name"));
            Reject(() => SetupEngine.ValidateTarget(context, custom), "пустую папку");

            string outside = Path.Combine(context.Data, "unexpected-file");
            var forceFailure = new CaptureProgress(step =>
            {
                if (step.Percent != 86) return;
                Directory.CreateDirectory(context.Data);
                File.WriteAllText(outside, "do-not-remove");
            });
            bool failed = false;
            try { SetupEngine.Install(context, options, forceFailure, CancellationToken.None); }
            catch (IOException) { failed = true; }
            Must(failed && File.ReadAllText(log) == "inert-update-fixture" && File.ReadAllText(outside) == "do-not-remove" &&
                 SetupEngine.InspectInstalled(context) is null, "Reinstall rollback did not restore the orphan or changed unrelated data.");

            var fresh = SetupEngine.Install(context, options with { Portable = null }, null, CancellationToken.None);
            Must(File.Exists(fresh.Exe) && fresh.RecoveryFolder is null && !Directory.Exists(stage) &&
                !Directory.EnumerateDirectories(Path.GetDirectoryName(context.DefaultInstall)!, ".wither-reinstall-*").Any() &&
                File.ReadAllText(outside) == "do-not-remove", "Reinstall did not remove the verified orphan without altering data.");
        }
        finally { Registry.CurrentUser.DeleteSubKey(context.RegistryKey, false); }
    }

    static void Reject(Action work, string detail)
    {
        try { work(); }
        catch (IOException ex) when (ex.Message.Contains(detail, StringComparison.OrdinalIgnoreCase)) { return; }
        throw new InvalidOperationException("Expected portable rejection: " + detail);
    }

    sealed class CaptureProgress(Action<SetupProgress>? trace = null) : IProgress<SetupProgress>
    {
        internal readonly List<SetupProgress> Updates = [];
        public void Report(SetupProgress value)
        {
            Updates.Add(value);
            trace?.Invoke(value);
        }
    }

    static void Must(bool value, string message) { if (!value) throw new InvalidOperationException(message); }
}
