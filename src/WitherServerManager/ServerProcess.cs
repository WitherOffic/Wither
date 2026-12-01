using System.Diagnostics;
using System.IO;
using System.Net.Http;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace WitherServerManager;

public sealed record Metrics(double Cpu, long Ram, TimeSpan Uptime, double? Tps = null);
public sealed record ServerExit(int Code, bool Requested, bool WasReady, bool Saved, ServerIssue? Issue = null,
    bool SavingFailed = false, string? BackupOperation = null, int JavaVersion = 0, bool JavaRetry = false,
    AutomaticLocalPort? AutomaticPort = null, bool PortRetry = false, bool ManagerClosed = false);

public sealed class ServerProcess
{
    internal const long StartupReserve = 512L * 1048576;
    const int BatchReviewLimit = 512 * 1024;
    readonly Storage storage;
    readonly Server server;
    readonly HostedSession? hosted;
    readonly object sync = new();
    readonly Queue<string> lines = new();
    readonly ModDependencyDiagnostics modDiagnostics = new();
    readonly HashSet<string> players = new(StringComparer.OrdinalIgnoreCase);
    readonly SemaphoreSlim input = new(1, 1);
    Process? process;
    Process? metricProcess;
    Task<ServerExit>? completion;
    bool requested, ready, saved, savingFailed, managerClosed;
    string? backupOperation;
    DateTimeOffset? started;
    long lastStamp;
    TimeSpan lastCpu;
    int lineCharacters;
    long consoleRevision;
    ServerIssue? issue;
    ProcessIdentity? identity;
    NetworkObservation? network;
    IdleTickState tickPause;
    GameTickMeter? tickMeter;
    LaunchHeap? launchHeap;
    public bool Running { get { if (hosted is not null) return hosted.Running; lock (sync) return process is not null; } }
    public bool Ready { get { if (hosted is not null) return hosted.Ready; lock (sync) return ready; } }
    public DateTimeOffset? Started { get { if (hosted is not null) return hosted.Started; lock (sync) return started; } }
    public string LastError => hosted?.LastError ?? Issue?.Message ?? "";
    internal ServerIssue? Issue
    {
        get { if (hosted is not null) return hosted.Issue; lock (sync) return issue; }
    }
    public Task<ServerExit>? Completion { get { if (hosted is not null) return hosted.Completion; lock (sync) return completion; } }
    public string[] Console { get { if (hosted is not null) return hosted.Console; lock (sync) return [.. lines]; } }
    internal ConsoleFrame ConsoleView()
    {
        if (hosted is not null) return hosted.ConsoleView();
        lock (sync) return new("local", consoleRevision, [.. lines]);
    }
    public string[] Players { get { if (hosted is not null) return hosted.Players; lock (sync) return players.Order(StringComparer.OrdinalIgnoreCase).ToArray(); } }
    public event Action<ServerExit>? Exited;

    public ServerProcess(Storage storage, Server server) : this(storage, server, supervised: false) { }

    internal ServerProcess(Storage storage, Server server, bool supervised)
    {
        this.storage = storage;
        this.server = server;
        if (!supervised) return;
        hosted = new HostedSession(storage, server);
        hosted.Exited += result => Exited?.Invoke(result);
    }

    internal bool AttachSession() => hosted?.Attach() == true;
    internal void DetachSession() => hosted?.Detach();
    internal string? ActiveNetworkDirectory => hosted?.NetworkDirectory;
    internal int ActiveJava => hosted?.JavaVersion ?? 0;
    internal BackupStopStatus? BackupStopStatus => hosted?.BackupStop;
    internal LaunchHeap? CurrentHeap
    {
        get { if (hosted is not null) return hosted.CurrentHeap; lock (sync) return launchHeap; }
    }
    internal IdleTickState TickPause
    {
        get { if (hosted is not null) return hosted.TickPause; lock (sync) return tickPause; }
    }
    internal NetworkObservation? Network
    {
        get { if (hosted is not null) return hosted.Network; lock (sync) return network; }
    }

    internal Task<LocalServerStatus> CheckNetworkAsync(string root, CancellationToken ct)
    {
        if (!Running) return ServerFiles.CheckMinecraftAsync(root, ct);
        ProcessIdentity? child;
        lock (sync) child = hosted is null ? identity : hosted.Child;
        if (child is null) throw new IOException("Контроллер ещё определяет процесс сервера. Повторите проверку через несколько секунд.");
        return CheckOwnedNetworkAsync(root, child, ct);
    }

    static Task<LocalServerStatus> CheckOwnedNetworkAsync(string root, ProcessIdentity child, CancellationToken ct) =>
        ServerFiles.CheckMinecraftAsync(root, ct, pid => OwnsProcess(child, pid));

    public LaunchEntry Resolve(PackInfo info)
    {
        if (server.CustomJavaArguments.Trim().Length != 0)
            return new(EntryKind.Java, "", [], PackInspector.Tokens(server.CustomJavaArguments));
        if (server.Entry.Trim().Length == 0)
            return info.Entry ?? throw new IOException("Точка запуска отсутствует. Подготовьте серверный пакет или укажите файл запуска.");
        if (info.ManagedEntryRecovery is { } missing && info.Entry is { } planned &&
            Installer.SameManagedPath(server.Entry.Trim(), missing.Entry)) return planned;
        if (info.LibraryRepair is { RestoreArguments: true } && info.Entry is { } recoverable &&
            (Installer.SameManagedPath(server.Entry.Trim(), recoverable.OriginalScript) ||
                recoverable.WorkingFolder == "." && Installer.SameManagedPath(server.Entry.Trim(), recoverable.File)))
            return recoverable;
        return ResolveEntryFile(storage.Root(server), server.Entry);
    }

