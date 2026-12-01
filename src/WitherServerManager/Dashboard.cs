using System.Collections.ObjectModel;
using System.ComponentModel;
using System.IO;
using System.Runtime.CompilerServices;
using System.Windows.Data;
using System.Windows.Media;

namespace WitherServerManager;

public abstract class Observable : INotifyPropertyChanged
{
    public event PropertyChangedEventHandler? PropertyChanged;
    protected void Notify([CallerMemberName] string? name = null) =>
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(name));
    protected bool Set<T>(ref T field, T value, [CallerMemberName] string? property = null)
    {
        if (EqualityComparer<T>.Default.Equals(field, value)) return false;
        field = value;
        Notify(property);
        return true;
    }
}

public sealed class Dashboard : Observable
{
    readonly Storage storage;
    readonly ListCollectionView visibleServers;
    public Dashboard(Storage storage)
    {
        this.storage = storage;
        visibleServers = new ListCollectionView(Servers) { Filter = MatchesSearch };
        Servers.CollectionChanged += (_, _) => RefreshCatalogue();
    }

    public ObservableCollection<ServerView> Servers { get; } = [];
    public ICollectionView VisibleServers => visibleServers;
    public int VisibleCount => visibleServers.Count;
    public int ActiveCount => Servers.Count(server => server.Session.Running);
    public string ResultCount => VisibleCount == Servers.Count ? Servers.Count.ToString() : $"{VisibleCount} из {Servers.Count}";
    public bool AtCatalogue => Selected is null;
    public bool HasSelection => Selected is not null;
    public bool HasServers => Servers.Count > 0;
    public bool IsNewCatalogue => !HasServers && !Busy;
    public bool HasNoResults => HasServers && VisibleCount == 0;
    public bool CanStart => Available && Selected is { Session.Running: false };
    public bool CanStop => Available && Selected is { Session.Running: true };
    public bool CanEdit => CanStart;
    public bool Available => !Busy;

    string message = "Перетащите папку или архив сборки.";
    DateTimeOffset messageAt = DateTimeOffset.UtcNow;
    bool messageExpired;
    public string Message
    {
        get => message;
        set
        {
            messageAt = DateTimeOffset.UtcNow;
            bool expired = messageExpired;
            messageExpired = false;
            if (Set(ref message, value) || expired) Notify(nameof(FooterMessage));
        }
    }

    public string FooterMessage => messageExpired ? "" : Message;

    internal void ExpireMessage(DateTimeOffset now)
    {
        if (Busy || messageExpired || now - messageAt < TimeSpan.FromSeconds(10)) return;
        messageExpired = true;
        Notify(nameof(FooterMessage));
    }

    bool busy;
    public bool Busy
    {
        get => busy;
        set
        {
            if (!Set(ref busy, value)) return;
            if (!value) messageAt = DateTimeOffset.UtcNow;
            Notify(nameof(IsNewCatalogue));
            Refresh();
        }
    }
    bool canCancel;
    public bool CanCancel { get => canCancel; set => Set(ref canCancel, value); }
    int? transferPercent;
    public int? TransferPercent
    {
        get => transferPercent;
        set { if (Set(ref transferPercent, value)) Notify(nameof(IndeterminateProgress)); }
    }
    public bool IndeterminateProgress => TransferPercent is null;

    ServerView? selected;
    public ServerView? Selected
    {
        get => selected;
        set
        {
            if (!Set(ref selected, value)) return;
            Notify(nameof(HasSelection));
            Notify(nameof(AtCatalogue));
            Refresh();
        }
    }

    string query = "";
    public string Query
    {
        get => query;
        set { if (Set(ref query, value)) RefreshCatalogue(); }
    }

    int filterMode;
    public int FilterMode
    {
        get => filterMode;
        set { if (Set(ref filterMode, value)) RefreshCatalogue(); }
    }

