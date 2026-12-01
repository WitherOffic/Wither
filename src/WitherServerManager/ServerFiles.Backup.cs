using System.IO;
using System.IO.Compression;
using System.Text;
using System.Text.RegularExpressions;
using Microsoft.VisualBasic.FileIO;

namespace WitherServerManager;

public static partial class ServerFiles
{
    const long BackupHeadroom = 64L * 1048576;
    internal const long RunningBackupHeadroom = BackupHeadroom + ServerProcess.StartupReserve;
    sealed record BackupEntry(string Source, string Name, bool Directory, long Size, DateTime Written);

    internal static string NewBackupName() => "backup-" + Stamp() + ".zip";
    internal static bool ValidBackupName(string name) => Regex.IsMatch(name, @"\Abackup-[0-9]{8}-[0-9]{6}-[0-9]{3}-[0-9a-f]{32}\.zip\z");

    public static string Backup(Storage storage, Server server, CancellationToken ct = default,
        IProgress<TransferProgress>? progress = null, bool deferCompression = false) =>
        CaptureBackup(storage, server, NewBackupName(), ct, progress, deferCompression);

    internal static string CaptureBackup(Storage storage, Server server, string name, CancellationToken ct,
        IProgress<TransferProgress>? progress, bool deferCompression)
    {
        ct.ThrowIfCancellationRequested();
        if (!ValidBackupName(name)) throw new IOException("Некорректное имя резервной копии.");
        SessionProtocol.RequireStopped(storage, server);
        if (ServerRestore.IsPending(storage, server))
            throw new IOException("Сначала завершите восстановление сервера. Для проверки перезапустите менеджер.");
        var root = storage.Slot(server);
        var folder = BackupDirectory(storage, server);
        var entries = new List<BackupEntry>();
        var paths = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        long bytes = 0, overhead = 0;
        foreach (var (path, directory) in Storage.Tree(root))
        {
            ct.ThrowIfCancellationRequested();
            if (!directory && JavaLaunchPaths.IsFileAlias(path)) continue;
            var relative = Path.GetRelativePath(root, path).Replace('\\', '/');
            _ = Storage.RelativeParts(relative);
            if (!paths.Add(relative)) throw new IOException($"Повторяющийся путь: {relative}.");
            var entryName = directory ? relative + "/" : relative;
            var size = directory ? 0 : new FileInfo(path).Length;
            bytes = checked(bytes + size);
            overhead = checked(overhead + 128 + 2L * Encoding.UTF8.GetByteCount(entryName));
            entries.Add(new(path, entryName, directory, size, File.GetLastWriteTimeUtc(path)));
            if (bytes > Storage.MaxArchiveBytes || entries.Count > Storage.MaxArchiveEntries)
                throw new IOException("Сборка превышает предел архива: 512 ГиБ или 250 000 элементов.");
        }
        Storage.RequireSpace(folder, checked(bytes + overhead + (deferCompression ? RunningBackupHeadroom : BackupHeadroom)));
        Directory.CreateDirectory(folder);
        var archive = Storage.Within(folder, name);
        var pending = Storage.Within(folder, name + ".part");
        var compression = deferCompression ? CompressionLevel.NoCompression : CompressionLevel.Fastest;
        var meter = new Storage.TransferMeter(progress, bytes, entries.Count(entry => !entry.Directory));
        var buffer = new byte[131072];
        try
        {
            WriteArchive(pending, zip =>
            {
                foreach (var item in entries)
                {
                    ct.ThrowIfCancellationRequested();
                    var entry = zip.CreateEntry(item.Name, compression);
                    var timestamp = item.Written.ToLocalTime();
                    if (timestamp.Year is >= 1980 and <= 2107) entry.LastWriteTime = timestamp;
                    if (item.Directory) continue;
                    Storage.RejectLink(item.Source);
                    using (var input = new FileStream(item.Source, FileMode.Open, FileAccess.Read, FileShare.Read, buffer.Length, FileOptions.SequentialScan))
                    using (var output = entry.Open())
                        Storage.TransferFile(input, output, buffer, item.Size, null, item.Name, meter, ct);
                    if (File.GetLastWriteTimeUtc(item.Source) != item.Written)
                        throw new IOException($"Файл изменился во время копирования: {item.Name}.");
                    meter.FileComplete();
                }
            });
            ct.ThrowIfCancellationRequested();
            File.Move(pending, archive);
        }
        finally { DeleteBackupScratch(pending); }
        meter.Report(force: true);
        LogBackup(storage, $"Создана резервная копия {server.Name}: {Path.GetFileName(archive)}.");
        if (!deferCompression) ApplyBackupRetention(storage, server);
        return archive;
    }

