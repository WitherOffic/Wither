using System.Collections;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Input;

namespace WitherServerManager;

public partial class MainWindow
{
    string? modWorkingRoot;
    sealed record BackupRow(string Path)
    {
        public string Label
        {
            get
            {
                var info = new FileInfo(Path);
                return $"{info.CreationTime:g} · {info.Length / 1048576d:N1} МиБ · {info.Name[..Math.Min(info.Name.Length, 26)]}";
            }
        }
    }

    sealed record RestoreRow(string Path)
    {
        public string Label => ServerFiles.RestoreHistoryTime(Path).ToLocalTime().ToString("dd.MM.yyyy HH:mm:ss");
    }

    void OpenServer(ServerView item)
    {
        if (view.Selected == item) return;
        view.Selected = item;
        FillSettings(item.Model);
        worldDraft = null;
        ResetMods();
        AllowedList.ItemsSource = null;
        PlayerName.Clear();
        whitelistLoaded = null;
        SetWhitelistAccess(null);
        CloseConsoleView();
        LogText.Clear();
        Tabs.SelectedIndex = 0;
        LogSource.SelectedIndex = 0;
        RefreshTab();
    }

    void OpenServerConsole(ServerView item)
    {
        OpenServer(item);
        Tabs.SelectedItem = ConsoleTab;
    }

    async void LaunchIssueClick(object sender, RoutedEventArgs e)
    {
        if (!view.Available || view.Selected is not { LaunchIssue: { } issue } item) return;
        switch (issue.Kind)
        {
            case ServerIssueKind.Entry:
            case ServerIssueKind.Java:
            case ServerIssueKind.Memory:
                Tabs.SelectedItem = LaunchTab;
                var field = issue.Kind == ServerIssueKind.Entry ? EntryFile : issue.Kind == ServerIssueKind.Java ? JavaVersion : MaxRam;
                await Dispatcher.InvokeAsync(() =>
                {
                    field.BringIntoView();
                    field.Focus();
                }, System.Windows.Threading.DispatcherPriority.Input);
                break;
            case ServerIssueKind.Network:
                Tabs.SelectedItem = WorldTab;
                break;
            case ServerIssueKind.Mods:
                if (issue.AffectedMod is not null && (ModList.ItemsSource is null || modWorkingRoot != item.NetworkRoot))
                    await LoadModsAsync();
                if (view.Selected != item) break;
                Tabs.SelectedItem = ModsTab;
                if (issue.AffectedMod is { } affected && modWorkingRoot == item.NetworkRoot)
                    FocusLaunchMod(affected, issue.DependencyMod);
                break;
            case ServerIssueKind.Logs:
                LogText.Clear();
                LogSource.SelectedIndex = 0;
                Tabs.SelectedItem = LogsTab;
                if (LogText.Text.Length == 0) LoadSelectedLog();
                break;
            case ServerIssueKind.World:
                Open(item.NetworkRoot);
                break;
            case ServerIssueKind.ServerPack:
                FindPackClick(sender, e);
                break;
            case ServerIssueKind.Retry:
                await StartServerAsync(item);
                break;
            default:
                OpenServerConsole(item);
                break;
        }
    }

    void TabChanged(object sender, SelectionChangedEventArgs e)
    {
        if (e.OriginalSource != Tabs) return;
        if (Tabs.SelectedItem != ModsTab) CancelModArtwork();
        RefreshTab();
        if (Tabs.SelectedItem is TabItem item) item.BringIntoView();
        if (Tabs.Template?.FindName("PART_SelectedContentHost", Tabs) is FrameworkElement surface) ControlAppearance.Reveal(surface);
    }

