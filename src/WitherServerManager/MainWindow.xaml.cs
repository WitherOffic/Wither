using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Threading;
using Microsoft.Win32;

namespace WitherServerManager;

public partial class MainWindow : Window
{
    readonly Storage storage;
    readonly JavaManager java;
    readonly Installer installer;
    readonly Dashboard view;
    internal PlayerHeadLookup PlayerHeads { get; }
    readonly DispatcherTimer timer = new() { Interval = TimeSpan.FromSeconds(1) };
    CancellationTokenSource? operation;
    bool closing, closeApproved;
    DateTimeOffset nextAutomation = DateTimeOffset.Now;
    Progress<string> Progress => new(message => view.Message = message);

    public MainWindow() : this(new Storage(AppContext.BaseDirectory)) { }

    internal MainWindow(Storage storage)
    {
        this.storage = storage;
        java = new JavaManager(storage);
        installer = new Installer(storage, java);
        modArtwork = new ModArtworkLookup(storage);
        PlayerHeads = new PlayerHeadLookup(storage);
        view = new Dashboard(storage);
        InitializeComponent();
        DataContext = view;
        CatalogueView.ServerRequested += OpenServer;
        CatalogueView.ConsoleRequested += OpenServerConsole;
        CatalogueView.ToggleRequested += ToggleCatalogueServer;
        ContentRendered += (_, _) => ControlAppearance.Reveal(CatalogueView, 210);
        TrackWindowFrame();
        timer.Tick += Tick;
    }

    protected override void OnClosed(EventArgs e)
    {
        timer.Stop();
        CancelModArtwork();
        PlayerHeads.Dispose();
        foreach (var item in view.Servers) item.Session.DetachSession();
        base.OnClosed(e);
    }

    async void WindowLoaded(object sender, RoutedEventArgs e)
    {
        timer.Start();
        await PerformAsync("Чтение списка серверов…", async _ =>
        {
            var imports = await Task.Run(storage.RecoverImports);
            int recovered = 0;
            int unavailable = imports.Errors.Length;
            int reattached = 0;
            foreach (var failure in imports.Errors)
                Report(new IOException(failure), "Не удалось завершить импорт");
            foreach (var server in storage.Servers)
            {
                try
                {
                    if (await Task.Run(() => ServerRestore.Recover(storage, server))) recovered++;
                    var item = await AddViewAsync(server, select: false);
                    if (item.Session.Running) reattached++;
                }
                catch (Exception ex)
                {
                    unavailable++;
                    Report(ex, $"Не удалось открыть «{server.Name}»");
                }
            }
            if (storage.Servers.Any(server => server.AutoStart)) UpdateStartup();
            if (unavailable == 0)
                view.Message = reattached > 0 ? $"Подключено к работающим серверам · {reattached}" :
                    imports.Recovered > 0 ? $"Завершено прерванных импортов · {imports.Recovered}" :
                    recovered > 0 ? $"Проверено незавершённых восстановлений · {recovered}" :
                    view.Servers.Count > 0 ? "Готово" : "Перетащите папку или архив сборки.";
            var backupRecoveryChecked = new HashSet<ServerView>();
            foreach (var item in view.Servers)
            {
                if (!TrackInterruptedBackup(item)) continue;
                backupRecoveryChecked.Add(item);
                if (interruptedBackups.TryGetValue(item, out var pending) && InterruptedBackupAction(item, pending) is { } action)
                    await RecoverInterruptedBackupAsync(item, pending, action);
            }
            if (Environment.GetCommandLineArgs().Contains("--autostart"))
                foreach (var server in view.Servers.Where(item => item.Model.AutoStart && !backupRecoveryChecked.Contains(item)))
                {
                    try { await LaunchAsync(server, interactive: false, CancellationToken.None); }
                    catch (Exception ex) { Report(ex, $"Автозапуск «{server.Model.Name}»"); }
                }
        });
    }

    async Task<ServerView> AddViewAsync(Server server, bool select)
    {
        var root = storage.Root(server);
        var pack = await Task.Run(() => InspectServer(root, server));
        var item = new ServerView(storage, server, pack);
        item.Session.Exited += result => Dispatcher.InvokeAsync(() => OnServerExited(item, result));
        if (item.Session.AttachSession()) item.RefreshFiles();
        item.PropertyChanged += (_, change) =>
        {
            if (change.PropertyName == nameof(ServerView.IsRunning))
                view.RefreshCatalogue(refilter: view.FilterMode != 0);
            else if (change.PropertyName is null && !string.IsNullOrWhiteSpace(view.Query))
                view.RefreshCatalogue();
        };
        view.Servers.Add(item);
        if (select) OpenServer(item);
        view.Refresh();
        return item;
    }

