using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace WitherServerManager;

public sealed record TransferProgress(long Bytes, long TotalBytes, int Files, int TotalFiles)
{
    public int Percent => TotalBytes > 0 ? (int)Math.Clamp(100d * Bytes / TotalBytes, 0, Files < TotalFiles ? 99 : 100)
        : TotalFiles > 0 ? 100 * Files / TotalFiles : 100;
}

public sealed record AutomaticLocalPort(string WorkingFolder, string Host, int Port);

public sealed class Server
{
    public string Id { get; set; } = Guid.NewGuid().ToString("N");
    public string Name { get; set; } = "";
    public string Folder { get; set; } = ".";
    public int Java { get; set; }
    public int MinRam { get; set; }
    public int MaxRam { get; set; }
    public int Threads { get; set; }
    public string Jvm { get; set; } = "";
    public string Arguments { get; set; } = "";
    public string Entry { get; set; } = "";
    public string CustomJavaArguments { get; set; } = "";
    public string ScriptApproval { get; set; } = "";
    public bool EulaApproved { get; set; }
    public string NetworkApproval { get; set; } = "";
    public AutomaticLocalPort? AutomaticPort { get; set; }
    public int LastSpawnProtectionRadius { get; set; }
    public bool AutoStart { get; set; }
    public bool RestartOnCrash { get; set; }
    public int CrashDelay { get; set; } = 30;
    public int BackupHours { get; set; }
    public int KeepBackups { get; set; }
    public int RestartHours { get; set; }
    public DateTimeOffset? LastBackup { get; set; }
    public DateTimeOffset? BackupScheduleSince { get; set; }
}

public sealed partial class Storage
{
    static readonly JsonSerializerOptions Json = new() { WriteIndented = true };
    readonly object logLock = new();
    public string Home { get; }
    public string Data => Path.Combine(Home, "data");
    public List<Server> Servers { get; }
    string Catalogue => Path.Combine(Data, "config", "servers.json");

    public Storage(string home)
    {
        Home = Path.GetFullPath(home);
        foreach (var folder in new[] { "config", "logs", "runtimes", "servers", "backups", "cache" })
            Directory.CreateDirectory(Path.Combine(Data, folder));
        Servers = File.Exists(Catalogue)
            ? JsonSerializer.Deserialize<List<Server>>(File.ReadAllText(Catalogue)) ?? []
            : [];
    }

    public string Slot(Server server) => Within(Path.Combine(Data, "servers"), server.Id);
    public string Root(Server server) => server.Folder == "." ? Slot(server) : Within(Slot(server), server.Folder);
    public void Save() => ReplaceText(Catalogue, JsonSerializer.Serialize(Servers, Json));

    internal string RemoveServer(Server server)
    {
        var index = Servers.IndexOf(server);
        if (index < 0) throw new IOException("Сервер уже удалён из каталога.");
        SessionProtocol.RequireStopped(this, server);
        if (ServerRestore.IsPending(this, server) || BackupRecovery.Read(this, server) is not null)
            throw new IOException("Дождитесь окончания резервного копирования или восстановления.");

        var source = Slot(server);
        var destination = Within(Data, Path.Combine("removed-servers", $"{DateTime.UtcNow:yyyyMMdd-HHmmss}-{server.Id}"));
        Directory.CreateDirectory(Path.GetDirectoryName(destination)!);
        bool moved = Directory.Exists(source);
        if (moved) Directory.Move(source, destination);
        Servers.RemoveAt(index);
        try { Save(); }
        catch
        {
            Servers.Insert(index, server);
            if (moved) Directory.Move(destination, source);
            throw;
        }
        return moved ? destination : "";
    }

    public string ServerLog(Server server) => Within(Path.Combine(Data, "logs"), server.Id + ".log");

    public void Log(string message)
    {
        lock (logLock)
            File.AppendAllText(Path.Combine(Data, "logs", "manager.log"), $"[{DateTimeOffset.Now:O}] {message}{Environment.NewLine}");
    }

    public static void ReplaceText(string path, string value, System.Text.Encoding? encoding = null) =>
        ReplaceFile(path, file =>
        {
            using var writer = new StreamWriter(file, encoding ?? new System.Text.UTF8Encoding(false), leaveOpen: true);
            writer.Write(value);
        });