    internal static LaunchEntry ResolveEntryFile(string root, string selected)
    {
        var relative = selected.Trim().Replace('/', '\\');
        if (PackInspector.IsLoaderArgumentFile(relative))
            relative = PackInspector.SelectLoaderArguments(root, relative) ?? throw new IOException(
                "Файл аргументов загрузчика для Windows отсутствует, а в варианте для Linux не удалось подтвердить команду и библиотеки.");
        var file = Storage.Within(root, relative);
        if (!File.Exists(file)) throw new IOException($"Файл запуска не найден: {relative}");
        return Path.GetExtension(file).ToLowerInvariant() switch
        {
            ".jar" => new(EntryKind.Jar, relative, [], ["nogui"]),
            ".txt" or ".args" => PackInspector.ReadArgumentLaunch(root, ".", null, batch: true, ["@" + relative]) ??
                new(EntryKind.Arguments, relative, [], ["nogui"]),
            ".bat" or ".cmd" => PackInspector.ReadScript(root, file) is { ScriptIsSimple: true, OriginalScript: not null } parsed &&
                (parsed.BatchSettingsResolved || Path.GetFileName(relative) == relative &&
                    (parsed.ScriptPauses || parsed.Kind == EntryKind.ClassPath || parsed.ArgumentSource is not null))
                ? parsed : new(EntryKind.Script, relative, [], []),
            ".sh" => PackInspector.ReadScript(root, file) is { ScriptIsSimple: true } sh ? sh
                : throw new IOException("Укажите эквивалентную команду Java или BAT/CMD для этого shell-скрипта."),
            ".ps1" => PackInspector.ReadScript(root, file) is { ScriptIsSimple: true } ps ? ps
                : throw new IOException("Не удалось выделить команду Java из этого сценария PowerShell. Выберите JAR, BAT/CMD или укажите команду Java."),
            _ => throw new IOException("Для запуска укажите JAR, BAT, CMD, SH, PS1 или файл аргументов Java.")
        };
    }

    public static async Task<string> ScriptDigestAsync(string path)
    {
        await using var file = File.OpenRead(path);
        return Convert.ToHexString(await SHA256.HashDataAsync(file));
    }

    public static string? ScriptToExecute(LaunchEntry entry, Server server, string work)
    {
        if (entry.Kind == EntryKind.Script) return entry.File;
        if (entry.Kind == EntryKind.ClassPath || entry.ArgumentSource is not null || entry.BatchSettingsResolved) return null;
        if (entry.Kind == EntryKind.Arguments && PackInspector.IsLoaderArgumentFile(entry.File)) return null;
        if (server.MinRam != 0 || server.MaxRam != 0 || server.Threads != 0 ||
            !string.IsNullOrWhiteSpace(server.Jvm) || !string.IsNullOrWhiteSpace(server.Arguments))
            return null;
        if (entry is not { ScriptIsSimple: true, ScriptPauses: false, OriginalScript: not null } ||
            Path.GetFileName(entry.OriginalScript) != entry.OriginalScript ||
            Path.GetExtension(entry.OriginalScript).ToLowerInvariant() is not (".bat" or ".cmd") ||
            LaunchMemory.ReadFlag(entry.Jvm, "-Xmx") == 0 || LaunchMemory.ReadFlag(entry.Jvm, "-Xms") == 0)
            return null;
        return Directory.EnumerateFiles(work, "java.*").Any(p => new[] { ".exe", ".com", ".bat", ".cmd" }
            .Contains(Path.GetExtension(p), StringComparer.OrdinalIgnoreCase)) ? null : entry.OriginalScript;
    }

    public static void ValidateBatchRuntime(string path)
    {
        if (new FileInfo(path).Length > BatchReviewLimit)
            throw new IOException("Сценарий слишком велик для проверки. Укажите JAR или команду Java.");
        ValidateBatchText(File.ReadAllText(path));
    }

    internal static async Task<(string Text, string Digest)> ReadBatchReviewAsync(string path, CancellationToken ct)
    {
        await using var stream = File.OpenRead(path);
        if (stream.Length > BatchReviewLimit)
            throw new IOException("Сценарий слишком велик для проверки. Укажите JAR или команду Java.");
        var bytes = new byte[(int)stream.Length];
        await stream.ReadExactlyAsync(bytes, ct).ConfigureAwait(false);
        Encoding.RegisterProvider(CodePagesEncodingProvider.Instance);
        var encoding = Encoding.GetEncoding(System.Globalization.CultureInfo.CurrentCulture.TextInfo.OEMCodePage);
        using var reader = new StreamReader(new MemoryStream(bytes), encoding, detectEncodingFromByteOrderMarks: true);
        var text = reader.ReadToEnd();
        ValidateBatchText(text);
        return (text, Convert.ToHexString(SHA256.HashData(bytes)));
    }

    static void ValidateBatchText(string content)
    {
        var pattern = """(?im)(?:\bset\s+"?\s*(?:java_home|path)\s*=|(?:[A-Z]:[\\/]|%[^%\r\n]+%[\\/]|\.{1,2}[\\/])(?:[^"\r\n|&<>]*?[\\/])?javaw?(?:\.exe)?\b)""";
        content = Regex.Replace(content, @"(?im)^\s*@?(?:rem\b|::).*?$", "");
        content = Regex.Replace(content, @"(?i)%JAVA_HOME%[\\/]bin[\\/]java(?:\.exe)?\b", "java");
        if (Regex.IsMatch(content, pattern))
            throw new IOException("BAT/CMD меняет путь к Java или использует другой java.exe. Выберите JAR или укажите параметры команды Java.");
    }

