using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Windows;
using WitherServerManager;

internal static class BackupRecoveryChecks
{
    public static async Task RunAsync(string work, string javaHome)
    {
        var folder = Path.Combine(work, "backup-recovery-" + Guid.NewGuid().ToString("N"));
        var fixture = Path.Combine(folder, "fixture");
        await ConsoleFixturePack.CreateAsync(fixture);
        foreach (var stage in new[] { "prepared", "stopping", "partial", "captured", "resumed", "unrelated-stop", "saving-failed" })
            await VerifyRestartAsync(new Storage(Path.Combine(folder, stage)), fixture, Path.GetFullPath(javaHome), stage);
    }

    static async Task VerifyRestartAsync(Storage storage, string fixture, string javaHome, string stage)
    {
        Storage.CopyTree(javaHome, new JavaManager(storage).Runtime(8));
        var server = await storage.ImportAsync(fixture, "Interrupted backup fixture");
        var root = storage.Root(server);
        server.Java = 8;
        server.EulaApproved = true;
        server.CustomJavaArguments = "-Xmx256M -jar server.jar" + (stage switch
        {
            "stopping" => " --slow-stop",
            "saving-failed" => " --fail-save-at-stop",
            _ => ""
        });
        ServerFiles.Set(root, "eula", "true", "eula.txt"); // Test Java fixture, no game code.
        ServerFiles.Set(root, "server-ip", "127.0.0.1");
        ServerFiles.Set(root, "server-port", "25683");
        storage.Save();

        var args = new ProcessStartInfo(Environment.ProcessPath!) { UseShellExecute = false, CreateNoWindow = true };
        foreach (var arg in new[] { "backup-crash-client", server.Id, stage }) args.ArgumentList.Add(arg);
        args.Environment["WITHER_TEST_STORAGE"] = storage.Home;
        using var client = Process.Start(args) ?? throw new InvalidOperationException("Could not start the test backup client.");
        MainWindow? window = null;
        try
        {
            await UntilAsync(() => File.Exists(Path.Combine(storage.Home, "backup-stage-ready")) || client.HasExited, stage);
            Check(!client.HasExited, $"Backup client failed during {stage}.");
            var pending = BackupRecovery.Read(storage, server) ?? throw new InvalidOperationException("Backup journal missing.");
            var original = SessionProtocol.ReadRecord(storage, server) ?? throw new InvalidOperationException("Session record missing.");
            if (stage == "stopping") Check(original.Exit is null && original.Child?.IsAlive() == true,
                "The test did not interrupt the manager while the original server was stopping.");

            client.Kill(entireProcessTree: false);
            await client.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(5));
            window = new MainWindow(new Storage(storage.Home))
            {
                ShowActivated = false, ShowInTaskbar = false, WindowStartupLocation = WindowStartupLocation.Manual, Left = -4096
            };
            window.Show();
            var view = (Dashboard)window.DataContext;
            await UntilAsync(() => !view.Busy && view.Servers.Count == 1 && BackupRecovery.Read(storage, server) is null,
                $"{stage}: {view.Message}");
            var item = view.Servers.Single();
            var record = SessionProtocol.ReadRecord(storage, server);
            if (stage is "unrelated-stop" or "saving-failed")
            {
                Check(record == original && !item.Session.Running && item.LaunchIssue?.Kind == ServerIssueKind.Logs,
                    "Recovery relaunched an unrelated manual stop or failed to explain it.");
            }
            else if (stage is "prepared" or "resumed")
            {
                await UntilAsync(() => !item.Session.Running && !original.Owner.IsAlive(), stage);
                var stopped = SessionProtocol.ReadRecord(storage, server);
                Check(stopped?.Key == original.Key && stopped.Exit is { Saved: true, ManagerClosed: true },
                    "Recovery replaced the session stopped by the manager shutdown.");
            }
            else
            {
                await UntilAsync(() => item.Session.Ready, stage);
                Check(record is { Exit: null } && record.Key != original.Key,
                    "Recovery started the wrong number of processes or replaced a working one.");
            }

            var archive = pending.ArchivePath(storage, server);
            if (stage is "captured" or "resumed")
            {
                using var zip = ZipFile.OpenRead(archive);
                using var contents = new StreamReader(zip.GetEntry("world/saved-at-stop.txt")!.Open());
                Check(contents.ReadToEnd() == "Saved by fixture" && new Storage(storage.Home).Servers.Single().LastBackup is not null,
                    "The committed snapshot or its catalogue timestamp was lost.");
            }
            else Check(ServerFiles.Backups(storage, server).Length == 0, "Recovery treated an unfinished snapshot as a backup.");
            if (stage == "partial")
                Check(!File.Exists(archive + ".part") && File.Exists(Path.Combine(Path.GetDirectoryName(archive)!, "unrelated.part")),
                    "Recovery removed the wrong partial file or retained its own incomplete output.");
            Console.WriteLine($"Forced manager exit and automatic recovery verified for {stage}.");
        }
        finally
        {
            if (!client.HasExited)
            {
                client.Kill(entireProcessTree: false);
                await client.WaitForExitAsync();
            }
            var view = window?.DataContext as Dashboard;
            var item = view?.Servers.FirstOrDefault();
            var session = item?.Session ?? new ServerProcess(storage, server, supervised: true);
            if (session.AttachSession()) await session.StopAsync(TimeSpan.FromSeconds(10));
            session.DetachSession();
            window?.Close();
        }
    }

    public static async Task RunClientAsync(Storage storage, string id, string stage)
    {
        var server = storage.Servers.Single(item => item.Id == id);
        var session = new ServerProcess(storage, server, supervised: true);
        var pack = PackInspector.Inspect(storage.Root(server));
        var java = new JavaManager(storage);
        await session.StartAsync(pack, java);
        await UntilAsync(() => session.Ready, stage);
        var pending = BackupRecovery.Begin(storage, server);
        if (stage == "stopping")
        {
            var stopping = session.StopForBackupAsync(pending);
            await UntilAsync(() => session.BackupStopStatus?.Operation == pending.Operation || stopping.IsCompleted, stage);
            Check(!stopping.IsCompleted, "Backup stop completed before test could interrupt the client.");
        }
        else if (stage == "unrelated-stop")
        {
            Check(await session.StopAsync() is { Saved: true, BackupOperation: null }, "Ordinary stop could not be staged.");
        }
        else if (stage == "saving-failed")
        {
            Check(await session.StopForBackupAsync(pending) is { SavingFailed: true, Saved: false }, "Failed save could not be staged.");
        }
        else if (stage is "partial" or "captured" or "resumed")
        {
            var exit = await session.StopForBackupAsync(pending);
            Check(pending.CanResume(exit) && exit?.Saved == true, "Backup stop not committed by the controller.");
            if (stage == "partial")
            {
                var archive = pending.ArchivePath(storage, server);
                var folder = Directory.CreateDirectory(Path.GetDirectoryName(archive)!).FullName;
                File.WriteAllText(archive + ".part", "Fixture for partial output");
                File.WriteAllText(Path.Combine(folder, "unrelated.part"), "Unrelated user file");
            }
            else ServerFiles.CaptureBackup(storage, server, pending.Archive, default, null, deferCompression: true);
            if (stage == "resumed")
            {
                await session.StartAsync(pack, java);
                await UntilAsync(() => session.Ready, stage);
            }
        }
        File.WriteAllText(Path.Combine(storage.Home, "backup-stage-ready"), stage);
        await Task.Delay(Timeout.Infinite);
    }

    static async Task UntilAsync(Func<bool> condition, string stage)
    {
        var deadline = DateTime.UtcNow.AddSeconds(16);
        while (!condition() && DateTime.UtcNow < deadline) await Task.Delay(75);
        Check(condition(), $"Timed out waiting for backup recovery during {stage}.");
    }

    static void Check(bool condition, string message)
    {
        if (!condition) throw new InvalidOperationException(message);
    }
}