    bool MatchesSearch(object item)
    {
        if (item is not ServerView server) return false;
        if (FilterMode == 1 && !server.Session.Running || FilterMode == 2 && server.Session.Running) return false;
        var text = Query.Trim();
        return text.Length == 0 || server.Name.Contains(text, StringComparison.CurrentCultureIgnoreCase)
            || server.VersionLine.Contains(text, StringComparison.OrdinalIgnoreCase);
    }

    public void ResetFilter()
    {
        Query = "";
        FilterMode = 0;
    }

    public void RefreshCatalogue(bool refilter = true)
    {
        if (refilter) visibleServers.Refresh();
        Notify(nameof(VisibleCount));
        Notify(nameof(ResultCount));
        Notify(nameof(ActiveCount));
        Notify(nameof(HasServers));
        Notify(nameof(IsNewCatalogue));
        Notify(nameof(HasNoResults));
    }

    public string Space => $"Свободно {new DriveInfo(Path.GetPathRoot(storage.Home)!).AvailableFreeSpace / 1073741824:N0} ГиБ";
    public string Addresses { get; } = $"Адреса в локальной сети · {string.Join("  ", ServerFiles.LocalAddresses().Take(3).DefaultIfEmpty("—"))}";
    public void Refresh()
    {
        Notify(nameof(Available));
        Notify(nameof(CanStart));
        Notify(nameof(CanStop));
        Notify(nameof(CanEdit));
        Notify(nameof(Space));
    }
}

public sealed class ServerView : Observable
{
    public Server Model { get; }
    public string Root { get; }
    public ServerProcess Session { get; }
    public DateTimeOffset? RetryAt { get; set; }
    internal int PendingJavaRetry { get; set; }
    internal AutomaticLocalPort? PendingPortRetry { get; set; }
    public DateTimeOffset AddedAt { get; } = DateTimeOffset.Now;
    public DateTimeOffset BackupCheck { get; set; }
    public int ConsecutiveFailures { get; set; }

    public ServerView(Storage storage, Server server, PackInfo pack)
    {
        Model = server;
        Root = storage.Root(server);
        NetworkRoot = Root;
        Session = new ServerProcess(storage, server, supervised: true);
        Online = new(online);
        this.pack = pack;
        RefreshFiles();
    }