    internal LaunchHeap? PreviewHeap(PackInfo pack, bool checkCapacity = true)
    {
        if (Running) return CurrentHeap;
        if (pack.Entry is null && string.IsNullOrWhiteSpace(server.Entry) && string.IsNullOrWhiteSpace(server.CustomJavaArguments)) return null;
        var entry = Resolve(pack);
        var root = storage.Root(server);
        var work = entry.WorkingFolder == "." ? root : Storage.Within(root, entry.WorkingFolder);
        var version = JavaVersion(pack, entry);
        var controlled = ScriptToExecute(entry, server, work) is null && entry.Kind != EntryKind.Java;
        var jvm = controlled ? UserJvmArguments(entry, work, version) : null;
        return HeapFor(entry, work, jvm, controlled ? 0 : -1)?.Resolve(checkCapacity ? LaunchMemory.Available(storage, server) : int.MaxValue);
    }

    internal int JavaVersion(PackInfo pack, LaunchEntry entry, int requiredJava = 0) => server.Java > 0 ? server.Java :
        Math.Max(requiredJava, Math.Max(pack.Java, entry.ClassJava));

    HeapRequest? HeapFor(LaunchEntry entry, string work, string[]? userJvm, int insertAt)
    {
        if (insertAt < 0)
        {
            var jvm = entry.Kind == EntryKind.Java
                ? LaunchMemory.JvmOptions(entry.Arguments)
                : entry.Jvm;
            var scriptMax = LaunchMemory.ReadFlag(jvm, "-Xmx");
            return scriptMax == 0 ? null : new(LaunchMemory.ReadFlag(jvm, "-Xms"), scriptMax, 0, -1);
        }
        var options = (userJvm ?? []).Concat(entry.Jvm);
        var min = server.MinRam != 0 ? server.MinRam : LaunchMemory.ReadFlag(options, "-Xms");
        var max = server.MaxRam != 0 ? server.MaxRam : LaunchMemory.ReadFlag(options, "-Xmx");
        if (entry.Kind == EntryKind.Arguments)
        {
            var file = LaunchMemory.JvmOptions(LaunchMemory.ReadArgumentFile(Storage.Within(work, entry.File))).ToArray();
            var fileMin = LaunchMemory.ReadFlag(file, "-Xms");
            var fileMax = LaunchMemory.ReadFlag(file, "-Xmx");
            if ((fileMin != 0 && server.MinRam != 0 && fileMin != server.MinRam) ||
                (fileMax != 0 && server.MaxRam != 0 && fileMax != server.MaxRam))
                throw new ServerLaunchException(new(ServerIssueKind.Memory,
                    $"Файл «{entry.File}» задаёт Xms или Xmx после параметров менеджера. Согласуйте значения с этим файлом или очистите соответствующее поле памяти."));
            if (fileMin != 0) min = fileMin;
            if (fileMax != 0) max = fileMax;
        }
        return new(min, max, LaunchMemory.Target(work), insertAt);
    }

