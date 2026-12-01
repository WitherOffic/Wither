using System.IO;
using System.IO.Compression;
using System.Security.Cryptography;
using WitherServerManager;

internal static class BackupChecks
{
    public static void Run(Storage storage)
    {
        var server = new Server { Name = "Snapshot fixture" };
        var root = storage.Root(server);
        var world = Directory.CreateDirectory(Path.Combine(root, "мир")).FullName;
        Directory.CreateDirectory(Path.Combine(world, "empty"));
        var payload = Path.Combine(world, "data.bin");
        File.WriteAllBytes(payload, new byte[4 * 1024 * 1024]);
        var hash = Hash(payload);
        File.WriteAllText(Path.Combine(root, "server.properties"), "server-port=25565\n");
        var folder = ServerFiles.BackupDirectory(storage, server);

        using (var cancel = new CancellationTokenSource())
        {
            try
            {
                ServerFiles.Backup(storage, server, cancel.Token, new CancelTransfer(cancel), deferCompression: true);
                throw new InvalidOperationException("Cancelled snapshot was published.");
            }
            catch (OperationCanceledException) when (cancel.IsCancellationRequested) { }
        }
        Check(Directory.GetFiles(folder).Length == 0 && Hash(payload) == hash, "Cancelled snapshot changed source data or left an archive.");

        var snapshot = ServerFiles.Backup(storage, server, deferCompression: true);
        using (var zip = ZipFile.OpenRead(snapshot))
        {
            var entry = zip.GetEntry("мир/data.bin");
            Check(entry is not null && entry.Length == entry.CompressedLength, "The first phase compressed the stopped server's data.");
        }
        var snapshotHash = Hash(snapshot);
        var capturedAt = File.GetCreationTimeUtc(snapshot);
        using (var cancel = new CancellationTokenSource())
        {
            try
            {
                ServerFiles.CompactBackup(storage, server, snapshot, cancel.Token, new CancelTransfer(cancel));
                throw new InvalidOperationException("Cancelled compression replaced the snapshot.");
            }
            catch (OperationCanceledException) when (cancel.IsCancellationRequested) { }
        }
        Check(Hash(snapshot) == snapshotHash && Directory.GetFiles(folder).Length == 1,
            "Cancelled compression changed the original ZIP or left temporary output.");

        File.WriteAllText(payload, "Live world changed after snapshot");
        Check(ServerFiles.CompactBackup(storage, server, snapshot, default) && File.GetCreationTimeUtc(snapshot) == capturedAt,
            "Compression did not replace the snapshot atomically or changed its timestamp.");
        var restored = Path.Combine(storage.Home, "backup-verified-" + Guid.NewGuid().ToString("N"));
        Storage.Extract(snapshot, restored);
        Check(Directory.Exists(Path.Combine(restored, "мир", "empty")) && Hash(Path.Combine(restored, "мир", "data.bin")) == hash,
            "The compressed ZIP did not restore the original snapshot.");
        Console.WriteLine("Backup cancellation, atomic compaction, original content, empty folders and CRC-checked extraction verified.");
    }

    static string Hash(string path)
    {
        using var file = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(file));
    }

    sealed class CancelTransfer(CancellationTokenSource cancel) : IProgress<TransferProgress>
    {
        public void Report(TransferProgress value) { if (value.Bytes > 0) cancel.Cancel(); }
    }

    static void Check(bool value, string message)
    {
        if (!value) throw new InvalidOperationException(message);
    }
}
