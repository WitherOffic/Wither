using System.IO;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace WitherServerManager;

public sealed partial class Storage
{
    readonly object importCommit = new();
    string CacheRoot => Path.Combine(Data, "cache");
    string ImportJournals => Path.Combine(Data, "config", "imports");
    sealed record PendingImport(Server Server, string Stage, bool Ready);

    public Task<Server> ImportAsync(string source, string? name = null,
        CancellationToken ct = default, IProgress<TransferProgress>? progress = null,
        Func<Server, string, CancellationToken, Task>? configure = null)
    {
        var path = Path.GetFullPath(source);
        bool directory = Directory.Exists(path);
        var server = NewServer(name ?? (directory
            ? Path.GetFileName(Path.TrimEndingDirectorySeparator(path))
            : TarSuffix(path) is { } suffix ? Path.GetFileName(path)[..^suffix.Length] : Path.GetFileNameWithoutExtension(path)));
        return ImportPreparedAsync(server, $"import-{server.Id}", stage =>
        {
            if (!directory)
            {
                Extract(path, stage, ct, progress);
                return;
            }
            var prefix = Path.TrimEndingDirectorySeparator(path) + Path.DirectorySeparatorChar;
            if (stage.StartsWith(prefix, StringComparison.OrdinalIgnoreCase))
                throw new IOException("Нельзя импортировать папку, содержащую каталог данных менеджера.");
            CopyTree(path, stage, ct, progress);
        }, ct, configure: configure);
    }

    internal Task<Server> AdoptInstallationAsync(string path, string name, CancellationToken ct, LaunchHeap? heap = null,
        Func<Server, string, CancellationToken, Task>? configure = null)
    {
        var absolute = Path.GetFullPath(path);
        var stage = Path.GetFileName(absolute);
        if (!string.Equals(Path.GetDirectoryName(absolute), CacheRoot, StringComparison.OrdinalIgnoreCase) ||
            !Regex.IsMatch(stage, "^install-[a-f0-9]{32}$"))
            throw new IOException("Папка установки должна находиться в каталоге кэша менеджера.");
        var server = NewServer(name);
        server.MinRam = heap?.Min ?? 0;
        server.MaxRam = heap?.Max ?? 0;
        return ImportPreparedAsync(server, stage, VerifyPreparedTree, ct, knownRoot: true, configure: configure);

        void VerifyPreparedTree(string folder)
        {
            // Installation outputs still pass the reparse-point checks used for external imports.
            foreach (var _ in Tree(folder)) ct.ThrowIfCancellationRequested();
        }
    }

    static Server NewServer(string name) => new() { Name = string.IsNullOrWhiteSpace(name) ? "Minecraft" : name };

    async Task<Server> ImportPreparedAsync(Server server, string stageName, Action<string> prepare, CancellationToken ct, bool knownRoot = false,
        Func<Server, string, CancellationToken, Task>? configure = null)
    {
        var stage = CheckedStage(stageName);
        Directory.CreateDirectory(ImportJournals);
        var journal = JournalFor(server.Id);
        var pending = new PendingImport(server, stageName, false);
        bool ready = false;
        try
        {
            WriteJournal(journal, pending);
            server.Folder = await Task.Run(() =>
            {
                prepare(stage);
                ct.ThrowIfCancellationRequested();
                return knownRoot ? "." : Path.GetRelativePath(stage, PackInspector.FindRoot(stage, ct));
            }, ct);
            if (configure is not null)
            {
                ct.ThrowIfCancellationRequested();
                await configure(server, server.Folder == "." ? stage : Within(stage, server.Folder), ct);
            }
            lock (importCommit)
            {
                ct.ThrowIfCancellationRequested();
                pending = pending with { Ready = true };
                WriteJournal(journal, pending);
                ready = true;
                return CommitImport(pending, journal);
            }
        }
        finally
        {
            if (!ready)
            {
                if (Directory.Exists(stage)) Directory.Delete(stage, recursive: true);
                File.Delete(journal);
            }
        }
    }