    internal static void ReplaceBytes(string path, byte[] bytes) => ReplaceFile(path, file => file.Write(bytes));

    static void ReplaceFile(string path, Action<FileStream> write)
    {
        var temp = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            using (var file = new FileStream(temp, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                write(file);
                file.Flush(flushToDisk: true);
            }
            File.Move(temp, path, overwrite: true);
        }
        finally
        {
            File.Delete(temp);
        }
    }

    public static string Within(string root, string relative)
    {
        var parts = RelativeParts(relative);
        var path = Path.GetFullPath(root);
        RejectLink(path);
        foreach (var part in parts)
        {
            path = Path.Combine(path, part);
            RejectLink(path);
        }
        return path;
    }

    internal static string[] RelativeParts(string relative)
    {
        if (Path.IsPathRooted(relative)) throw new IOException($"Абсолютный путь: {relative}");
        var parts = relative.Split(['/', '\\'], StringSplitOptions.RemoveEmptyEntries);
        if (parts.Length is 0 or > 128 || parts.Any(part => part is "." or ".." || part.EndsWith('.') || part.EndsWith(' ')
            || part.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0
            || Regex.IsMatch(part.Split('.')[0].TrimEnd(), @"^(?:CON|PRN|AUX|NUL|CONIN\$|CONOUT\$|(?:COM|LPT)[1-9¹²³])$", RegexOptions.IgnoreCase)))
            throw new IOException($"Недопустимый путь: {relative}");
        return parts;
    }

    public static void RejectLink(string path)
    {
        if (Path.Exists(path) && File.GetAttributes(path).HasFlag(FileAttributes.ReparsePoint))
            throw new IOException($"Символические ссылки и точки повторного анализа запрещены: {path}");
    }

    public static IEnumerable<string> Files(string root) => Tree(root).Where(item => !item.Directory).Select(item => item.Path);

    public static IEnumerable<(string Path, bool Directory)> Tree(string root)
    {
        RejectLink(root);
        var pending = new Stack<string>();
        pending.Push(root);
        while (pending.TryPop(out var folder))
        {
            foreach (var item in Directory.EnumerateFileSystemEntries(folder))
            {
                RejectLink(item);
                bool dir = Directory.Exists(item);
                yield return (item, dir);
                if (dir) pending.Push(item);
            }
        }
    }

    public static void RequireSpace(string path, long bytes)
    {
        var drive = new DriveInfo(Path.GetPathRoot(Path.GetFullPath(path))!);
        if (drive.AvailableFreeSpace < bytes)
            throw new IOException($"На диске {drive.Name} нужно свободное место: {bytes / 1048576:N0} МиБ.");
    }