    PackInfo pack;
    public PackInfo Pack { get => pack; set { pack = value; Notify(null); } }
    Metrics metrics = new(0, 0, TimeSpan.Zero);
    readonly Queue<double> cpuSamples = new(), memorySamples = new();
    DateTimeOffset? sampledSession;
    DateTimeOffset nextSample;
    ulong systemMemory;
    public double[] CpuHistory { get; private set; } = [];
    public double[] MemoryHistory { get; private set; } = [];
    readonly ObservableCollection<string> online = [];
    public ReadOnlyObservableCollection<string> Online { get; }
    public bool CanManagePlayers => Session.Ready;
    public string Status => Session.Ready ? "Запущен" : Session.Running ? "Запускается" :
        PendingPortRetry is not null ? "Подбор порта" : PendingJavaRetry > 0 ? "Подбор Java" : RetryAt is not null ? "Ожидает рестарта" :
        HasLaunchIssue ? "Требует внимания" : "Остановлен";
    static readonly Brush Active = Frozen("#A1E6D0"), Pending = Frozen("#FFC38E"), Idle = Frozen("#A0AFB9"), Failed = Frozen("#FFA8A2");
    public Brush Chip => Session.Ready ? Active : Session.Running || PendingJavaRetry > 0 || PendingPortRetry is not null || RetryAt is not null
        ? Pending : HasLaunchIssue ? Failed : Idle;
    public string Name => Model.Name;
    public string Uptime => Session.Running
        ? metrics.Uptime.ToString(metrics.Uptime.Days > 0 ? @"d\.hh\:mm\:ss" : @"hh\:mm\:ss") : "—";
    public string CpuUsage => Session.Running ? $"{metrics.Cpu:N1}%" : "—";
    public string Memory => Session.Running && metrics.Ram > 0 ? $"{metrics.Ram / 1048576:N0} МиБ" : "—";
    public string TickRate => Session.TickPause == IdleTickState.Paused ? "Пауза" : metrics.Tps is double value ? $"{value:N1}" : "—";
    public int PlayerCount => IsRunning ? CurrentLocalStatus?.Online ?? Online.Count : 0;
    public string PlayerCountLabel => IsRunning && CurrentLocalStatus?.Capacity is int max ? $"{PlayerCount} / {max}" : PlayerCount.ToString();
    public string CardAddress => address;
    public bool IsRunning => Session.Running;
    public string MainAction => IsRunning ? "Остановить" : !HasManualLaunch && (CanPrepare || CanPreparePrism || CanPrepareLoader)
        ? "Подготовить" : "Запустить";
    public string CardLoad => $"{metrics.Cpu:N0}% CPU   ·   {Memory}   ·   {PlayerCount} игр.";
    public string CardVersion => Pack.Minecraft.Length > 0
        ? $"{(Pack.Loader.Length > 0 ? Pack.Loader : "Minecraft")} {Pack.Minecraft}" + (Pack.LoaderVersion.Length > 0 ? $" · {Pack.LoaderVersion}" : "")
        : Pack.Description;
    public Brush LoaderInk => Pack.Loader switch
    {
        "Forge" or "NeoForge" => Bronze,
        "Fabric" or "Quilt" => Lilac,
        "Paper" or "Purpur" or "Folia" or "Spigot" => Sky,
        _ => Active
    };
    static readonly Brush Bronze = Frozen("#FFC384"), Lilac = Frozen("#C9B5FE"), Sky = Frozen("#8BCBFF");
    ServerIssue? preparationIssue;
    internal ServerIssue? PreparationIssue { get => preparationIssue; set { if (Set(ref preparationIssue, value)) Notify(null); } }
    public ServerIssue? LaunchIssue => Session.Running || PendingJavaRetry > 0 || PendingPortRetry is not null ? null : PreparationIssue ?? Session.Issue;
    public bool HasLaunchIssue => LaunchIssue is not null;
    public string LaunchIssueAction => LaunchIssue?.Kind switch
    {
        ServerIssueKind.Entry => "Настроить запуск",
        ServerIssueKind.Java => "Настроить Java",
        ServerIssueKind.Memory => "Настроить память",
        ServerIssueKind.Network => "Открыть сетевые настройки",
        ServerIssueKind.Mods => "Открыть моды",
        ServerIssueKind.ServerPack => "Найти серверную сборку",
        ServerIssueKind.Retry => "Повторить запуск",
        ServerIssueKind.World => "Открыть папку",
        ServerIssueKind.Logs => "Открыть журнал",
        _ => "Открыть консоль"
    };
    public string Error => Session.Running ? Session.LastError : "";
    public string VersionLine
    {
        get
        {
            var minecraft = Pack.Minecraft.Length > 0 ? $"Minecraft {Pack.Minecraft}" : "";
            var loader = Pack.LoaderVersion.Length > 0 ? $"{Pack.Loader} {Pack.LoaderVersion}".Trim() : Pack.Loader;
            if (minecraft.Length == 0) return loader.Length > 0 ? loader : Pack.Description;
            return loader.Length > 0 ? $"{minecraft} · {loader}" : minecraft;
        }
    }
    public string JavaLine
    {
        get
        {
            var text = Model.Java > 0 ? $"Java {Model.Java} выбрана вручную." :
                Session.ActiveJava > 0 ? $"Java {Session.ActiveJava} · текущий запуск." :
                Pack.Java > 0 ? $"Java {Pack.Java} · {Pack.JavaEvidence}. Runtime будет загружен при необходимости." : "Java не определена автоматически.";
            if (Pack.Entry is not null || HasManualLaunch)
            {
                try
                {
                    if (Session.PreviewHeap(Pack) is { } heap)
                    {
                        var initial = heap.Min > 0 ? $"Xms {heap.Min:N0} МиБ · " : "";
                        text += $" {(IsRunning ? "Текущий запуск" : "Оценка для запуска")} · {initial}Xmx {heap.Max:N0} МиБ.";
                    }
                    else if (!IsRunning) text += " Лимит памяти задаёт сценарий или ручная команда.";
                }
                catch (Exception ex) when (ex is IOException or FormatException or UnauthorizedAccessException) { text += " " + ex.Message; }
            }
            return text;
        }
    }
    public string LaunchSource => !string.IsNullOrWhiteSpace(Model.CustomJavaArguments) ? "Ручная команда" :
        !string.IsNullOrWhiteSpace(Model.Entry) ? Model.Entry : Pack.Entry?.OriginalScript ?? Pack.Entry?.ArgumentSource ?? Pack.Entry?.File ?? "Не определён";
    public string OverviewJava => Model.Java > 0 ? $"{Model.Java} · вручную" : Session.ActiveJava > 0 ? $"{Session.ActiveJava} · автоматически" :
        Pack.Java > 0 ? $"{Pack.Java} · автоматически" : "Не определена";
    public string PackSummary => $"{Pack.Description} · {LaunchSource}" + (Pack.Findings.Length > 0 ? "\n\n" + string.Join("\n", Pack.Findings) : "");
    public bool CanPrepare => File.Exists(Path.Combine(Root, "modrinth.index.json"));
    public bool CanPreparePrism => Pack.Prism?.HasServerRecipe == true;
    public bool CanPrepareLoader => Pack.Bootstrap is not null && !HasManualLaunch && !IsRunning;
    internal bool HasManualLaunch => !string.IsNullOrWhiteSpace(Model.Entry) || !string.IsNullOrWhiteSpace(Model.CustomJavaArguments);
    public bool ShowFindPack => Pack.Kind != PackKind.Server && Pack.Bootstrap is null && LaunchIssue?.Kind != ServerIssueKind.ServerPack;
    public bool CanPause => PauseDelay is not null;
    internal int? PauseDelay { get; private set; }
    string address = "—";
    public string Network => $"Адрес привязки · {address}";
    public string ConnectAddress { get; private set; } = "";
    public string LocalConnection => CurrentLocalStatus?.Summary ?? "";
    public string ConnectionLatency => CurrentLocalStatus is { Kind: LocalStatusKind.Minecraft, ResponseMilliseconds: long latency }
        ? $"Отклик сервера · {latency:N0} мс" : "";
    public string Pause => IdleTickPause.Describe(PauseDelay, IsRunning, Session.TickPause);
    internal string NetworkRoot { get; private set; }
    internal string WorkingRelative(string file) => Path.GetRelativePath(Root, Path.Combine(NetworkRoot, file));
    LocalServerStatus? localStatus;
    DateTimeOffset observedAt;
    DateTimeOffset? observedSession;
    LocalServerStatus? CurrentLocalStatus
    {
        get
        {
            var now = DateTimeOffset.UtcNow;
            var manual = observedSession == Session.Started && now - observedAt < TimeSpan.FromSeconds(45) ? localStatus : null;
            if (Session.Network is { } update && now - update.ObservedAt < TimeSpan.FromSeconds(45) &&
                (manual is null || update.ObservedAt > observedAt)) return update.ToStatus();
            return manual;
        }
    }