    internal (int Recovered, string[] Errors) RecoverImports()
    {
        if (!Directory.Exists(ImportJournals)) return (0, []);
        var errors = new List<string>();
        int recovered = 0;
        lock (importCommit)
        {
            foreach (var journal in Directory.EnumerateFiles(ImportJournals, "*.json"))
            {
                try
                {
                    Storage.RejectLink(journal);
                    if (new FileInfo(journal).Length > 128 * 1024) throw new IOException("Журнал импорта слишком велик.");
                    var pending = JsonSerializer.Deserialize<PendingImport>(File.ReadAllText(journal), Json)
                        ?? throw new IOException("Журнал импорта пуст.");
                    if (pending.Server is null || string.IsNullOrWhiteSpace(pending.Server.Folder) ||
                        !string.Equals(journal, JournalFor(pending.Server.Id), StringComparison.OrdinalIgnoreCase))
                        throw new IOException("Журнал импорта содержит другой идентификатор сервера.");
                    var stage = CheckedStage(pending.Stage);
                    if (pending.Stage.StartsWith("import-", StringComparison.Ordinal) && pending.Stage != "import-" + pending.Server.Id)
                        throw new IOException("Журнал ссылается на временную папку другого импорта.");
                    var slot = Slot(pending.Server);
                    if (pending.Ready)
                    {
                        CommitImport(pending, journal);
                        recovered++;
                    }
                    else
                    {
                        if (Path.Exists(slot) || Servers.Any(server => server.Id == pending.Server.Id))
                            throw new IOException("У незавершённого импорта уже есть рабочая папка или запись в каталоге. Проверьте журнал вручную.");
                        if (Directory.Exists(stage)) Directory.Delete(stage, recursive: true);
                        File.Delete(journal);
                    }
                }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException)
                {
                    errors.Add($"{Path.GetFileName(journal)} · {ex.Message}");
                }
            }
        }
        return (recovered, errors.ToArray());
    }

    Server CommitImport(PendingImport pending, string journal)
    {
        var server = pending.Server;
        var stage = CheckedStage(pending.Stage);
        var slot = Slot(server);
        var existing = Servers.FirstOrDefault(item => string.Equals(item.Id, server.Id, StringComparison.OrdinalIgnoreCase));
        if (Directory.Exists(stage))
        {
            if (Path.Exists(slot) || existing is not null)
                throw new IOException("Найдены две папки импортированного сервера или запись без завершённого переноса.");
            var stagedRoot = server.Folder == "." ? stage : Within(stage, server.Folder);
            if (!Directory.Exists(stagedRoot)) throw new IOException("Корневая папка импорта отсутствует.");
            Directory.Move(stage, slot);
        }
        var root = Root(existing ?? server);
        if (!Directory.Exists(root)) throw new IOException("Рабочая папка импортированного сервера отсутствует.");
        if (existing is null)
        {
            Servers.Add(server);
            try { Save(); }
            catch
            {
                Servers.Remove(server);
                throw;
            }
        }
        File.Delete(journal);
        try { Log($"Импортирован сервер {server.Name} ({server.Id})."); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
        return existing ?? server;
    }

    string JournalFor(string id) => Guid.TryParseExact(id, "N", out _) ? Within(ImportJournals, id + ".json")
        : throw new IOException("Некорректный идентификатор импорта.");

    string CheckedStage(string name)
    {
        if (string.IsNullOrEmpty(name) || !Regex.IsMatch(name, "^(?:import|install)-[a-f0-9]{32}$"))
            throw new IOException("Некорректный путь к временным файлам импорта.");
        return Within(CacheRoot, name);
    }

    static void WriteJournal(string path, PendingImport pending) => ReplaceText(path, JsonSerializer.Serialize(pending, Json));
}
