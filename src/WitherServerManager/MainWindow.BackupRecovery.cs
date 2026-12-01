using System.IO;
using System.Text.Json;

namespace WitherServerManager;

public partial class MainWindow
{
    readonly Dictionary<ServerView, BackupRecovery> interruptedBackups = [];

    bool TrackInterruptedBackup(ServerView item)
    {
        try
        {
            if (BackupRecovery.Read(storage, item.Model) is not { } pending) return false;
            interruptedBackups.Add(item, pending);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException)
        {
            Report(ex, $"Восстановление копирования «{item.Name}»");
        }
        return true;
    }

    BackupRecoveryAction? InterruptedBackupAction(ServerView item, BackupRecovery pending)
    {
        try
        {
            var action = pending.Decide(storage, item.Model, item.Session.BackupStopStatus);
            if (action == BackupRecoveryAction.Wait || action == BackupRecoveryAction.Resume && item.Session.Running) return null;
            return action;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException)
        {
            interruptedBackups.Remove(item);
            Report(ex, $"Восстановление копирования «{item.Name}»");
            return null;
        }
    }

    async Task RecoverInterruptedBackupAsync(ServerView item, BackupRecovery pending, BackupRecoveryAction action)
    {
        interruptedBackups.Remove(item);
        try
        {
            var archive = pending.ArchivePath(storage, item.Model);
            var snapshot = File.Exists(archive);
            if (action == BackupRecoveryAction.Resume)
            {
                view.Message = $"Возобновление работы «{item.Name}» после прерванного копирования…";
                if (!await LaunchAsync(item, interactive: false, CancellationToken.None))
                    throw new IOException(item.Session.LastError.Length > 0 ? item.Session.LastError : "Проверьте журнал сервера.");
            }
            if (snapshot)
            {
                DateTimeOffset written = File.GetCreationTimeUtc(archive);
                if (item.Model.LastBackup is null || item.Model.LastBackup < written)
                {
                    item.Model.LastBackup = written;
                    storage.Save();
                }
            }
            pending.Clear(storage, item.Model);
            if (action == BackupRecoveryAction.Unverified)
            {
                item.PreparationIssue = new(ServerIssueKind.Logs, "Состояние сервера после прерванного копирования не подтверждено. Проверьте журнал перед запуском.");
                view.Message = $"«{item.Name}» · {item.PreparationIssue.Message}";
            }
            else if (action == BackupRecoveryAction.Resume)
                view.Message = snapshot ? $"Снимок «{item.Name}» сохранён. Сервер запущен." : $"Копирование «{item.Name}» прервано. Сервер запущен.";
            else if (snapshot)
                view.Message = $"Снимок «{item.Name}» сохранён.";
            else if (action == BackupRecoveryAction.Abandon)
                view.Message = $"Копирование «{item.Name}» прервано до записи снимка.";
            else
                view.Message = $"Проверено прерванное копирование «{item.Name}».";
            if (snapshot) RefreshBackupList(item);
            storage.Log(view.Message);
        }
        catch (Exception ex)
        {
            Report(ex, $"Восстановление копирования «{item.Name}»");
        }
    }
}
