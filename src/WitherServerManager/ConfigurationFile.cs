using System.IO;
using System.Text;

namespace WitherServerManager;

internal sealed record ConfigurationRevision(string Stamp, DateTime Written, long Size)
{
    public override string ToString() => $"{Written.ToLocalTime():dd.MM.yyyy HH:mm:ss} · {Size / 1024d:N1} КиБ";
}

internal sealed class ConfigurationFile
{
    const int MaxBytes = 1024 * 1024;
    static readonly UTF8Encoding Utf8 = new(false, true);
    static readonly Encoding Legacy = Encoding.GetEncoding(28591, EncoderFallback.ExceptionFallback, DecoderFallback.ExceptionFallback);
    static readonly Encoding[] EncodingsWithBom =
    [
        new UTF32Encoding(false, true, true), new UTF32Encoding(true, true, true),
        new UTF8Encoding(true, true), new UnicodeEncoding(false, true, true), new UnicodeEncoding(true, true, true)
    ];
    static readonly HashSet<string> Extensions = new(StringComparer.OrdinalIgnoreCase)
    { ".properties", ".cfg", ".conf", ".toml", ".json", ".json5", ".yaml", ".yml", ".txt", ".xml", ".snbt", ".js", ".zs" };

    readonly byte[]? original;
    readonly Encoding encoding;
    internal string Text { get; }
    internal bool Exists => original is not null;

    ConfigurationFile(byte[]? bytes)
    {
        original = bytes;
        var bom = EncodingsWithBom.FirstOrDefault(candidate => bytes.AsSpan().StartsWith(candidate.Preamble));
        encoding = bom ?? Utf8;
        try { Text = encoding.GetString(bytes.AsSpan(encoding.Preamble.Length)); }
        catch (DecoderFallbackException) when (bom is null)
        {
            encoding = Legacy;
            Text = encoding.GetString(bytes.AsSpan());
        }
    }

    internal static bool Editable(string path) => Extensions.Contains(Path.GetExtension(path)) &&
        !Path.GetFileName(path).Equals("eula.txt", StringComparison.OrdinalIgnoreCase) &&
        !Path.GetFileName(path).Equals(Installer.RecipeFile, StringComparison.OrdinalIgnoreCase);

    internal static string[] List(Storage storage, Server server, string working)
    {
        var root = storage.Root(server);
        if (!string.Equals(root, working, StringComparison.OrdinalIgnoreCase))
            working = Storage.Within(root, Path.GetRelativePath(root, working));
        var files = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var folder in new[] { root, working }.Distinct(StringComparer.OrdinalIgnoreCase))
        {
            if (!Directory.Exists(folder)) continue;
            foreach (var file in Directory.EnumerateFiles(folder).Where(Editable)) Add(file);
            foreach (var name in new[] { "config", "defaultconfigs", "kubejs", "scripts", "plugins" })
                AddFolder(Storage.Within(folder, name));

            var world = ServerFiles.Get(folder, "level-name", "world");
            string worldConfig;
            try { worldConfig = Storage.Within(folder, Path.Combine(world, "serverconfig")); }
            catch (IOException) { continue; }
            AddFolder(worldConfig);
        }

        foreach (var (copy, _, _) in HistoryFolders(storage, server))
            foreach (var file in Storage.Files(copy).Where(Editable))
            {
                var relative = Path.GetRelativePath(copy, file);
                if (new FileInfo(file).Length <= MaxBytes) files.Add(relative);
            }
        return files.Order(StringComparer.OrdinalIgnoreCase).ToArray();