    void RefreshTab()
    {
        if (view.Selected is null || Tabs is null) return;
        if (Tabs.SelectedItem == ConsoleTab || Tabs.SelectedItem == OverviewTab) RefreshConsole();
        else if (Tabs.SelectedItem == ModsTab)
        {
            if (ModList.ItemsSource is not ListCollectionView files || modWorkingRoot != view.Selected.NetworkRoot) _ = LoadModsAsync();
            else LoadModArtwork(view.Selected, view.Selected.NetworkRoot, ((IEnumerable)files.SourceCollection).OfType<ModFile>());
        }
        else if (Tabs.SelectedItem == WorldTab && (worldDraft is null || worldDraft.Root != view.Selected.NetworkRoot)) LoadWorldSettings();
        else if (Tabs.SelectedItem == PlayersTab) LoadWhitelist();
        else if (Tabs.SelectedItem == BackupsTab) LoadBackups();
        else if (Tabs.SelectedItem == LogsTab && LogText.Text.Length == 0) LoadSelectedLog();
    }

    void OpenFolderClick(object sender, RoutedEventArgs e)
    {
        if (view.Selected is { } item) Open(item.Root);
    }

    async void DeleteServerClick(object sender, RoutedEventArgs e)
    {
        if (!view.CanEdit || view.Selected is not { } item) return;
        var dialog = new FormDialog(this, "Удалить сервер", "Удалить сервер", defaultToCancel: true);
        dialog.Hint($"«{item.Name}» исчезнет из каталога. Папка сервера переместится в data\\removed-servers, резервные копии останутся доступны на диске.");
        if (dialog.ShowDialog() != true) return;
        await PerformAsync("Удаление сервера…", _ =>
        {
            var destination = storage.RemoveServer(item.Model);
            item.Session.DetachSession();
            consoleReadings.Remove(item);
            if (overviewServer == item)
            {
                overviewServer = null;
                overviewFrame = ConsoleFrame.Empty;
            }
            ResetMods();
            view.Selected = null;
            view.Servers.Remove(item);
            if (item.Model.AutoStart) UpdateStartup();
            view.Message = destination.Length == 0 ? $"«{item.Name}» удалён из каталога." : $"«{item.Name}» перемещён в папку удалённых серверов.";
            return Task.CompletedTask;
        });
    }

    async void TcpClick(object sender, RoutedEventArgs e)
    {
        if (view.Selected is not { } item) return;
        await PerformAsync("Проверка Minecraft на этом компьютере…", async ct =>
        {
            view.Message = (await CheckLocalStatusAsync(item, ct)).Summary;
        }, cancel: true);
    }

    async void PublicTcpClick(object sender, RoutedEventArgs e)
    {
        if (view.Selected is not { } item) return;
        var dialog = new FormDialog(this, "Доступность из Интернета", "Отправить адрес и проверить");
        dialog.Hint("Сервис mcsrvstat.us получит введённый публичный адрес и порт для запроса статуса Java Edition. Результат сервиса может быть кеширован.");
        var host = dialog.Text("Публичный IP или домен");
        var port = dialog.Text("Внешний TCP-порт", ServerFiles.Port(item.NetworkRoot).ToString());
        if (dialog.ShowDialog() != true) return;
        await PerformAsync("Внешняя проверка Minecraft…", async ct =>
        {
            var online = await ServerFiles.CheckPublicAsync(host.Text.Trim().Trim('[', ']'), Number(port, "Порт", 1, 65535), ct);
            view.Message = online ? "Внешний сервис получил ответ Minecraft."
                : "Внешний сервис не получил ответ Minecraft. Проверьте привязку, порт и проброс.";
        }, cancel: true);
    }

    async void PauseClick(object sender, RoutedEventArgs e)
    {
        if (view.Selected is not { PauseDelay: int current, Session.Running: false } item) return;
        var dialog = new FormDialog(this, "Пауза тиков без игроков", "Сохранить");
        dialog.Hint("Ноль выключает паузу. Для проверки после сохранения запустите сервер, дождитесь статуса паузы на вкладке «Обзор» и войдите в игру.");
        if (item.Pack.Loader is not "Vanilla")
            dialog.Hint("При пустом сервере фоновые задачи модов и плагинов могут ждать следующего входа игрока.");
        var relative = item.WorkingRelative("server.properties");
        var seconds = dialog.Text("Задержка, секунды", current.ToString(System.Globalization.CultureInfo.InvariantCulture));
        if (dialog.ShowDialog() != true) return;
        await PerformAsync("Изменение паузы тиков…", _ =>
        {
            var time = Number(seconds, "Задержка", 0, 86400);
            SessionProtocol.RequireStopped(storage, item.Model);
            if (IdleTickPause.ReadDelay(item.NetworkRoot, item.Pack) != current)
                throw new IOException("Задержка изменилась после открытия окна. Откройте настройку ещё раз.");
            if (time == current)
            {
                view.Message = "Задержка паузы уже настроена.";
                return Task.CompletedTask;
            }
            ServerFiles.SetWithSnapshot(storage, item.Model, IdleTickPause.Property, time.ToString(System.Globalization.CultureInfo.InvariantCulture), relative);
            item.RefreshFiles();
            view.Message = "Настройка паузы сохранена.";
            return Task.CompletedTask;
        });
    }