    public async Task StartAsync(PackInfo info, JavaManager java, IProgress<string>? progress = null, CancellationToken ct = default, int requiredJava = 0,
        IReadOnlySet<int>? reservedPorts = null, AutomaticLocalPort? retryPort = null)
    {
        if (Running) throw new InvalidOperationException("Сервер уже запущен.");
        var launchLog = new List<string>();
        var root = storage.Root(server);
        var entry = Resolve(info);
        var work = entry.WorkingFolder == "." ? root : Storage.Within(root, entry.WorkingFolder);
        if (!ServerFiles.AcceptedEula(work)) throw new IOException("Для запуска необходимо принять Minecraft EULA.");
        try { Storage.RequireSpace(root, StartupReserve); }
        catch (IOException ex) { throw new ServerLaunchException(new(ServerIssueKind.Retry, ex.Message + " Освободите место и повторите запуск."), ex); }
        var script = ScriptToExecute(entry, server, work);
        var scriptPath = script is null ? null : Storage.Within(root, script);
        if (scriptPath is not null)
        {
            ValidateBatchRuntime(scriptPath);
            if (server.ScriptApproval != await ScriptDigestAsync(scriptPath))
                throw new IOException("Просмотрите и подтвердите содержимое сценария перед запуском.");
        }
        int restoredJava = 0;
        if (info.ManagedEntryRecovery is { } recovery && entry.WorkingFolder == "." &&
            Installer.SameManagedPath(entry.File, recovery.Entry))
        {
            try { restoredJava = await new Installer(storage, java).RestoreManagedEntryAsync(server, recovery, progress, ct); }
            catch (Exception ex) when (ex is IOException or HttpRequestException or UnauthorizedAccessException or InvalidDataException or
                System.Text.Json.JsonException || ex is OperationCanceledException && !ct.IsCancellationRequested)
            {
                throw new ServerLaunchException(new(ServerIssueKind.Retry,
                    $"Не удалось восстановить файлы запуска {recovery.Loader} {recovery.Minecraft}. {ex.Message}"), ex);
            }
            launchLog.Add($"[Менеджер] Восстановлены файлы запуска {recovery.Loader} {recovery.Minecraft}.");
        }
        if (info.LibraryRepair is { } libraryRepair && entry.Kind == EntryKind.Arguments &&
            Installer.SameManagedPath(entry.File, libraryRepair.File) &&
            Installer.SameManagedPath(entry.WorkingFolder, libraryRepair.Recipe.WorkingFolder))
        {
            var recipe = libraryRepair.Recipe;
            try { restoredJava = await new Installer(storage, java).RestoreLoaderLibrariesAsync(server, libraryRepair, progress, ct); }
            catch (Exception ex) when (ex is IOException or HttpRequestException or UnauthorizedAccessException or InvalidDataException or
                System.Text.Json.JsonException || ex is OperationCanceledException && !ct.IsCancellationRequested)
            {
                throw new ServerLaunchException(new(ServerIssueKind.Retry,
                    $"Не удалось восстановить библиотеки {recipe.Loader} {recipe.Version}. {ex.Message}"), ex);
            }
            var files = libraryRepair.RestoreArguments ? "аргументы запуска и недостающие библиотеки" : "библиотеки";
            launchLog.Add($"[Менеджер] Восстановлены {files} {recipe.Loader} {recipe.Version}.");
        }
        int version = JavaVersion(info, entry, Math.Max(requiredJava, restoredJava));
        if (PackInspector.MissingLauncherLibraries(root, work, entry) is { } missingLibraries)
        {
            int restored = await PrepareLauncherLibrariesAsync(root, missingLibraries, progress, ct);
            if (restored > 0) launchLog.Add($"[Менеджер] Восстановлены библиотеки {missingLibraries.Loader} {missingLibraries.Version} · файлов: {restored}.");
        }
        if (PackInspector.MissingLauncherGame(root, work, entry, server.Jvm) is { } requiredGame)
        {
            int gameJava = await PrepareLauncherGameAsync(root, requiredGame, progress, ct);
            if (server.Java == 0) version = Math.Max(version, gameJava);
            launchLog.Add($"[Менеджер] Загружен сервер Minecraft {requiredGame.Minecraft} · {requiredGame.RelativeFile}.");
        }
        bool javaRetry = requiredJava > 0 && server.Java == 0;
        if (info.UsesForgeStarter && version > 0 && version < info.Java)
            throw new ServerLaunchException(new(ServerIssueKind.Java, $"Для Minecraft {info.Minecraft} требуется Java {info.Java}. " +
                "Очистите поле «Версия Java», чтобы менеджер выбрал её автоматически."));
        string executable;
        try { executable = await java.EnsureAsync(version, progress, ct); }
        catch (Exception ex) when (ex is HttpRequestException || ex is OperationCanceledException && !ct.IsCancellationRequested)
        {
            throw new ServerLaunchException(new(ServerIssueKind.Retry,
                $"Не удалось скачать Java {version}. Проверьте подключение к Интернету и повторите запуск."), ex);
        }
        catch (Exception ex) when (ex is IOException or InvalidDataException or UnauthorizedAccessException)
        {
            throw new ServerLaunchException(new(ServerIssueKind.Retry, $"Не удалось подготовить Java {version}. {ex.Message}"), ex);
        }
        var psi = JavaManager.ProcessInfo(executable, work);
        var noOverrides = server.MinRam == 0 && server.MaxRam == 0 && server.Threads == 0 && server.Jvm.Length == 0 && server.Arguments.Length == 0;
        var useOriginal = script is not null && entry.Kind != EntryKind.Script;
        var unixLoaderArguments = entry.Kind == EntryKind.Arguments && PackInspector.IsUnixLoaderArguments(entry.File)
            ? Storage.Within(work, entry.File) : null;
        HeapRequest? heapRequest;
        if (javaRetry) launchLog.Add($"[Менеджер] Повторный запуск на Java {version} по версии класса из журнала.");
        if (entry.ScriptPauses)
            launchLog.Add("[Менеджер] Параметры взяты из BAT/CMD. Java запущена напрямую, чтобы процесс завершился без нажатия клавиши.");
        else if (entry.BatchSettingsResolved)
            launchLog.Add("[Менеджер] Java запускается напрямую с настройками BAT/CMD.");
        if (unixLoaderArguments is not null)
            launchLog.Add("[Менеджер] Параметры загрузчика из unix_args.txt адаптированы для Windows.");
        if (scriptPath is not null)
        {
            if (hosted is null && server.ScriptApproval != await ScriptDigestAsync(scriptPath))
                throw new IOException("Сценарий запуска изменился во время подготовки Java.");
            if (entry.Kind == EntryKind.Script && !noOverrides)
                launchLog.Add("[Менеджер] Параметры памяти и JVM задаёт BAT/CMD. Для переопределения укажите JAR или команду Java.");
            psi = BatchProcessInfo(executable, root, scriptPath);
            heapRequest = HeapFor(entry, work, null, -1);
        }
        else if (entry.Kind == EntryKind.Java)
        {
            foreach (var arg in entry.Arguments) psi.ArgumentList.Add(arg);
            heapRequest = HeapFor(entry, work, null, -1);
        }
        else
        {
            var userJvm = UserJvmArguments(entry, work, version);
            if (userJvm is not null) psi.ArgumentList.Add("@user_jvm_args.txt");
            foreach (var arg in entry.Jvm.Where(a => !IsHeap(a))) psi.ArgumentList.Add(arg);
            var jvmOverrides = PackInspector.Tokens(server.Jvm);
            if (jvmOverrides.Any(IsHeap)) throw new IOException("Задайте -Xms и -Xmx в полях памяти.");
            foreach (var arg in jvmOverrides) psi.ArgumentList.Add(arg);
            heapRequest = HeapFor(entry, work, userJvm, psi.ArgumentList.Count);
            if (server.Threads > 0) psi.ArgumentList.Add($"-XX:ActiveProcessorCount={server.Threads}");
            if (entry.Kind == EntryKind.Jar)
            {
                psi.ArgumentList.Add("-jar");
                psi.ArgumentList.Add(Storage.Within(work, entry.File));
            }
            else if (entry.Kind == EntryKind.ClassPath)
            {
                psi.ArgumentList.Add("-cp");
                psi.ArgumentList.Add(PackInspector.ClassPathArgument(entry, root, work));
                psi.ArgumentList.Add(entry.File);
            }
            else psi.ArgumentList.Add("@" + Storage.Within(work, entry.File));
            var gameArgs = server.Arguments.Trim().Length == 0 ? entry.Arguments : PackInspector.Tokens(server.Arguments);
            foreach (var arg in gameArgs) psi.ArgumentList.Add(arg);
            if (entry.Kind == EntryKind.Arguments && !gameArgs.Contains("nogui", StringComparer.OrdinalIgnoreCase))
                psi.ArgumentList.Add("nogui");
        }
        ct.ThrowIfCancellationRequested();
        if (retryPort is not null && retryPort != server.AutomaticPort)
            throw ChangedAutomaticPort();
        AutomaticLocalPort? automaticPort = null;
        if (server.AutomaticPort is { } selectedPort && SupportsAutomaticPort(entry) && !HasPortOverride(entry, server, work))
        {
            automaticPort = ServerFiles.PrepareAutomaticLocalPort(storage, server, work, reservedPorts ?? new HashSet<int>());
            if (automaticPort is not null && automaticPort.Port != selectedPort.Port)
                launchLog.Add($"[Менеджер] Локальный порт {selectedPort.Port} занят. Используется {automaticPort.Port}.");
        }
        bool portRetry = retryPort is not null;
        if (portRetry)
        {
            if (automaticPort is null) throw ChangedAutomaticPort();
            launchLog.Add($"[Менеджер] Повторный запуск после конфликта локального порта. Порт {automaticPort.Port}.");
        }
        var fileDescription = useOriginal ? entry.OriginalScript : entry.Kind == EntryKind.Java ? "команда Java" : entry.File;
        launchLog.Add($"[Менеджер] Java {version} · {fileDescription} · {server.Name}");
        storage.Log($"Запуск {server.Name}: Java {version}, {fileDescription}.");
        var trackTicks = !Version.TryParse(info.Minecraft, out var gameVersion) || gameVersion >= new Version(1, 8);
        if (hosted is not null)
        {
            await hosted.StartAsync(new(executable, psi.WorkingDirectory, work, scriptPath, psi.ArgumentList.ToArray(), [.. launchLog], heapRequest,
                version, javaRetry, unixLoaderArguments, automaticPort, portRetry, trackTicks), ct);
            return;
        }
        using var budget = await LaunchMemory.LockAsync(storage, ct);
        var heap = LaunchMemory.Apply(heapRequest, storage, server, psi, launchLog);
        foreach (var line in launchLog) Append(line);
        StartProcess(psi, work, heap, version, javaRetry, unixLoaderArguments, automaticPort, portRetry, trackTicks);
    }