    internal static bool CompactBackup(Storage storage, Server server, string archive, CancellationToken ct,
        IProgress<TransferProgress>? progress = null)
    {
        ct.ThrowIfCancellationRequested();
        var folder = BackupDirectory(storage, server);
        var original = Storage.Within(folder, Path.GetFileName(archive));
        var info = new FileInfo(original);
        var length = info.Length;
        var written = info.LastWriteTimeUtc;
        var created = info.CreationTimeUtc;
        Storage.RequireSpace(folder, checked(length + BackupHeadroom));
        var pending = original + "." + Guid.NewGuid().ToString("N") + ".compact.part";
        try
        {
            using (var source = ZipFile.OpenRead(original))
            {
                var bytes = source.Entries.Sum(entry => entry.Length);
                if (bytes > Storage.MaxArchiveBytes || source.Entries.Count > Storage.MaxArchiveEntries)
                    throw new IOException("Снимок превышает предел архива.");
                var meter = new Storage.TransferMeter(progress, bytes, source.Entries.Count(Storage.IsFileEntry));
                var buffer = new byte[131072];
                WriteArchive(pending, target =>
                {
                    foreach (var entry in source.Entries)
                    {
                        ct.ThrowIfCancellationRequested();
                        var copy = target.CreateEntry(entry.FullName, CompressionLevel.Fastest);
                        copy.LastWriteTime = entry.LastWriteTime;
                        copy.ExternalAttributes = entry.ExternalAttributes;
                        if (!Storage.IsFileEntry(entry)) continue;
                        using (var input = entry.Open())
                        using (var output = copy.Open())
                            Storage.TransferFile(input, output, buffer, entry.Length, entry.Crc32, entry.FullName, meter, ct);
                        meter.FileComplete();
                    }
                });
                meter.Report(force: true);
            }
            ct.ThrowIfCancellationRequested();
            if (new FileInfo(pending).Length >= length) return false;
            info.Refresh();
            if (!info.Exists || info.Length != length || info.LastWriteTimeUtc != written || info.CreationTimeUtc != created)
                throw new IOException("Файл копии изменился во время сжатия.");
            File.SetCreationTimeUtc(pending, created);
            ct.ThrowIfCancellationRequested();
            File.Move(pending, original, overwrite: true);
            LogBackup(storage, $"Сжатие копии {server.Name}: {Path.GetFileName(original)}.");
            return true;
        }
        finally { DeleteBackupScratch(pending); }
    }

    static void WriteArchive(string path, Action<ZipArchive> write)
    {
        using var file = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.None, 131072, FileOptions.SequentialScan);
        using (var zip = new ZipArchive(file, ZipArchiveMode.Create, leaveOpen: true)) write(zip);
        file.Flush(flushToDisk: true);
    }

    internal static void ApplyBackupRetention(Storage storage, Server server)
    {
        if (server.KeepBackups <= 0) return;
        foreach (var old in Backups(storage, server).Skip(server.KeepBackups))
        {
            try { FileSystem.DeleteFile(old, UIOption.OnlyErrorDialogs, RecycleOption.SendToRecycleBin); }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or OperationCanceledException)
            { LogBackup(storage, $"Не удалось перенести старую копию в корзину: {ex.Message}"); }
        }
    }

    static void DeleteBackupScratch(string path)
    {
        try { File.Delete(path); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
    }

    static void LogBackup(Storage storage, string message)
    {
        try { storage.Log(message); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
    }
}
