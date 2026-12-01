using System.IO;

namespace WitherServerManager;

internal sealed class AddonImport : IDisposable
{
    readonly string stage;
    readonly List<(string Staged, ModFile File)> entries = [];
    readonly List<string> scratch = [];

    AddonImport(string stage) => this.stage = stage;

    internal IEnumerable<ModFile> Files => entries.Select(entry => entry.File);

    internal static AddonImport Prepare(Storage storage, string[] sourcePaths, CancellationToken ct,
        IProgress<TransferProgress>? progress = null)
    {
        ct.ThrowIfCancellationRequested();
        if (sourcePaths.Length == 0) throw new IOException("Выберите хотя бы один JAR.");
        var sources = sourcePaths.Select(Path.GetFullPath).Distinct(StringComparer.OrdinalIgnoreCase).Select(path =>
        {
            Storage.RejectLink(path);
            var file = new FileInfo(path);
            if (!file.Extension.Equals(".jar", StringComparison.OrdinalIgnoreCase)) throw new IOException("Выберите файлы JAR.");
            return file;
        }).ToArray();
        var stage = Storage.Within(Path.Combine(storage.Data, "cache"), "addons-" + Guid.NewGuid().ToString("N"));
        var total = sources.Sum(file => file.Length);
        Storage.RequireSpace(stage, checked(total + 64 * 1024 * 1024));
        var batch = new AddonImport(stage);
        Directory.CreateDirectory(stage);
        var meter = new Storage.TransferMeter(progress, total, sources.Length);
        var buffer = new byte[131072];
        try
        {
            var names = new HashSet<(bool Plugin, string Name)>();
            foreach (var file in sources)
            {
                ct.ThrowIfCancellationRequested();
                var temp = Path.Combine(stage, batch.entries.Count + ".jar");
                batch.scratch.Add(temp);
                Storage.RejectLink(file.FullName);
                using (var input = new FileStream(file.FullName, FileMode.Open, FileAccess.Read, FileShare.Read, buffer.Length, FileOptions.SequentialScan))
                using (var output = new FileStream(temp, FileMode.CreateNew, FileAccess.Write, FileShare.None, buffer.Length))
                {
                    Storage.TransferFile(input, output, buffer, file.Length, null, file.Name, meter, ct);
                    output.Flush(flushToDisk: true);
                }
                var addon = ServerFiles.ReadMod(temp, file.Name, enabled: true, validate: true);
                if (!names.Add((addon.Plugin, file.Name.ToUpperInvariant()))) throw new IOException($"В выборе два файла «{file.Name}».");
                batch.entries.Add((temp, addon));
                meter.FileComplete();
            }
            ct.ThrowIfCancellationRequested();
            meter.Report(force: true);
            return batch;
        }
        catch { batch.Dispose(); throw; }
    }

    internal (int Enabled, int Disabled) Install(Storage storage, Server server, string working, bool allDisabled, CancellationToken ct)
    {
        ServerFiles.RequireAddonEdit(storage, server);
        if (!Directory.Exists(working)) throw new IOException("Рабочая папка сервера недоступна.");
        var prepared = new List<(string Source, string Destination, bool Enabled)>();
        foreach (var (source, addon) in entries)
        {
            ct.ThrowIfCancellationRequested();
            var active = ServerFiles.AddonPath(storage, server, working, addon, enabled: true);
            var inactive = ServerFiles.AddonPath(storage, server, working, addon, enabled: false);
            if (Path.Exists(active) || Path.Exists(inactive) ||
                Path.Exists(ServerFiles.AddonPath(storage, server, working, addon, enabled: false, legacy: true)))
                throw new IOException($"«{addon.File}» уже есть в рабочей папке сервера.");
            var enabled = !allDisabled && addon.Side != "Клиент";
            prepared.Add((source, enabled ? active : inactive, enabled));
        }
        foreach (var folder in prepared.Select(entry => Path.GetDirectoryName(entry.Destination)!).Distinct(StringComparer.OrdinalIgnoreCase))
            Directory.CreateDirectory(folder);
        ct.ThrowIfCancellationRequested();
        ServerFiles.RequireAddonEdit(storage, server);
        var moved = new Stack<(string Source, string Destination, long Size, DateTime Written)>();
        try
        {
            foreach (var entry in prepared)
            {
                var info = new FileInfo(entry.Source);
                var move = (entry.Source, entry.Destination, info.Length, info.LastWriteTimeUtc);
                File.Move(entry.Source, entry.Destination);
                moved.Push(move);
            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            bool incomplete = false;
            while (moved.TryPop(out var file))
            {
                try
                {
                    Storage.RejectLink(file.Destination);
                    var target = new FileInfo(file.Destination);
                    if (!target.Exists || target.Length != file.Size || target.LastWriteTimeUtc != file.Written)
                    { incomplete = true; continue; }
                    File.Move(file.Destination, file.Source);
                }
                catch (Exception rollback) when (rollback is IOException or UnauthorizedAccessException)
                { incomplete = true; }
            }
            if (incomplete) throw new IOException("Установка прервана. Обновите список, чтобы увидеть добавленные файлы.", ex);
            throw;
        }
        foreach (var entry in prepared) storage.Log($"{server.Name}: добавлен {Path.GetFileName(entry.Destination)} в {Path.GetFileName(Path.GetDirectoryName(entry.Destination))}.");
        return (prepared.Count(entry => entry.Enabled), prepared.Count(entry => !entry.Enabled));
    }

    public void Dispose()
    {
        if (!Directory.Exists(stage)) return;
        try { Storage.RejectLink(stage); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return; }
        foreach (var file in scratch)
            try { File.Delete(file); }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
        try { Directory.Delete(stage, recursive: false); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
    }
}