    async void LoadModsClick(object sender, RoutedEventArgs e) => await LoadModsAsync();

    async void AddAddonClick(object sender, RoutedEventArgs e)
    {
        if (!view.CanEdit || view.Selected is not { } item) return;
        var picker = new Microsoft.Win32.OpenFileDialog
        {
            Title = "Выберите моды или плагины", Filter = "Файлы JAR (*.jar)|*.jar", Multiselect = true
        };
        if (picker.ShowDialog(this) == true) await ImportAddonsAsync(item, picker.FileNames);
    }

    internal Task ImportAddonsAsync(ServerView item, string[] files) => PerformAsync("Проверка выбранных JAR…", async ct =>
    {
        if (item.Session.Running) throw new IOException("Остановите сервер перед добавлением файлов.");
        var working = item.NetworkRoot;
        bool copying = true;
        var progress = new Progress<TransferProgress>(value =>
        {
            if (!copying || ct.IsCancellationRequested) return;
            view.TransferPercent = value.Percent;
            view.Message = $"Проверка JAR · {value.Percent}% · {value.Files} / {value.TotalFiles} файлов";
        });
        AddonImport batch;
        try { batch = await Task.Run(() => AddonImport.Prepare(storage, files, ct, progress), ct); }
        finally { copying = false; view.TransferPercent = null; }
        using (batch)
        {
            var list = batch.Files.ToArray();
            var dialog = new FormDialog(this, "Добавить моды и плагины", "Добавить");
            dialog.Hint($"Сервер «{item.Name}». Выбрано файлов: {list.Length}. Добавляйте JAR из источников, которым доверяете.");
            foreach (var entry in list.Take(12))
                dialog.Hint($"{entry.File} · {entry.Type}" + (entry.Format.Length == 0 ? "" : $" · {entry.Format}") +
                    (entry.Side == "Клиент" ? " · только для клиента" : ""));
            if (list.Length > 12) dialog.Hint($"Ещё файлов: {list.Length - 12}.");
            if (list.Any(entry => entry.Side == "Клиент")) dialog.Hint("Файлы с пометкой «только для клиента» будут добавлены выключенными.");
            var unsupported = list.Any(entry =>
                item.Pack.Loader == "Vanilla" || entry.Plugin && item.Pack.Loader is "Fabric" or "Quilt" or "Forge" or "NeoForge" ||
                !entry.Plugin && item.Pack.Loader is "Paper" or "Purpur" or "Folia" or "Spigot" or "Bukkit");
            if (unsupported) dialog.Hint("Для части файлов нужен совместимый загрузчик.");
            var disabled = dialog.Check("Добавить все выключенными");
            disabled.IsChecked = unsupported;
            if (dialog.ShowDialog() != true) { view.Message = "Добавление файлов отменено."; return; }
            if (item.NetworkRoot != working || item.Session.Running) throw new IOException("Рабочая папка или состояние сервера изменились.");
            var allDisabled = disabled.IsChecked == true;
            var result = await Task.Run(() => batch.Install(storage, item.Model, working, allDisabled, ct), ct);
            await UpdateModJavaAsync(item);
            await RefreshModsAsync(item);
            view.Message = $"Добавлено · включено {result.Enabled}, выключено {result.Disabled}.";
        }
    }, cancel: true);