    internal void RecordLocalStatus(LocalServerStatus result, DateTimeOffset? session)
    {
        localStatus = result;
        observedSession = session;
        observedAt = DateTimeOffset.UtcNow;
        Notify(nameof(LocalConnection));
        Notify(nameof(ConnectionLatency));
        Notify(nameof(PlayerCountLabel));
        Notify(nameof(CardLoad));
    }

    public void RefreshFiles(string? workingFolder = null)
    {
        NetworkRoot = workingFolder ?? ResolveNetworkRoot();
        localStatus = null;
        var host = ServerFiles.BindHost(NetworkRoot);
        var port = ServerFiles.Port(NetworkRoot);
        var connectHost = host switch { "" or "0.0.0.0" => "127.0.0.1", "::" => "::1", _ => host };
        if (connectHost.Contains(':')) connectHost = $"[{connectHost}]";
        ConnectAddress = $"{connectHost}:{port}";
        if (host.Length == 0) host = "все интерфейсы";
        else if (host.Contains(':')) host = $"[{host}]";
        address = $"{host}:{port}";
        PauseDelay = HasManualLaunch ? null : IdleTickPause.ReadDelay(NetworkRoot, Pack);
        Notify(null);
    }

    string ResolveNetworkRoot()
    {
        if (Session.ActiveNetworkDirectory is { } active) return active;
        if (Session.Running) return NetworkRoot;
        try
        {
            var folder = Session.Resolve(Pack).WorkingFolder;
            return folder == "." ? Root : Storage.Within(Root, folder);
        }
        catch (Exception ex) when (ex is IOException or FormatException) { return Root; }
    }