    static PackInfo InspectServer(string root, Server server, LaunchEntry? configured = null)
    {
        if (configured is null && !string.IsNullOrWhiteSpace(server.Entry) && string.IsNullOrWhiteSpace(server.CustomJavaArguments))
        {
            try { configured = ServerProcess.ResolveEntryFile(root, server.Entry); }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or FormatException) { }
        }
        bool inspectMods = string.IsNullOrWhiteSpace(server.CustomJavaArguments) &&
            (string.IsNullOrWhiteSpace(server.Entry) || configured is { Kind: EntryKind.Jar });
        try { inspectMods &= !PackInspector.Tokens(server.Jvm).Any(PackInspector.ChangesModDiscovery); }
        catch (FormatException) { inspectMods = false; }
        return PackInspector.Inspect(root, inspectMods, configured);
    }

    void CatalogueClick(object sender, RoutedEventArgs e) => view.Selected = null;

    void MinimizeWindowClick(object sender, RoutedEventArgs e) => SystemCommands.MinimizeWindow(this);
    void CloseWindowClick(object sender, RoutedEventArgs e) => SystemCommands.CloseWindow(this);
    void ToggleWindowSizeClick(object sender, RoutedEventArgs e)
    {
        if (WindowState == WindowState.Maximized) SystemCommands.RestoreWindow(this);
        else SystemCommands.MaximizeWindow(this);
    }

    void OpenDataClick(object sender, RoutedEventArgs e) => Open(storage.Data);

    void OnServerExited(ServerView item, ServerExit result)
    {
        if (result.Requested || closing || item.Session.Running) return;
        if (result.Code == 0 && result.WasReady) return;
        var issue = result.Issue ?? ServerIssue.FromExit(result.Code, result.WasReady);
        bool javaMismatch = !result.WasReady && issue.IsJavaVersionMismatch(result.JavaVersion);
        bool portConflict = !result.WasReady && issue.AddressInUse;
        if (portConflict && !result.PortRetry && result.AutomaticPort is { } automaticPort && item.Model.AutomaticPort == automaticPort)
        {
            item.RetryAt = null;
            item.PendingPortRetry = automaticPort;
            if (result.JavaRetry && item.Model.Java == 0) item.PendingJavaRetry = result.JavaVersion;
            view.Message = $"«{item.Model.Name}» · локальный порт занят. Повторяю запуск.";
            storage.Log(view.Message);
            item.Refresh();
            return;
        }
        if (javaMismatch) item.RetryAt = null;
        if (javaMismatch && item.Model.Java == 0 && !result.JavaRetry)
        {
            item.PendingJavaRetry = issue.RequiredJava;
            view.Message = $"«{item.Model.Name}» · требуется Java {issue.RequiredJava}. Повторяю запуск.";
            storage.Log(view.Message);
            item.Refresh();
            return;
        }
        view.Message = $"«{item.Model.Name}» · {issue.Message}";
        storage.Log(view.Message);
        if (!javaMismatch && !(portConflict && result.PortRetry) && item.Model.RestartOnCrash && item.ConsecutiveFailures < 5)
        {
            item.ConsecutiveFailures++;
            item.RetryAt = DateTimeOffset.Now.AddSeconds(Math.Max(5, item.Model.CrashDelay));
        }
        else if (!javaMismatch && !(portConflict && result.PortRetry) && item.ConsecutiveFailures >= 5) view.Message += " · Пять попыток рестарта исчерпаны.";
        item.Refresh();
        view.Refresh();
        System.Media.SystemSounds.Exclamation.Play();
    }

    async Task PerformAsync(string title, Func<CancellationToken, Task> work, bool cancel = false)
    {
        if (view.Busy || closing) return;
        view.Busy = true;
        view.CanCancel = cancel;
        view.TransferPercent = null;
        view.Message = title;
        using var ct = new CancellationTokenSource();
        operation = ct;
        try { await work(ct.Token); }
        catch (OperationCanceledException) when (ct.IsCancellationRequested) { view.Message = "Операция отменена."; }
        catch (Exception ex) { Report(ex, title.TrimEnd('…', '.')); }
        finally
        {
            operation = null;
            view.CanCancel = false;
            view.TransferPercent = null;
            view.Busy = false;
            view.Selected?.Refresh();
        }
    }

    void Report(Exception exception, string action)
    {
        var message = exception is OperationCanceledException ? "Истекло время ожидания источника."
            : exception.Message;
        view.Message = $"{action} · {message}";
        try { storage.Log($"{action}: {exception}"); }
        catch (IOException) { }
        catch (UnauthorizedAccessException) { }
    }

    void CancelClick(object sender, RoutedEventArgs e) => operation?.Cancel();

    void DragFiles(object sender, DragEventArgs e)
    {
        bool canCopy = view.Available && e.AllowedEffects.HasFlag(DragDropEffects.Copy) && ImportablePaths(e.Data) is not null;
        e.Effects = canCopy ? DragDropEffects.Copy : DragDropEffects.None;
        DropHint.Visibility = canCopy ? Visibility.Visible : Visibility.Collapsed;
        e.Handled = true;
    }

    void DragLeft(object sender, DragEventArgs e) => DropHint.Visibility = Visibility.Collapsed;

    static bool CanImport(string path)
    {
        if (Directory.Exists(path)) return true;
        if (!File.Exists(path)) return false;
        var extension = Path.GetExtension(path);
        return extension.Equals(".zip", StringComparison.OrdinalIgnoreCase) ||
            extension.Equals(".mrpack", StringComparison.OrdinalIgnoreCase) || Storage.TarSuffix(path) is not null;
    }

    internal static string[]? ImportablePaths(IDataObject data) =>
        data.GetDataPresent(DataFormats.FileDrop) && data.GetData(DataFormats.FileDrop) is string[] { Length: > 0 } paths &&
        paths.All(CanImport) ? paths : null;

    async void DropFiles(object sender, DragEventArgs e)
    {
        DropHint.Visibility = Visibility.Collapsed;
        e.Handled = true;
        if (view.Available && e.AllowedEffects.HasFlag(DragDropEffects.Copy) && ImportablePaths(e.Data) is { } paths)
            await ImportAsync(paths);
    }

    async void ImportClick(object sender, RoutedEventArgs e)
    {
        var dialog = new FormDialog(this, "Импорт сборки", "Продолжить");
        dialog.Hint("Менеджер скопирует файлы в свой каталог data/servers.");
        var choice = dialog.Choice("Источник", ["Архив сборки", "Папка сервера"]);
        if (dialog.ShowDialog() != true) return;
        if (choice.SelectedIndex == 0)
        {
            var pick = new OpenFileDialog { Filter = "Архивы сборок Minecraft|*.zip;*.tar;*.tar.gz;*.tgz;*.mrpack", Multiselect = true };
            if (pick.ShowDialog(this) == true) await ImportAsync(pick.FileNames);
        }
        else
        {
            var pick = new OpenFolderDialog { Title = "Выберите папку Minecraft-сервера" };
            if (pick.ShowDialog(this) == true) await ImportAsync([pick.FolderName]);
        }
    }

    internal Task ImportAsync(string[] paths) => PerformAsync("Подготовка импорта…", async ct =>
    {
        int imported = 0;
        string? lastError = null;
        ServerView? runAfterImport = null;
        for (var index = 0; index < paths.Length && !ct.IsCancellationRequested; index++)
        {
            var path = paths[index];
            var label = $"Импорт {index + 1} / {paths.Length} · {Path.GetFileName(Path.TrimEndingDirectorySeparator(path))}";
            view.TransferPercent = null;
            view.Message = $"{label} · подсчёт файлов…";
            bool copying = true;
            var progress = new Progress<TransferProgress>(value =>
            {
                if (!copying || ct.IsCancellationRequested) return;
                view.TransferPercent = value.TotalBytes < 0 ? null : value.Percent;
                view.Message = value.TotalBytes < 0 ? $"{label} · распаковано {value.Bytes / 1048576d:N1} МиБ · файлы {value.Files}" :
                    $"{label} · {value.Percent}% · {value.Bytes / 1048576d:N1} / {value.TotalBytes / 1048576d:N1} МиБ" +
                    $" · файлы {value.Files} / {value.TotalFiles}";
            });
            try
            {
                bool launch = false;
                var server = await storage.ImportAsync(path, ct: ct, progress: progress, configure: async (item, root, token) =>
                {
                    copying = false;
                    await ConfigureNewServerAsync(item, root, token, paths.Length == 1 ? () => launch = true : null);
                });
                copying = false;
                view.Message = $"{label} · чтение настроек запуска…";
                var added = await AddViewAsync(server, select: true);
                if (launch) runAfterImport = added;
                imported++;
            }
            catch (OperationCanceledException) when (ct.IsCancellationRequested) { break; }
            catch (Exception ex)
            {
                Report(ex, $"Импорт {Path.GetFileName(path)}");
                lastError = view.Message;
            }
            finally { copying = false; }
        }
        if (imported > 0) Tabs.SelectedIndex = 0;
        if (runAfterImport is not null)
        {
            await LaunchAfterSetupAsync(runAfterImport, ct);
            return;
        }
        if (ct.IsCancellationRequested && imported < paths.Length)
            view.Message = $"Импорт отменён · добавлено {imported} из {paths.Length}.";
        else
            view.Message = imported == paths.Length ? $"Импорт завершён · {imported}." :
                $"Импортировано {imported} из {paths.Length} · {lastError}";
    }, cancel: true);

    async void NewServerClick(object sender, RoutedEventArgs e)
    {
        var dialog = new FormDialog(this, "Создать сервер", "Скачать и подготовить");
        var loader = dialog.Choice("Загрузчик", Installer.Loaders);
        var version = dialog.Choice("Версия Minecraft", [], editable: true);
        var build = dialog.Choice("Сборка загрузчика", [], editable: true);
        build.Visibility = Visibility.Collapsed;
        using var ended = new CancellationTokenSource();
        var catalogues = new Dictionary<string, string[]>(StringComparer.Ordinal);
        var buildCatalogues = new Dictionary<(string Loader, string Version), PublishedBuild[]>();
        CancellationTokenSource? pending = null;
        CancellationTokenSource? pendingBuilds = null;
        (string Loader, string Version)? activeBuildCatalogue = null;
        PublishedBuild[] published = [];
        async Task RefreshBuildsAsync()
        {
            if (ended.IsCancellationRequested || loader.SelectedItem is not string selectedLoader) return;
            var key = (Loader: selectedLoader, Version: version.Text.Trim());
            if (key == activeBuildCatalogue) return;
            activeBuildCatalogue = key;
            pendingBuilds?.Cancel();
            pendingBuilds = null;
            published = [];
            build.Visibility = selectedLoader == "Vanilla" ? Visibility.Collapsed : Visibility.Visible;
            build.ItemsSource = published;
            build.Text = "";
            build.ToolTip = "Пустое поле позволяет подобрать сборку автоматически.";
            if (Installer.VersionCatalogue(selectedLoader) == "Vanilla" || !LoaderBootstrap.VersionId(key.Version)) return;

            using var request = CancellationTokenSource.CreateLinkedTokenSource(ended.Token);
            pendingBuilds = request;
            build.ToolTip = "Загрузка опубликованных сборок…";
            try
            {
                if (!buildCatalogues.TryGetValue(key, out var choices))
                {
                    await Task.Delay(200, request.Token);
                    buildCatalogues[key] = choices = await Installer.BuildsAsync(key.Loader, key.Version, request.Token);
                }
                if (request.IsCancellationRequested) return;
                var typed = build.Text;
                published = choices;
                build.ItemsSource = choices;
                if (typed.Length == 0) build.SelectedItem = choices.FirstOrDefault(choice => choice.Recommended);
                else build.Text = typed;
                build.ToolTip = choices.Any(choice => choice.Recommended)
                    ? "Можно оставить предложенную сборку или выбрать другую."
                    : "Выберите опубликованную сборку.";
            }
            catch (OperationCanceledException) when (request.IsCancellationRequested) { }
            catch (Exception ex)
            {
                if (!request.IsCancellationRequested)
                {
                    build.ToolTip = "Список сборок недоступен. Можно указать номер вручную.";
                    Report(ex, "Каталог сборок");
                }
            }
            finally { if (ReferenceEquals(pendingBuilds, request)) pendingBuilds = null; }
        }
        async Task RefreshVersionsAsync()
        {
            if (ended.IsCancellationRequested || loader.SelectedItem is not string selectedLoader) return;
            pending?.Cancel();
            using var request = CancellationTokenSource.CreateLinkedTokenSource(ended.Token);
            pending = request;
            var catalogue = Installer.VersionCatalogue(selectedLoader);
            var previous = version.SelectedItem as string;
            var typed = previous is null ? version.Text : "";
            version.ItemsSource = Array.Empty<string>();
            version.Text = typed;
            try
            {
                if (!catalogues.TryGetValue(catalogue, out var versions))
                    catalogues[catalogue] = versions = await Installer.VersionsAsync(catalogue, request.Token);
                if (request.IsCancellationRequested) return;
                string entered = version.Text;
                version.ItemsSource = versions;
                if (entered.Length == 0 && versions.Length != 0)
                    version.SelectedIndex = Math.Max(0, Array.IndexOf(versions, previous));
                else version.Text = entered;
                await RefreshBuildsAsync();
            }
            catch (OperationCanceledException) { }
            catch (Exception ex) { if (!request.IsCancellationRequested) Report(ex, "Каталог версий"); }
            finally { if (ReferenceEquals(pending, request)) pending = null; }
        }
        var versionText = DependencyPropertyDescriptor.FromProperty(ComboBox.TextProperty, typeof(ComboBox))!;
        EventHandler onVersionChanged = async (_, _) => await RefreshBuildsAsync();
        versionText.AddValueChanged(version, onVersionChanged);
        dialog.Loaded += async (_, _) => await Task.WhenAll(RefreshVersionsAsync(), RefreshBuildsAsync());
        loader.SelectionChanged += async (_, _) => await Task.WhenAll(RefreshVersionsAsync(), RefreshBuildsAsync());
        dialog.Validate(() =>
        {
            if (string.IsNullOrWhiteSpace(version.Text)) return "Укажите версию Minecraft.";
            if (!string.IsNullOrWhiteSpace(build.Text) || build.SelectedItem is PublishedBuild) return null;
            if (pendingBuilds is not null) return "Дождитесь списка сборок.";
            return published.Length == 0 || published.Any(choice => choice.Recommended) ? null : "Выберите сборку из списка.";
        });
        dialog.Closed += (_, _) =>
        {
            versionText.RemoveValueChanged(version, onVersionChanged);
            ended.Cancel();
        };
        if (dialog.ShowDialog() != true) return;
        var enteredBuild = build.Text.Trim();
        var buildId = build.SelectedItem is PublishedBuild selected && enteredBuild == selected.ToString() ? selected.Id : enteredBuild;
        await PerformAsync("Подготовка сервера…", ct => AddPreparedServerAsync(configure =>
            installer.CreateAsync("", version.Text.Trim(), (string)loader.SelectedItem, buildId, Progress, ct, configure), ct), cancel: true);
    }

    async void PrepareClick(object sender, RoutedEventArgs e)
    {
        var item = view.Selected;
        if (item is null || !item.CanPrepare) return;
        await PrepareModrinthAsync(item);
    }

    async Task PrepareModrinthAsync(ServerView item)
    {
        var dialog = new FormDialog(this, "Подготовить сервер Modrinth", "Подготовить");
        dialog.Hint("Будет создана отдельная серверная копия. Файлы с пометкой «только клиент» пропускаются.");
        var optional = dialog.Check("Включить необязательные серверные файлы");
        if (dialog.ShowDialog() != true) return;
        await PerformAsync("Установка сборки Modrinth…", ct => AddPreparedServerAsync(configure =>
            installer.PrepareModrinthAsync(item.Root, item.Name + " — сервер", optional.IsChecked == true, Progress, ct, configure), ct), cancel: true);
    }

    async void PreparePrismClick(object sender, RoutedEventArgs e)
    {
        if (view.Selected is { CanPreparePrism: true } item) await PreparePrismAsync(item);
    }

    Task PreparePrismAsync(ServerView item) => PerformAsync("Чтение профиля Prism…", async ct =>
    {
        var profile = await Task.Run(() => PrismProfile.Read(item.Root), ct);
        if (!profile.HasServerRecipe) throw new IOException("Профиль требует ручной настройки загрузчика.");
        var mods = profile.Loader == "Vanilla" ? [] : await Task.Run(() => profile.Modules(item.Root, ct), ct);
        var serverMods = mods.Count(mod => !mod.Plugin && mod.Side is "Сервер" or "Обе стороны");
        var unknown = mods.Count(mod => !mod.Plugin && mod.Side is not ("Сервер" or "Обе стороны" or "Клиент"));
        var dialog = new FormDialog(this, "Подготовить сервер из Prism", "Подготовить");
        var loader = profile.LoaderVersion.Length == 0 ? profile.Loader : $"{profile.Loader} {profile.LoaderVersion}";
        dialog.Hint($"Отдельная серверная установка Minecraft {profile.Minecraft} · {loader}.");
        if (profile.ExtraComponents.Length > 0)
            dialog.Hint($"Дополнительные компоненты требуют ручной настройки: {string.Join(", ", profile.ExtraComponents.Take(8))}.");
        dialog.Hint("В серверную папку попадут выбранные конфигурации и локальные моды.");
        if (serverMods > 0) dialog.Hint($"Модов с отметкой поддержки сервера: {serverMods}.");
        var includeUnknown = unknown > 0 ? dialog.Check($"Перенести моды с неизвестной стороной ({unknown})") : null;
        var config = dialog.Check("Перенести конфигурации и серверные скрипты сборки");
        config.IsChecked = profile.Loader != "Vanilla";
        if (dialog.ShowDialog() != true) { view.Message = "Подготовка сервера отменена."; return; }
        await AddPreparedServerAsync(configure => installer.PreparePrismAsync(item.Root, profile, item.Name + " — сервер",
            includeUnknown?.IsChecked == true, config.IsChecked == true, Progress, ct, configure), ct);
    }, cancel: true);

    async void PrepareLoaderClick(object sender, RoutedEventArgs e)
    {
        if (view.Selected is { CanPrepareLoader: true } item) await PrepareLoaderAsync(item);
    }

    Task PrepareLoaderAsync(ServerView item) => PerformAsync("Анализ серверной сборки…", async ct =>
    {
        item.Pack = await Task.Run(() => InspectServer(item.Root, item.Model), ct);
        if (item.Pack.Bootstrap is not { } bootstrap)
            throw new IOException(item.Pack.PreparationProblem ?? "Подготовка недоступна для текущего состава сборки. Проверьте настройки запуска.");
        await PrepareLoaderCopyAsync(item, bootstrap, ct);
    }, cancel: true);

    async Task PrepareLoaderCopyAsync(ServerView item, LoaderBootstrap bootstrap, CancellationToken ct)
    {
        var dialog = new FormDialog(this, "Подготовить серверную копию", bootstrap.RepairsLibraries ? "Восстановить" : "Подготовить");
        dialog.Hint($"Minecraft {bootstrap.Minecraft} · {bootstrap.Loader} {bootstrap.Version}");
        if (bootstrap.RepairsLibraries) dialog.Hint("В сборке не хватает файлов загрузчика. Менеджер установит файлы этой версии.");
        dialog.Hint("Менеджер скачает и проверит файлы официального загрузчика. Миры, моды и настройки попадут в отдельную копию.");
        dialog.Hint("Для запуска копии используются файлы новой установки. Исходные файлы остаются в папке сборки.");
        if (bootstrap.Heap is { } heap)
        {
            var origin = bootstrap.FromServerPackCreator && !bootstrap.RepairsLibraries ? "из variables.txt" : "из сборки";
            dialog.Hint($"Память {origin} · начальная {(heap.Min == 0 ? "авто" : $"{heap.Min:N0} МиБ")} · лимит {(heap.Max == 0 ? "авто" : $"{heap.Max:N0} МиБ")}.");
        }
        if (dialog.ShowDialog() != true) { view.Message = "Подготовка сервера отменена."; return; }
        await AddPreparedServerAsync(configure => installer.PrepareBootstrapAsync(item.Root, bootstrap, item.Name + " — сервер",
            Progress, ct, configure), ct);
    }

    void FindPackClick(object sender, RoutedEventArgs e)
    {
        if (view.Selected is { } item)
        {
            var url = item.CanPrepare ? "https://modrinth.com/modpacks?q=" : "https://www.curseforge.com/minecraft/search?class=modpacks&search=";
            var name = item.Model.Name;
            try
            {
                var manifest = Storage.Within(item.Root, item.CanPrepare ? "modrinth.index.json" : "manifest.json");
                if (File.Exists(manifest) && new FileInfo(manifest).Length < 4 * 1024 * 1024)
                {
                    using var json = System.Text.Json.JsonDocument.Parse(File.ReadAllText(manifest));
                    if (PackInspector.Value(json.RootElement, "name") is { Length: > 0 } title) name = title;
                }
            }
            catch (Exception ex) when (ex is IOException or System.Text.Json.JsonException) { }
            Open(url + Uri.EscapeDataString(name));
        }
    }

    async void RefreshClick(object sender, RoutedEventArgs e)
    {
        if (view.Selected is not { } item) return;
        await PerformAsync("Анализ сборки…", async _ =>
        {
            item.Pack = await Task.Run(() => InspectServer(item.Root, item.Model));
            item.RefreshFiles();
            view.Message = "Анализ завершён.";
        });
    }

    async void HeaderPowerClick(object sender, RoutedEventArgs e)
    {
        if (view.Selected is not { } item) return;
        if (item.IsRunning) await StopServerAsync(item);
        else await StartServerAsync(item);
    }

    void OpenActionMenu(object sender, RoutedEventArgs e)
    {
        if (sender is not Button { ContextMenu: { } menu } anchor) return;
        menu.PlacementTarget = anchor;
        menu.IsOpen = true;
    }

    void ActionMenuOpened(object sender, RoutedEventArgs e)
    {
        if (sender is ContextMenu menu) ControlAppearance.Reveal(menu, 140);
    }

    void CatalogueVisibilityChanged(object sender, DependencyPropertyChangedEventArgs e)
    {
        if (sender is ServerCatalogue { IsVisible: true } catalogue) ControlAppearance.Reveal(catalogue);
    }

    void AnalysisExpanded(object sender, RoutedEventArgs e)
    {
        if (sender is Expander { Content: FrameworkElement content }) ControlAppearance.Reveal(content, 140);
    }

    async void ToggleCatalogueServer(ServerView item)
    {
        if (item.IsRunning) await StopServerAsync(item);
        else await StartServerAsync(item);
    }

    async Task StartServerAsync(ServerView item)
    {
        if (!view.Available || item.IsRunning) return;
        if (item.Pack.Kind == PackKind.ClientPack && item.CanPrepare && !item.HasManualLaunch)
        {
            await PrepareModrinthAsync(item);
            return;
        }
        if (item.CanPreparePrism && !item.HasManualLaunch)
        {
            await PreparePrismAsync(item);
            return;
        }
        item.RetryAt = null;
        item.ConsecutiveFailures = 0;
        await PerformAsync("Запуск сервера…", async ct => await LaunchAsync(item, interactive: true, ct), cancel: true);
    }

    async Task<bool> LaunchAsync(ServerView item, bool interactive, CancellationToken ct)
    {
        if (item.Session.Running) return false;
        int requiredJava = item.PendingJavaRetry;
        var retryPort = item.PendingPortRetry;
        item.PendingJavaRetry = 0;
        item.PendingPortRetry = null;
        item.PreparationIssue = null;
        try { return await RequestLaunchAsync(item, interactive, ct, requiredJava, retryPort); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or FormatException or InvalidOperationException
            or System.ComponentModel.Win32Exception or System.Text.Json.JsonException)
        {
            item.PreparationIssue = ex is ServerLaunchException problem ? problem.Issue : new(ServerIssueKind.Retry, ex.Message);
            if (interactive) OpenServer(item);
            throw;
        }
        finally
        {
            if (requiredJava > 0 || retryPort is not null) item.Refresh();
        }
    }

    async Task<bool> RequestLaunchAsync(ServerView item, bool interactive, CancellationToken ct, int requiredJava, AutomaticLocalPort? retryPort)
    {
        var model = item.Model;
        if (ServerRestore.IsPending(storage, model))
            throw new IOException("Сначала завершите восстановление сервера. Для проверки перезапустите менеджер.");
        item.Pack = await Task.Run(() => InspectServer(item.Root, item.Model), ct);
        if (!item.HasManualLaunch && item.Pack.Bootstrap is { } bootstrap)
        {
            if (!interactive) throw new ServerLaunchException(new(ServerIssueKind.Retry,
                "Подготовьте серверную копию с загрузчиком перед автозапуском."));
            await PrepareLoaderCopyAsync(item, bootstrap, ct);
            return false;
        }
        if (!item.HasManualLaunch && item.Pack.JarChoices.Length > 0)
        {
            if (!interactive) throw new ServerLaunchException(new(ServerIssueKind.Entry, "В сборке несколько серверных JAR. Откройте сервер и выберите файл запуска."));
            var choice = ChooseServerJar(item.Pack, importing: false);
            if (choice is null) { view.Message = "Запуск отменён."; return false; }
            var selected = ServerProcess.ResolveEntryFile(item.Root, choice.File);
            var selectedPack = await Task.Run(() => InspectServer(item.Root, model, selected), ct);
            var previous = model.Entry;
            model.Entry = choice.File;
            try { storage.Save(); }
            catch { model.Entry = previous; throw; }
            item.Pack = selectedPack;
            if (view.Selected == item) FillSettings(model);
        }
        if (item.Pack.PreparationProblem is { } problem && !item.HasManualLaunch)
            throw new ServerLaunchException(new(ServerIssueKind.Entry, problem));
        if (item.Pack.Entry is null && !item.HasManualLaunch && item.Pack.Kind is PackKind.Client or PackKind.ClientPack)
            throw new ServerLaunchException(new(ServerIssueKind.ServerPack,
                "В этой папке найдены файлы клиента Minecraft. Для запуска скачайте и импортируйте серверный пакет сборки."));
        LaunchEntry entry;
        try { entry = item.Session.Resolve(item.Pack); }
        catch (Exception ex) when (ex is IOException or FormatException)
        {
            throw new ServerLaunchException(new(ServerIssueKind.Entry, ex.Message), ex);
        }
        var working = entry.WorkingFolder == "." ? item.Root : Storage.Within(item.Root, entry.WorkingFolder);
        if (item.Session.JavaVersion(item.Pack, entry, requiredJava) == 0 &&
            PackInspector.MissingLauncherGame(item.Root, working, entry, model.Jvm) is null)
            throw new ServerLaunchException(new(ServerIssueKind.Java, "Версия Java не распознана. Укажите версию, которую требует эта сборка. Менеджер скачает её автоматически."));
        // The EULA and the server configuration are read by Minecraft from its working directory.
        if (!model.EulaApproved || !ServerFiles.AcceptedEula(working))
        {
            if (!interactive) throw new IOException("Откройте сервер вручную и примите Minecraft EULA.");
            var dialog = new FormDialog(this, "Условия Minecraft", "Принять и продолжить");
            dialog.Hint("Запускайте сборки, которым доверяете. Серверный JAR и его моды будут выполняться от вашего имени.");
            dialog.Link("Открыть Minecraft EULA", () => Open(MinecraftEulaUrl));
            dialog.Require(dialog.Check("Я принимаю Minecraft EULA"));
            if (dialog.ShowDialog() != true) { view.Message = "Запуск отменён."; return false; }
            ServerFiles.SetWithSnapshot(storage, model, "eula", "true", Path.GetRelativePath(item.Root, Path.Combine(working, "eula.txt")));
            model.EulaApproved = true;
            storage.Save();
        }
        var script = ServerProcess.ScriptToExecute(entry, model, working);
        if (script is not null)
        {
            var path = Storage.Within(item.Root, script);
            (string Text, string Digest) review;
            try { review = await ServerProcess.ReadBatchReviewAsync(path, ct); }
            catch (IOException ex) { throw new ServerLaunchException(new(ServerIssueKind.Entry, ex.Message), ex); }
            if (model.ScriptApproval != review.Digest)
            {
                if (!interactive) throw new IOException("Сценарий запуска изменился или ещё не подтверждён.");
                var dialog = new FormDialog(this, "Проверка сценария запуска", "Разрешить выполнение");
                dialog.Hint("Windows выполнит этот сценарий от вашего имени. Проверьте также файлы и программы, которые он вызывает.");
                dialog.Text(script, review.Text, multiline: true).IsReadOnly = true;
                dialog.Require(dialog.Check("Разрешаю выполнить показанный BAT/CMD"));
                if (dialog.ShowDialog() != true) { view.Message = "Запуск отменён."; return false; }
                if (review.Digest != await ServerProcess.ScriptDigestAsync(path)) throw new IOException("Сценарий изменился во время просмотра.");
                model.ScriptApproval = review.Digest;
                storage.Save();
            }
        }
        var host = ServerFiles.BindHost(working);
        var network = ServerFiles.NetworkSignature(host, ServerFiles.Port(working));
        var loopback = host.Equals("localhost", StringComparison.OrdinalIgnoreCase) || ServerFiles.LocalBindAddress(host) is not null;
        if (!loopback && model.NetworkApproval != network)
        {
            if (!interactive) throw new IOException("Подтвердите настройки сети при ручном запуске.");
            var dialog = new FormDialog(this, "Доступ к серверу", "Продолжить");
            dialog.Hint($"Адрес в сборке: {(host.Length == 0 ? "все интерфейсы" : host)} · порт {ServerFiles.Port(working)}.");
            var shared = dialog.Check("Разрешить текущую привязку к сети");
            dialog.Hint("Без этой отметки сервер будет доступен только с этого компьютера (127.0.0.1).");
            if (dialog.ShowDialog() != true) { view.Message = "Запуск отменён."; return false; }
            if (shared.IsChecked == true) model.NetworkApproval = network;
            else
            {
                ServerFiles.SetWithSnapshot(storage, model, "server-ip", "127.0.0.1",
                    Path.GetRelativePath(item.Root, Path.Combine(working, "server.properties")));
                model.NetworkApproval = "";
                item.RefreshFiles();
            }
            storage.Save();
        }
        HashSet<int>? reservedPorts = null;
        if (model.AutomaticPort is not null)
        {
            var folders = CatalogueNetworkFolders(model);
            reservedPorts = await Task.Run(() => ReadCataloguePorts(folders, ct), ct);
        }
        var previousAutomaticPort = model.AutomaticPort;
        await item.Session.StartAsync(item.Pack, java, Progress, ct, requiredJava, reservedPorts, retryPort);
        if (item.Pack.ManagedEntryRecovery is not null || item.Pack.LibraryRepair is not null)
            item.Pack = await Task.Run(() => InspectServer(item.Root, item.Model));
        item.RefreshFiles(working);
        if (item == view.Selected && previousAutomaticPort != model.AutomaticPort && worldDraft is { } draft && ReadWorldForm() == draft.Initial)
        {
            worldDraft = null;
            if (Tabs.SelectedItem == WorldTab) LoadWorldSettings();
        }
        item.Refresh();
        if (interactive && (view.Selected == item || !item.Session.Running)) OpenServerConsole(item);
        if (item.Session.Running) view.Message = $"Запрос запуска отправлен · «{model.Name}». Подробности в консоли.";
        return item.Session.Running;
    }

    Task StopServerAsync(ServerView item) =>
        PerformAsync("Сохранение мира и остановка…", async _ =>
        {
            await item.Session.StopAsync();
            item.RetryAt = null;
            item.Refresh();
            view.Message = $"«{item.Model.Name}» остановлен.";
        });

    async void RestartClick(object sender, RoutedEventArgs e)
    {
        if (view.Selected is not { } item) return;
        await PerformAsync("Перезапуск сервера…", async ct =>
        {
            await item.Session.StopAsync();
            await LaunchAsync(item, interactive: true, ct);
        });
    }

    async void ForceStopClick(object sender, RoutedEventArgs e)
    {
        if (view.Selected is not { Session.Running: true } item) return;
        if (Confirm("Принудительное завершение", "Несохранённые данные мира могут быть потеряны. Завершить процесс и его дочерние процессы?"))
            await PerformAsync("Завершение процесса…", _ => item.Session.TerminateAsync());
    }

    void UpdateStartup()
    {
        var executable = App.ExecutablePath;
        const string name = "WitherServerManager";
        var value = $"\"{executable}\" --autostart";
        using var key = Registry.CurrentUser.CreateSubKey(@"Software\Microsoft\Windows\CurrentVersion\Run");
        if (storage.Servers.Any(server => server.AutoStart))
        {
            if (!string.Equals(key.GetValue(name) as string, value, StringComparison.OrdinalIgnoreCase)) key.SetValue(name, value);
        }
        else if (string.Equals(key.GetValue(name) as string, value, StringComparison.OrdinalIgnoreCase))
            key.DeleteValue(name, throwOnMissingValue: false);
    }

    async void WindowClosing(object? sender, CancelEventArgs e)
    {
        if (closeApproved) return;
        if (view.Busy || closing) { e.Cancel = true; return; }
        var active = view.Servers.Where(item => item.Session.Running).ToArray();
        if (active.Length == 0) return;
        e.Cancel = true;
        if (!Confirm("Закрыть менеджер", $"Сохранить миры и остановить серверы ({active.Length}) перед выходом?")) return;
        closing = true;
        view.Busy = true;
        view.Message = "Сохранение миров и завершение процессов…";
        try
        {
            await Task.WhenAll(active.Select(item => item.Session.StopAsync()));
            closeApproved = true;
            Close();
        }
        catch (Exception ex) { Report(ex, "Выход"); }
        finally { closing = false; view.Busy = false; }
    }

    async void Tick(object? sender, EventArgs e)
    {
        if (closing) return;
        view.ExpireMessage(DateTimeOffset.UtcNow);
        foreach (var item in view.Servers) item.Refresh();
        RefreshConsole();
        if (view.Busy) return;
        if (view.Servers.FirstOrDefault(item => (item.PendingPortRetry is not null || item.PendingJavaRetry > 0) &&
            !item.IsRunning && !interruptedBackups.ContainsKey(item)) is { } startupRetry)
        {
            var message = startupRetry.PendingPortRetry is not null ? "Повторный запуск сервера после конфликта порта…" : "Повторный запуск с подходящей Java…";
            await PerformAsync(message, ct => LaunchAsync(startupRetry, interactive: false, ct), cancel: true);
            return;
        }
        if (DateTimeOffset.Now < nextAutomation) return;
        nextAutomation = DateTimeOffset.Now.AddSeconds(5);
        view.Refresh();
        foreach (var (item, pending) in interruptedBackups.ToArray())
        {
            if (InterruptedBackupAction(item, pending) is not { } action) continue;
            await PerformAsync("Проверка прерванного копирования…", _ => RecoverInterruptedBackupAsync(item, pending, action));
            return;
        }
        var now = DateTimeOffset.Now;
        foreach (var item in view.Servers)
        {
            if (interruptedBackups.ContainsKey(item)) continue;
            var model = item.Model;
            if (item.Session.Started is { } alive && item.Session.Ready && now - alive > TimeSpan.FromMinutes(10)) item.ConsecutiveFailures = 0;
            if (item.RetryAt is { } retry && now >= retry && !item.Session.Running)
            {
                item.RetryAt = null;
                await PerformAsync("Автоматический рестарт…", async ct => await LaunchAsync(item, interactive: false, ct));
                return;
            }
            if (model.BackupHours > 0 && now - (model.LastBackup ?? model.BackupScheduleSince ?? item.AddedAt) >= TimeSpan.FromHours(model.BackupHours) && now >= item.BackupCheck)
            {
                item.BackupCheck = now.AddMinutes(5);
                await RunBackupAsync(item, scheduled: true);
                return;
            }
            if (model.RestartHours > 0 && item.Session.Ready && item.Session.Started is { } started
                && now - started >= TimeSpan.FromHours(model.RestartHours))
            {
                await PerformAsync("Плановый перезапуск…", async ct =>
                {
                    await item.Session.StopAsync();
                    await LaunchAsync(item, interactive: false, ct);
                });
                return;
            }
        }
    }

    static async Task<LocalServerStatus> CheckLocalStatusAsync(ServerView item, CancellationToken ct)
    {
        var root = item.NetworkRoot;
        var session = item.Session.Started;
        var status = await item.Session.CheckNetworkAsync(root, ct);
        if (!ct.IsCancellationRequested && item.Session.Started == session && item.NetworkRoot == root)
            item.RecordLocalStatus(status, session);
        return status;
    }

    bool Confirm(string title, string message)
    {
        var dialog = new FormDialog(this, title, "Подтвердить", defaultToCancel: true);
        dialog.Hint(message);
        return dialog.ShowDialog() == true;
    }

    void LicensesClick(object sender, RoutedEventArgs e)
    {
        var assembly = typeof(App).Assembly;
        var notices = new List<string>();
        foreach (var resource in new[] { "Licenses.DotNet", "Licenses.Wpf", "Licenses.DotNetThirdParty",
            "Licenses.SkiaSharp", "Licenses.SkiaSharpThirdParty" })
        {
            using var stream = assembly.GetManifestResourceStream(resource);
            if (stream is null) continue;
            using var reader = new StreamReader(stream);
            notices.Add(reader.ReadToEnd());
        }
        var dialog = new FormDialog(this, "Лицензии компонентов", "Готово", showCancel: false);
        var text = dialog.Text("Лицензионные уведомления", string.Join(Environment.NewLine + Environment.NewLine, notices), multiline: true);
        text.IsReadOnly = true;
        text.TextWrapping = TextWrapping.Wrap;
        dialog.ShowDialog();
    }

    void Open(string path)
    {
        try { Process.Start(new ProcessStartInfo(path) { UseShellExecute = true }); }
        catch (Exception ex) { Report(ex, "Открытие"); }
    }
}