    Task LoadModsAsync()
    {
        if (view.Selected is not { } item) return Task.CompletedTask;
        return PerformAsync("Чтение метаданных модов и плагинов…", async _ =>
        {
            var count = await RefreshModsAsync(item);
            view.Message = $"Моды и плагины · {count} файлов.";
        });
    }

    void ResetMods()
    {
        CancelModArtwork();
        modWorkingRoot = null;
        ModList.ItemsSource = null;
        ModCount.Text = "";
        ModEmpty.Text = "";
    }

    async Task<int> RefreshModsAsync(ServerView item, ModFile? preferred = null)
    {
        var working = item.NetworkRoot;
        var entries = await Task.Run(() => ServerFiles.Mods(working));
        if (item == view.Selected && working == item.NetworkRoot)
        {
            var selected = preferred ?? ModList.SelectedItem as ModFile;
            var scroll = ModList.Template?.FindName("ScrollViewer", ModList) as ScrollViewer;
            var offset = scroll?.VerticalOffset ?? 0;
            var files = new ListCollectionView(entries.ToArray()) { Filter = CurrentModFilter() };
            modWorkingRoot = working;
            ModList.ItemsSource = files;
            ShowModResults(files, selected);
            if (offset > 0) scroll?.ScrollToVerticalOffset(offset);
            CancelModArtwork();
            if (Tabs.SelectedItem == ModsTab) LoadModArtwork(item, working, entries);
        }
        return entries.Count;
    }

    void FilterMods(object sender, RoutedEventArgs e)
    {
        if (ModSearch is null || ModFilter is null || ModList?.ItemsSource is not ListCollectionView files) return;
        var selected = ModList.SelectedItem as ModFile;
        files.Filter = CurrentModFilter();
        ShowModResults(files, selected);
    }

    Predicate<object> CurrentModFilter()
    {
        var query = ModSearch.Text.Trim();
        var filter = ModFilter.SelectedIndex;
        bool Contains(string text) => text.Contains(query, StringComparison.OrdinalIgnoreCase);
        return value => value is ModFile mod &&
            (query.Length == 0 || Contains(mod.Name) || Contains(mod.File) || Contains(mod.Version) ||
                Contains(mod.Side) || Contains(mod.Type) || Contains(mod.Format) || mod.ModIds.Any(Contains)) &&
            (filter switch { 1 => mod.Enabled, 2 => !mod.Enabled, 3 => mod.Side == "Клиент", 4 => mod.Plugin, _ => true });
    }

    void FocusLaunchMod(string affected, string? dependency)
    {
        if (ModList.ItemsSource is not ListCollectionView files) return;
        var addons = ((ICollection)files.SourceCollection).OfType<ModFile>();
        ModFile? Find(string id) => addons.Where(mod => mod.ModIds.Contains(id, StringComparer.OrdinalIgnoreCase))
            .OrderByDescending(mod => mod.Enabled).FirstOrDefault();
        var dependencyFile = dependency is not null ? Find(dependency) : null;
        var file = dependencyFile ?? Find(affected);
        if (file is null)
        {
            var names = addons.Where(mod => !mod.Plugin && mod.Name.Equals(affected, StringComparison.OrdinalIgnoreCase)).Take(2).ToArray();
            if (names.Length == 1) file = names[0];
        }
        ModFilter.SelectedIndex = 0;
        ModSearch.Text = dependencyFile is not null ? dependency! : file is not null ? affected : "";
        ModList.SelectedItem = file;
        if (file is not null) ModList.ScrollIntoView(file);
    }

    void ShowModResults(ListCollectionView files, ModFile? selected)
    {
        var total = ((ICollection)files.SourceCollection).Count;
        ModCount.Text = files.Count == total ? $"{total:N0}" : $"{files.Count:N0} из {total:N0}";
        ModEmpty.Text = files.Count != 0 ? "" : total == 0 ? "Модов и плагинов пока нет" : "По этому фильтру ничего не найдено";
        if (selected is not null)
            ModList.SelectedItem = files.OfType<ModFile>().FirstOrDefault(file => file.Plugin == selected.Plugin &&
                file.Enabled == selected.Enabled && file.InLegacyDisabledFolder == selected.InLegacyDisabledFolder &&
                file.File.Equals(selected.File, StringComparison.OrdinalIgnoreCase));
    }

