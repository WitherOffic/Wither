using System.IO;
using System.IO.Compression;
using System.Text.Json;
using WitherServerManager;

internal static class ImportChecks
{
    public static async Task RunAsync(Storage storage)
    {
        var input = Path.Combine(storage.Home, "import-fixture-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(input);
        var large = Path.Combine(input, "fixture.dat");
        const long largeSize = 12 * 1024 * 1024;
        using (var file = File.Create(large)) file.SetLength(largeSize);
        var zip = Path.Combine(storage.Home, Guid.NewGuid() + ".zip");
        ZipFile.CreateFromDirectory(input, zip, CompressionLevel.Fastest, false);

        foreach (var path in new[] { input, zip })
        {
            var before = storage.Servers.Count;
            using var cancelled = new CancellationTokenSource();
            var partial = new ProgressSink(value =>
            {
                if (value.Bytes > 0 && value.Bytes < value.TotalBytes) cancelled.Cancel();
            });
            try
            {
                await storage.ImportAsync(path, ct: cancelled.Token, progress: partial);
                throw new InvalidOperationException("Cancelled import succeeded.");
            }
            catch (OperationCanceledException) when (cancelled.IsCancellationRequested) { }
            Check(storage.Servers.Count == before && Directory.Exists(input) && File.Exists(zip) &&
                new FileInfo(large).Length == largeSize, "Cancel changed the catalogue or source.");
            Check(!Directory.EnumerateDirectories(Path.Combine(storage.Data, "cache"), "import-*").Any()
                && !Directory.EnumerateFiles(Path.Combine(storage.Data, "config", "imports")).Any(),
                "Cancelled import left cache data or journal.");

            TransferProgress? last = null;
            var server = await storage.ImportAsync(path, progress: new ProgressSink(value => last = value));
            var importedFile = Path.Combine(storage.Root(server), "fixture.dat");
            Check(last is { Percent: 100, Files: 1, TotalFiles: 1 } && last.Bytes == last.TotalBytes &&
                new FileInfo(importedFile).Length == largeSize, "Incomplete import progress or imported content.");
        }

        var beforeSetup = storage.Servers.Count;
        using (var cancelled = new CancellationTokenSource())
        {
            try
            {
                await storage.ImportAsync(zip, ct: cancelled.Token, configure: (_, root, _) =>
                {
                    ServerFiles.Set(root, "server-port", "25582");
                    cancelled.Cancel();
                    return Task.CompletedTask;
                });
                throw new InvalidOperationException("Cancelled setup was committed.");
            }
            catch (OperationCanceledException) when (cancelled.IsCancellationRequested) { }
        }
        Check(storage.Servers.Count == beforeSetup && !Directory.EnumerateDirectories(Path.Combine(storage.Data, "cache"), "import-*").Any() &&
            !Directory.EnumerateFiles(Path.Combine(storage.Data, "config", "imports")).Any() && !File.Exists(Path.Combine(input, "server.properties")),
            "Cancelling setup left a server in the catalogue or updated the source.");

        var preparing = WriteInterrupted(storage, ready: false, moved: false);
        var staged = WriteInterrupted(storage, ready: true, moved: false);
        var moved = WriteInterrupted(storage, ready: true, moved: true);
        var fresh = new Storage(storage.Home);
        var recovered = fresh.RecoverImports();
        Check(recovered is { Recovered: 2, Errors.Length: 0 } &&
            !Directory.Exists(preparing.Stage) && !Directory.Exists(fresh.Slot(preparing.Server)) &&
            Directory.Exists(fresh.Root(staged.Server)) && Directory.Exists(fresh.Root(moved.Server)) &&
            fresh.Servers.Count(s => s.Id == staged.Server.Id || s.Id == moved.Server.Id) == 2,
            "Recovery did not distinguish unfinished copying from finished staging.");
        Check(new Storage(storage.Home).RecoverImports().Recovered == 0, "Recovery is not idempotent.");
        WriteJournal(fresh, moved.Server, "import-" + moved.Server.Id, ready: true);
        var alreadySaved = new Storage(storage.Home);
        Check(alreadySaved.RecoverImports() is { Recovered: 1, Errors.Length: 0 } &&
            alreadySaved.Servers.Count(s => s.Id == moved.Server.Id) == 1,
            "A shutdown after saving the catalogue duplicated a server.");

        await CheckCatalogueFailureAsync(fresh, input);
        var install = Path.Combine(fresh.Data, "cache", "install-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(install);
        var localFile = Path.Combine(install, "server.properties");
        File.WriteAllText(localFile, "server-port=25572");
        File.SetCreationTimeUtc(localFile, new DateTime(2001, 1, 2, 3, 4, 5, DateTimeKind.Utc));
        var origin = File.GetCreationTimeUtc(localFile);
        var installed = await fresh.AdoptInstallationAsync(install, "Prepared installation", default);
        Check(!Directory.Exists(install) &&
            File.GetCreationTimeUtc(Path.Combine(fresh.Root(installed), "server.properties")) == origin &&
            ServerFiles.Port(fresh.Root(installed)) == 25572, "Prepared installation was not moved intact.");

        Console.WriteLine("Folder and ZIP cancellation, exact completion, crash recovery, catalogue failure and prepared-install adoption verified.");
    }

    static async Task CheckCatalogueFailureAsync(Storage storage, string path)
    {
        var catalogue = Path.Combine(storage.Data, "config", "servers.json");
        int count = storage.Servers.Count;
        using (File.Open(catalogue, FileMode.Open, FileAccess.Read, FileShare.Read))
        {
            try
            {
                await storage.ImportAsync(path, configure: (server, root, _) =>
                {
                    server.Name = "Retry after catalogue write";
                    ServerFiles.Set(root, "server-port", "25584");
                    return Task.CompletedTask;
                });
                throw new InvalidOperationException("Import could replace a locked catalogue.");
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
            Check(storage.Servers.Count == count, "Failed catalogue commit registered a server in memory.");
        }
        var fresh = new Storage(storage.Home);
        Check(fresh.RecoverImports() is { Recovered: 1, Errors.Length: 0 } &&
            fresh.Servers.Count(s => s.Name == "Retry after catalogue write") == 1, "A sealed import was lost after failed catalogue replacement.");
        var recovered = fresh.Servers.Single(s => s.Name == "Retry after catalogue write");
        Check(ServerFiles.Port(fresh.Root(recovered)) == 25584, "Recovery lost confirmed setup values.");
        // Reload verifies the recovered record was persisted, not only inserted in memory.
        Check(new Storage(storage.Home).Servers.Count == count + 1, "Recovered catalogue was not saved.");
    }

    static (Server Server, string Stage) WriteInterrupted(Storage storage, bool ready, bool moved)
    {
        var server = new Server { Name = $"Fixture {Guid.NewGuid():N}" };
        var stageName = "import-" + server.Id;
        var stage = Path.Combine(storage.Data, "cache", stageName);
        var content = moved ? storage.Slot(server) : stage;
        Directory.CreateDirectory(content);
        File.WriteAllText(Path.Combine(content, "server.properties"), "server-port=25573");
        WriteJournal(storage, server, stageName, ready);
        return (server, stage);
    }

    static void WriteJournal(Storage storage, Server server, string stage, bool ready)
    {
        var journal = Path.Combine(storage.Data, "config", "imports", server.Id + ".json");
        File.WriteAllText(journal, JsonSerializer.Serialize(new { Server = server, Stage = stage, Ready = ready }));
    }

    static void Check(bool valid, string failure)
    {
        if (!valid) throw new InvalidOperationException(failure);
    }

    sealed class ProgressSink(Action<TransferProgress> observe) : IProgress<TransferProgress>
    {
        public void Report(TransferProgress value) => observe(value);
    }
}