    public void Refresh()
    {
        metrics = Session.Sample();
        SampleUsage();
        var activePlayers = Session.Players;
        if (!online.SequenceEqual(activePlayers))
        {
            var names = activePlayers.ToHashSet(StringComparer.Ordinal);
            for (var index = online.Count - 1; index >= 0; index--)
                if (!names.Contains(online[index])) online.RemoveAt(index);
            for (var index = 0; index < activePlayers.Length; index++)
                if (index >= online.Count || online[index] != activePlayers[index]) online.Insert(index, activePlayers[index]);
        }
        if (Set(ref reportedRunning, IsRunning, nameof(IsRunning)))
        {
            Notify(nameof(MainAction));
            Notify(nameof(JavaLine));
        }
        if (reportedJava != Session.ActiveJava)
        {
            reportedJava = Session.ActiveJava;
            Notify(nameof(JavaLine));
            Notify(nameof(OverviewJava));
        }
        if (Set(ref reportedIssue, LaunchIssue, nameof(LaunchIssue)))
        {
            Notify(nameof(HasLaunchIssue));
            Notify(nameof(LaunchIssueAction));
            Notify(nameof(ShowFindPack));
        }
        foreach (var key in new[] { nameof(Status), nameof(Chip), nameof(CpuUsage), nameof(Memory), nameof(Uptime), nameof(TickRate), nameof(PlayerCountLabel), nameof(CanManagePlayers),
            nameof(CardLoad), nameof(LocalConnection), nameof(ConnectionLatency), nameof(Error), nameof(Pause) })
            Notify(key);
    }

    bool reportedRunning;

    void SampleUsage()
    {
        var session = Session.Started;
        var now = DateTimeOffset.UtcNow;
        bool newSession = sampledSession != session;
        if (newSession)
        {
            sampledSession = session;
            cpuSamples.Clear();
            memorySamples.Clear();
            nextSample = now;
            systemMemory = session is null ? 0 : ServerProcess.MemoryStatus().Total;
        }
        if (session is not null && now >= nextSample && metrics.Ram > 0)
        {
            nextSample = now.AddSeconds(1);
            cpuSamples.Enqueue(metrics.Cpu / 100);
            memorySamples.Enqueue(metrics.Ram / (double)Math.Max(1UL, systemMemory));
            if (cpuSamples.Count > 60) cpuSamples.Dequeue();
            if (memorySamples.Count > 60) memorySamples.Dequeue();
        }
        else if (!newSession || CpuHistory.Length == 0) return;

        CpuHistory = cpuSamples.ToArray();
        MemoryHistory = memorySamples.ToArray();
        Notify(nameof(CpuHistory));
        Notify(nameof(MemoryHistory));
    }
    int reportedJava;
    ServerIssue? reportedIssue;

    static Brush Frozen(string color)
    {
        var result = (Brush)new BrushConverter().ConvertFromInvariantString(color)!;
        result.Freeze();
        return result;
    }
}