    async void ToggleModClick(object sender, RoutedEventArgs e)
    {
        if (!view.CanEdit || view.Selected is not { } item || sender is not Button { DataContext: ModFile mod }) return;
        var working = item.NetworkRoot;
        if (modWorkingRoot != working) { await LoadModsAsync(); return; }
        await PerformAsync("Изменение состояния мода…", async _ =>
        {
            if (view.Selected != item || item.Session.Running || item.NetworkRoot != working || modWorkingRoot != working)
                throw new IOException("Состояние сервера изменилось. Обновите список файлов.");
            await Task.Run(() => ServerFiles.ToggleMod(storage, item.Model, working, mod));
            await UpdateModJavaAsync(item);
            await RefreshModsAsync(item, mod with { Enabled = !mod.Enabled, InLegacyDisabledFolder = false });
            view.Message = $"{mod.File} · {(mod.Enabled ? "отключён" : "включён")}.";
        });
    }

    async Task UpdateModJavaAsync(ServerView item)
    {
        if (item.Pack.Loader is "Fabric" or "Quilt")
            item.Pack = await Task.Run(() => InspectServer(item.Root, item.Model));
    }

    void ModPageClick(object sender, RoutedEventArgs e)
    {
        if (ModList.SelectedItem is ModFile mod && Uri.TryCreate(mod.Url, UriKind.Absolute, out var url) && url.Scheme is "http" or "https")
            Open(url.AbsoluteUri);
        else view.Message = "Для выбранного файла нет ссылки в метаданных.";
    }

    void FillSettings(Server model)
    {
        static string Optional(int value) => value == 0 ? "" : value.ToString(System.Globalization.CultureInfo.InvariantCulture);
        ServerName.Text = model.Name;
        EntryFile.Text = model.Entry;
        ManualJava.Text = model.CustomJavaArguments;
        ExtraJvm.Text = model.Jvm;
        GameArgs.Text = model.Arguments;
        JavaVersion.Text = Optional(model.Java);
        MinRam.Text = Optional(model.MinRam);
        MaxRam.Text = Optional(model.MaxRam);
        Threads.Text = Optional(model.Threads);
        AutoStart.IsChecked = model.AutoStart;
        AutoCrash.IsChecked = model.RestartOnCrash;
        CrashDelay.Text = model.CrashDelay.ToString();
        BackupHours.Text = model.BackupHours.ToString();
        KeepBackups.Text = model.KeepBackups.ToString();
        RestartHours.Text = model.RestartHours.ToString();
    }

    static int Number(TextBox box, string name, int min, int max, bool optional = false)
    {
        if (optional && box.Text.Trim().Length == 0) return 0;
        if (int.TryParse(box.Text, out var value) && value >= min && value <= max) return value;
        throw new IOException($"{name} · введите целое число от {min} до {max}.");
    }

    void ResetLaunchResourcesClick(object sender, RoutedEventArgs e)
    {
        JavaVersion.Clear();
        MinRam.Clear();
        MaxRam.Clear();
        Threads.Clear();
    }

    void ChooseJavaVersionClick(object sender, RoutedEventArgs e)
    {
        if (view.CanEdit && sender is MenuItem { Tag: string version }) JavaVersion.Text = version;
    }