        void Add(string file) => files.Add(Path.GetRelativePath(root, file));
        void AddFolder(string folder)
        {
            if (Directory.Exists(folder)) foreach (var file in Storage.Files(folder).Where(Editable)) Add(file);
        }
    }

    static string ChangesRoot(Storage storage, Server server) =>
        Storage.Within(Path.Combine(storage.Data, "backups"), $"{server.Id}/changes");

    static IEnumerable<(string Folder, string Stamp, DateTime Written)> HistoryFolders(Storage storage, Server server)
    {
        var changes = ChangesRoot(storage, server);
        if (!Directory.Exists(changes)) yield break;
        foreach (var folder in Directory.EnumerateDirectories(changes))
        {
            var stamp = Path.GetFileName(folder);
            if (!ServerRestore.TryReadKey(stamp, out var written) || (File.GetAttributes(folder) & FileAttributes.ReparsePoint) != 0) continue;
            yield return (folder, stamp, written);
        }
    }

    internal static ConfigurationRevision[] History(Storage storage, Server server, string relative)
    {
        _ = Target(storage, server, relative);
        var result = new List<ConfigurationRevision>();
        foreach (var (folder, stamp, written) in HistoryFolders(storage, server))
        {
            var copy = new FileInfo(Storage.Within(folder, relative));
            if (copy.Exists && copy.Length <= MaxBytes) result.Add(new(stamp, written, copy.Length));
        }
        return result.OrderByDescending(entry => entry.Written).ThenByDescending(entry => entry.Stamp, StringComparer.Ordinal).ToArray();
    }

    internal static ConfigurationFile Open(Storage storage, Server server, string relative) => new(ReadBytes(Target(storage, server, relative)));
    internal static ConfigurationFile OpenRevision(Storage storage, Server server, string relative, ConfigurationRevision revision) =>
        new(ReadBytes(RevisionPath(storage, server, relative, revision)) ?? throw new IOException("Копия файла недоступна."));

    static string RevisionPath(Storage storage, Server server, string relative, ConfigurationRevision revision)
    {
        _ = Target(storage, server, relative);
        if (!ServerRestore.TryReadKey(revision.Stamp, out _)) throw new IOException("Некорректная версия файла.");
        return Storage.Within(ChangesRoot(storage, server), Path.Combine(revision.Stamp, relative));
    }

    internal void Save(Storage storage, Server server, string relative, string text)
    {
        if (!Exists) throw new IOException("Выберите копию, чтобы вернуть отсутствующий файл.");
        var length = encoding.GetByteCount(text) + encoding.Preamble.Length;
        if (length > MaxBytes) throw new IOException("Файл больше 1 МиБ.");
        Validate(relative, text);
        var bytes = new byte[length];
        encoding.Preamble.CopyTo(bytes);
        encoding.GetBytes(text.AsSpan(), bytes.AsSpan(encoding.Preamble.Length));
        Replace(storage, server, relative, bytes);
    }

    internal void Restore(Storage storage, Server server, string relative, ConfigurationRevision revision, ConfigurationFile preview)
    {
        var source = RevisionPath(storage, server, relative, revision);
        if (preview.original is not { } bytes || !Matches(bytes, ReadBytes(source)))
            throw new IOException("Копия изменилась. Откройте историю снова.");
        Replace(storage, server, relative, bytes);
    }

    void Replace(Storage storage, Server server, string relative, byte[] bytes)
    {
        RequireStopped(storage, server);
        var target = Target(storage, server, relative);
        if (!Matches(original, ReadBytes(target))) throw new IOException("Файл изменён другой программой. Откройте его заново.");
        if (Matches(original, bytes)) return;
        ServerFiles.Snapshot(storage, server, relative);
        RequireStopped(storage, server);
        if (!Matches(original, ReadBytes(target))) throw new IOException("Файл изменился во время сохранения. Откройте его заново.");
        Directory.CreateDirectory(Path.GetDirectoryName(target)!);
        Storage.ReplaceBytes(target, bytes);
    }

    static void Validate(string relative, string text)
    {
        if (Path.GetFileName(relative).Equals("server.properties", StringComparison.OrdinalIgnoreCase) &&
            JavaProperties.ParseText(text).Get("server-port") is { } value && (!int.TryParse(value.Trim(), out int port) || port is < 1 or > 65535))
            throw new IOException("Для server-port нужно число от 1 до 65535.");
    }

    static string Target(Storage storage, Server server, string relative) => Editable(relative)
        ? Storage.Within(storage.Root(server), relative) : throw new IOException("Файл недоступен в редакторе конфигураций.");

    static void RequireStopped(Storage storage, Server server)
    {
        SessionProtocol.RequireStopped(storage, server);
        if (ServerRestore.IsPending(storage, server)) throw new IOException("Сначала завершите восстановление сервера.");
    }

    static bool Matches(byte[]? before, byte[]? after) => before is null || after is null ? before == after : before.AsSpan().SequenceEqual(after);

    static byte[]? ReadBytes(string path)
    {
        try
        {
            using var file = File.OpenRead(path);
            if (file.Length > MaxBytes) throw new IOException("Файл больше 1 МиБ. Откройте его из папки сервера.");
            var bytes = new byte[(int)file.Length];
            file.ReadExactly(bytes);
            return bytes;
        }
        catch (Exception ex) when (ex is FileNotFoundException or DirectoryNotFoundException) { return null; }
    }
}