    static ServerLaunchException ChangedAutomaticPort() => new(new(ServerIssueKind.Network,
        "Настройки порта изменились. Проверьте их на вкладке «Мир и сеть» и запустите сервер."));

    async Task<int> PrepareLauncherLibrariesAsync(string root, LauncherLibraryDownload missing, IProgress<string>? progress, CancellationToken ct)
    {
        try
        {
            SessionProtocol.RequireStopped(storage, server);
            return await Installer.InstallMissingLauncherLibrariesAsync(root, missing, progress, ct);
        }
        catch (Exception ex) when (ex is IOException or HttpRequestException or UnauthorizedAccessException or System.Text.Json.JsonException ||
            ex is OperationCanceledException && !ct.IsCancellationRequested)
        {
            throw new ServerLaunchException(new(ServerIssueKind.Retry,
                $"Не удалось восстановить библиотеки {missing.Loader} {missing.Version}. {ex.Message}"), ex);
        }
    }

    async Task<int> PrepareLauncherGameAsync(string root, LauncherGameDownload game, IProgress<string>? progress, CancellationToken ct)
    {
        try
        {
            SessionProtocol.RequireStopped(storage, server);
            var target = Storage.Within(root, game.RelativeFile);
            return await Installer.InstallMissingGameAsync(game.Minecraft, target, progress, ct);
        }
        catch (Exception ex) when (ex is IOException or HttpRequestException or UnauthorizedAccessException ||
            ex is OperationCanceledException && !ct.IsCancellationRequested)
        {
            throw new ServerLaunchException(new(ServerIssueKind.Retry,
                $"Не удалось подготовить серверный JAR Minecraft {game.Minecraft}. {ex.Message}"), ex);
        }
    }

    internal static bool SupportsAutomaticPort(LaunchEntry? entry) => entry is { Kind: EntryKind.Jar or EntryKind.Arguments or EntryKind.ClassPath } &&
        !entry.Arguments.Any(arg => arg == "-p" || OverridesPort(arg)) && !entry.Jvm.Any(OverridesPort);

    static bool OverridesPort(string arg) => arg.Split('=', 2)[0] is "--port" or "--server-port" or "-Dserver.port" or "-Dminecraft.server.port";

    static bool HasPortOverride(LaunchEntry entry, Server server, string work)
    {
        if (PackInspector.Tokens(server.Arguments).Any(arg => arg == "-p" || OverridesPort(arg)) ||
            PackInspector.Tokens(server.Jvm).Any(OverridesPort)) return true;
        if (entry.Kind != EntryKind.Arguments) return false;
        var args = LaunchMemory.ReadArgumentFile(Storage.Within(work, entry.File)).ToArray();
        return args.Any(OverridesPort) || args.Zip(args.Skip(1)).Any(pair => pair.First == "-p" && int.TryParse(pair.Second, out _));
    }

    internal void AddLaunchLog(string line) => Append(line);

    internal ProcessIdentity? StartProcess(ProcessStartInfo psi, string networkDirectory, LaunchHeap? heap = null, int javaVersion = 0,
        bool javaRetry = false, string? unixLoaderArguments = null, AutomaticLocalPort? automaticPort = null, bool portRetry = false,
        bool trackTicks = true)
    {
        lock (sync)
        {
            if (process is not null) throw new InvalidOperationException("Сервер уже запущен.");
            var paths = JavaLaunchPaths.Prepare(psi, storage.Home, unixLoaderArguments);
            Process child;
            try { child = Process.Start(psi) ?? throw new IOException("Не удалось создать процесс сервера."); }
            catch { paths?.Dispose(); throw; }
            ready = requested = saved = savingFailed = managerClosed = false;
            backupOperation = null;
            issue = null;
            modDiagnostics.Reset();
            network = null;
            tickPause = IdleTickState.Unobserved;
            tickMeter = trackTicks ? new() : null;
            launchHeap = heap;
            started = DateTimeOffset.Now;
            players.Clear();
            process = child;
            metricProcess = null;
            lastStamp = 0;
            ProcessIdentity? launched;
            try { launched = ProcessIdentity.From(child); }
            catch (Exception ex) when (ex is InvalidOperationException or System.ComponentModel.Win32Exception) { launched = null; }
            identity = launched;
            Append("[Менеджер] Сервер запускается.");
            completion = Task.Run(() => ObserveAsync(child, launched, networkDirectory, paths, javaVersion, javaRetry, automaticPort, portRetry));
            return launched;
        }
    }