    public static void CopyTree(string from, string to, CancellationToken ct = default, IProgress<TransferProgress>? progress = null,
        Func<string, bool>? include = null)
    {
        ct.ThrowIfCancellationRequested();
        RejectLink(from);
        var tree = new List<(string Path, bool Directory, long Size)>();
        foreach (var (path, directory) in Tree(from))
        {
            ct.ThrowIfCancellationRequested();
            if (include is not null && !include(Path.GetRelativePath(from, path))) continue;
            tree.Add((path, directory, directory ? 0 : new FileInfo(path).Length));
        }
        long bytes = tree.Sum(item => item.Size);
        RequireSpace(to, checked(bytes + 64L * 1048576));
        var transfer = new TransferMeter(progress, bytes, tree.Count(item => !item.Directory));
        var buffer = new byte[131072];
        Directory.CreateDirectory(to);
        foreach (var (path, directory, size) in tree)
        {
            ct.ThrowIfCancellationRequested();
            var dest = Within(to, Path.GetRelativePath(from, path));
            if (directory) { Directory.CreateDirectory(dest); continue; }
            Directory.CreateDirectory(Path.GetDirectoryName(dest)!);
            RejectLink(path);
            using (var input = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read, buffer.Length, FileOptions.SequentialScan))
            using (var output = new FileStream(dest, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                TransferFile(input, output, buffer, size, null, Path.GetFileName(path), transfer, ct);
            File.SetLastWriteTimeUtc(dest, File.GetLastWriteTimeUtc(path));
            transfer.FileComplete();
        }
        transfer.Report(force: true);
    }

    internal const int MaxArchiveEntries = 250_000;
    internal const long MaxArchiveBytes = 512L * 1024 * 1024 * 1024;

    public static void Extract(string source, string target, CancellationToken ct = default, IProgress<TransferProgress>? progress = null)
    {
        ct.ThrowIfCancellationRequested();
        if (TarSuffix(source) is { } suffix)
        {
            ExtractTar(source, target, suffix, ct, progress);
            return;
        }
        using var zip = ZipFile.OpenRead(source);
        if (zip.Entries.Count > MaxArchiveEntries) throw new IOException("В архиве слишком много файлов.");
        long bytes = zip.Entries.Sum(file => file.Length);
        RequireSpace(target, checked(bytes + 64L * 1048576));
        if (bytes > MaxArchiveBytes) throw new IOException("Распакованный архив превышает 512 ГиБ.");
        var entries = new List<(ZipArchiveEntry Entry, string Path)>();
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var entry in zip.Entries)
        {
            ct.ThrowIfCancellationRequested();
            if (((entry.ExternalAttributes >> 16) & 0xF000) == 0xA000
                || (entry.ExternalAttributes & (int)FileAttributes.ReparsePoint) != 0)
                throw new IOException($"В архиве есть ссылка: {entry.FullName}");
            var path = Within(target, entry.FullName);
            if (!seen.Add(path)) throw new IOException($"Повторяющийся путь в архиве: {entry.FullName}");
            entries.Add((entry, path));
        }
        Directory.CreateDirectory(target);
        var transfer = new TransferMeter(progress, bytes, entries.Count(item => IsFileEntry(item.Entry)));
        var buffer = new byte[131072];
        foreach (var (entry, path) in entries)
        {
            ct.ThrowIfCancellationRequested();
            if (!IsFileEntry(entry))
            {
                Directory.CreateDirectory(path);
                continue;
            }
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            using (var input = entry.Open())
            using (var output = new FileStream(path, FileMode.CreateNew))
                TransferFile(input, output, buffer, entry.Length, entry.Crc32, entry.FullName, transfer, ct);
            File.SetLastWriteTime(path, entry.LastWriteTime.LocalDateTime);
            transfer.FileComplete();
        }
        transfer.Report(force: true);
    }

    internal static bool IsFileEntry(ZipArchiveEntry entry) => entry.Name.Length != 0 && !entry.FullName.EndsWith('\\');

    internal static void TransferFile(Stream input, Stream output, byte[] buffer, long expected, uint? expectedCrc, string name,
        TransferMeter transfer, CancellationToken ct)
    {
        long length = 0;
        uint crc = uint.MaxValue;
        while (true)
        {
            ct.ThrowIfCancellationRequested();
            int count = input.Read(buffer);
            if (count == 0) break;
            length += count;
            if (length > expected) throw new IOException($"Некорректный размер файла: {name}");
            if (expectedCrc.HasValue)
                for (var index = 0; index < count; index++)
                    crc = CrcTable[(byte)(crc ^ buffer[index])] ^ (crc >> 8);
            output.Write(buffer, 0, count);
            transfer.Advance(count);
        }
        if (length != expected || expectedCrc.HasValue && ~crc != expectedCrc.Value)
            throw new IOException($"Содержимое файла не совпадает с ожидаемым: {name}");
    }

    internal sealed class TransferMeter(IProgress<TransferProgress>? sink, long totalBytes, int totalFiles)
    {
        long bytes, lastUpdate;
        int files;

        public void Advance(int count) { bytes += count; Report(); }
        public void FileComplete() { files++; Report(); }

        public void Report(bool force = false, bool complete = false)
        {
            if (sink is null) return;
            long now = Stopwatch.GetTimestamp();
            if (!force && lastUpdate != 0 && Stopwatch.GetElapsedTime(lastUpdate, now).TotalMilliseconds < 150) return;
            lastUpdate = now;
            sink.Report(new(bytes, complete && totalBytes < 0 ? bytes : totalBytes, files, complete && totalFiles < 0 ? files : totalFiles));
        }
    }

    static readonly uint[] CrcTable = Enumerable.Range(0, 256).Select(index =>
    {
        uint value = (uint)index;
        for (var shift = 0; shift < 8; shift++)
            value = (value >> 1) ^ ((value & 1) != 0 ? 0xedb88320u : 0);
        return value;
    }).ToArray();
}
