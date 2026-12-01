using System.IO;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace WitherServerManager;

internal enum BackupRecoveryAction { Wait, Abandon, Resume, Superseded, Unverified }

internal sealed record BackupRecovery(string Operation, string Session, string Installation, string Archive)
{
    static string JournalPath(Storage storage, Server server)
    {
        if (!Guid.TryParseExact(server.Id, "N", out _)) throw new IOException("Некорректный идентификатор сервера.");
        return Storage.Within(Path.Combine(storage.Data, "config"), $"backups/{server.Id}.json");
    }

    internal static BackupRecovery Begin(Storage storage, Server server)
    {
        var path = JournalPath(storage, server);
        if (File.Exists(path)) throw new IOException("Сначала проверьте прерванное копирование при повторном открытии менеджера.");
        var record = SessionProtocol.ReadRecord(storage, server);
        var installation = SessionProtocol.Installation(storage);
        if (record is not { Exit: null, Child: not null } || record.Installation != installation ||
            !SessionProtocol.IsActive(storage, server, record))
            throw new IOException("Активная сессия сервера изменилась. Повторите создание копии.");
        var job = new BackupRecovery(Guid.NewGuid().ToString("N"), record.Key, installation, ServerFiles.NewBackupName());
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        Storage.ReplaceText(path, JsonSerializer.Serialize(job));
        return job;
    }

    internal static BackupRecovery? Read(Storage storage, Server server)
    {
        var path = JournalPath(storage, server);
        if (!File.Exists(path)) return null;
        using var file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
        if (file.Length > 8192) throw new IOException("Слишком большой журнал резервного копирования.");
        var job = JsonSerializer.Deserialize<BackupRecovery>(file);
        if (job is null || !Guid.TryParseExact(job.Operation, "N", out _) || !Guid.TryParseExact(job.Session, "N", out _) ||
            job.Installation is not { Length: 64 } || job.Archive is null || !ServerFiles.ValidBackupName(job.Archive))
            throw new IOException("Повреждён журнал резервного копирования.");
        return job;
    }

    internal bool CanResume(ServerExit? exit) => exit is { Code: 0, Requested: true, SavingFailed: false } && exit.BackupOperation == Operation;

    internal BackupRecoveryAction Decide(Storage storage, Server server, BackupStopStatus? observed)
    {
        var record = SessionProtocol.ReadRecord(storage, server);
        if (Installation != SessionProtocol.Installation(storage) || record?.Installation != Installation)
            return BackupRecoveryAction.Unverified;
        if (record.Key != Session) return BackupRecoveryAction.Superseded;
        if (record.Exit is { } exit)
        {
            if (CanResume(exit)) return BackupRecoveryAction.Resume;
            return exit is { ManagerClosed: true, Code: 0, Saved: true, SavingFailed: false }
                ? BackupRecoveryAction.Abandon : BackupRecoveryAction.Unverified;
        }
        if (!SessionProtocol.IsActive(storage, server, record)) return BackupRecoveryAction.Unverified;
        if (record.Manager is { } manager && !manager.IsAlive()) return BackupRecoveryAction.Wait;
        // The status reply uses the same sequential pipe as the stop request. A new client's reply observes any earlier accepted stop.
        return observed?.Session != Session || observed.Operation == Operation ? BackupRecoveryAction.Wait : BackupRecoveryAction.Abandon;
    }

    internal string ArchivePath(Storage storage, Server server) => Storage.Within(ServerFiles.BackupDirectory(storage, server), Archive);

    internal void Clear(Storage storage, Server server)
    {
        if (Read(storage, server) != this) return;
        var scratch = Storage.Within(ServerFiles.BackupDirectory(storage, server), Archive + ".part");
        if (File.Exists(scratch)) File.Delete(scratch);
        File.Delete(JournalPath(storage, server));
    }
}