    internal SessionSnapshot Snapshot(long revision, bool delta = false)
    {
        lock (sync)
        {
            string[]? output = null;
            int? lineCount = null;
            if (revision != consoleRevision)
            {
                if (delta && revision >= 0 && revision < consoleRevision && revision >= consoleRevision - lines.Count)
                {
                    var changed = (int)(consoleRevision - revision);
                    output = lines.Skip(lines.Count - changed).ToArray();
                    lineCount = lines.Count;
                }
                else output = [.. lines];
            }
            return new(ready, started, issue?.Message ?? "", Sample(), players.Order(StringComparer.OrdinalIgnoreCase).ToArray(),
                consoleRevision, output, network, backupOperation, tickPause, lineCount);
        }
    }

    public static ProcessStartInfo BatchProcessInfo(string executable, string root, string path)
    {
        var psi = JavaManager.ProcessInfo(executable, root);
        psi.FileName = Path.Combine(Environment.SystemDirectory, "cmd.exe");
        psi.Environment["WITHER_STARTUP"] = path;
        psi.Environment["NoDefaultCurrentDirectoryInExePath"] = "1";
        psi.Arguments = "/d /v:off /s /c \"\"%WITHER_STARTUP%\"\"";
        return psi;
    }

    static bool IsHeap(string arg) => arg.StartsWith("-Xms", StringComparison.OrdinalIgnoreCase)
        || arg.StartsWith("-Xmx", StringComparison.OrdinalIgnoreCase);

    static string[]? UserJvmArguments(LaunchEntry entry, string work, int version)
    {
        if (version < 9 || entry.Kind != EntryKind.Arguments && !entry.UseUserJvmFile) return null;
        var file = Storage.Within(work, "user_jvm_args.txt");
        return File.Exists(file) ? LaunchMemory.ReadArgumentFile(file).ToArray() : null;
    }

    async Task<ServerExit> ObserveAsync(Process child, ProcessIdentity? launched, string networkDirectory, JavaLaunchPaths? paths,
        int javaVersion, bool javaRetry, AutomaticLocalPort? automaticPort, bool portRetry)
    {
        using var launchPaths = paths;
        var stdout = PumpAsync(child.StandardOutput);
        var stderr = PumpAsync(child.StandardError);
        using var stopProbe = new CancellationTokenSource();
        var probeToken = stopProbe.Token;
        var networkMonitor = launched is null ? Task.CompletedTask : Task.Run(() => PollNetworkAsync(child, launched, networkDirectory, probeToken));
        var tickMonitor = tickMeter is null ? Task.CompletedTask : PollTicksAsync(child, probeToken);
        await child.WaitForExitAsync();
        await stopProbe.CancelAsync();
        // A detached process can inherit output pipes. A slow disk can hold a settings read.
        await Task.WhenAny(Task.WhenAll(stdout, stderr, networkMonitor, tickMonitor), Task.Delay(TimeSpan.FromSeconds(5)));
        var code = child.ExitCode;
        ServerExit result;
        lock (sync)
        {
            issue = !requested && (code != 0 || !ready) ? issue ?? ServerIssue.FromExit(code, ready) : null;
            result = new(code, requested, ready, saved && !savingFailed, issue, savingFailed, backupOperation, javaVersion, javaRetry,
                automaticPort, portRetry, managerClosed);
            process = null;
            identity = null;
            network = null;
            tickPause = IdleTickState.Unobserved;
            tickMeter = null;
            launchHeap = null;
            metricProcess?.Dispose();
            metricProcess = null;
            started = null;
            ready = false;
            players.Clear();
            child.Dispose();
        }
        Append($"[Менеджер] Процесс завершён. Код {code}.");
        Exited?.Invoke(result);
        return result;
    }

    async Task PollTicksAsync(Process child, CancellationToken ct)
    {
        using var timer = new PeriodicTimer(TimeSpan.FromSeconds(1));
        try
        {
            while (await timer.WaitForNextTickAsync(ct))
            {
                await input.WaitAsync(ct);
                try
                {
                    lock (sync)
                    {
                        if (process != child || requested) return;
                        if (!ready || tickPause == IdleTickState.Paused ||
                            tickMeter?.TryRequest(Stopwatch.GetTimestamp()) != true) continue;
                    }
                    await child.StandardInput.WriteLineAsync(GameTickMeter.Command.AsMemory(), ct);
                    await child.StandardInput.FlushAsync(ct);
                }
                finally { input.Release(); }
            }
        }
        catch (OperationCanceledException) when (ct.IsCancellationRequested) { }
        catch (Exception ex) when (ex is IOException or InvalidOperationException) { }
    }

