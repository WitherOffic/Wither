using System.IO;
using System.Globalization;
using System.Text;

namespace WitherServerManager;

internal sealed class ServerRestore
{
    readonly string journal;
    internal string Slot { get; }
    internal string Stage { get; }
    internal string Previous { get; }

    ServerRestore(Storage storage, Server server, string key)
    {
        journal = JournalPath(storage, server);
        Slot = storage.Slot(server);
        Stage = Storage.Within(Path.Combine(storage.Data, "cache"), $"restore-{key}");
        Previous = Storage.Within(Path.Combine(storage.Data, "backups"), $"{server.Id}/before-restore-{key}");
    }

    static string JournalPath(Storage storage, Server server) =>
        Storage.Within(Path.Combine(storage.Data, "config"), $"restore-{server.Id}.journal");

    internal static bool IsPending(Storage storage, Server server) => File.Exists(JournalPath(storage, server));

    internal static ServerRestore Begin(Storage storage, Server server)
    {
        SessionProtocol.RequireStopped(storage, server);
        var key = DateTime.UtcNow.ToString("yyyyMMdd-HHmmss-fff", CultureInfo.InvariantCulture) + $"-{Guid.NewGuid():N}";
        var restore = new ServerRestore(storage, server, key);
        if (!Directory.Exists(restore.Slot)) throw new IOException("Рабочая папка сервера отсутствует.");
        if (File.Exists(restore.journal)) throw new IOException("У сервера уже есть незавершённое восстановление.");
        Directory.CreateDirectory(Path.GetDirectoryName(restore.Previous)!);
        var temporary = restore.journal + "-" + key + ".tmp";
        try
        {
            using (var file = new FileStream(temporary, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                file.Write(Encoding.ASCII.GetBytes(key));
                file.Flush(flushToDisk: true);
            }
            File.Move(temporary, restore.journal);
        }
        finally { File.Delete(temporary); }
        return restore;
    }

    internal static bool Recover(Storage storage, Server server)
    {
        var file = JournalPath(storage, server);
        if (!File.Exists(file)) return false;
        SessionProtocol.RequireStopped(storage, server);
        if (new FileInfo(file).Length != 52)
            throw new IOException($"Повреждён журнал восстановления «{server.Name}». Файлы сохранены. Журнал: {file}");
        var key = File.ReadAllText(file);
        if (!TryReadKey(key, out _))
            throw new IOException($"Повреждён журнал восстановления «{server.Name}». Файлы сохранены. Журнал: {file}");
        var restore = new ServerRestore(storage, server, key);
        var rolledBack = restore.Reconcile();
        storage.Log(rolledBack
            ? $"Незавершённое восстановление «{server.Name}» отменено. Рабочая папка возвращена."
            : $"Проверено незавершённое восстановление «{server.Name}». Рабочая папка доступна.");
        return true;
    }

    internal static bool TryReadKey(string key, out DateTime time)
    {
        time = default;
        return key.Length == 52 && key[19] == '-' && Guid.TryParseExact(key[20..], "N", out _) &&
            DateTime.TryParseExact(key[..19], "yyyyMMdd-HHmmss-fff", CultureInfo.InvariantCulture,
                DateTimeStyles.AssumeUniversal | DateTimeStyles.AdjustToUniversal, out time);
    }

    bool Reconcile()
    {
        bool active = Directory.Exists(Slot);
        bool previous = Directory.Exists(Previous);
        bool staged = Directory.Exists(Stage);
        if ((!active && !previous) || (active && previous && staged))
            throw new IOException($"Состояние восстановления неоднозначно. Файлы сохранены в {Slot}, {Previous} и {Stage}.");

        // The original is authoritative until the completed staging directory has taken its place.
        if (!active) Directory.Move(Previous, Slot);
        if (staged) Directory.Delete(Stage, recursive: true);
        File.Delete(journal);
        return !active;
    }

    internal static string Replace(Storage storage, Server server, Action<string> stageContent, CancellationToken ct)
    {
        var restore = Begin(storage, server);
        try
        {
            stageContent(restore.Stage);
            var root = server.Folder == "." ? restore.Stage : Storage.Within(restore.Stage, server.Folder);
            if (!Directory.Exists(root) || !Storage.Files(root).Any())
                throw new IOException("В копии отсутствуют файлы корневой папки сервера.");
            ct.ThrowIfCancellationRequested();
            Directory.Move(restore.Slot, restore.Previous);
            Directory.Move(restore.Stage, restore.Slot);
        }
        catch (Exception original)
        {
            try { restore.Reconcile(); }
            catch (Exception recovery) when (recovery is IOException or UnauthorizedAccessException)
            {
                throw new IOException("Не удалось завершить восстановление. Журнал сохранён для следующего запуска менеджера. " +
                    recovery.Message, new AggregateException(original, recovery));
            }
            throw;
        }
        restore.Reconcile();
        storage.Log($"Восстановлен сервер {server.Name}. Предыдущее состояние: {restore.Previous}.");
        return restore.Previous;
    }
}
