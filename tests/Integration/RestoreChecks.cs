using System.IO;
using System.IO.Compression;
using WitherServerManager;

internal static class RestoreChecks
{
    public static async Task RunAsync(Storage storage, Server server, string backup)
    {
        int originalPort = ServerFiles.Port(storage.Root(server));
        var invalid = Path.Combine(ServerFiles.BackupDirectory(storage, server), $"backup-invalid-{Guid.NewGuid():N}.zip");
        using (var zip = ZipFile.Open(invalid, ZipArchiveMode.Create)) zip.CreateEntry("unrelated.txt");
        try
        {
            ServerFiles.Restore(storage, server, invalid);
            throw new InvalidOperationException("An unrelated backup was accepted.");
        }
        catch (IOException ex) when (ex.Message.Contains("корневой папки", StringComparison.Ordinal)) { }
        CheckUnchanged(storage, server, originalPort);

        using (var cancellation = new CancellationTokenSource())
        {
            await cancellation.CancelAsync();
            try
            {
                ServerFiles.Restore(storage, server, backup, cancellation.Token);
                throw new InvalidOperationException("Cancelled restore completed.");
            }
            catch (OperationCanceledException) { }
        }
        CheckUnchanged(storage, server, originalPort);

        using (var cancellation = new CancellationTokenSource())
        {
            try
            {
                ServerRestore.Replace(storage, server, stage =>
                {
                    Storage.CopyTree(storage.Slot(server), stage);
                    cancellation.Cancel();
                }, cancellation.Token);
                throw new InvalidOperationException("Cancelled staging reached the swap.");
            }
            catch (OperationCanceledException) { }
        }
        CheckUnchanged(storage, server, originalPort);

        var staged = ServerRestore.Begin(storage, server);
        Storage.CopyTree(staged.Slot, staged.Stage);
        Check(ServerRestore.Recover(new Storage(storage.Home), server) && !Directory.Exists(staged.Stage),
            "A staged restore could not be rolled back.");
        CheckUnchanged(storage, server, originalPort);

        var interrupted = ServerRestore.Begin(storage, server);
        Storage.CopyTree(interrupted.Slot, interrupted.Stage);
        ServerFiles.Set(Path.Combine(interrupted.Stage, server.Folder), "server-port", "25590");
        Directory.Move(interrupted.Slot, interrupted.Previous);

        var moved = new Storage(Path.Combine(storage.Home, "pending-restore-" + Guid.NewGuid().ToString("N")));
        var journal = $"restore-{server.Id}.journal";
        File.Copy(Path.Combine(storage.Data, "config", journal), Path.Combine(moved.Data, "config", journal));
        Storage.CopyTree(interrupted.Stage, Path.Combine(moved.Data, "cache", Path.GetFileName(interrupted.Stage)));
        Storage.CopyTree(interrupted.Previous,
            Path.Combine(moved.Data, "backups", server.Id, Path.GetFileName(interrupted.Previous)));
        Check(ServerRestore.Recover(moved, server), "The uncompleted restore was not recognized after relocation.");
        CheckUnchanged(moved, server, originalPort);
        Check(!Directory.Exists(interrupted.Slot) && Directory.Exists(interrupted.Previous),
            "Recovery at another path affected the original portable installation.");

        Check(ServerRestore.Recover(new Storage(storage.Home), server) && !Directory.Exists(interrupted.Previous)
            && !Directory.Exists(interrupted.Stage), "The original was not returned after the first rename.");
        CheckUnchanged(storage, server, originalPort);

        var committed = ServerRestore.Begin(storage, server);
        Storage.CopyTree(committed.Slot, committed.Stage);
        ServerFiles.Set(Path.Combine(committed.Stage, server.Folder), "server-port", "25591");
        Directory.Move(committed.Slot, committed.Previous);
        Directory.Move(committed.Stage, committed.Slot);
        Check(ServerRestore.Recover(new Storage(storage.Home), server)
            && ServerFiles.Port(Path.Combine(committed.Previous, server.Folder)) == originalPort,
            "A completed restore or its history was lost.");
        CheckUnchanged(storage, server, 25591);

        var ambiguous = ServerRestore.Begin(storage, server);
        Storage.CopyTree(ambiguous.Slot, ambiguous.Stage);
        Storage.CopyTree(ambiguous.Slot, ambiguous.Previous);
        try
        {
            ServerRestore.Recover(new Storage(storage.Home), server);
            throw new InvalidOperationException("Ambiguous state was resolved automatically.");
        }
        catch (IOException ex) when (ex.Message.Contains("неоднозначно", StringComparison.Ordinal)) { }
        Check(Directory.Exists(ambiguous.Slot) && Directory.Exists(ambiguous.Stage) && Directory.Exists(ambiguous.Previous)
            && ServerRestore.IsPending(storage, server), "An ambiguous recovery lost files.");
        Directory.Move(ambiguous.Previous, ambiguous.Previous + ".fixture");
        ServerRestore.Recover(storage, server);
        CheckUnchanged(storage, server, 25591);
        Console.WriteLine("Restore cancellation, malformed ZIP, rollback, durable commit and ambiguous-state safety verified.");
    }

    static void CheckUnchanged(Storage storage, Server server, int expectedPort) =>
        Check(!ServerRestore.IsPending(storage, server) && ServerFiles.Port(storage.Root(server)) == expectedPort,
            "Unexpected working tree or pending journal.");

    static void Check(bool valid, string message)
    {
        if (!valid) throw new InvalidOperationException(message);
    }
}