    async Task PollNetworkAsync(Process child, ProcessIdentity launched, string root, CancellationToken ct)
    {
        var began = Stopwatch.GetTimestamp();
        try
        {
            while (!ct.IsCancellationRequested)
            {
                try
                {
                    var status = await CheckOwnedNetworkAsync(root, launched, ct);
                    lock (sync)
                    {
                        if (ct.IsCancellationRequested || process != child || requested || child.HasExited) return;
                        network = new(status);
                        if (!ready && status.Kind == LocalStatusKind.Minecraft)
                        {
                            ready = true;
                            issue = null;
                            Append("[Менеджер] Сервер ответил на локальную проверку Minecraft.");
                        }
                    }
                }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException or InvalidOperationException
                    or System.Net.NetworkInformation.NetworkInformationException or System.Net.Sockets.SocketException) { }
                var interval = Ready || Stopwatch.GetElapsedTime(began) >= TimeSpan.FromMinutes(2) ? 12 : 2;
                await Task.Delay(TimeSpan.FromSeconds(interval), ct);
            }
        }
        catch (OperationCanceledException) when (ct.IsCancellationRequested) { }
    }

    async Task PumpAsync(StreamReader reader)
    {
        try
        {
            while (await reader.ReadLineAsync() is { } line) Append(line);
        }
        catch (IOException) { }
        catch (ObjectDisposedException) { }
    }

    void Append(string line)
    {
        lock (sync)
        {
            var original = line;
            line = ConsoleFrame.DisplayLine(line);
            if (tickMeter?.Consume(line, Stopwatch.GetTimestamp()) == true) return;
            lines.Enqueue(line);
            consoleRevision++;
            lineCharacters += line.Length;
            while (lines.Count > 2000 || lineCharacters > 500_000)
                lineCharacters -= lines.Dequeue().Length;

            if (!ready && line.Contains("Done (", StringComparison.Ordinal) &&
                (line.Contains("For help", StringComparison.OrdinalIgnoreCase) || line.Contains("type \"help\"", StringComparison.OrdinalIgnoreCase)))
            {
                ready = true;
                issue = null;
            }
            if (process is not null && !requested && IdleTickPause.Reported(line))
                tickPause = IdleTickState.Paused;
            if (Regex.Match(line, @"(?:^|\]:\s*)([A-Za-z0-9_]{1,16}) (joined|left) the game\b") is { Success: true } player)
            {
                if (player.Groups[2].Value == "joined")
                {
                    players.Add(player.Groups[1].Value);
                    if (tickPause == IdleTickState.Paused) tickPause = IdleTickState.Resumed;
                }
                else players.Remove(player.Groups[1].Value);
            }
            if (requested)
            {
                if (line.Contains("All dimensions are saved", StringComparison.OrdinalIgnoreCase)
                    || line.Contains("Saving chunks for level", StringComparison.OrdinalIgnoreCase)
                    || line.Contains("Saved the game", StringComparison.OrdinalIgnoreCase)
                    || line.Contains("Saved the world", StringComparison.OrdinalIgnoreCase)) saved = true;
                if (line.Contains("Exception stopping the server", StringComparison.OrdinalIgnoreCase)
                    || line.Contains("Failed to save chunk", StringComparison.OrdinalIgnoreCase)
                    || line.Contains("Couldn't save chunk", StringComparison.OrdinalIgnoreCase)
                    || line.Contains("Failed to save player data", StringComparison.OrdinalIgnoreCase)
                    || line.Contains("Failed to save world", StringComparison.OrdinalIgnoreCase)) savingFailed = true;
            }
            if (process is not null)
            {
                var detail = !ready && !requested ? modDiagnostics.Read(line) : null;
                var recognized = detail ?? ServerIssue.FromOutput(line);
                if (recognized is not null && (issue is null ||
                    issue.Kind == ServerIssueKind.Mods && (recognized.Kind != ServerIssueKind.Mods || issue.AffectedMod is null) ||
                    recognized.ReportedJava > 0 && issue.Kind is ServerIssueKind.Java or ServerIssueKind.Entry ||
                    recognized.AddressInUse && issue.Kind == ServerIssueKind.Network))
                    issue = recognized;
            }
            try { File.AppendAllText(storage.ServerLog(server), original + Environment.NewLine, Encoding.UTF8); }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
        }
    }

    public async Task SendAsync(string command)
    {
        if (command.IndexOfAny(['\r', '\n', '\0']) >= 0) throw new ArgumentException("Можно отправлять одну команду за раз.");
        if (hosted is not null) { await hosted.SendAsync(command); return; }
        await input.WaitAsync();
        try
        {
            Process child;
            lock (sync)
            {
                child = process ?? throw new IOException("Сервер остановлен.");
                if (command.Contains("time", StringComparison.OrdinalIgnoreCase))
                    tickMeter?.ManualTimeCommand(Stopwatch.GetTimestamp());
            }
            await child.StandardInput.WriteLineAsync(command);
            await child.StandardInput.FlushAsync();
            Append($"[Команда] {command}");
        }
        finally { input.Release(); }
    }

    public Task<ServerExit?> StopAsync(TimeSpan? timeout = null) => StopAsync(timeout, backup: null);

    internal Task<ServerExit?> StopForBackupAsync(BackupRecovery backup) => StopAsync(null, backup);

    internal Task<ServerExit?> StopOnManagerExitAsync() => StopAsync(null, null, managerExit: true);

    async Task<ServerExit?> StopAsync(TimeSpan? timeout, BackupRecovery? backup, bool managerExit = false)
    {
        if (hosted is not null) return await hosted.StopAsync(timeout, backup);
        Task<ServerExit>? ended;
        lock (sync)
        {
            if (process is null) return null;
            ended = completion;
        }
        await RequestStopAsync(backup?.Operation, managerExit);
        try { return await ended!.WaitAsync(timeout ?? TimeSpan.FromMinutes(3)); }
        catch (TimeoutException ex) { throw new IOException("Сервер не завершился после stop. Проверьте консоль или подтвердите принудительное завершение.", ex); }
    }

    internal async Task RequestStopAsync(string? operation = null, bool managerExit = false)
    {
        lock (sync)
        {
            if (process is null) return;
            if (requested)
            {
                if (operation is not null && backupOperation != operation) throw new IOException("Остановка сервера уже началась.");
                return;
            }
            requested = true;
            managerClosed = managerExit;
            backupOperation = operation;
        }
        try
        {
            await SendAsync("stop");
            await input.WaitAsync();
            try
            {
                lock (sync) process?.StandardInput.Close();
            }
            finally { input.Release(); }
        }
        catch (Exception ex) when (ex is IOException or ObjectDisposedException or InvalidOperationException) { }
    }

    public async Task TerminateAsync()
    {
        if (hosted is not null) { await hosted.TerminateAsync(); return; }
        lock (sync)
        {
            requested = true;
            backupOperation = null;
            if (process is { HasExited: false }) process.Kill(entireProcessTree: true);
        }
    }

    public Metrics Sample()
    {
        if (hosted is not null) return hosted.Sample();
        lock (sync)
        {
            if (process is null || started is null) return new(0, 0, TimeSpan.Zero);
            try
            {
                if (process.HasExited) return new(0, 0, TimeSpan.Zero);
                if ((metricProcess is null || metricProcess.HasExited) && process.ProcessName.Equals("cmd", StringComparison.OrdinalIgnoreCase))
                {
                    metricProcess?.Dispose();
                    metricProcess = FindJavaChild(process.Id);
                    lastStamp = 0;
                }
                var measured = metricProcess ?? process;
                measured.Refresh();
                var current = measured.TotalProcessorTime;
                var now = Stopwatch.GetTimestamp();
                var cpu = lastStamp == 0 ? 0 : (current - lastCpu).TotalSeconds /
                    Stopwatch.GetElapsedTime(lastStamp, now).TotalSeconds / Environment.ProcessorCount * 100;
                lastStamp = now;
                lastCpu = current;
                return new(Math.Clamp(cpu, 0, 100), measured.WorkingSet64, DateTimeOffset.Now - started.Value,
                    tickPause == IdleTickState.Paused ? null : tickMeter?.Read(now));
            }
            catch (Exception ex) when (ex is InvalidOperationException or System.ComponentModel.Win32Exception)
            {
                return new(0, 0, DateTimeOffset.Now - started.Value);
            }
        }
    }

    static bool OwnsProcess(ProcessIdentity launched, int pid)
    {
        using var root = launched.Open();
        if (root is null) return false;
        if (pid == launched.Id) return true;
        var processes = ReadProcesses().ToDictionary(entry => entry.Id, entry => entry.Parent);
        var visited = new HashSet<int>();
        long youngest = long.MaxValue;
        try
        {
            while (visited.Add(pid) && processes.TryGetValue(pid, out var parent))
            {
                using var member = Process.GetProcessById(pid);
                if (member.HasExited) return false;
                var started = member.StartTime.ToUniversalTime().Ticks;
                if (started < launched.StartTicks || started > youngest) return false;
                if (parent == launched.Id) return !root.HasExited;
                youngest = started;
                pid = parent;
            }
        }
        catch (Exception ex) when (ex is ArgumentException or InvalidOperationException or System.ComponentModel.Win32Exception) { }
        return false;
    }

    static Process? FindJavaChild(int pid)
    {
        var entries = ReadProcesses().ToLookup(entry => entry.Parent);
        var queue = new Queue<int>();
        var visited = new HashSet<int> { pid };
        queue.Enqueue(pid);
        while (queue.TryDequeue(out var parent))
            foreach (var entry in entries[parent])
            {
                if (!visited.Add(entry.Id)) continue;
                if (entry.Name.Equals("java.exe", StringComparison.OrdinalIgnoreCase))
                {
                    try { return Process.GetProcessById(entry.Id); }
                    catch (ArgumentException) { continue; }
                }
                queue.Enqueue(entry.Id);
            }
        return null;
    }

    internal static long ResidentBytes(ProcessIdentity? identity)
    {
        using var process = identity?.Open();
        if (process is null) return 0;
        try
        {
            if (!process.ProcessName.Equals("cmd", StringComparison.OrdinalIgnoreCase)) return process.WorkingSet64;
            using var java = FindJavaChild(process.Id);
            return java is not null && java.StartTime.ToUniversalTime().Ticks >= identity!.StartTicks ? java.WorkingSet64 : 0;
        }
        catch (Exception ex) when (ex is InvalidOperationException or System.ComponentModel.Win32Exception) { return 0; }
    }

    static List<(int Id, int Parent, string Name)> ReadProcesses()
    {
        var snapshot = CreateToolhelp32Snapshot(2, 0);
        if (snapshot == new IntPtr(-1)) return [];
        try
        {
            var item = new ProcessEntry { Size = (uint)Marshal.SizeOf<ProcessEntry>() };
            var entries = new List<(int Id, int Parent, string Name)>();
            if (Process32First(snapshot, ref item))
                do { entries.Add(((int)item.ProcessId, (int)item.Parent, item.Name)); }
                while (Process32Next(snapshot, ref item));
            return entries;
        }
        finally { CloseHandle(snapshot); }
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct ProcessEntry
    {
        public uint Size, Usage, ProcessId;
        public UIntPtr Heap;
        public uint Module, Threads, Parent;
        public int Priority;
        public uint Flags;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 260)]
        public string Name;
    }

    [DllImport("kernel32.dll")] static extern IntPtr CreateToolhelp32Snapshot(uint flags, uint pid);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, EntryPoint = "Process32FirstW")] static extern bool Process32First(IntPtr snapshot, ref ProcessEntry entry);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, EntryPoint = "Process32NextW")] static extern bool Process32Next(IntPtr snapshot, ref ProcessEntry entry);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr handle);

    public static (ulong Total, ulong Available) MemoryStatus()
    {
        var status = new MemoryInfo { Length = (uint)Marshal.SizeOf<MemoryInfo>() };
        if (!GlobalMemoryStatusEx(ref status)) return (8UL * 1073741824, 4UL * 1073741824);
        return (status.TotalPhysical, status.AvailPhysical);
    }

    [StructLayout(LayoutKind.Sequential)]
    struct MemoryInfo
    {
        public uint Length, Load;
        public ulong TotalPhysical, AvailPhysical, TotalPageFile, AvailPageFile, TotalVirtual, AvailVirtual, AvailExtendedVirtual;
    }
    [DllImport("kernel32.dll")] static extern bool GlobalMemoryStatusEx(ref MemoryInfo status);
}