    async void SaveLaunchClick(object sender, RoutedEventArgs e)
    {
        if (view.Selected is not { Session.Running: false } item) return;
        await PerformAsync("Сохранение запуска…", async token =>
        {
            var model = item.Model;
            var entry = EntryFile.Text.Trim();
            var manual = ManualJava.Text.Trim();
            if (ServerName.Text.Trim().Length == 0) throw new IOException("Введите имя сервера.");
            if (entry.Length != 0 && !File.Exists(Storage.Within(item.Root, entry))) throw new IOException("Файл запуска не найден.");
            if (entry.Length != 0 && manual.Length != 0) throw new IOException("Укажите файл запуска или ручную команду Java.");
            var javaVersion = Number(JavaVersion, "Версия Java", 8, 999, optional: true);
            var min = Number(MinRam, "Xms", 128, 1_048_576, optional: true);
            var max = Number(MaxRam, "Xmx", 128, 1_048_576, optional: true);
            var threads = Number(Threads, "Потоки JVM", 1, 4096, optional: true);
            if (PackInspector.Tokens(ExtraJvm.Text).Any(arg => arg.StartsWith("-Xms", StringComparison.OrdinalIgnoreCase) ||
                arg.StartsWith("-Xmx", StringComparison.OrdinalIgnoreCase)))
                throw new IOException("Задайте -Xms и -Xmx в полях памяти.");
            _ = PackInspector.Tokens(GameArgs.Text);
            _ = PackInspector.Tokens(manual);
            if (max > 0 && min > max) throw new ServerLaunchException(new(ServerIssueKind.Memory, "Память JVM: Xms ≤ Xmx."));
            var draft = new Server
            {
                Id = model.Id, Folder = model.Folder, Name = ServerName.Text.Trim(), Entry = entry, CustomJavaArguments = manual, MinRam = min, MaxRam = max,
                Java = javaVersion, Threads = threads, Jvm = ExtraJvm.Text.Trim(), Arguments = GameArgs.Text.Trim()
            };
            var pack = await Task.Run(() => InspectServer(item.Root, draft), token);
            _ = new ServerProcess(storage, draft).PreviewHeap(pack, checkCapacity: false);
            model.Name = draft.Name;
            model.Entry = entry;
            model.CustomJavaArguments = manual;
            model.Jvm = draft.Jvm;
            model.Arguments = draft.Arguments;
            model.Java = javaVersion;
            model.MinRam = min;
            model.MaxRam = max;
            model.Threads = threads;
            storage.Save();
            item.Pack = pack;
            item.RefreshFiles();
            view.Message = max > 0 && max > LaunchMemory.Available(storage, model)
                ? "Настройки сохранены. Текущий запас памяти меньше указанного Xmx." : "Настройки запуска сохранены.";
        });
    }

    void ChooseEntryClick(object sender, RoutedEventArgs e)
    {
        if (view.Selected is not { Session.Running: false } item) return;
        var picker = new Microsoft.Win32.OpenFileDialog
        {
            Title = "Выберите файл запуска",
            InitialDirectory = item.Root,
            Filter = "Файлы запуска (*.jar;*.bat;*.cmd;*.sh;*.ps1;*.txt;*.args)|*.jar;*.bat;*.cmd;*.sh;*.ps1;*.txt;*.args"
        };
        if (picker.ShowDialog(this) != true) return;
        try
        {
            var relative = Path.GetRelativePath(item.Root, picker.FileName);
            Storage.Within(item.Root, relative);
            EntryFile.Text = relative;
            ManualJava.Clear();
        }
        catch (IOException ex) { Report(ex, "Выберите файл из папки сервера"); }
    }

    async void SaveScheduleClick(object sender, RoutedEventArgs e)
    {
        if (view.Selected is not { } item) return;
        await PerformAsync("Сохранение расписания…", _ =>
        {
            var crash = Number(CrashDelay, "Задержка", 5, 86400);
            var backup = Number(BackupHours, "Интервал копий", 0, 8760);
            var keep = Number(KeepBackups, "Число копий", 0, 1000);
            var restart = Number(RestartHours, "Интервал рестарта", 0, 8760);
            var model = item.Model;
            model.AutoStart = AutoStart.IsChecked == true;
            model.RestartOnCrash = AutoCrash.IsChecked == true;
            if (!model.RestartOnCrash) item.RetryAt = null;
            model.CrashDelay = crash;
            if (model.BackupHours == 0 && backup > 0) model.BackupScheduleSince = DateTimeOffset.Now;
            model.BackupHours = backup;
            model.KeepBackups = keep;
            model.RestartHours = restart;
            storage.Save();
            UpdateStartup();
            view.Message = "Расписание сохранено.";
            return Task.CompletedTask;
        });
    }

    async void BackupClick(object sender, RoutedEventArgs e)
    {
        if (view.Selected is not { } item) return;
        if (item.Session.Running && !Confirm("Резервная копия", "Сохранить мир и остановить сервер на время записи снимка? После записи сервер запустится, затем менеджер сожмёт копию.")) return;
        await RunBackupAsync(item);
    }

    internal Task RunBackupAsync(ServerView item, bool scheduled = false) =>
        PerformAsync(scheduled ? "Плановая резервная копия…" : "Создание резервной копии…", token => BackupAsync(item, token), cancel: true);

    async Task BackupAsync(ServerView item, CancellationToken token)
    {
        var wasRunning = item.Session.Running;
        bool resume = false;
        string? archive = null;
        Exception? captureError = null;
        BackupRecovery? interruption = null;
        ServerExit? exit = null;
        try
        {
            if (wasRunning)
            {
                if (!item.Session.Ready) throw new IOException("Дождитесь окончания запуска сервера.");
                Storage.RequireSpace(storage.Data, ServerFiles.RunningBackupHeadroom);
                token.ThrowIfCancellationRequested();
                interruption = BackupRecovery.Begin(storage, item.Model);
                view.Message = "Сохранение мира и остановка…";
                exit = await item.Session.StopForBackupAsync(interruption);
                resume = interruption.CanResume(exit);
                if (exit is not { Saved: true } || !resume)
                    throw new IOException("Сервер не подтвердил сохранение мира при остановке. Проверьте консоль.");
            }
            archive = await BackupProgressAsync(wasRunning ? "Запись снимка мира" : "Запись резервной копии", token,
                progress => interruption is null ? ServerFiles.Backup(storage, item.Model, token, progress) :
                    ServerFiles.CaptureBackup(storage, item.Model, interruption.Archive, token, progress, deferCompression: true));
            item.Model.LastBackup = DateTimeOffset.UtcNow;
            storage.Save();
        }
        catch (Exception ex) { captureError = ex; }

        if (resume)
        {
            view.CanCancel = false;
            view.Message = "Возобновление работы сервера…";
            try
            {
                if (!await LaunchAsync(item, interactive: false, CancellationToken.None))
                    throw new IOException(item.Session.LastError.Length > 0 ? item.Session.LastError : "Проверьте консоль.");
            }
            catch (Exception ex)
            {
                if (archive is not null) RefreshBackupList(item);
                var result = archive is not null ? "Копия доступна во вкладке «Копии»." : captureError?.Message;
                throw new IOException($"{result} Не удалось снова запустить сервер. {ex.Message}".TrimStart(), ex);
            }
        }

        if (interruption is not null && (resume || exit is not null)) interruption.Clear(storage, item.Model);
        if (archive is not null) RefreshBackupList(item);
        if (captureError is OperationCanceledException && token.IsCancellationRequested)
        {
            view.Message = resume ? "Запись копии отменена. Сервер снова запущен." : "Запись копии отменена.";
            return;
        }
        if (captureError is not null)
            throw new IOException(captureError.Message + (resume ? " Сервер снова запущен." : ""), captureError);
        if (archive is null) return;

        string? note = null;
        if (wasRunning)
        {
            view.CanCancel = true;
            try
            {
                await BackupProgressAsync("Сжатие снимка", token,
                    progress => ServerFiles.CompactBackup(storage, item.Model, archive, token, progress));
            }
            catch (OperationCanceledException) when (token.IsCancellationRequested) { note = "Сжатие отменено. Снимок доступен."; }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException)
            {
                Report(ex, "Сжатие копии");
                note = "Снимок доступен без дополнительного сжатия.";
            }
            await Task.Run(() => ServerFiles.ApplyBackupRetention(storage, item.Model));
            RefreshBackupList(item);
        }
        view.Message = note ?? $"Копия создана · {new FileInfo(archive).Length / 1048576d:N1} МиБ.";
    }

    async Task<T> BackupProgressAsync<T>(string title, CancellationToken token, Func<IProgress<TransferProgress>, T> work)
    {
        var reporting = true;
        var progress = new Progress<TransferProgress>(value =>
        {
            if (!reporting || token.IsCancellationRequested) return;
            view.TransferPercent = value.Percent;
            view.Message = $"{title} · {value.Percent}% · {value.Files} / {value.TotalFiles} файлов";
        });
        view.Message = title + "…";
        try { return await Task.Run(() => work(progress), token); }
        finally { reporting = false; view.TransferPercent = null; }
    }

    void RefreshBackupList(ServerView item)
    {
        if (view.Selected == item && Tabs.SelectedItem == BackupsTab) LoadBackups();
    }

    void LoadBackups()
    {
        if (view.Selected is not { } item) return;
        try
        {
            BackupList.ItemsSource = ServerFiles.Backups(storage, item.Model).Select(path => new BackupRow(path)).ToArray();
            RestoreHistoryList.ItemsSource = ServerFiles.RestoreHistory(storage, item.Model).Select(path => new RestoreRow(path)).ToArray();
        }
        catch (Exception ex) { Report(ex, "Резервные копии"); }
    }

    async void RestoreClick(object sender, RoutedEventArgs e)
    {
        if (view.Selected is not { Session.Running: false } item || BackupList.SelectedItem is not BackupRow row) return;
        if (!Confirm("Восстановить сервер", "Текущие файлы появятся в истории восстановления. Применить выбранную резервную копию?")) return;
        await RestoreAsync(item, token => ServerFiles.Restore(storage, item.Model, row.Path, token));
    }

    async void RestorePreviousClick(object sender, RoutedEventArgs e)
    {
        if (view.Selected is not { Session.Running: false } item || RestoreHistoryList.SelectedItem is not RestoreRow row) return;
        if (!Confirm("Вернуть состояние сервера", $"Вернуть состояние от {row.Label}? Текущее состояние будет добавлено в историю.")) return;
        await RestoreAsync(item, token => ServerFiles.RestorePrevious(storage, item.Model, row.Path, token));
    }

    Task RestoreAsync(ServerView item, Func<CancellationToken, string> restore) =>
        PerformAsync("Подготовка файлов восстановления…", async token =>
        {
            await Task.Run(() => restore(token), token);
            item.Pack = await Task.Run(() => InspectServer(item.Root, item.Model));
            item.RefreshFiles();
            if (view.Selected == item)
            {
                ResetMods();
                whitelistLoaded = null;
                worldDraft = null;
                RefreshTab();
            }
            view.Message = $"«{item.Model.Name}» восстановлен. Прежнее состояние доступно в истории.";
        }, cancel: true);

    void OpenBackupsClick(object sender, RoutedEventArgs e)
    {
        if (view.Selected is not { } item) return;
        try
        {
            var dir = Path.GetDirectoryName(ServerFiles.BackupDirectory(storage, item.Model))!;
            Directory.CreateDirectory(dir);
            Open(dir);
        }
        catch (Exception ex) { Report(ex, "Каталог копий"); }
    }

    void OpenLogsClick(object sender, RoutedEventArgs e) => Open(Path.Combine(storage.Data, "logs"));
    void ReloadLogClick(object sender, RoutedEventArgs e) => LoadSelectedLog();

    void LogSourceChanged(object sender, SelectionChangedEventArgs e)
    {
        if (Tabs?.SelectedItem is TabItem selected && selected == LogsTab) LoadSelectedLog();
    }

    void LoadSelectedLog()
    {
        if (view.Selected is not { } item) return;
        ShowLog(LogSource.SelectedIndex == 1 ? Path.Combine(storage.Data, "logs", "manager.log") : storage.ServerLog(item.Model));
    }

    void ShowLog(string path)
    {
        try
        {
            if (!File.Exists(path)) { LogText.Text = "Записей пока нет."; return; }
            using var file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
            var offset = Math.Max(0, file.Length - 800_000);
            file.Seek(offset, SeekOrigin.Begin);
            using var reader = new StreamReader(file);
            if (offset > 0) reader.ReadLine();
            LogText.Text = reader.ReadToEnd();
            LogText.ScrollToEnd();
        }
        catch (Exception ex) { Report(ex, "Чтение журнала"); }
    }
}
