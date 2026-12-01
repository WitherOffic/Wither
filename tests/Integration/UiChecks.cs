using System.IO;
using System.IO.Compression;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using WitherServerManager;

internal static partial class UiChecks
{
    const string LabWorkingFolder = "Каталог мира";

    public static Task RunAsync(string work, string? runtime) => OnUiThreadAsync(() => CheckAsync(work, runtime), runtime is null ? 45 : 60);

    internal static Task RunOfficialPreparationAsync(string work) => OnUiThreadAsync(() => CheckOfficialPreparationAsync(work), 120);

    internal static Task OnUiThreadAsync(Func<Task> run, int timeoutSeconds)
    {
        var result = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        var ui = new Thread(() =>
        {
            try
            {
                RenderOptions.ProcessRenderMode = System.Windows.Interop.RenderMode.SoftwareOnly;
                var app = new App();
                app.InitializeComponent();
                app.ShutdownMode = ShutdownMode.OnExplicitShutdown;
                var dispatcher = Dispatcher.CurrentDispatcher;
                _ = dispatcher.InvokeAsync(async () =>
                {
                    try
                    {
                        await run();
                        result.SetResult();
                    }
                    catch (Exception ex) { result.SetException(ex); }
                    finally { dispatcher.BeginInvokeShutdown(DispatcherPriority.Background); }
                });
                Dispatcher.Run();
            }
            catch (Exception ex) { result.TrySetException(ex); }
        }) { IsBackground = true, Name = "WPF integration" };
        ui.SetApartmentState(ApartmentState.STA);
        ui.Start();
        return result.Task.WaitAsync(TimeSpan.FromSeconds(timeoutSeconds));
    }

    static async Task CheckAsync(string work, string? runtime)
    {
        var path = Path.Combine(work, "ui-" + Guid.NewGuid().ToString("N"));
        var empty = new Storage(Path.Combine(path, "empty"));
        var storage = new Storage(Path.Combine(path, "populated"));
        var zip = Path.Combine(path, "Example.ZIP");
        var tar = Path.Combine(path, "Example.TAR.GZ");
        var text = Path.Combine(path, "Example.txt");
        using (System.IO.Compression.ZipFile.Open(zip, System.IO.Compression.ZipArchiveMode.Create)) { }
        File.WriteAllBytes(tar, []);
        File.WriteAllText(text, "Not an importable file");
        Check(MainWindow.ImportablePaths(new DataObject(DataFormats.FileDrop, new[] { empty.Home, zip, tar }))?.Length == 3,
            "Folder, ZIP or TAR.GZ rejected as a drag source.");
        Check(MainWindow.ImportablePaths(new DataObject(DataFormats.FileDrop, new[] { zip, text })) is null &&
            MainWindow.ImportablePaths(new DataObject(DataFormats.FileDrop, new[] { zip + ".zip" })) is null &&
            MainWindow.ImportablePaths(new DataObject(DataFormats.Text, zip)) is null,
            "Unsupported, missing or plain-text drag sources were accepted.");
        CreateServer(storage, "Северный мир", "Vanilla", "26.1", 25, 25565);
        CreateServer(storage, "Лаборатория", "Fabric", "1.21.11", 21, 25566);
        CreateServer(storage, "Песочница", "Paper", "1.21.11", 21, 25567);
        storage.Save();
        var laboratory = storage.Servers.Single(s => s.Name == "Лаборатория");
        var labRoot = storage.Root(laboratory);
        var labWorking = Directory.CreateDirectory(Path.Combine(labRoot, LabWorkingFolder)).FullName;
        LaunchMetadataChecks.WriteVersionedJar(Path.Combine(labWorking, "server.jar"),
            "net.fabricmc.loader.impl.launch.server.FabricServerLauncher", "1.21.11", 21);
        File.WriteAllText(Path.Combine(labRoot, "run.bat"), $"cd \"{LabWorkingFolder}\"\r\njava -jar server.jar nogui\r\n");
        var labBackup = ServerFiles.Backup(storage, laboratory);
        var labBefore = ServerFiles.Restore(storage, laboratory, labBackup);
        var interrupted = ServerRestore.Begin(storage, laboratory);
        Directory.Move(interrupted.Slot, interrupted.Previous);

        var blank = NewWindow(empty);
        blank.Show();
        await SettleAsync(blank);
        var blankView = (Dashboard)blank.DataContext;
        Check(blankView.AtCatalogue && blankView.IsNewCatalogue, "Empty catalogue missing.");
        Check(Descendants(blank).OfType<TextBlock>().Any(x => x.IsVisible && x.Text == "Перетащите сборку сюда"),
            "Empty drop guidance hidden.");
        blank.Close();

        var window = NewWindow(storage);
        window.Show();
        await SettleAsync(window);
        var view = (Dashboard)window.DataContext;
        Check(view.AtCatalogue && view.VisibleCount == 3, "Startup did not open the catalogue.");
        var chrome = System.Windows.Shell.WindowChrome.GetWindowChrome(window);
        var productVersion = typeof(App).Assembly.GetName().Version!.ToString(3);
        Check(window.FindName("AppVersion") is TextBlock { IsVisible: true } versionLabel && versionLabel.Text == $"Бета {productVersion}",
            "The visible title bar does not show the current beta version.");
        Check(chrome is not null && chrome.CaptionHeight + chrome.ResizeBorderThickness.Top == ((FrameworkElement)window.FindName("TitleBar")).ActualHeight &&
            window.FontFamily.Source == "Segoe UI" &&
            Descendants(window).OfType<Button>().Count(button => button.IsVisible &&
                System.Windows.Shell.WindowChrome.GetIsHitTestVisibleInChrome(button)) == 5,
            "The compact title bar did not expose the catalogue, window actions, and Segoe UI.");
        CheckRoundedWindow(window);
        await CheckWindowStateCornersAsync(window);
        var licenses = window.Dispatcher.InvokeAsync(() =>
        {
            var dialog = Application.Current.Windows.OfType<FormDialog>().Single(item => item.IsVisible);
            try
            {
                dialog.UpdateLayout();
                CheckRoundedWindow(dialog);
                Check(Descendants(dialog).OfType<TextBox>().Any(box => box.IsReadOnly &&
                    box.Text.Contains("MIT", StringComparison.Ordinal)), "Embedded notices are inaccessible.");
            }
            finally { Click(Descendants(dialog).OfType<Button>().Single(button => AutomationProperties.GetName(button) == "Закрыть окно")); }
        }, DispatcherPriority.ApplicationIdle);
        Click(Descendants(window).OfType<Button>().Single(button => Equals(button.Content, "Лицензии")));
        await licenses.Task;
        Check(Directory.Exists(storage.Root(laboratory)) && !ServerRestore.IsPending(storage, laboratory)
            && !Directory.Exists(interrupted.Previous), "The manager did not recover the interrupted restore on startup.");
        Check(Descendants(window).OfType<Image>().Any(x => x.IsVisible && x.Source is BitmapSource { PixelWidth: > 0 }),
            "Embedded banner missing.");
        Check(Descendants(window).OfType<Button>().Any(b => b.IsVisible && b.IsEnabled && b.Content as string == "Создать сервер"),
            "Creation action missing.");
        Check(Descendants(window).OfType<Button>().Any(b => b.IsVisible && b.IsEnabled && AutomationProperties.GetName(b) == "Импортировать сборку"),
            "Import action missing.");
        var import = Descendants(window).OfType<Button>().Single(b => b.IsVisible && AutomationProperties.GetName(b) == "Импортировать сборку");
        await CheckControlThemeAsync(window, import);

        var catalogue = (ServerCatalogue)window.FindName("CatalogueView");
        var search = (TextBox)catalogue.FindName("SearchBox");
        search.SetCurrentValue(TextBox.TextProperty, "fabric");
        await LayoutAsync(window);
        Check(view.Query == "fabric" && view.VisibleCount == 1, "Typing in search did not filter by loader.");
        Check(VisibleTile(window, "Лаборатория") is not null && VisibleTile(window, "Северный мир") is null,
            "Filtered cards do not match the result count.");

        var filter = Descendants(catalogue).OfType<ComboBox>().Single();
        var toggle = (ToggleButton)filter.Template.FindName("Toggle", filter);
        toggle.SetCurrentValue(ToggleButton.IsCheckedProperty, true);
        await LayoutAsync(window);
        Check(filter.IsDropDownOpen, "The filter dropdown did not open from its toggle.");
        filter.SetCurrentValue(ComboBox.IsDropDownOpenProperty, false);
        filter.SetCurrentValue(Selector.SelectedIndexProperty, 1);
        await LayoutAsync(window);
        Check(view.FilterMode == 1 && view.HasNoResults, "The running-state filter did not apply.");
        Click(Descendants(window).OfType<Button>().Single(b => b.IsVisible && b.Content as string == "Сбросить поиск и фильтр"));
        await LayoutAsync(window);
        Check(view.FilterMode == 0 && view.Query.Length == 0 && view.VisibleCount == 3, "Reset did not restore the catalogue.");

        search.SetCurrentValue(TextBox.TextProperty, "Лаборатория");
        await LayoutAsync(window);
        Click(VisibleTile(window, "Лаборатория") ?? throw new InvalidOperationException("Server tile not found."));
        await LayoutAsync(window);
        Check(view.Selected?.Name == "Лаборатория" && view.HasSelection && !catalogue.IsVisible, "The card did not open the server.");
        var tabs = (TabControl)window.FindName("Tabs");
        Check(tabs.IsVisible && tabs.Items.Count == 9 && view.CanStart && !view.CanStop, "Server tabs or action state were lost.");
        var section = Descendants(window).OfType<TextBlock>().Single(x => x.IsVisible && x.Text == "Последние события");
        Check(section.Foreground is SolidColorBrush titleInk && titleInk.Color.R >= 200, "Server details have unreadable text.");
        await CheckServerOverviewAsync(window, tabs, view.Selected!);
        SelectServerSection(tabs, "Консоль");
        await LayoutAsync(window);
        var console = (TextBox)window.FindName("ConsoleText");
        Check(console.IsVisible && console.IsReadOnly, "Console is not reachable from the server screen.");
        var overview = (TabItem)tabs.Items[0];
        var consoleTab = (TabItem)window.FindName("ConsoleTab");
        var first = overview.TranslatePoint(new Point(0, 0), tabs);
        var second = consoleTab.TranslatePoint(new Point(0, 0), tabs);
        Check(tabs.TabStripPlacement == Dock.Top && first.X < second.X &&
            console.TranslatePoint(new Point(0, 0), tabs).Y > first.Y + overview.ActualHeight,
            "The horizontal server navigation did not leave room for the selected section.");
        await WorldSettingsAsync(window, tabs, storage, laboratory, runtime);
        await PauseSettingsAsync(window, view, tabs, storage, labWorking);
        ServerFiles.Set(labWorking, "online-mode", "false");
        File.WriteAllText(Path.Combine(labWorking, "whitelist.json"), "[{\"name\":\"NestedPlayer\"}]");
        PlayerHeadChecks.Cache(storage, "NestedPlayer");
        SelectServerSection(tabs, "Игроки");
        await LayoutAsync(window);
        Check(((ListBox)window.FindName("AllowedList")).Items.Cast<string>().SequenceEqual(new[] { "NestedPlayer" }),
            "The player list did not use the detected working folder.");
        Check(!Descendants(window).OfType<TextBlock>().Any(t => t.IsVisible && t.Text == "Белый список пока пуст"),
            "An empty-state label covered an existing whitelist entry.");
        var players = view.Selected!;
        var whitelist = (ListBox)window.FindName("AllowedList");
        await ObserveAsync(() => Descendants(whitelist).OfType<PlayerHead>().Any(head =>
            head.Source is BitmapSource face && PlayerHeadChecks.HasOverlay(face)), () => "The white list item had no rendered head.");
        var access = (CheckBox)window.FindName("WhitelistAccess");
        var addPlayer = (Button)window.FindName("AddWhitelistPlayer");
        var removePlayer = (Button)window.FindName("RemoveWhitelistPlayer");
        var playerName = (TextBox)window.FindName("PlayerName");
        Check(access.IsVisible && access.IsEnabled && access.IsChecked == false && !addPlayer.IsEnabled && !removePlayer.IsEnabled &&
            ((Button)window.FindName("PlayerModeration")).IsEnabled, "The compact player controls started with an incorrect state.");
        var accessToggle = (IToggleProvider)new ToggleButtonAutomationPeer(access).GetPattern(PatternInterface.Toggle);
        await RespondToConfirmationAsync(window, "Белый список", "Отмена", accessToggle.Toggle);
        Check(access.IsChecked == false && ServerFiles.Get(labWorking, "white-list", "false") == "false",
            "Cancelling the whitelist dialog changed the switch or the server settings.");
        playerName.Text = "OfflinePlayer";
        Check(addPlayer.IsEnabled, "Entering a player name did not enable the add icon.");
        Click(addPlayer);
        await ObserveAsync(() => !view.Busy && whitelist.Items.Cast<string>().Contains("OfflinePlayer"), () => view.Message);
        Check(File.ReadAllText(Path.Combine(labWorking, "whitelist.json")).Contains(PlayerAccessList.OfflineUuid("OfflinePlayer").ToString()),
            "Adding a nickname on a stopped offline server did not store the deterministic ID.");
        await RespondToConfirmationAsync(window, "Белый список", "Подтвердить", accessToggle.Toggle);
        await ObserveAsync(() => access.IsChecked == true && !view.Busy, () => view.Message);
        Check(whitelist.Items.Cast<string>().Contains("OfflinePlayer") && ServerFiles.Get(labWorking, "white-list", "false") == "true",
            "The confirmed switch did not persist or lost the player list.");
        playerName.Text = "Unrelated";
        whitelist.SelectedItem = "OfflinePlayer";
        Check(removePlayer.IsEnabled, "Selecting a player did not enable removal.");
        await RespondToConfirmationAsync(window, "Белый список", "Подтвердить", () => Click(removePlayer));
        await ObserveAsync(() => whitelist.Items.Cast<string>().SequenceEqual(new[] { "NestedPlayer" }), () => view.Message);
        Console.WriteLine("The offline whitelist switch respects cancellation, persists confirmed access, and removes the selected player.");
        await CheckStoppedModerationAsync(window, view, labWorking);

        var modSource = Path.Combine(path, "Локальный мод.jar");
        AddonChecks.WriteJar(modSource, "fabric.mod.json", "{\"name\":\"Local mod\",\"version\":\"3\",\"environment\":\"*\"}");
        tabs.SelectedItem = window.FindName("ModsTab");
        Check(ControlAppearance.GetIcon((TabItem)tabs.SelectedItem) == window.FindResource("IconAdd"),
            "The mods section did not use the plus icon.");
        await ObserveAsync(() => !view.Busy, () => view.Message);
        await LayoutAsync(window);
        var modList = (ListBox)window.FindName("ModList");
        Check(Descendants(window).OfType<Button>().Any(button => button.IsVisible && button.IsEnabled && button.Content as string == "Добавить JAR…"),
            "The local JAR action was not available for a stopped server.");
        var install = window.ImportAddonsAsync(players, [modSource]);
        await ObserveAsync(() => Application.Current.Windows.OfType<FormDialog>().Any(dialog => dialog.IsVisible), () => view.Message);
        var preview = Application.Current.Windows.OfType<FormDialog>().Single(dialog => dialog.IsVisible);
        Click(Descendants(preview).OfType<Button>().Single(button => button.Content as string == "Добавить"));
        await install;
        Check(modList.Items.Cast<ModFile>().Any(mod => mod is { Name: "Local mod", Enabled: true }) &&
            File.Exists(Path.Combine(labWorking, "mods", Path.GetFileName(modSource))) && File.Exists(modSource),
            "The local addon preview did not install into the detected working folder.");
        var modSearch = (TextBox)window.FindName("ModSearch");
        var modFilter = (ComboBox)window.FindName("ModFilter");
        modSearch.Text = "Fabric";
        await LayoutAsync(window);
        Check(modList.Items.Cast<ModFile>().Single().Version == "3", "The file format did not participate in the mod search.");
        modFilter.SelectedIndex = 2;
        Check(modList.Items.IsEmpty && ((TextBlock)window.FindName("ModCount")).Text == "0 из 1", "The state filter or result count did not update.");
        modFilter.SelectedIndex = 0;
        await LayoutAsync(window);
        var emptyArtwork = Descendants(modList).OfType<Border>().Single(border => border.Name == "ModArtworkPlaceholder");
        Check(emptyArtwork.IsVisible && Descendants(emptyArtwork).OfType<ContentControl>().Any(icon => icon.Content == window.FindResource("IconAdd")),
            "An addon without a platform cover did not show the plus placeholder.");
        var modState = Descendants(modList).OfType<Button>().Single(b => AutomationProperties.GetAutomationId(b) == "ModState");
        Check(modState.IsEnabled && AutomationProperties.GetName(modState) == "Отключить Local mod", "The mod row has no enabled state action.");
        Click(modState);
        var disabledFile = Path.Combine(labWorking, "mods", Path.GetFileName(modSource) + ".disabled");
        await ObserveAsync(() => !view.Busy && File.Exists(disabledFile), () => view.Message);
        await LayoutAsync(window);
        var enableMod = Descendants(modList).OfType<Button>().Single(b => AutomationProperties.GetAutomationId(b) == "ModState");
        var changes = Path.Combine(storage.Data, "backups", laboratory.Id, "changes");
        Check(modList.SelectedItem is ModFile { Enabled: false } && AutomationProperties.GetName(enableMod) == "Включить Local mod" &&
            (!Directory.Exists(changes) || !Directory.EnumerateFiles(changes, Path.GetFileName(modSource), SearchOption.AllDirectories).Any()),
            "Disabling the file created a snapshot or lost the selected card.");
        Click(enableMod);
        await ObserveAsync(() => !view.Busy && modList.Items.Cast<ModFile>().Single().Enabled && !File.Exists(disabledFile), () => view.Message);
        modSearch.Text = "";
        Console.WriteLine("WPF local JAR preview installed an addon into the nested working directory.");
        tabs.SelectedItem = window.FindName("BackupsTab");
        await LayoutAsync(window);
        var history = (ListBox)window.FindName("RestoreHistoryList");
        var copies = (ListBox)window.FindName("BackupList");
        Check(Math.Abs(copies.ActualWidth - history.ActualWidth) <= 1 && Math.Abs(copies.ActualHeight - history.ActualHeight) <= 1,
            "Backup and restore history lists do not have matching dimensions.");
        var returnButton = Descendants(window).OfType<Button>().Single(b => b.IsVisible && b.Content as string == "Вернуть состояние");
        Check(history.IsVisible && history.Items.Count == 1 && Directory.Exists(labBefore) && !returnButton.IsEnabled,
            "Restore history is missing or allows an empty selection.");
        history.SelectedIndex = 0;
        await LayoutAsync(window);
        Check(returnButton.IsEnabled, "A saved state cannot be selected for recovery.");

        Click(Descendants(window).OfType<Button>().Single(b => AutomationProperties.GetName(b) == "Каталог серверов"));
        await LayoutAsync(window);
        Check(view.AtCatalogue && catalogue.IsVisible && view.Query == "Лаборатория" && view.VisibleCount == 1,
            "Returning to the catalogue reset the search.");
        var quickConsole = TileAction(window, "ServerConsole", "Лаборатория");
        Check(TileAction(window, "ServerToggle", "Лаборатория") is { IsEnabled: true, Content: "Запустить" },
            "Quick start button not available.");
        Click(quickConsole);
        await LayoutAsync(window);
        Check(view.Selected?.Name == "Лаборатория" && console.IsVisible, "Quick console opened the wrong screen.");
        Click(Descendants(window).OfType<Button>().Single(b => AutomationProperties.GetName(b) == "Каталог серверов"));
        view.ResetFilter();
        window.Width = 920;
        window.Height = window.MinHeight;
        await LayoutAsync(window);
        Check(catalogue.TileColumns == 2 && view.VisibleCount == 3, "Narrow layout did not wrap cards to two columns.");
        var compactHeader = (FrameworkElement)catalogue.FindName("CatalogueHeader");
        Check(compactHeader.ActualHeight <= 120, "The populated catalogue banner did not collapse.");
        foreach (var server in view.VisibleServers.OfType<ServerView>())
        {
            var power = TileAction(window, "ServerToggle", server.Name);
            var terminal = TileAction(window, "ServerConsole", server.Name);
            var tile = VisibleTile(window, server.Name)!;
            var area = (FrameworkElement)VisualTreeHelper.GetParent(tile);
            var rightOfPower = power.TranslatePoint(new Point(power.ActualWidth, 0), area).X;
            var terminalStart = terminal.TranslatePoint(new Point(0, 0), area).X;
            Check(rightOfPower < terminalStart && terminalStart + terminal.ActualWidth <= area.ActualWidth &&
                Equals(terminal.ToolTip, "Открыть консоль"), "Catalogue shortcuts overlap or lack a label.");
        }

        var editable = new ComboBox { IsEditable = true, ItemsSource = new[] { "1.21.11", "26.1" } };
        var editorWindow = new Window { Content = editable, Width = 320, Height = 115, ShowActivated = false,
            ShowInTaskbar = false, WindowStartupLocation = WindowStartupLocation.Manual, Left = -4096 };
        editorWindow.Show();
        await editorWindow.Dispatcher.InvokeAsync(editorWindow.UpdateLayout, DispatcherPriority.ApplicationIdle);
        var editor = (TextBox)editable.Template.FindName("PART_EditableTextBox", editable);
        editor.Text = "26.1";
        Check(editable.Text == "26.1" && editor.IsVisible, "The editable version picker did not accept text.");
        editorWindow.Close();

        var external = Path.Combine(path, "Импорт из папки");
        Directory.CreateDirectory(external);
        File.WriteAllText(Path.Combine(external, "server.properties"), "server-port=25569");
        bool couldCancel = false;
        view.PropertyChanged += (_, e) =>
        {
            if (e.PropertyName == nameof(Dashboard.CanCancel)) couldCancel |= view.CanCancel;
        };
        await ImportUsingSetupAsync(window, [external]);
        Check(couldCancel && !view.CanCancel && view.TransferPercent is null &&
            view.Selected?.Name == "Импорт из папки" && view.Servers.Count == 4 &&
            File.Exists(Path.Combine(external, "server.properties")), "Import did not finish through the WPF workflow.");
        var imported = view.Selected!;
        var actions = await OpenMenuAsync(window, "ServerActions");
        var delete = actions.Items.OfType<MenuItem>().Single(option => Equals(option.Header, "Удалить сервер…"));
        actions.IsOpen = false;
        void Delete() => delete.RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent, delete));
        await RespondToConfirmationAsync(window, "Удалить сервер", "Отмена", Delete);
        Check(Directory.Exists(imported.Root) && view.Selected == imported, "Cancelling removal changed the imported server.");
        await RespondToConfirmationAsync(window, "Удалить сервер", "Удалить сервер", Delete);
        await ObserveAsync(() => !view.Busy && view.AtCatalogue && view.Servers.Count == 3, () => view.Message);
        Check(!Directory.Exists(imported.Root) && new Storage(storage.Home).Servers.All(server => server.Id != imported.Model.Id) &&
            Directory.EnumerateFiles(Path.Combine(storage.Data, "removed-servers"), "server.properties", SearchOption.AllDirectories).Single() is { } recovered &&
            File.ReadAllText(recovered) == File.ReadAllText(Path.Combine(external, "server.properties")), "Removed server files or the original import were lost.");
        view.ExpireMessage(DateTimeOffset.UtcNow.AddSeconds(11));
        Check(view.FooterMessage.Length == 0 && view.Message.Contains("папку удалённых серверов"), "Published footer messages do not expire independently of operation status.");
        await InitialSetupAsync(window, storage, view, path);
        await SavedWorldSetupAsync(window, view, path);
        await ManagedRepairSetupAsync(window, view, path);
        await LaunchGuidanceAsync(window, storage, view, tabs);
        await PrismGuidanceAsync(window, view, path);
        await BootstrapGuidanceAsync(window, view, path);
        await ServerPackCreatorGuidanceAsync(window, view, path);
        window.Close();
        Console.WriteLine("WPF catalogue, filtering, navigation, quick console, drag validation and responsive layout verified.");
        if (runtime is not null)
        {
            var java = Path.GetFullPath(runtime);
            await CheckImportAndStartAsync(path, java);
            await CheckQuickLifecycleAsync(path, java);
        }
    }

    static async Task CheckOfficialPreparationAsync(string work)
    {
        const string version = "1.12.2";
        var storage = new Storage(Path.Combine(work, "official-preparation-" + Guid.NewGuid().ToString("N")));
        var window = NewWindow(storage);
        window.Show();
        try
        {
            await SettleAsync(window);
            var view = (Dashboard)window.DataContext;
            var createAction = Descendants(window).OfType<Button>().Single(button => button.IsVisible && Equals(button.Content, "Создать сервер"));
            var create = window.Dispatcher.InvokeAsync(() => Click(createAction));
            await ConfirmPickerAsync("Создать сервер", "Скачать и подготовить", dialog =>
                CreationChoice(dialog, "Версия Minecraft").Text = version);
            await create.Task;
            await AddWithoutStartingAsync("Vanilla " + version);

            var source = Directory.CreateDirectory(Path.Combine(storage.Home, "Пример Modrinth")).FullName;
            File.WriteAllText(Path.Combine(source, "modrinth.index.json"), $$$"""
                {"formatVersion":1,"game":"minecraft","name":"Пример Modrinth","versionId":"fixture","files":[],"dependencies":{"minecraft":"{{{version}}}"}}
                """);
            var overrides = Directory.CreateDirectory(Path.Combine(source, "server-overrides")).FullName;
            File.WriteAllText(Path.Combine(overrides, "server.properties"), "motd=Modrinth preparation\nspawn-protection=0\n");
            await ImportUsingSetupAsync(window, [source]);
            var client = view.Selected!;
            Check(client.Pack.Kind == PackKind.ClientPack, "The Modrinth manifest specimen was not classified as a client pack.");
            var prepare = window.Dispatcher.InvokeAsync(() => Click((Button)window.FindName("ServerPower")));
            await ConfirmPickerAsync("Подготовить сервер Modrinth", "Подготовить");
            await prepare.Task;
            await AddWithoutStartingAsync("Пример Modrinth — сервер");
            Check(ServerFiles.Get(view.Selected!.Root, "motd", "") == "Modrinth preparation" && !client.IsRunning &&
                File.Exists(Path.Combine(source, "modrinth.index.json")), "Preparing the pack lost the server settings or modified the client import.");
            Console.WriteLine("Vanilla 1.12.2 creation and a Modrinth server copy downloaded the official JAR and offered the launch controls before catalogue commit.");

            const string foliaVersion = "1.19.4";
            const string stableFoliaVersion = "1.21.11";
            string? requestedBuild = null;
            var createFolia = window.Dispatcher.InvokeAsync(() => Click(createAction));
            FormDialog? FindCreator() => Application.Current.Windows.OfType<FormDialog>()
                .SingleOrDefault(dialog => dialog.IsVisible && dialog.Title == "Создать сервер");
            await ObserveAsync(() => FindCreator() is not null, () => view.Message);
            var creator = FindCreator()!;
            try
            {
                var family = CreationChoice(creator, "Загрузчик");
                var game = CreationChoice(creator, "Версия Minecraft");
                var builds = CreationChoice(creator, "Сборка загрузчика");
                Check(!builds.IsVisible, "Vanilla displayed the unnecessary build selector.");
                family.SelectedItem = "Purpur";
                await ObserveAsync(() => game.Items.Contains(stableFoliaVersion) && !game.Items.Contains(version),
                    () => "The Purpur catalogue did not replace the Mojang versions.");
                game.SelectedItem = stableFoliaVersion;
                await ObserveAsync(() => builds.SelectedItem is PublishedBuild { Recommended: true, Channel: "" },
                    () => "The latest Purpur build was not selected.");
                family.SelectedItem = "Folia";
                await ObserveAsync(() => game.Items.Contains(foliaVersion) && !game.Items.Contains(version), () => "The Folia catalogue did not replace the Mojang versions.");
                game.SelectedItem = stableFoliaVersion;
                await ObserveAsync(() => builds.SelectedItem is PublishedBuild { Recommended: true, Channel: "STABLE" },
                    () => "A stable Folia build was not selected.");
                game.SelectedItem = foliaVersion;
                await ObserveAsync(() => builds.Items.Count > 0 && builds.Items.OfType<PublishedBuild>().All(build => build.Channel == "ALPHA"),
                    () => "Older Folia builds were not offered with their release channel.");
                Check(builds.SelectedIndex == -1 && builds.Text.Length == 0, "The previous version carried over a build or selected an alpha automatically.");
                Click(SetupButton(creator, "Скачать и подготовить"));
                Check(creator.IsVisible, "An alpha-only version started preparing without a build choice.");
                var explicitBuild = builds.Items.OfType<PublishedBuild>().First();
                builds.SelectedItem = explicitBuild;
                requestedBuild = explicitBuild.Id;
                Click(SetupButton(creator, "Скачать и подготовить"));
            }
            finally { if (creator.IsVisible) creator.Close(); }
            await createFolia.Task;
            await AddWithoutStartingAsync("Folia " + foliaVersion, "Folia", foliaVersion, 17);
            Check(view.Selected?.Pack.LoaderVersion == requestedBuild, "The exact alpha build chosen in the catalogue was not installed.");
            Console.WriteLine("The creation dialog defaulted to the latest Purpur and stable Folia builds, then installed the explicitly chosen legacy Folia build.");

            static ComboBox CreationChoice(FormDialog dialog, string name) =>
                Descendants(dialog).OfType<ComboBox>().Single(box => AutomationProperties.GetName(box) == name);

            async Task ConfirmPickerAsync(string title, string action, Action<FormDialog>? configure = null)
            {
                FormDialog? Find() => Application.Current.Windows.OfType<FormDialog>().SingleOrDefault(dialog => dialog.IsVisible && dialog.Title == title);
                await ObserveAsync(() => Find() is not null, () => view.Message);
                var dialog = Find()!;
                try { configure?.Invoke(dialog); Click(SetupButton(dialog, action)); }
                finally { if (dialog.IsVisible) dialog.Close(); }
            }

            async Task AddWithoutStartingAsync(string name, string loader = "Vanilla", string minecraft = version, int java = 8)
            {
                var dialog = await WaitForInitialSetupAsync(view, seconds: 35);
                try
                {
                    var form = Descendants(dialog).OfType<ServerSetupForm>().Single();
                    var launch = SetupButton(dialog, "Добавить и запустить");
                    Check(form.EulaInput.IsVisible && form.EulaInput.IsChecked == false && !launch.IsEnabled &&
                        form.RuntimeHint.Text.Contains($"Java {java}", StringComparison.Ordinal),
                        "An official installation did not offer first-launch consent and a detected Java version.");
                    Click(SetupButton(dialog, "Добавить сервер"));
                }
                finally { if (dialog.IsVisible) dialog.Close(); }
                await ObserveAsync(() => !view.Busy && view.Selected?.Name == name, () => view.Message);
                var item = view.Selected!;
                Check(item.Pack is { Kind: PackKind.Server } && item.Pack.Minecraft == minecraft && item.Pack.Loader == loader && item.Pack.Java == java &&
                    new FileInfo(Path.Combine(item.Root, "server.jar")).Length > 20_000_000 &&
                    !item.IsRunning && !item.Model.EulaApproved && !ServerFiles.AcceptedEula(item.Root),
                    "The official installation or a save without explicit startup was incorrect.");
            }
        }
        finally { window.Close(); }
    }

    static async Task ServerPackCreatorGuidanceAsync(MainWindow window, Dashboard view, string work)
    {
        var source = ServerPackCreatorChecks.Create(Path.Combine(work, "ui-spc"), manifest: false);
        await ImportUsingSetupAsync(window, [source]);
        var selected = view.Selected ?? throw new InvalidOperationException("ServerPackCreator pack did not open.");
        var count = view.Servers.Count;
        await LayoutAsync(window);
        Click((Button)window.FindName("ServerPower"));
        await ObserveAsync(() => Application.Current.Windows.OfType<FormDialog>().Any(dialog =>
            dialog.IsVisible && dialog.Title == "Подготовить серверную копию"), () => view.Message);
        var preview = Application.Current.Windows.OfType<FormDialog>().Single(dialog => dialog.IsVisible);
        try
        {
            var hints = Descendants(preview).OfType<TextBlock>().ToArray();
            Check(hints.Any(hint => hint.Text.Contains("Minecraft 1.20.1 · Fabric 0.16.14", StringComparison.Ordinal)) &&
                hints.Any(hint => hint.Text.Contains("Память из variables.txt", StringComparison.Ordinal) &&
                    hint.Text.Contains("256", StringComparison.Ordinal)), "ServerPackCreator metadata was omitted in the preparation dialog.");
        }
        finally { preview.Close(); }
        await ObserveAsync(() => !view.Busy, () => view.Message);
        Check(selected.CanPrepareLoader && !selected.IsRunning && view.Servers.Count == count,
            "Canceling ServerPackCreator preparation changed the catalogue.");
        Console.WriteLine("ServerPackCreator versions and memory hints appear before preparing an official server.");
    }

    static async Task PauseSettingsAsync(MainWindow window, Dashboard view, TabControl tabs, Storage storage, string working)
    {
        var item = view.Selected ?? throw new InvalidOperationException("No server selected.");
        var originalRootFile = File.ReadAllBytes(Path.Combine(item.Root, "server.properties"));
        var motd = ServerFiles.Get(working, "motd", "");
        ServerFiles.Set(working, IdleTickPause.Property, "-1");
        item.RefreshFiles();
        tabs.SelectedItem = window.FindName("WorldTab");
        await LayoutAsync(window);
        Check(item.Pause == "Пауза тиков выключена.", "A negative pause delay was shown as active.");
        var action = Descendants(window).OfType<Button>().Single(b => b.IsVisible && b.IsEnabled && b.Content as string == "Пауза без игроков…");
        var submit = window.Dispatcher.InvokeAsync(() =>
        {
            var dialog = Application.Current.Windows.OfType<FormDialog>().Single();
            try
            {
                var seconds = Descendants(dialog).OfType<TextBox>().Single();
                Check(seconds.Text == "0", "The dialog displayed a disabled value it could not save.");
                seconds.Text = "8";
                Click(Descendants(dialog).OfType<Button>().Single(b => b.Content as string == "Сохранить"));
            }
            finally { if (dialog.IsVisible) dialog.Close(); }
        }, DispatcherPriority.ApplicationIdle);
        Click(action);
        await submit.Task;
        await ObserveAsync(() => !view.Busy && item.PauseDelay == 8, () => view.Message);
        var history = Path.Combine(storage.Data, "backups", item.Model.Id, "changes");
        var snapshot = Directory.EnumerateFiles(history, "server.properties", SearchOption.AllDirectories)
            .Single(path => File.ReadAllText(path).Contains("pause-when-empty-seconds=-1", StringComparison.Ordinal));
        Check(ServerFiles.Get(working, IdleTickPause.Property, "") == "8" && ServerFiles.Get(working, "motd", "") == motd &&
            File.Exists(snapshot) && originalRootFile.SequenceEqual(File.ReadAllBytes(Path.Combine(item.Root, "server.properties"))),
            "The pause form changed files outside the detected working path or lost the original settings.");
        Console.WriteLine("Tick pause settings used the nested working directory and saved the prior file.");
    }

    static async Task BootstrapGuidanceAsync(MainWindow window, Dashboard view, string work)
    {
        var source = BootstrapChecks.Fixture(Path.Combine(work, "ui-bootstrap"));
        await ImportUsingSetupAsync(window, [source]);
        var item = view.Selected ?? throw new InvalidOperationException("Bootstrap pack did not open.");
        await LayoutAsync(window);
        var prepare = (Button)window.FindName("ServerPower");
        Check(item.CanPrepareLoader && prepare.IsVisible && prepare.IsEnabled && Equals(prepare.Content, "Подготовить"),
            "The primary action did not offer official loader preparation.");
        var menu = await OpenMenuAsync(window, "ServerActions");
        Check(menu.Items.OfType<MenuItem>().Any(x => x.IsVisible && x.IsEnabled && Equals(x.Header, "Подготовить сервер")),
            "The server menu did not retain preparation without launching.");
        menu.IsOpen = false;
        var serverCount = view.Servers.Count;
        Click(prepare);
        await ObserveAsync(() => Application.Current.Windows.OfType<FormDialog>().Any(dialog => dialog.IsVisible && dialog.Title == "Подготовить серверную копию"),
            () => view.Message);
        var preview = Application.Current.Windows.OfType<FormDialog>().Single(dialog => dialog.IsVisible);
        try
        {
            Check(Descendants(preview).OfType<TextBlock>().Any(label => label.Text.Contains("1.16.5 · Forge 36.2.42", StringComparison.Ordinal)),
                "The preview did not show the exact versions.");
        }
        finally { preview.Close(); }
        await ObserveAsync(() => !view.Busy, () => view.Message);
        Check(!item.IsRunning && view.Servers.Count == serverCount, "Canceling bootstrap preparation created a server.");
        Console.WriteLine("Starting an installer-only pack offers the exact version and cancels without creating a server.");

        var repair = BootstrapChecks.MissingLibrariesFixture(Path.Combine(work, "ui-loader-repair"));
        foreach (var file in new[] { "bootstrap.jar", "modhandler.jar", "patched.jar" })
            File.WriteAllText(Path.Combine(repair.Work, "libraries", file), "");
        await ImportUsingSetupAsync(window, [repair.Root]);
        var damaged = view.Selected ?? throw new InvalidOperationException("Repair pack did not open.");
        Check(damaged.Pack.Kind == PackKind.Server && !damaged.CanPrepareLoader, "A healthy launch showed a repair action.");
        var missing = Path.Combine(damaged.Root, "Игровой мир", "libraries", "bootstrap.jar");
        File.Move(missing, missing + ".moved");
        Click(prepare);
        await ObserveAsync(() => Application.Current.Windows.OfType<FormDialog>().Any(dialog =>
            dialog.IsVisible && dialog.Title == "Подготовить серверную копию"), () => view.Message);
        var restore = Application.Current.Windows.OfType<FormDialog>().Single(dialog => dialog.IsVisible);
        try
        {
            Check(damaged.CanPrepareLoader && Descendants(restore).OfType<Button>().Any(button => Equals(button.Content, "Восстановить")) &&
                Descendants(restore).OfType<TextBlock>().Any(label => label.Text.Contains("1.21.1 · NeoForge 21.1.268", StringComparison.Ordinal)),
                "Losing a library after import did not offer repair from the first Start click.");
        }
        finally { restore.Close(); }
        await ObserveAsync(() => !view.Busy, () => view.Message);
        Check(!damaged.IsRunning && !File.Exists(missing) && File.Exists(missing + ".moved"), "Cancellation modified the imported files.");
        Console.WriteLine("Losing a library after import opened the repair dialog on the first Start click.");

        foreach (bool missingArguments in new[] { false, true })
        {
            var standard = BootstrapChecks.StandardLibrariesFixture(Path.Combine(work, $"ui-official-loader-{missingArguments}"));
            if (missingArguments) File.Move(standard.Arguments, standard.Arguments + ".previous");
            await ImportUsingSetupAsync(window, [standard.Root], (setup, _) =>
            {
                var form = Descendants(setup).OfType<ServerSetupForm>().Single();
                var note = missingArguments ? "восстановит файл аргументов" : "восстановит недостающие библиотеки";
                Check(form.WaitHint.Text.Contains(note, StringComparison.Ordinal) && SetupButton(setup, "Добавить и запустить").IsVisible,
                    "The import wizard did not offer normal startup for a recoverable loader.");
                Click(SetupButton(setup, "Добавить сервер"));
            });
            var recovered = view.Selected ?? throw new InvalidOperationException("The recoverable pack did not open.");
            await LayoutAsync(window);
            Check(recovered.Pack.LibraryRepair?.RestoreArguments == missingArguments && !recovered.CanPrepareLoader && Equals(prepare.Content, "Запустить"),
                "The recoverable pack still asked to create a server copy.");
            Click(prepare);
            await ObserveAsync(() => Application.Current.Windows.OfType<FormDialog>().Any(dialog => dialog.IsVisible && dialog.Title == "Условия Minecraft"),
                () => view.Message);
            Application.Current.Windows.OfType<FormDialog>().Single(dialog => dialog.IsVisible).Close();
            await ObserveAsync(() => !view.Busy, () => view.Message);
            Check(!recovered.IsRunning && !ServerFiles.AcceptedEula(recovered.NetworkRoot),
                "Canceling startup modified the EULA for a recoverable pack.");
        }
        Console.WriteLine("Missing generated arguments or libraries allow Start directly from import and preserve the usual EULA step.");
    }

    static async Task PrismGuidanceAsync(MainWindow window, Dashboard view, string work)
    {
        var source = PrismChecks.Create(Path.Combine(work, "ui-prism"));
        await ImportUsingSetupAsync(window, [source]);
        var item = view.Selected ?? throw new InvalidOperationException("Prism profile did not open.");
        await LayoutAsync(window);
        var prepare = (Button)window.FindName("ServerPower");
        Check(item.CanPreparePrism && prepare.IsVisible && prepare.IsEnabled && Equals(prepare.Content, "Подготовить"),
            "Prism preparation was not available as the primary action.");
        var serverCount = view.Servers.Count;
        Click(prepare);
        await ObserveAsync(() => Application.Current.Windows.OfType<FormDialog>().Any(dialog => dialog.IsVisible && dialog.Title == "Подготовить сервер из Prism"),
            () => view.Message);
        var preview = Application.Current.Windows.OfType<FormDialog>().Single(dialog => dialog.IsVisible);
        try
        {
            Check(Descendants(preview).OfType<TextBlock>().Any(label => label.Text.Contains("1.21.11 · Fabric 0.20.1", StringComparison.Ordinal)) &&
                Descendants(preview).OfType<CheckBox>().Any(box => box.Content as string == "Перенести моды с неизвестной стороной (1)" && box.IsChecked == false),
                "Prism preparation hid the selected versions or carried ambiguous mods by default.");
        }
        finally { preview.Close(); }
        await ObserveAsync(() => !view.Busy, () => view.Message);
        Check(!item.IsRunning && view.Servers.Count == serverCount, "Canceling Prism preparation created a server.");
        Console.WriteLine("Starting a Prism profile opens the server preparation dialog and supports cancellation.");
    }

    static async Task LaunchGuidanceAsync(MainWindow window, Storage storage, Dashboard view, TabControl tabs)
    {
        var source = Directory.CreateDirectory(Path.Combine(Path.GetDirectoryName(storage.Home)!, "Client only")).FullName;
        Directory.CreateDirectory(Path.Combine(source, "mods"));
        File.WriteAllText(Path.Combine(source, "options.txt"), "fullscreen:false\n");
        await ImportUsingSetupAsync(window, [source], (dialog, _) =>
        {
            Check(!Descendants(dialog).OfType<ComboBox>().Any(box => box.IsVisible),
                "World settings were offered for a client-only pack.");
            Click(SetupButton(dialog, "Пропустить"));
        });
        var item = view.Selected ?? throw new InvalidOperationException("Imported client did not open.");
        var start = (Button)window.FindName("ServerPower");
        Click(start);
        await ObserveAsync(() => !view.Busy && item.LaunchIssue?.Kind == ServerIssueKind.ServerPack, () => view.Message);
        var action = (Button)window.FindName("LaunchIssueAction");
        Check(action.IsVisible && action.Content as string == "Найти серверную сборку" && !item.Session.Running &&
            !File.Exists(Path.Combine(item.Root, "eula.txt")), "A client pack reached runtime or did not offer server-pack guidance.");

        var incomplete = Directory.CreateDirectory(Path.Combine(Path.GetDirectoryName(storage.Home)!, "Missing launcher")).FullName;
        File.WriteAllText(Path.Combine(incomplete, "server.properties"), "server-port=25565\r\n");
        await ImportUsingSetupAsync(window, [incomplete]);
        var missing = view.Selected ?? throw new InvalidOperationException("Imported incomplete pack did not open.");
        Click(start);
        await ObserveAsync(() => !view.Busy && missing.LaunchIssue?.Kind == ServerIssueKind.Entry, () => view.Message);
        Check(action.IsVisible && action.Content as string == "Настроить запуск", "Missing entry point did not offer manual launch setup.");
        Click(action);
        await LayoutAsync(window);
        Check(tabs.SelectedItem == window.FindName("LaunchTab"), "Launch guidance did not open manual setup.");
        Console.WriteLine("Imported client and incomplete pack showed distinct recovery actions before Java or EULA.");
    }

    static async Task ImportUsingSetupAsync(MainWindow window, string[] paths, Action<FormDialog, int>? configure = null)
    {
        var work = window.ImportAsync(paths);
        for (var i = 0; i < paths.Length; i++)
        {
            var dialog = await WaitForInitialSetupAsync((Dashboard)window.DataContext);
            try
            {
                if (configure is null) Click(SetupButton(dialog, "Пропустить"));
                else configure(dialog, i);
            }
            finally { if (dialog.IsVisible) dialog.Close(); }
            // Let the modal close and the current archive finish before finding the next form.
            await Dispatcher.Yield(DispatcherPriority.Background);
        }
        await work;
    }

    static async Task<FormDialog> WaitForInitialSetupAsync(Dashboard view, int seconds = 8)
    {
        FormDialog? FindSetup() => Application.Current.Windows.OfType<FormDialog>()
            .SingleOrDefault(dialog => dialog.IsVisible && dialog.Title == "Первичная настройка");
        await ObserveAsync(() => FindSetup() is not null, () => view.Message, seconds);
        return FindSetup()!;
    }

    static Button SetupButton(FormDialog dialog, string text) =>
        Descendants(dialog).OfType<Button>().Single(x => Equals(x.Content, text));

    static async Task SavedWorldSetupAsync(MainWindow window, Dashboard view, string work)
    {
        var source = Directory.CreateDirectory(Path.Combine(work, "Сборка с сохранённым миром")).FullName;
        const string filename = "Подходящий сервер.jar";
        LaunchMetadataChecks.WriteVersionedJar(Path.Combine(source, filename), "net.minecraft.bundler.Main", "1.20.1", 17, dataVersion: 3465);
        LaunchMetadataChecks.WriteVersionedJar(Path.Combine(source, "Новое ядро.jar"), "net.minecraft.bundler.Main", "26.1", 25, dataVersion: 4786);
        WorldChoiceChecks.WriteWorld(source, "world", 3465);
        var archive = Path.Combine(work, "Сборка с сохранённым миром.zip");
        ZipFile.CreateFromDirectory(source, archive, CompressionLevel.Fastest, includeBaseDirectory: true);
        await ImportUsingSetupAsync(window, [archive], (dialog, _) =>
        {
            var form = Descendants(dialog).OfType<ServerSetupForm>().Single();
            Check(form.WorldOptions.IsVisible && form.RuntimeHint.Text.Contains("Java 17", StringComparison.Ordinal) &&
                SetupButton(dialog, "Добавить и запустить").IsVisible,
                "The world-selected launch file did not take the user directly to the regular setup.");
            Click(SetupButton(dialog, "Добавить сервер"));
        });
        Check(view.Selected is { Model.Entry: "", Pack: { Java: 17, Entry.File: filename, JarChoices.Length: 0 } },
            "Setup did not retain automatic launch selection.");
        Console.WriteLine("ZIP import matched the saved world without opening a JAR picker.");
    }

    static async Task ManagedRepairSetupAsync(MainWindow window, Dashboard view, string work)
    {
        var source = Directory.CreateDirectory(Path.Combine(work, "Сервер без ядра")).FullName;
        var recipe = new Installer.Recipe("1.20.1", "Vanilla", "", 17, "server.jar");
        File.WriteAllText(Path.Combine(source, Installer.RecipeFile), System.Text.Json.JsonSerializer.Serialize(recipe));
        var neoSource = Directory.CreateDirectory(Path.Combine(work, "NeoForge без файлов запуска")).FullName;
        var neo = new Installer.Recipe("1.21.1", "NeoForge", "21.1.268", 21, "libraries/net/neoforged/neoforge/21.1.268/win_args.txt");
        File.WriteAllText(Path.Combine(neoSource, Installer.RecipeFile), System.Text.Json.JsonSerializer.Serialize(neo));
        foreach (var (folder, chosen, hint) in new[] { (source, recipe, "server.jar"), (neoSource, neo, "файлы загрузчика") })
        {
            await ImportUsingSetupAsync(window, [folder], (dialog, _) =>
            {
                var form = Descendants(dialog).OfType<ServerSetupForm>().Single();
                Check(form.WorldOptions.IsVisible && form.WaitHint.Text.Contains(hint, StringComparison.Ordinal) &&
                    form.RuntimeHint.Text.Contains($"Java {chosen.Java}", StringComparison.Ordinal) && SetupButton(dialog, "Добавить и запустить").IsVisible,
                    "A recoverable managed installation did not offer the normal first-start flow.");
                Click(SetupButton(dialog, "Добавить сервер"));
            });
            Check(view.Selected is { IsRunning: false } item && item.Pack.ManagedEntryRecovery == chosen &&
                !File.Exists(Path.Combine(item.Root, chosen.Entry)), "Add-only triggered a managed repair download or bypassed initial setup.");
        }
        Console.WriteLine("Initial setup offers normal startup for missing JARs and NeoForge files and downloads nothing on add-only.");
    }

    static async Task InitialSetupAsync(MainWindow window, Storage storage, Dashboard view, string work)
    {
        const string wrapper = "Серверная сборка";
        const string props = "# Настройки сборки\r\nserver-ip=192.0.2.10\r\nserver-port=25581\r\n" +
            "gamemode=2\r\ndifficulty=3\r\npvp=false\r\nspawn-protection=24\r\nlevel-name=Мой мир\r\n";
        var source = Path.Combine(work, "Архив для настройки");
        var root = Path.Combine(source, wrapper);
        var working = Directory.CreateDirectory(Path.Combine(root, LabWorkingFolder)).FullName;
        File.WriteAllBytes(Path.Combine(root, "server.jar"), []);
        LaunchMetadataChecks.WriteVersionedJar(Path.Combine(working, "server.jar"), "net.minecraftforge.fixture.ServerMain", "1.12.2", 8);
        File.WriteAllText(Path.Combine(root, "run.bat"), $"cd \"{LabWorkingFolder}\"\r\njava -jar server.jar nogui\r\n");
        File.WriteAllText(Path.Combine(root, Installer.RecipeFile),
            System.Text.Json.JsonSerializer.Serialize(new Installer.Recipe("1.12.2", "Forge", "14.23.5.2860", 8, "server.jar")));
        const string outerProps = "server-port=25580";
        File.WriteAllText(Path.Combine(root, "server.properties"), outerProps);
        File.WriteAllText(Path.Combine(working, "server.properties"), props);
        var zip = Path.Combine(work, "Первый сервер.zip");
        var skipZip = Path.Combine(work, "Пропущенный сервер.zip");
        var localZip = Path.Combine(work, "Локальный сервер.zip");
        System.IO.Compression.ZipFile.CreateFromDirectory(source, zip);
        File.Copy(zip, skipZip);
        File.Copy(zip, localZip);
        var archiveHash = System.Security.Cryptography.SHA256.HashData(File.ReadAllBytes(zip));
        var count = storage.Servers.Count;

        int automaticPort = 0;
        await ImportUsingSetupAsync(window, [zip, skipZip, localZip], (dialog, index) =>
        {
            T Field<T>(string label) where T : FrameworkElement =>
                Descendants(dialog).OfType<T>().Single(x => AutomationProperties.GetName(x) == label);
            var name = Field<TextBox>("Имя сервера");
            var port = Field<TextBox>("Порт");
            var access = Field<ComboBox>("Доступ к серверу");
            var mode = Field<ComboBox>("Режим игры");
            var difficulty = Field<ComboBox>("Сложность");
            var spawn = Descendants(dialog).OfType<CheckBox>().Single(x => Equals(x.Content, "Защита спавна"));
            var pvp = Field<CheckBox>("Разрешить бой между игроками");
            dialog.UpdateLayout();
            var form = Descendants(dialog).OfType<ServerSetupForm>().Single();
            var accessArea = new Rect(access.TranslatePoint(new Point(), form), access.RenderSize);
            var portArea = new Rect(port.TranslatePoint(new Point(), form), port.RenderSize);
            var modeArea = new Rect(mode.TranslatePoint(new Point(), form), mode.RenderSize);
            var difficultyArea = new Rect(difficulty.TranslatePoint(new Point(), form), difficulty.RenderSize);
            Check(accessArea.Right < portArea.Left && accessArea.Top == portArea.Top &&
                modeArea.Right < difficultyArea.Left && modeArea.Top == difficultyArea.Top && form.ActualHeight < 440,
                $"Setup fields did not fit in aligned rows. Height {form.ActualHeight}, connection {accessArea} / {portArea}, world {modeArea} / {difficultyArea}.");
            Check(storage.Servers.Count == count + index && access.SelectedIndex == 0 && mode.SelectedIndex == 2 &&
                difficulty.SelectedIndex == 3 && spawn.IsChecked == true && pvp.IsChecked == false,
                "Setup did not open before catalogue commit or did not read the nested server properties.");
            if (index < 2) Check(port.Text == "25581", "Setup changed an available imported port.");
            else
            {
                Check(int.TryParse(port.Text, out automaticPort) && automaticPort is > 0 and <= 65535 and not (25581 or 25583) &&
                    form.PortHint.IsVisible && form.PortHint.Text.Contains("25581", StringComparison.Ordinal),
                    "Setup did not choose a different port after another imported server kept the original.");
            }
            if (index == 1)
            {
                // Skip must keep the original even if the fields have been edited.
                port.Text = "30000";
                Click(SetupButton(dialog, "Пропустить"));
                return;
            }
            if (index == 0)
            {
                name.Text = "Готовый мир";
                port.Text = "70000";
                Click(SetupButton(dialog, "Добавить сервер"));
                Check(dialog.IsVisible && Descendants(dialog).OfType<TextBlock>().Any(x => x.IsVisible && x.Text.Contains("65535")),
                    "Invalid port was accepted or validation was not shown in the wizard.");
                port.Text = "25583";
                access.SelectedIndex = 1;
                mode.SelectedIndex = 1;
                difficulty.SelectedIndex = 0;
                pvp.IsChecked = true;
                spawn.IsChecked = false;
            }
            Click(SetupButton(dialog, "Добавить сервер"));
        });

        var configured = storage.Servers.Single(x => x.Name == "Готовый мир");
        var skipped = storage.Servers.Single(x => x.Name == "Пропущенный сервер");
        var local = storage.Servers.Single(x => x.Name == "Локальный сервер");
        var preparedRoot = storage.Root(configured);
        var target = Path.Combine(preparedRoot, LabWorkingFolder);
        var settings = JavaProperties.Read(Path.Combine(target, "server.properties"));
        Check(settings.Get("spawn-protection") == "0" && settings.Get("gamemode") == "1" && settings.Get("difficulty") == "0" &&
            settings.Get("pvp") == "true" && settings.Get("level-name") == "Мой мир" && ServerFiles.Port(target) == 25583 &&
            ServerFiles.BindHost(target) == "" && configured.LastSpawnProtectionRadius == 24 &&
            configured.NetworkApproval == ServerFiles.NetworkSignature("", 25583), "Confirmed setup settings were not committed correctly.");
        Check(File.ReadAllText(Path.Combine(preparedRoot, "server.properties")) == outerProps &&
            File.ReadAllText(Path.Combine(storage.Root(skipped), LabWorkingFolder, "server.properties")) == props &&
            ServerFiles.BindHost(Path.Combine(storage.Root(local), LabWorkingFolder)) == "127.0.0.1" &&
            ServerFiles.Port(Path.Combine(storage.Root(local), LabWorkingFolder)) == automaticPort && local.NetworkApproval.Length == 0 &&
            !File.Exists(Path.Combine(target, "eula.txt")) && !view.Servers.Any(x => x.IsRunning) &&
            archiveHash.SequenceEqual(System.Security.Cryptography.SHA256.HashData(File.ReadAllBytes(zip))),
            "The wizard modified the archive, changed skipped settings, started the server, or lost safe local defaults.");
        Console.WriteLine("ZIP setup prefilled nested world options, validated port, and committed explicit network access, local defaults, or unchanged settings per archive.");
    }

    static async Task WorldSettingsAsync(MainWindow window, TabControl tabs, Storage storage, Server server, string? runtime)
    {
        var root = storage.Root(server);
        var working = Path.Combine(root, LabWorkingFolder);
        var source = Path.Combine(working, "server.properties");
        var rootBytes = File.ReadAllBytes(Path.Combine(root, "server.properties"));
        const string original = "# Сборка\r\nserver-port=25550\nserver\\-port : 25\\\r\n  566\r\n" +
            "motd: \\u041C\\u0438\\u0440\\!\nserver-ip=127.0.0.1\r\ndifficulty 1\n" +
            "rcon.password: \\ leading\\:secret  \r\nplugin\\ settings = custom\\u00A7\n";
        File.WriteAllText(source, original, System.Text.Encoding.UTF8);
        var originalBytes = File.ReadAllBytes(source);
        tabs.SelectedItem = window.FindName("WorldTab");
        await LayoutAsync(window);
        Click(Descendants(window).OfType<Button>().Single(button => button.IsVisible && Equals(button.Content, "Перечитать")));
        await LayoutAsync(window);

        var port = (TextBox)window.FindName("WorldPort");
        var motd = (TextBox)window.FindName("WorldMotd");
        var difficulty = (ComboBox)window.FindName("WorldDifficulty");
        var save = (Button)window.FindName("SaveWorld");
        var feedback = (TextBlock)window.FindName("WorldFeedback");
        var spawn = (CheckBox)window.FindName("WorldSpawnProtection");
        var radius = (TextBlock)window.FindName("WorldSpawnRadius");
        var decreaseRadius = (Button)window.FindName("DecreaseSpawnRadius");
        var increaseRadius = (Button)window.FindName("IncreaseSpawnRadius");
        Check(port.IsVisible && port.Text == "25566" && motd.Text == "Мир!" && difficulty.SelectedValue as string == "easy" && !save.IsEnabled,
            "The world form did not load Java properties or prevent a no-op save.");
        Check(spawn.IsVisible && spawn.IsEnabled && spawn.IsChecked == true && radius.Text == "16",
            "Missing spawn protection did not show the Minecraft default.");
        port.Text = "65536";
        Click(save);
        Check(feedback.Text.Contains("65535", StringComparison.Ordinal) && originalBytes.SequenceEqual(File.ReadAllBytes(source)),
            "An invalid port could alter the file.");

        const string updatedMotd = " Мир: #2 = 🌱 \\ конец ";
        port.Text = "25576";
        motd.Text = updatedMotd;
        difficulty.SelectedIndex = 3;
        Click(save);
        Check(!save.IsEnabled && feedback.Text.Contains("копии", StringComparison.Ordinal), "World save did not complete.");
        var saved = File.ReadAllText(source);
        Check(File.ReadAllBytes(source).AsSpan().StartsWith(System.Text.Encoding.UTF8.Preamble) &&
            saved.StartsWith("# Сборка\r\nserver-port=25550\nserver-port=25576\r\n", StringComparison.Ordinal) &&
            saved.EndsWith("rcon.password: \\ leading\\:secret  \r\nplugin\\ settings = custom\\u00A7\n", StringComparison.Ordinal),
            "World save changed unrelated settings, comments, encoding or line endings.");
        var loaded = JavaProperties.Read(source);
        Check(loaded.Get("motd", "") == updatedMotd && loaded.Get("difficulty", "") == "3" && ServerFiles.Port(working) == 25576 &&
            rootBytes.SequenceEqual(File.ReadAllBytes(Path.Combine(root, "server.properties"))),
            "Changed settings did not round-trip or update the port used by the manager.");
        var originalFile = Directory.EnumerateFiles(Path.Combine(storage.Data, "backups", server.Id, "changes"), "server.properties", SearchOption.AllDirectories).Single();
        Check(originalBytes.SequenceEqual(File.ReadAllBytes(originalFile)), "The original settings snapshot differs from the source.");

        File.AppendAllText(source, "plugin.new=true\r\n");
        port.Text = "25577";
        Click(save);
        Check(feedback.Text.Contains("Перечитать", StringComparison.Ordinal) && File.ReadAllText(source).EndsWith("plugin.new=true\r\n", StringComparison.Ordinal) &&
            ServerFiles.Port(working) == 25576, "World save overwrote outside changes.");
        if (runtime is not null)
        {
            var fixture = Path.Combine(storage.Home, "properties-fixture");
            await ConsoleFixturePack.CreateAsync(fixture);
            var psi = JavaManager.ProcessInfo(Path.Combine(runtime, "bin", "java.exe"), fixture);
            foreach (var arg in new[] { "-jar", "server.jar", "--check-properties", source }) psi.ArgumentList.Add(arg);
            using var launchPaths = JavaLaunchPaths.Prepare(psi, Path.GetDirectoryName(storage.Home)!);
            using var process = System.Diagnostics.Process.Start(psi) ?? throw new IOException("Java properties check did not start.");
            await process.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(5));
            Check(process.ExitCode == 0, await process.StandardError.ReadToEndAsync());
            Console.WriteLine("Java 8 Properties loaded the saved nested server settings.");
        }
        Console.WriteLine("World form validated the port, preserved unrelated Java properties and rejected a stale save.");

        var reload = Descendants(window).OfType<Button>().Single(x => x.IsVisible && Equals(x.Content, "Перечитать"));
        port.Text = "25576";
        ServerFiles.Set(working, "spawn-protection", "24");
        Click(reload);
        Check(spawn.IsChecked == true && radius.Text == "24" && !save.IsEnabled, "The saved custom radius did not load.");
        Click(increaseRadius);
        Click(decreaseRadius);
        Check(!save.IsEnabled && radius.Text == "24", "The radius controls did not return to the saved value.");
        Click(increaseRadius);
        var toggler = (IToggleProvider)new ToggleButtonAutomationPeer(spawn).GetPattern(PatternInterface.Toggle);
        toggler.Toggle();
        await LayoutAsync(window);
        Check(spawn.IsChecked == false && !increaseRadius.IsEnabled && save.IsEnabled && ServerFiles.Get(working, "spawn-protection", "") == "24",
            "Toggling protection changed the file before save or left radius controls enabled.");
        Click(save);
        var disabled = new Storage(storage.Home).Servers.Single(item => item.Id == server.Id);
        Check(ServerFiles.Get(working, "spawn-protection", "") == "0" && disabled.LastSpawnProtectionRadius == 25 &&
            !save.IsEnabled && rootBytes.SequenceEqual(File.ReadAllBytes(Path.Combine(root, "server.properties"))),
            "Turning off spawn protection failed to preserve the custom radius or modified the wrong file.");

        toggler.Toggle();
        await LayoutAsync(window);
        Check(spawn.IsChecked == true && radius.Text == "25" && increaseRadius.IsEnabled,
            "Turning protection on did not restore the remembered radius.");
        Click(save);
        Check(ServerFiles.Get(working, "spawn-protection", "") == "25" && !save.IsEnabled,
            "The remembered radius did not return to the server settings.");
        Console.WriteLine("Spawn protection toggles in the world form, saves to the working directory, and restores its custom radius.");

        File.AppendAllText(source, "view-distance=12\r\nsimulation-distance=10\r\nallow-flight=false\r\nforce-gamemode=custom\r\n");
        Click(reload);
        var rules = (Expander)window.FindName("WorldRulesExpander");
        var viewDistance = (TextBlock)window.FindName("WorldViewDistance");
        var simulation = (TextBlock)window.FindName("WorldSimulationDistance");
        var reduce = (Button)window.FindName("ReduceDistances");
        var increase = (Button)window.FindName("IncreaseViewDistance");
        var decrease = (Button)window.FindName("DecreaseViewDistance");
        var flight = (CheckBox)window.FindName("WorldAllowFlight");
        var force = (CheckBox)window.FindName("WorldForceGameMode");
        Check(!rules.IsExpanded && !simulation.IsVisible, "World advanced settings added more visible controls before expansion.");
        ((IExpandCollapseProvider)new ExpanderAutomationPeer(rules).GetPattern(PatternInterface.ExpandCollapse)).Expand();
        await LayoutAsync(window);
        Check(viewDistance.Text == "12" && simulation.IsVisible && simulation.Text == "10" &&
            flight.IsChecked == false && force.IsChecked is null && reduce.IsEnabled, "World settings did not inherit the imported values.");
        Click(decrease);
        Click(increase);
        Check(!save.IsEnabled, "Returning distance control to its original value created a dirty draft.");
        var beforePerformance = File.ReadAllBytes(source);
        Click(reduce);
        ((IToggleProvider)new ToggleButtonAutomationPeer(flight).GetPattern(PatternInterface.Toggle)).Toggle();
        Check(viewDistance.Text == "8" && simulation.Text == "6" && flight.IsChecked == true && save.IsEnabled && !reduce.IsEnabled &&
            beforePerformance.SequenceEqual(File.ReadAllBytes(source)), "The preset failed to stage changes or wrote before saving.");
        Click(save);
        var properties = JavaProperties.Read(source);
        Check(properties.Get("view-distance") == "8" && properties.Get("simulation-distance") == "6" &&
            properties.Get("allow-flight") == "true" && properties.Get("force-gamemode") == "custom" &&
            properties.Get("plugin settings") == "custom§" && !save.IsEnabled &&
            Directory.EnumerateFiles(Path.Combine(storage.Data, "backups", server.Id, "changes"), "server.properties", SearchOption.AllDirectories)
                .Any(file => beforePerformance.SequenceEqual(File.ReadAllBytes(file))),
            "Saving advanced settings lost another property or the original snapshot.");

        ServerFiles.Set(working, "view-distance", "32");
        ServerFiles.Set(working, "simulation-distance", "3");
        Click(reload);
        Check(!increase.IsEnabled && !((Button)window.FindName("DecreaseSimulationDistance")).IsEnabled,
            "Distance buttons allowed stepping beyond the supported range.");
        Click(reduce);
        Click(save);
        Check(ServerFiles.Get(working, "simulation-distance", "") == "3" && ServerFiles.Get(working, "view-distance", "") == "8",
            "The lower-load preset increased an already smaller distance.");

        var item = ((Dashboard)window.DataContext).Selected!;
        var known = item.Pack;
        item.Pack = known with { Minecraft = "1.16.5" };
        try
        {
            Click(reload);
            await LayoutAsync(window);
            Check(!simulation.IsVisible && viewDistance.IsVisible, "Minecraft 1.16.5 showed the newer simulation setting.");
            var forceToggle = (IToggleProvider)new ToggleButtonAutomationPeer(force).GetPattern(PatternInterface.Toggle);
            forceToggle.Toggle();
            if (force.IsChecked != true) forceToggle.Toggle();
            Click(save);
            Check(ServerFiles.Get(working, "force-gamemode", "") == "true" && ServerFiles.Get(working, "simulation-distance", "") == "3" &&
                rootBytes.SequenceEqual(File.ReadAllBytes(Path.Combine(root, "server.properties"))),
                "Changing the join mode on a legacy server changed unrelated data.");
        }
        finally { item.Pack = known; Click(reload); }
        var network = (CheckBox)window.FindName("WorldNetworkAccess");
        var license = (CheckBox)window.FindName("WorldOnlineMode");
        var hardcore = (CheckBox)window.FindName("WorldHardcore");
        var networkHint = (TextBlock)window.FindName("WorldNetworkHint");
        Check(network.IsChecked == false && license.IsChecked == true && hardcore.IsChecked == false &&
            networkHint.Text.Contains("только на этом компьютере"), "Imported local access or the default gameplay switches are incorrect.");
        network.IsChecked = true;
        license.IsChecked = false;
        hardcore.IsChecked = true;
        Check(save.IsEnabled && JavaProperties.Read(source).Get("server-ip") == "127.0.0.1",
            "Switching network access bypassed the save button.");
        Click(save);
        Check(ServerFiles.BindHost(working) == "" && item.Model.NetworkApproval == ServerFiles.NetworkSignature("", 25576)
            && ServerFiles.Get(working, "online-mode", "") == "false" && ServerFiles.Get(working, "hardcore", "") == "true"
            && networkHint.Text.Contains("проброс порта"), "Network, Hardcore or license switches failed to persist.");
        network.IsChecked = false;
        Click(save);
        Check(ServerFiles.BindHost(working) == "127.0.0.1" && item.Model.NetworkApproval.Length == 0,
            "Disabling network access did not return to a local binding.");
        var selection = (DockPanel)difficulty.Template.FindName("Selection", difficulty);
        Check(selection.Children.OfType<ContentControl>().First().Content is Geometry, "The selected difficulty has no visible icon.");
        Console.WriteLine("World rules, independent chunk limits, load preset, snapshots and legacy simulation visibility verified.");
    }

    static async Task CheckQuickLifecycleAsync(string path, string runtime)
    {
        var storage = new Storage(Path.Combine(path, "lifecycle"));
        PlayerHeadChecks.Cache(storage, "PlayerOne");
        var fixture = Path.Combine(path, "console-fixture");
        await ConsoleFixturePack.CreateAsync(fixture, pauses: true, quietReady: true);
        Storage.CopyTree(runtime, new JavaManager(storage).Runtime(8));
        var server = await storage.ImportAsync(fixture, "Тестовый Java-процесс");
        server.Java = 8;
        server.EulaApproved = true;
        var root = storage.Root(server);
        ServerFiles.Set(root, "eula", "true", "eula.txt"); // Synthetic console fixture, no game binaries.
        ServerFiles.Set(root, "server-ip", "127.0.0.1");
        ServerFiles.Set(root, "server-port", "25683");
        server.ScriptApproval = await ServerProcess.ScriptDigestAsync(Path.Combine(root, "run.bat"));
        storage.Save();

        var window = NewWindow(storage);
        window.Show();
        await SettleAsync(window);
        var view = (Dashboard)window.DataContext;
        var item = view.Servers.Single();
        try
        {
            Click(TileAction(window, "ServerToggle", server.Name));
            await ObserveAsync(() => !view.Busy && item.Session.Ready, () => view.Message);
            Check(item.Session.Console.Any(line => line.Contains("локальную проверку Minecraft", StringComparison.Ordinal)),
                "A status response did not establish readiness without a startup log marker.");
            Check(view.AtCatalogue && view.ActiveCount == 1, "Quick start left the catalogue or did not count the process.");
            var script = Path.Combine(root, "run.bat");
            Check(item.Pack.Entry is { ScriptPauses: true } && ServerProcess.ScriptToExecute(item.Pack.Entry, server, root) is null &&
                File.ReadAllBytes(script).SequenceEqual(File.ReadAllBytes(Path.Combine(fixture, "run.bat"))),
                "A recognized pause was not bypassed or the original BAT was edited.");
            await ObserveAsync(() => item.PlayerCountLabel == "2 / 20", () => item.LocalConnection);
            Check(item.LocalConnection.Contains("Minecraft отвечает", StringComparison.Ordinal) &&
                item.CardLoad.Contains("2 игр.", StringComparison.Ordinal),
                "Local status did not update both player counters.");
            view.FilterMode = 1;
            await LayoutAsync(window);
            Check(view.VisibleCount == 1 && TileAction(window, "ServerToggle", server.Name).Content as string == "Остановить",
                "The running filter or stop button did not update.");

            Click(VisibleTile(window, server.Name) ?? throw new InvalidOperationException("Active server card missing."));
            await LayoutAsync(window);
            Check(Equals(((Button)window.FindName("ServerPower")).Content, "Остановить") &&
                ((TextBox)window.FindName("OverviewOutput")) is { IsVisible: true, Text.Length: > 0 } &&
                Descendants(window).OfType<TextBlock>().Any(x => x.IsVisible && x.Text == "2 / 20"),
                "The running server did not show the stop action, console preview and player count.");
            var menu = await OpenMenuAsync(window, "ServerActions");
            Check(menu.Items.OfType<MenuItem>().Any(x => x.IsVisible && x.IsEnabled && Equals(x.Header, "Перезапустить")),
                "An active server could not be restarted from the server menu.");
            menu.IsOpen = false;
            ((TabControl)window.FindName("Tabs")).SelectedItem = window.FindName("WorldTab");
            await LayoutAsync(window);
            Click(Descendants(window).OfType<Button>().Single(b => b.IsVisible && b.Content as string == "Проверить локально"));
            await ObserveAsync(() => !view.Busy && view.Message.Contains("Игроки 2 / 20", StringComparison.Ordinal), () => view.Message);
            var port = (TextBox)window.FindName("WorldPort");
            port.Text = "25684";
            Check(port.IsVisible && !port.IsEnabled && !((Button)window.FindName("SaveWorld")).IsEnabled && ServerFiles.Port(root) == 25683,
                "World settings allowed an edit while the server was running.");
            Check(!((CheckBox)window.FindName("WorldSpawnProtection")).IsEnabled,
                "Spawn protection could be changed while the server was running.");
            var advanced = (Expander)window.FindName("WorldRulesExpander");
            advanced.IsExpanded = true;
            await LayoutAsync(window);
            Check(advanced.IsEnabled && ((TextBlock)window.FindName("WorldViewDistance")).IsVisible &&
                !((Button)window.FindName("IncreaseViewDistance")).IsEnabled && !((CheckBox)window.FindName("WorldAllowFlight")).IsEnabled,
                "Advanced world settings were hidden or editable while the server was running.");
            Click(Descendants(window).OfType<Button>().Single(b => AutomationProperties.GetName(b) == "Каталог серверов"));
            await LayoutAsync(window);

            Click(TileAction(window, "ServerConsole", server.Name));
            await LayoutAsync(window);
            var input = (TextBox)window.FindName("CommandInput");
            var console = (TextBox)window.FindName("ConsoleText");
            var send = (Button)window.FindName("ConsoleSend");
            Check(send.IsVisible && !send.IsEnabled && AutomationProperties.GetName(send) == "Отправить команду",
                "The command icon did not expose its action or allowed an empty command.");
            var quickList = Descendants(window).OfType<Button>().Single(b => b.IsVisible && Equals(b.Tag, "list"));
            Check(quickList.IsEnabled, "The quick players command was unavailable on the running server.");
            Click(quickList);
            await ObserveAsync(() => console.Text.Contains("players online", StringComparison.Ordinal),
                () => "The quick command did not reach the server console.");
            input.Text = "/list";
            Check(send.IsEnabled, "The send icon did not enable when a command was entered.");
            Click(send);
            await ObserveAsync(() => console.Text.Split("players online", StringSplitOptions.None).Length >= 3 && input.Text.Length == 0,
                () => "The console missed the list response.");
            await ConsoleReadingAsync(window, storage, view, item);
            await CheckLogToolbarAsync(window, storage);
            await window.UpdateWhitelistAsync(item, "add", "LivePlayer");
            await ObserveAsync(() => item.Session.Console.Any(line => line.Contains("Fixture received whitelist add LivePlayer", StringComparison.Ordinal)),
                () => "Live whitelist operation did not reach the server console.");
            Check(!File.Exists(Path.Combine(item.NetworkRoot, PlayerAccessList.JsonFile)), "The manager edited the whitelist directly on a running server.");
            await CheckLivePlayerToolsAsync(window, view, item);
            await BackupWorkflowAsync(window, view, storage, item);
            Click(Descendants(window).OfType<Button>().Single(b => AutomationProperties.GetName(b) == "Каталог серверов"));
            await LayoutAsync(window);

            Click(TileAction(window, "ServerToggle", server.Name));
            await ObserveAsync(() => !view.Busy && !item.IsRunning, () => view.Message);
            Check(view.AtCatalogue && view.ActiveCount == 0 && view.HasNoResults &&
                item.Session.Console.Any(x => x.Contains("Saved the game", StringComparison.Ordinal)),
                "Quick stop did not save the session or update the running filter.");
            Check(item.PlayerCount == 0 && item.LocalConnection.Length == 0, "Stopped server kept stale local status.");
            Console.WriteLine("Quick start, network status, console command and graceful stop verified on a real local Java process.");

            using var occupiedPort = new System.Net.Sockets.TcpListener(System.Net.IPAddress.Loopback, 25683);
            occupiedPort.ExclusiveAddressUse = true;
            occupiedPort.Start();
            view.FilterMode = 0;
            await LayoutAsync(window);
            Click(TileAction(window, "ServerToggle", server.Name));
            await ObserveAsync(() => !view.Busy && !item.IsRunning && item.LaunchIssue?.Kind == ServerIssueKind.Network, () => view.Message);
            var exit = SessionProtocol.ReadRecord(storage, server)?.Exit;
            Check(exit is { Requested: false, WasReady: false, Issue.Kind: ServerIssueKind.Network },
                "The controller did not persist the fast process failure.");
            Check(item.Session.Completion is { } completed && await completed.WaitAsync(TimeSpan.FromSeconds(3)) == exit,
                "The failed restart retained the previous attempt's result.");

            var reopened = NewWindow(new Storage(storage.Home));
            reopened.Show();
            try
            {
                await SettleAsync(reopened);
                Click(VisibleTile(reopened, server.Name) ?? throw new InvalidOperationException("Failed server card missing."));
                await LayoutAsync(reopened);
                var action = (Button)reopened.FindName("LaunchIssueAction");
                Check(action.IsVisible && action.Content as string == "Открыть сетевые настройки", "Reopening lost the port diagnosis.");
                Click(action);
                await LayoutAsync(reopened);
                var tabs = (TabControl)reopened.FindName("Tabs");
                Check(tabs.SelectedItem == reopened.FindName("WorldTab"), "Port recovery did not open network settings.");
                tabs.SelectedItem = reopened.FindName("ConsoleTab");
                Check(((TextBox)reopened.FindName("ConsoleText")).Text.Contains("BindException", StringComparison.Ordinal),
                    "Reopening lost the failed launch output.");
            }
            finally { reopened.Close(); }
            Console.WriteLine("Occupied TCP port produced a persisted diagnosis with an action to open network settings.");

            server.CustomJavaArguments = "-Xmx256M -jar server.jar --hold-startup";
            storage.Save();
            if (!view.AtCatalogue)
                Click(Descendants(window).OfType<Button>().Single(b => AutomationProperties.GetName(b) == "Каталог серверов"));
            await LayoutAsync(window);
            Click(TileAction(window, "ServerToggle", server.Name));
            await ObserveAsync(() => !view.Busy && item.Session.Network?.Kind == LocalStatusKind.DifferentProcess, () => item.LocalConnection);
            Check(item.IsRunning && !item.Session.Ready && item.PlayerCount == 0, "A foreign port made the starting process ready.");
            Click(TileAction(window, "ServerToggle", server.Name));
            await ObserveAsync(() => !view.Busy && !item.IsRunning, () => view.Message);
            Console.WriteLine("Controller checked the real connection owner before treating a warming server as ready.");

            var mods = Directory.CreateDirectory(Path.Combine(root, "mods")).FullName;
            var disabled = Directory.CreateDirectory(Path.Combine(root, "disabled-mods")).FullName;
            ModDependencyChecks.WriteMod(Path.Combine(mods, "build-assist.jar"), "fabric.mod.json",
                """{"schemaVersion":1,"id":"workshop","name":"Builder's Tools","version":"1.0.0"}""");
            ModDependencyChecks.WriteMod(Path.Combine(disabled, "automation.jar"), "fabric.mod.json",
                """{"schemaVersion":1,"id":"fixture_library","name":"Automation Library","version":"2.1.0"}""");
            server.CustomJavaArguments = "-Xmx256M -jar server.jar --report-mod-failure";
            storage.Save();
            Click(TileAction(window, "ServerToggle", server.Name));
            await ObserveAsync(() => !view.Busy && !item.IsRunning && item.LaunchIssue?.Kind == ServerIssueKind.Mods, () => view.Message);
            var modExit = SessionProtocol.ReadRecord(storage, server)?.Exit;
            Check(modExit is { Issue: { AffectedMod: "workshop", DependencyMod: "fixture_library" } } &&
                modExit.Issue.Message.Contains("[2.0,3.0)") && modExit.Issue.Message.Contains("отсутствует"),
                "The controller lost the detailed mod diagnosis or replaced it with the later generic exception.");
            Click(VisibleTile(window, server.Name) ?? throw new InvalidOperationException("Failed server card missing."));
            await LayoutAsync(window);
            Click((Button)window.FindName("LaunchIssueAction"));
            var modList = (ListBox)window.FindName("ModList");
            await ObserveAsync(() => !view.Busy && modList.SelectedItem is ModFile, () => view.Message);
            Check(((TabControl)window.FindName("Tabs")).SelectedItem == window.FindName("ModsTab") &&
                modList.SelectedItem is ModFile { File: "automation.jar", Enabled: false } && modList.Items.Count == 1,
                "The diagnostic action did not locate the disabled dependency by metadata ID.");

            server.CustomJavaArguments = "-Xmx256M -jar server.jar --report-quilt-failure";
            storage.Save();
            Click((Button)window.FindName("ServerPower"));
            await ObserveAsync(() => !view.Busy && !item.IsRunning && item.LaunchIssue?.DependencyMod == "absent_library", () => view.Message);
            await LayoutAsync(window);
            Click((Button)window.FindName("LaunchIssueAction"));
            Check(modList.SelectedItem is ModFile { File: "build-assist.jar" } && modList.Items.Count == 1,
                "The diagnostic action did not find the mod that requested a missing dependency by display name.");
            Console.WriteLine("Detailed mod failures persisted across the controller boundary and focused the dependency or requesting mod.");
        }
        finally
        {
            if (item.IsRunning) await item.Session.StopAsync();
            window.Close();
        }
    }

    static async Task CheckImportAndStartAsync(string path, string runtime)
    {
        using var occupied = new System.Net.Sockets.TcpListener(System.Net.IPAddress.Loopback, 0) { ExclusiveAddressUse = true };
        occupied.Start();
        var occupiedPort = ((System.Net.IPEndPoint)occupied.LocalEndpoint).Port;
        System.Net.Sockets.TcpListener? lateConflict = null;
        var storage = new Storage(Path.Combine(path, "import-and-start"));
        var archiveContent = Path.Combine(path, "fixture-ready-tar");
        var pack = Path.Combine(archiveContent, "Сборка из архива");
        await ConsoleFixturePack.CreateAsync(pack, pauses: true);
        const string workFolder = "Игровой мир";
        var packWork = Directory.CreateDirectory(Path.Combine(pack, workFolder)).FullName;
        var library = Directory.CreateDirectory(Path.Combine(pack, "Библиотеки сервера")).FullName;
        File.Move(Path.Combine(pack, "server.jar"), Path.Combine(library, "entry.jar"));
        var settings = Directory.CreateDirectory(Path.Combine(packWork, "Параметры запуска")).FullName;
        const string memoryArguments = "# Initial memory\n-Xms128M -Dfixture.argfile=\"value from file\"\n";
        const string launchArguments = "-Xmx256M\n-classpath \"../Библиотеки сервера/*\" ConsoleFixture --report-launch \"world #1\"\n";
        File.WriteAllText(Path.Combine(settings, "memory.args"), memoryArguments);
        File.WriteAllText(Path.Combine(settings, "launch.args"), launchArguments);
        const string launchScript = """
            $ErrorActionPreference = 'Stop'
            Set-Location -LiteralPath "$PSScriptRoot\Игровой мир"
            & "$env:JAVA_HOME\bin\java.exe" `
                '@Параметры запуска/memory.args' `
                '@Параметры запуска/launch.args' nogui @args
            exit $LASTEXITCODE
            """;
        var script = Path.Combine(pack, "start.ps1");
        File.Move(Path.Combine(pack, "run.bat"), script);
        File.WriteAllText(script, launchScript);
        ServerFiles.Set(packWork, "eula", "false", "eula.txt"); // Keep approval explicit in the setup of the test server.
        Directory.CreateDirectory(Path.Combine(packWork, "mods"));
        Directory.CreateDirectory(Path.Combine(packWork, "config"));
        ServerFiles.Set(packWork, "server-port", occupiedPort.ToString(System.Globalization.CultureInfo.InvariantCulture));
        Storage.CopyTree(runtime, new JavaManager(storage).Runtime(8));
        var archive = Path.Combine(path, "Импорт с запуском.tar.gz");
        TarImportChecks.MakeArchive(archiveContent, archive);
        var window = NewWindow(storage);
        window.Show();
        await SettleAsync(window);
        var view = (Dashboard)window.DataContext;
        int displayedPort = 0;
        try
        {
            var workflow = ImportUsingSetupAsync(window, [archive], (setup, _) =>
            {
                Check(SetupButton(setup, "Добавить сервер").IsVisible, "The add-only action disappeared from a ready import.");
                var form = Descendants(setup).OfType<ServerSetupForm>().Single();
                Check(int.TryParse(form.PortInput.Text, out displayedPort) && displayedPort != occupiedPort &&
                    form.PortHint.Text.Contains(occupiedPort.ToString(), StringComparison.Ordinal) && form.AutomaticPortInput.IsChecked == true,
                    "The setup did not detect the occupied game port.");
                lateConflict = new System.Net.Sockets.TcpListener(System.Net.IPAddress.Loopback, displayedPort) { ExclusiveAddressUse = true };
                lateConflict.Start();
                var launch = SetupButton(setup, "Добавить и запустить");
                Check(form.EulaInput.IsVisible && form.EulaInput.IsChecked == false && !launch.IsEnabled && !form.BatchPreview.IsVisible,
                    "The direct launch consent must be blank and added to the initial setup.");
                Click(launch);
                Check(setup.IsVisible, "Launching skipped the consent requirement.");
                form.EulaInput.IsChecked = true; // Only the synthetic Java fixture is launched.
                Check(launch.IsEnabled, "Explicit acceptance did not enable direct launch.");
                Click(launch);
            });
            await AwaitSetupLaunchAsync(workflow, view);
            await ObserveAsync(() => view.Selected?.Session.Ready == true && ((TextBox)window.FindName("ConsoleText")).IsVisible, () => view.Message);
            var working = view.Selected!.NetworkRoot;
            var effectivePort = ServerFiles.Port(working);
            Check(storage.Servers.Count == 1 && storage.Servers[0].Folder == "Сборка из архива" && storage.Servers[0].Java == 0 && view.Selected.Pack is
                { Java: 8, Entry: { Kind: EntryKind.ClassPath, WorkingFolder: workFolder, OriginalScript: "start.ps1" } } &&
                view.Selected.Pack.JavaEvidence.Contains("ConsoleFixture", StringComparison.Ordinal) &&
                view.Selected.Pack.Entry?.ArgumentSource == Path.Combine("Параметры запуска", "launch.args") &&
                view.Selected.Session.CurrentHeap is { Min: 128, Max: 256 } &&
                view.Selected.Session.Console.Contains("fixture launch: value from file [--report-launch, world #1, nogui]") &&
                view.Selected.Model.EulaApproved && ServerFiles.AcceptedEula(working) &&
                ServerFiles.BindHost(working) == "127.0.0.1" && File.Exists(archive) && ServerFiles.Port(packWork) == occupiedPort &&
                effectivePort != displayedPort && effectivePort != occupiedPort && await ServerFiles.CheckLocalAsync(working) &&
                !ServerFiles.AcceptedEula(packWork) &&
                File.ReadAllText(Path.Combine(storage.Root(storage.Servers[0]), "start.ps1")) == launchScript &&
                File.ReadAllText(Path.Combine(working, "Параметры запуска", "memory.args")) == memoryArguments &&
                File.ReadAllText(Path.Combine(working, "Параметры запуска", "launch.args")) == launchArguments,
                "Direct launch did not preserve both argument files, effective parameters and detected runtime in the working copy.");
            Check(await view.Selected.Session.StopAsync() is { Saved: true }, "The imported PowerShell session did not save when stopped.");
            await CheckLatePortConflictAsync(window, storage, view, view.Selected, effectivePort);
            await CheckAutomaticPortRestartAsync(window, storage, view, view.Selected, ServerFiles.Port(working));
            await CheckNativeImportConsentAsync(window, storage, view, path, Path.Combine(library, "entry.jar"));
            await CheckConfiguredBatchImportAsync(window, view, path, Path.Combine(library, "entry.jar"));
            await CheckAmbiguousJarImportAsync(window, storage, view, path, Path.Combine(library, "entry.jar"));
            await CheckPreparedLaunchAsync(window, storage, view, Path.Combine(library, "entry.jar"));
            Console.WriteLine("Nested PowerShell TAR.GZ and BAT imports started from setup with explicit consent and no additional dialogs.");
        }
        finally
        {
            lateConflict?.Stop();
            if (view.Selected is { IsRunning: true } item) await item.Session.StopAsync();
            window.Close();
        }
    }

    static async Task CheckLatePortConflictAsync(MainWindow window, Storage storage, Dashboard view, ServerView item, int originalPort)
    {
        var working = item.NetworkRoot;
        var ready = Path.Combine(working, "fixture-bind-ready");
        var release = Path.Combine(working, "fixture-bind-release");
        File.WriteAllText(Path.Combine(working, "fixture-bind-request"), "");
        Click((Button)window.FindName("ServerPower"));
        await ObserveAsync(() => File.Exists(ready), () => view.Message);
        using var conflict = new System.Net.Sockets.TcpListener(System.Net.IPAddress.Loopback, originalPort) { ExclusiveAddressUse = true };
        conflict.Start();
        File.WriteAllText(release, "");
        await ObserveAsync(() => !view.Busy && item.Session.Ready && ServerFiles.Port(working) != originalPort, () => view.Message);
        int port = ServerFiles.Port(working);
        var saved = new Storage(storage.Home).Servers.Single(server => server.Id == item.Model.Id);
        var log = File.ReadAllText(storage.ServerLog(item.Model));
        const string retry = "Повторный запуск после конфликта локального порта.";
        Check(item.ConnectAddress == $"127.0.0.1:{port}" && item.Model.AutomaticPort?.Port == port &&
            saved.AutomaticPort == item.Model.AutomaticPort && item.PendingPortRetry is null &&
            log.Contains("Address already in use", StringComparison.Ordinal) &&
            log.Split(retry, StringSplitOptions.None).Length == 2,
            "The bind failure did not produce exactly one automatic retry with a persisted replacement and updated address.");
        Check(await item.Session.StopAsync() is { Saved: true, PortRetry: true }, "The retried session did not save on stop.");
        Console.WriteLine("A real bind conflict after the manager's preflight triggered exactly one automatic local-port retry.");
    }

    static async Task CheckAutomaticPortRestartAsync(MainWindow window, Storage storage, Dashboard view, ServerView item, int previousPort)
    {
        var working = item.NetworkRoot;
        var before = item.Model.AutomaticPort;
        Check(before?.Port == previousPort, "The initial automatic port was not recorded.");
        using var conflict = new System.Net.Sockets.TcpListener(System.Net.IPAddress.Loopback, previousPort) { ExclusiveAddressUse = true };
        conflict.Start();
        var power = (Button)window.FindName("ServerPower");
        Click(power);
        await ObserveAsync(() => !view.Busy && item.Session.Ready && ServerFiles.Port(working) != previousPort, () => view.Message);
        int currentPort = ServerFiles.Port(working);
        var stored = new Storage(storage.Home).Servers.Single(server => server.Id == item.Model.Id);
        var snapshots = Path.Combine(storage.Data, "backups", item.Model.Id, "changes");
        Check(stored.AutomaticPort == (before! with { Port = currentPort }) && item.ConnectAddress == $"127.0.0.1:{currentPort}" &&
            item.Session.Console.Any(line => line.Contains($"Локальный порт {previousPort} занят", StringComparison.Ordinal)) &&
            Directory.EnumerateFiles(snapshots, "server.properties", SearchOption.AllDirectories)
                .Any(file => ServerFiles.Port(Path.GetDirectoryName(file)!) == previousPort),
            "A launch-time port change lost the old settings, live address, explanation, or preference.");
        Click(power);
        await ObserveAsync(() => !view.Busy && !item.IsRunning, () => view.Message);
        Check(item.Session.Completion is { } ended && await ended is { Saved: true }, "The session on the new port did not save on stop.");

        ((TabControl)window.FindName("Tabs")).SelectedItem = window.FindName("WorldTab");
        await LayoutAsync(window);
        var automatic = (CheckBox)window.FindName("WorldAutoPort");
        var port = (TextBox)window.FindName("WorldPort");
        Check(automatic.IsEnabled && automatic.IsChecked == true && port.Text == currentPort.ToString(),
            $"World settings did not reflect the automatic port {currentPort}. Shown {port.Text}, checked {automatic.IsChecked}, enabled {automatic.IsEnabled}.");
        port.Text = previousPort.ToString();
        Check(automatic.IsChecked == false, "A manually entered port did not disable future automatic replacement.");
        Click((Button)window.FindName("SaveWorld"));
        Check(new Storage(storage.Home).Servers.Single(server => server.Id == item.Model.Id).AutomaticPort is null,
            "A manually saved port retained permission for automatic replacement.");
        Click(power);
        await ObserveAsync(() => !view.Busy && !item.IsRunning && item.LaunchIssue?.Kind == ServerIssueKind.Network, () => view.Message);
        Check(ServerFiles.Port(working) == previousPort && item.PendingPortRetry is null, "A fixed port was silently retried or replaced on a bind failure.");
        Console.WriteLine("A previously configured automatic port recovered from a later conflict. The world switch and manual port stayed consistent.");
    }

    static async Task CheckPreparedLaunchAsync(MainWindow window, Storage storage, Dashboard view, string fixtureJar)
    {
        foreach (bool start in new[] { false, true })
        {
            var stage = Directory.CreateDirectory(Path.Combine(storage.Data, "cache", "install-" + Guid.NewGuid().ToString("N"))).FullName;
            File.Copy(fixtureJar, Path.Combine(stage, "server.jar"));
            File.WriteAllText(Path.Combine(stage, Installer.RecipeFile), System.Text.Json.JsonSerializer.Serialize(
                new Installer.Recipe("1.12.2", "Vanilla", "", 8, "server.jar")));
            var workflow = window.AddPreparedServerAsync(configure => storage.AdoptInstallationAsync(stage, "Подготовленный сервер",
                CancellationToken.None, configure: configure), CancellationToken.None);
            var dialog = await WaitForInitialSetupAsync(view);
            try
            {
                var form = Descendants(dialog).OfType<ServerSetupForm>().Single();
                var launch = SetupButton(dialog, "Добавить и запустить");
                Check(form.EulaInput.IsVisible && form.EulaInput.IsChecked == false && !launch.IsEnabled,
                    "A prepared installation did not offer explicit first-launch consent.");
                form.EulaInput.IsChecked = true; // This stage contains only the synthetic console fixture.
                Check(launch.IsEnabled, "The prepared installation could not start after confirmation.");
                Click(start ? launch : SetupButton(dialog, "Добавить сервер"));
            }
            finally { if (dialog.IsVisible) dialog.Close(); }
            await AwaitSetupLaunchAsync(workflow, view);

            var item = view.Selected!;
            Check(item.Pack.Loader == "Vanilla" && item.Pack.Minecraft == "1.12.2" && item.Model.EulaApproved == start &&
                ServerFiles.AcceptedEula(item.Root) == start && !Directory.Exists(stage),
                "The staged installation did not adopt the selected setup and consent.");
            if (start)
            {
                await ObserveAsync(() => item.Session.Ready && ((TextBox)window.FindName("ConsoleText")).IsVisible, () => view.Message);
                Check(await item.Session.StopAsync() is { Saved: true }, "The prepared process did not save on stop.");
            }
            else Check(!item.IsRunning && item.Session.Completion is null, "Saving a prepared installation started it.");
        }
        Console.WriteLine("Prepared installations offer explicit save or start choices, and the started process reaches the console without a second dialog.");
    }

    static async Task AwaitSetupLaunchAsync(Task workflow, Dashboard view)
    {
        await ObserveAsync(() => workflow.IsCompleted || Application.Current.Windows.OfType<FormDialog>().Any(dialog => dialog.IsVisible &&
            dialog.Title is "Условия Minecraft" or "Проверка сценария запуска" or "Доступ к серверу"), () => view.Message);
        var repeated = Application.Current.Windows.OfType<FormDialog>().FirstOrDefault(dialog => dialog.IsVisible &&
            dialog.Title is "Условия Minecraft" or "Проверка сценария запуска" or "Доступ к серверу");
        if (repeated is not null)
        {
            repeated.Close();
            await workflow;
            throw new InvalidOperationException("Setup opened another launch consent dialog.");
        }
        await workflow;
    }

    static async Task CheckConfiguredBatchImportAsync(MainWindow window, Dashboard view, string path, string fixtureJar)
    {
        var archiveRoot = Path.Combine(path, "batch-with-settings");
        var pack = Directory.CreateDirectory(Path.Combine(archiveRoot, "Сборка с запуском")).FullName;
        const string workFolder = "Папка сервера";
        const string scriptsFolder = "Папка запуска";
        const string settingsFile = "Параметры запуска.cmd";
        const string launchScript = """
            @echo off
            call "%~dp0Параметры запуска.cmd"
            cd /d "%~dp0..\Папка сервера"
            java %JAVA_ARGS% -jar "%SERVER_JAR%" --report-launch "world #2" nogui
            """;
        const string settings = """
            set "SERVER_JAR=game server.jar"
            set "MIN_RAM=128M"
            set "MAX_RAM=256M"
            set JAVA_ARGS=-Xms%MIN_RAM% -Xmx%MAX_RAM% -Dfixture.argfile="from batch settings"
            """;
        var sourceWork = Directory.CreateDirectory(Path.Combine(pack, workFolder)).FullName;
        File.Copy(fixtureJar, Path.Combine(sourceWork, "game server.jar"));
        LaunchMetadataChecks.WriteVersionedJar(Path.Combine(pack, "paper-26.1.jar"), "io.papermc.fixture.Main", "26.1", 25);
        var launcher = Directory.CreateDirectory(Path.Combine(pack, scriptsFolder)).FullName;
        File.WriteAllText(Path.Combine(launcher, "start.bat"), launchScript);
        File.WriteAllText(Path.Combine(launcher, settingsFile), settings);
        ServerFiles.Set(sourceWork, "server-ip", "127.0.0.1");
        ServerFiles.Set(sourceWork, "server-port", (ServerFiles.FindFreeGamePort(25565, new HashSet<int>()) ??
            throw new InvalidOperationException("No free port for the batch test.")).ToString());
        var archive = Path.Combine(path, "Сценарий рядом с сервером.zip");
        System.IO.Compression.ZipFile.CreateFromDirectory(archiveRoot, archive);
        var workflow = ImportUsingSetupAsync(window, [archive], (setup, _) =>
        {
            var form = Descendants(setup).OfType<ServerSetupForm>().Single();
            var launch = SetupButton(setup, "Добавить и запустить");
            Check(form.EulaInput.IsVisible && !launch.IsEnabled && !form.BatchPreview.IsVisible,
                "A configured BAT did not offer a direct launch with independent EULA consent.");
            form.EulaInput.IsChecked = true; // Synthetic fixture.
            Click(launch);
        });
        await AwaitSetupLaunchAsync(workflow, view);
        await ObserveAsync(() => view.Selected?.Session.Ready == true, () => view.Message);
        var item = view.Selected!;
        try
        {
            Check(item.Model.Folder == "Сборка с запуском" &&
                item.Pack is { Java: 8, Minecraft: "", Entry: { WorkingFolder: workFolder, BatchSettingsResolved: true } plan } &&
                plan.OriginalScript == Path.Combine(scriptsFolder, "start.bat") &&
                item.Session.ActiveJava == 8 && item.Session.CurrentHeap is { Min: 128, Max: 256 } &&
                item.Session.Console.Contains("fixture launch: from batch settings [--report-launch, world #2, nogui]") &&
                item.Model.ScriptApproval == "" && File.ReadAllText(Path.Combine(item.Root, scriptsFolder, settingsFile)) == settings &&
                File.ReadAllText(Path.Combine(item.Root, scriptsFolder, "start.bat")) == launchScript && !ServerFiles.AcceptedEula(sourceWork),
                "The original batch settings did not reach the portable Java process.");
        }
        finally { Check(await item.Session.StopAsync() is { Saved: true }, "The configured batch session did not stop cleanly."); }
        Console.WriteLine("ZIP import found the sibling launcher and ran Java 8 with its JVM settings despite an unrelated Java 25 server JAR.");
    }

    static async Task CheckAmbiguousJarImportAsync(MainWindow window, Storage storage, Dashboard view, string path, string fixtureJar)
    {
        var source = Directory.CreateDirectory(Path.Combine(path, "mixed-jars")).FullName;
        const string older = "server-1.12.2.jar";
        File.Copy(fixtureJar, Path.Combine(source, older));
        LaunchMetadataChecks.WriteVersionedJar(Path.Combine(source, "paper-26.1.jar"), "io.papermc.fixture.Main", "26.1", 25);
        var workflow = window.ImportAsync([source]);
        FormDialog? FindPicker() => Application.Current.Windows.OfType<FormDialog>().SingleOrDefault(x => x.IsVisible && x.Title == "Файл запуска");
        await ObserveAsync(() => FindPicker() is not null, () => view.Message);
        var picker = FindPicker()!;
        try
        {
            var select = Descendants(picker).OfType<ComboBox>().Single();
            var next = SetupButton(picker, "Продолжить настройку");
            Check(select.SelectedIndex == -1 && select.Items.Count == 2 && !next.IsEnabled,
                "Ambiguous setup selected an executable without the user.");
            select.SelectedItem = select.Items.OfType<LaunchJarChoice>().Single(choice => choice.File == older);
            Check(next.IsEnabled, "The chosen JAR could not be applied.");
            Click(next);
        }
        finally { if (picker.IsVisible) picker.Close(); }
        var setup = await WaitForInitialSetupAsync(view);
        try
        {
            var form = Descendants(setup).OfType<ServerSetupForm>().Single();
            var start = SetupButton(setup, "Добавить и запустить");
            Check(form.RuntimeHint.Text.Contains("Java 8", StringComparison.Ordinal) && !start.IsEnabled &&
                form.EulaInput.IsChecked == false, "The selected file did not determine Java or bypassed startup consent.");
            form.EulaInput.IsChecked = true; // Synthetic server fixture.
            Click(start);
        }
        finally { if (setup.IsVisible) setup.Close(); }
        await AwaitSetupLaunchAsync(workflow, view);
        await ObserveAsync(() => view.Selected?.Session.Ready == true, () => view.Message);
        var item = view.Selected!;
        try
        {
            Check(item.Model.Entry == older && item.Session.ActiveJava == 8 &&
                new Storage(storage.Home).Servers.Single(server => server.Id == item.Model.Id).Entry == older,
                "The import did not launch or persist the chosen JAR.");
        }
        finally { Check(await item.Session.StopAsync() is { Saved: true }, "The chosen server did not save on stop."); }

        ((TabControl)window.FindName("Tabs")).SelectedItem = window.FindName("LaunchTab");
        await LayoutAsync(window);
        ((TextBox)window.FindName("EntryFile")).Clear();
        Click(Descendants(window).OfType<Button>().Single(button => button.IsVisible && Equals(button.Content, "Сохранить настройки")));
        await ObserveAsync(() => !view.Busy && item.Model.Entry.Length == 0 && item.Pack.JarChoices.Length == 2, () => view.Message);
        Click((Button)window.FindName("ServerPower"));
        await ObserveAsync(() => FindPicker() is not null, () => view.Message);
        var laterPicker = FindPicker()!;
        try
        {
            var select = Descendants(laterPicker).OfType<ComboBox>().Single();
            Check(select.SelectedIndex == -1, "An already imported server guessed an executable before launch.");
            select.SelectedItem = select.Items.OfType<LaunchJarChoice>().Single(choice => choice.File == older);
            Click(SetupButton(laterPicker, "Запустить"));
        }
        finally { if (laterPicker.IsVisible) laterPicker.Close(); }
        await ObserveAsync(() => !view.Busy && item.Session.Ready, () => view.Message);
        Check(item.Model.Entry == older && item.Session.ActiveJava == 8 &&
            await item.Session.StopAsync() is { Saved: true }, "The file chooser at launch did not reuse automatic Java selection.");
        Console.WriteLine("Ambiguous import and later launch both required a JAR selection and started the remembered choice with Java 8.");
    }

    static async Task CheckNativeImportConsentAsync(MainWindow window, Storage storage, Dashboard view, string path, string fixtureJar)
    {
        var pack = Directory.CreateDirectory(Path.Combine(path, "native-bat-consent")).FullName;
        File.Copy(fixtureJar, Path.Combine(pack, "server.jar"));
        const string scriptText = "@echo off\r\njava -Xms128M -Xmx256M -jar server.jar nogui\r\n";
        File.WriteAllText(Path.Combine(pack, "run.bat"), scriptText);
        ServerFiles.Set(pack, "eula", "true", "eula.txt"); // Imported file alone is no evidence of consent by this user.
        ServerFiles.Set(pack, "server-ip", "127.0.0.1");

        await ImportUsingSetupAsync(window, [pack], (dialog, _) => Confirm(dialog, launchAfter: false));
        Check(view.Selected is { IsRunning: false, Model: { EulaApproved: false, ScriptApproval: "" } } &&
            view.Selected!.Session.Completion is null, "Add-only stored approvals or started the server.");

        var workflow = ImportUsingSetupAsync(window, [pack], (dialog, _) => Confirm(dialog, launchAfter: true));
        await AwaitSetupLaunchAsync(workflow, view);
        await ObserveAsync(() => view.Selected?.Session.Ready == true, () => view.Message);
        var item = view.Selected!;
        Check(item.Model.EulaApproved && item.Model.ScriptApproval == await ServerProcess.ScriptDigestAsync(Path.Combine(item.Root, "run.bat")) &&
            new Storage(storage.Home).Servers.Single(s => s.Id == item.Model.Id).ScriptApproval == item.Model.ScriptApproval &&
            File.ReadAllText(Path.Combine(pack, "run.bat")) == scriptText,
            "The native script approval was not scoped to the exact copy or persisted with the import.");
        Check(await item.Session.StopAsync() is { Saved: true }, "The imported BAT session did not save when stopped.");

        static void Confirm(FormDialog dialog, bool launchAfter)
        {
            var form = Descendants(dialog).OfType<ServerSetupForm>().Single();
            var launch = SetupButton(dialog, "Добавить и запустить");
            Check(form.EulaInput.IsChecked == false && form.BatchInput.IsChecked == false && !launch.IsEnabled &&
                form.BatchPreview.IsVisible && !form.BatchPreview.IsExpanded, "Imported files preapproved the launch or did not offer script review.");
            form.EulaInput.IsChecked = true;
            Check(!launch.IsEnabled, "EULA acceptance also approved the BAT.");
            form.BatchPreview.IsExpanded = true;
            Check(form.BatchText.IsReadOnly && form.BatchText.Text.Contains("-jar server.jar nogui", StringComparison.Ordinal),
                "The exact BAT being approved was not shown.");
            form.BatchInput.IsChecked = true;
            Check(launch.IsEnabled, "Both approvals did not enable the main action.");
            form.EulaInput.IsChecked = false;
            Check(!launch.IsEnabled, "Clearing one independent approval left the launch enabled.");
            form.EulaInput.IsChecked = true;
            Click(launchAfter ? launch : SetupButton(dialog, "Добавить сервер"));
        }
    }

    static async Task ConsoleReadingAsync(MainWindow window, Storage storage, Dashboard view, ServerView item)
    {
        var console = (TextBox)window.FindName("ConsoleText");
        var query = (TextBox)window.FindName("ConsoleSearch");
        var follow = (Button)window.FindName("ConsoleFollow");
        var searchToggle = (Button)window.FindName("ConsoleSearchToggle");
        var latest = (Button)window.FindName("ConsoleLatest");
        var notice = (TextBlock)window.FindName("ConsoleNotice");
        var result = (TextBlock)window.FindName("ConsoleFindStatus");
        var mode = (ComboBox)window.FindName("ConsoleMode");
        await ObserveAsync(() => item.CpuHistory.Length >= 2 && item.MemoryHistory.Length >= 2, () => "Usage history is not sampling the running server.");
        Check(Descendants(window).OfType<ResourceGraph>().Count(graph => graph.IsVisible && graph.Samples?.Count >= 2) == 2,
            "The console did not show both usage graphs.");
        await ObserveAsync(() => item.Session.Sample().Tps is > 17 and < 19 && item.TickRate is not ("—" or "Пауза"),
            () => "The controller did not measure and display a real TPS rate.");
        Check(item.Uptime != "—" && console.TextWrapping == TextWrapping.Wrap &&
            console.HorizontalScrollBarVisibility == ScrollBarVisibility.Disabled &&
            Descendants(window).OfType<TextBlock>().Any(label => label.IsVisible && label.Text == "Время работы"),
            $"The metrics panel was incomplete or console wrapping was disabled. Uptime: {item.Uptime} Wrapping: {console.TextWrapping} Scrollbar: {console.HorizontalScrollBarVisibility}");
        mode.SelectedIndex = 1;
        await item.Session.SendAsync("console-important");
        await ObserveAsync(() => console.Text.Contains("PlayerOne fell from a high place"), () => view.Message);
        Check(console.Text.Contains("Сервер запускается.") && console.Text.Contains("Сервер запущен.") &&
            console.Text.Contains("<PlayerOne> Hello") && console.Text.Contains("issued server command:") &&
            console.Text.Contains("[Команда] console-important") && !console.Text.Contains("fixture startup noise"),
            "Important console output lost events or kept routine noise.");
        mode.SelectedIndex = 0;
        Check(console.Text.Contains("fixture startup noise"), "Full console output could not be restored.");
        await item.Session.SendAsync("console-wrap");
        await ObserveAsync(() => console.Text.Contains("wrap-end"), () => view.Message);
        await LayoutAsync(window);
        var firstWrappedLine = console.GetLineIndexFromCharacterIndex(console.Text.IndexOf("wrap-start", StringComparison.Ordinal));
        var lastWrappedLine = console.GetLineIndexFromCharacterIndex(console.Text.IndexOf("wrap-end", StringComparison.Ordinal));
        Check(lastWrappedLine > firstWrappedLine, "A long console line still extends beyond the viewport.");
        await item.Session.SendAsync("console-anchors");
        await ObserveAsync(() => console.Text.Contains("console-anchor: after", StringComparison.Ordinal), () => view.Message);
        Check(!query.IsVisible && !latest.IsVisible, "The console used screen space for search or a jump button before they were needed.");
        var viewport = console.ActualHeight;
        Click(searchToggle);
        await LayoutAsync(window);
        Check(query.IsVisible && console.ActualHeight < viewport, "The search icon did not reveal a separate search row.");
        query.Text = "console-anchor:";
        console.Select(0, 0);
        Click(Descendants(window).OfType<Button>().Single(b => AutomationProperties.GetName(b) == "Следующее совпадение"));
        Check(result.Text == "1 из 2" && console.SelectedText == "console-anchor:" && Equals(follow.ToolTip, "К новым строкам") && !latest.IsVisible,
            "Searching forward did not select or pause at the first match.");
        var first = console.SelectionStart;
        Click(Descendants(window).OfType<Button>().Single(b => AutomationProperties.GetName(b) == "Предыдущее совпадение"));
        Check(result.Text == "2 из 2" && console.SelectionStart > first, "Reverse search did not wrap.");
        var selected = console.SelectionStart;
        await LayoutAsync(window);
        Check((Button)window.FindName("ConsoleCopy") is { IsVisible: true, IsEnabled: true },
            "The visible copy command could not copy the selection.");
        await item.Session.SendAsync("console-burst");
        await ObserveAsync(() => item.Session.Console.Any(line => line == "fixture burst complete") &&
            notice.Text.StartsWith("Новых строк:", StringComparison.Ordinal) && latest.IsVisible,
            () => "The burst, pending-line count or jump button did not arrive.");
        Check(console.SelectionStart == selected && console.SelectedText == "console-anchor:" &&
            !console.Text.Contains("fixture burst complete", StringComparison.Ordinal), "Live output replaced the frozen selection.");
        Check(File.ReadAllText(storage.ServerLog(item.Model)).Contains("console-anchor: after", StringComparison.Ordinal) &&
            !item.Session.Console.Any(line => line.StartsWith("console-anchor", StringComparison.Ordinal)), "The test did not cross the live-buffer limit.");
        Click(Descendants(window).OfType<Button>().Single(b => AutomationProperties.GetName(b) == "Каталог серверов"));
        await LayoutAsync(window);
        Click(TileAction(window, "ServerConsole", item.Name));
        await LayoutAsync(window);
        Check(query.IsVisible && query.Text == "console-anchor:" && result.Text == "2 из 2" && console.SelectedText == "console-anchor:",
            "Returning from the catalogue lost the console view.");
        Click(latest);
        await ObserveAsync(() => console.Text.Contains("fixture burst complete", StringComparison.Ordinal), () => "The console did not resume.");
        Check(Equals(follow.ToolTip, "Пауза вывода") && !latest.IsVisible && !console.Text.Contains("console-anchor", StringComparison.Ordinal) &&
            console.SelectionLength == 0, "Resuming did not restore the latest tail.");
        Click(searchToggle);
        await LayoutAsync(window);
        Check(!query.IsVisible && console.ActualHeight > viewport - 3, "Closing search did not return the viewport to the log.");
        await item.Session.SendAsync("console-anchors");
        await ObserveAsync(() => console.Text.Contains("console-anchor: after", StringComparison.Ordinal),
            () => $"The tail missed a later update. Controls: {follow.ToolTip}, {notice.Text}.");
        Check(console.Text == string.Join(Environment.NewLine, item.Session.Console) &&
            Equals(follow.ToolTip, "Пауза вывода"), "A bounded incremental update shifted or corrupted the displayed tail.");
        await LayoutAsync(window);
        console.ScrollToHome();
        await ObserveAsync(() => Equals(follow.ToolTip, "К новым строкам"), () => "Scrolling back did not pause the live view.");
        var width = window.Width;
        var height = window.Height;
        window.Width = 920;
        window.Height = window.MinHeight;
        await LayoutAsync(window);
        var root = (FrameworkElement)window.Content;
        var uptime = Descendants(window).OfType<TextBlock>().Single(label => label.IsVisible && label.Text == "Время работы");
        Check(uptime.TranslatePoint(new Point(0, uptime.ActualHeight), root).Y < root.ActualHeight - 44,
            "The fourth metric overlapped the footer at minimum window height.");
        string[] actions = ["ConsoleSearchToggle", "ConsoleFollow", "ConsoleCopy", "ConsoleActions", "ConsoleSend"];
        foreach (var name in actions)
        {
            var button = (Button)window.FindName(name);
            var bounds = new Rect(button.TranslatePoint(new Point(0, 0), root), button.RenderSize);
            Check(button.IsVisible && bounds.Width >= 42 && bounds.Height >= 40 &&
                bounds.X >= 0 && bounds.Right <= root.ActualWidth && bounds.Bottom <= root.ActualHeight,
                $"Console action '{name}' was clipped in a narrow window.");
        }
        var menu = await OpenMenuAsync(window, "ConsoleActions");
        Check(menu.Items.OfType<MenuItem>().Count(x => x.IsVisible && x.IsEnabled) == 2,
            "The running console did not offer the full log and forced stop in its menu.");
        menu.IsOpen = false;
        window.Width = width;
        window.Height = height;
        Click(follow);
        Console.WriteLine("WPF console retains search and selection through rollover and catalogue navigation, then resumes the live tail.");
    }

    static async Task BackupWorkflowAsync(MainWindow window, Dashboard view, Storage storage, ServerView item)
    {
        var world = Directory.CreateDirectory(Path.Combine(item.Root, "world")).FullName;
        File.WriteAllBytes(Path.Combine(world, "snapshot-payload.bin"), new byte[4 * 1024 * 1024]);
        ((TabControl)window.FindName("Tabs")).SelectedItem = window.FindName("BackupsTab");
        await LayoutAsync(window);

        var started = SessionProtocol.ReadRecord(storage, item.Model)!.Key;
        var restartedBeforeCompression = false;
        System.ComponentModel.PropertyChangedEventHandler observe = (_, change) =>
        {
            if (change.PropertyName != nameof(Dashboard.Message) || !view.Message.StartsWith("Сжатие снимка", StringComparison.Ordinal)) return;
            var record = SessionProtocol.ReadRecord(storage, item.Model);
            restartedBeforeCompression |= record is { Exit: null, Child: not null } && record.Key != started;
        };
        view.PropertyChanged += observe;
        try { await window.RunBackupAsync(item); }
        finally { view.PropertyChanged -= observe; }
        await ObserveAsync(() => item.Session.Ready, () => view.Message);
        Check(restartedBeforeCompression && item.Model.LastBackup is not null, "Backup did not restart the stopped server before compaction.");
        var backup = ServerFiles.Backups(storage, item.Model).Single();
        using (var zip = System.IO.Compression.ZipFile.OpenRead(backup))
        {
            var payload = zip.GetEntry("world/snapshot-payload.bin");
            var stopped = zip.GetEntry("world/saved-at-stop.txt");
            Check(payload is not null && payload.CompressedLength < payload.Length && stopped is not null,
                "The archive does not contain the world saved during shutdown.");
            using var reader = new StreamReader(stopped!.Open());
            Check(reader.ReadToEnd() == "Saved by fixture", "Shutdown data was not copied to the archive.");
        }

        var restarted = SessionProtocol.ReadRecord(storage, item.Model)!.Key;
        var cancelled = window.RunBackupAsync(item);
        Check(view.CanCancel && view.Busy, "Backup cancellation was not reachable.");
        Click((Button)window.FindName("CancelButton"));
        await cancelled;
        await ObserveAsync(() => item.Session.Ready, () => view.Message);
        Check(SessionProtocol.ReadRecord(storage, item.Model)!.Key != restarted &&
            ServerFiles.Backups(storage, item.Model).SequenceEqual([backup]) && view.Message.Contains("отменена", StringComparison.Ordinal),
            "Cancel during shutdown left the server stopped or published another archive.");

        var beforeFailure = SessionProtocol.ReadRecord(storage, item.Model)!.Key;
        using (File.Open(Path.Combine(world, "locked-by-fixture.bin"), FileMode.CreateNew, FileAccess.ReadWrite, FileShare.None))
            await window.RunBackupAsync(item);
        await ObserveAsync(() => item.Session.Ready, () => view.Message);
        Check(SessionProtocol.ReadRecord(storage, item.Model)!.Key != beforeFailure &&
            ServerFiles.Backups(storage, item.Model).SequenceEqual([backup]) &&
            Directory.GetFiles(ServerFiles.BackupDirectory(storage, item.Model)).Length == 1 &&
            BackupRecovery.Read(storage, item.Model) is null &&
            view.Message.Contains("Сервер снова запущен", StringComparison.Ordinal),
            "An unavailable source file left the server stopped or published an incomplete ZIP.");
        Console.WriteLine("Backup restarted before compaction and resumed the server after cancellation or a locked file.");
    }

    static async Task CheckLogToolbarAsync(MainWindow window, Storage storage)
    {
        var tabs = (TabControl)window.FindName("Tabs");
        var selector = (ComboBox)window.FindName("LogSource");
        var log = (TextBox)window.FindName("LogText");
        SelectServerSection(tabs, "Журналы");
        await LayoutAsync(window);
        Check(selector.IsVisible && selector.SelectedIndex == 0 && log.Text.Contains("fixture burst complete", StringComparison.Ordinal),
            "The logs toolbar did not default to the selected server's log.");
        storage.Log("manager journal fixture");
        selector.SelectedIndex = 1;
        Check(log.Text.Contains("manager journal fixture", StringComparison.Ordinal), "The source picker did not open the manager log.");
        storage.Log("manager journal fixture refreshed");
        Click((Button)window.FindName("ReloadLogButton"));
        Check(log.Text.Contains("manager journal fixture refreshed", StringComparison.Ordinal), "The reload icon did not refresh the active log.");
        SelectServerSection(tabs, "Консоль");
        await LayoutAsync(window);
    }

    static async Task CheckLivePlayerToolsAsync(MainWindow window, Dashboard view, ServerView item)
    {
        var tabs = (TabControl)window.FindName("Tabs");
        SelectServerSection(tabs, "Игроки");
        await LayoutAsync(window);
        var access = (CheckBox)window.FindName("WhitelistAccess");
        var toggle = (IToggleProvider)new ToggleButtonAutomationPeer(access).GetPattern(PatternInterface.Toggle);
        Check(access.IsChecked == false, "The running server did not show its saved whitelist access.");
        await RespondToConfirmationAsync(window, "Белый список", "Подтвердить", toggle.Toggle);
        await ObserveAsync(() => access.IsChecked == true &&
            item.Session.Console.Any(line => line == "Fixture received whitelist on"), () => view.Message);
        var online = (ListBox)window.FindName("OnlineList");
        var allowed = (ListBox)window.FindName("AllowedList");
        var add = (Button)window.FindName("AddWhitelistPlayer");
        var name = (TextBox)window.FindName("PlayerName");
        var hint = (TextBlock)window.FindName("WhitelistNameHint");
        var gameMode = (Button)window.FindName("PlayerGameMode");
        var menu = await OpenMenuAsync(window, "PlayerModeration");
        Check(menu.Items.OfType<MenuItem>().Where(option => option.Tag is "kick" or "ban" or "operator").All(option => !option.IsEnabled) &&
            !gameMode.IsEnabled && !add.IsEnabled, "Online player actions enabled without a selected player.");
        menu.IsOpen = false;
        await item.Session.SendAsync("report-player-join");
        await ObserveAsync(() => online.Items.Contains("PlayerOne"), () => "The online list did not show the joined player.");
        await ObserveAsync(() => Descendants(online).OfType<PlayerHead>().Any(head =>
            head.Source is BitmapSource face && PlayerHeadChecks.HasOverlay(face)), () => "The online player item had no rendered head.");
        online.SelectedItem = "PlayerOne";
        Check(gameMode.IsEnabled && add.IsEnabled && name.Text.Length == 0 && hint.Text == "Выбран PlayerOne",
            "The selected player's name was not offered automatically.");
        Click(add);
        await ObserveAsync(() => item.Session.Console.Contains("Fixture received whitelist add PlayerOne") &&
            allowed.Items.Contains("playerone") && !add.IsEnabled, () => view.Message);
        Check(name.Text.Length == 0 && Equals(online.SelectedItem, "PlayerOne"),
            "Adding the selected player altered the text field or online selection.");
        name.Text = "TypedPlayer";
        Check(add.IsEnabled, "A manually entered player was blocked by the online selection.");
        Click(add);
        await ObserveAsync(() => item.Session.Console.Contains("Fixture received whitelist add TypedPlayer"), () => view.Message);
        name.Clear();
        Check(!add.IsEnabled, "The case-insensitively listed player could be added twice.");

        menu = await OpenMenuAsync(window, "PlayerGameMode");
        Check(menu.Items.OfType<MenuItem>().Count(choice => choice.IsVisible) == 4, "The modern game modes are missing.");
        await item.Session.SendAsync("report-second-player-join");
        await ObserveAsync(() => online.Items.Contains("Alex"), () => "The online list missed the second player.");
        Check(Equals(online.SelectedItem, "PlayerOne") && menu.IsOpen, "A background join cleared the selected player or closed the menu.");
        ChooseMode(menu, "creative");
        await ObserveAsync(() => item.Session.Console.Contains("Fixture received gamemode creative PlayerOne") &&
            view.Message.Contains("Команда отправлена", StringComparison.Ordinal), () => view.Message);

        menu = await OpenMenuAsync(window, "PlayerGameMode");
        online.SelectedItem = "Alex";
        ChooseMode(menu, "survival");
        Check(view.Message.Contains("Выберите игрока снова", StringComparison.Ordinal) &&
            !item.Session.Console.Any(line => line.StartsWith("Fixture received gamemode survival ", StringComparison.Ordinal)),
            "Changing selection with the menu open could retarget a game mode command.");
        online.SelectedItem = null;
        Check(!add.IsEnabled && !item.Session.Console.Contains("Fixture received whitelist add Alex"),
            "The add action stayed active without a username or selection.");
        online.SelectedItem = "PlayerOne";

        var pack = item.Pack;
        try
        {
            item.Pack = pack with { Minecraft = "1.7.10" };
            menu = await OpenMenuAsync(window, "PlayerGameMode");
            Check(menu.Items.OfType<MenuItem>().Count(choice => choice.IsVisible) == 3 &&
                menu.Items.OfType<MenuItem>().Single(choice => Equals(choice.Tag, "spectator")).Visibility == Visibility.Collapsed,
                "Spectator mode was displayed for a legacy server without it.");
            ChooseMode(menu, "adventure");
            await ObserveAsync(() => item.Session.Console.Contains("Fixture received gamemode 2 PlayerOne"),
                () => "The legacy command did not use the numeric mode.");
        }
        finally { item.Pack = pack; }

        menu = await OpenMenuAsync(window, "PlayerModeration");
        await RespondToConfirmationAsync(window, "Права оператора", "Подтвердить", () => ChoosePlayerMenuItem(menu, "operator"),
            () => online.SelectedItem = "Alex");
        await ObserveAsync(() => !view.Busy && view.Message.Contains("Выберите игрока снова", StringComparison.Ordinal), () => view.Message);
        Check(!item.Session.Console.Contains("Fixture received op PlayerOne"), "Granting privileges allowed a stale player selection.");
        online.SelectedItem = "PlayerOne";
        menu = await OpenMenuAsync(window, "PlayerModeration");
        await RespondToConfirmationAsync(window, "Права оператора", "Подтвердить", () => ChoosePlayerMenuItem(menu, "operator"));
        await ObserveAsync(() => item.Session.Console.Contains("Fixture received op PlayerOne"), () => view.Message);
        menu = await OpenMenuAsync(window, "PlayerModeration");
        Check(menu.Items.OfType<MenuItem>().Any(option => Equals(option.Tag, "operator") && Equals(option.Header, "Снять права оператора")),
            "The action did not switch after the player became an operator.");
        await RespondToConfirmationAsync(window, "Права оператора", "Подтвердить", () => ChoosePlayerMenuItem(menu, "operator"));
        await ObserveAsync(() => item.Session.Console.Contains("Fixture received deop PlayerOne"), () => view.Message);
        online.SelectedItem = "Alex";
        menu = await OpenMenuAsync(window, "PlayerModeration");
        await RespondToConfirmationAsync(window, "Блокировка игрока", "Отмена", () => ChoosePlayerMenuItem(menu, "ban"));
        Check(!item.Session.Console.Contains("Fixture received ban Alex"), "Cancelling a ban sent a command.");
        menu = await OpenMenuAsync(window, "PlayerModeration");
        await RespondToConfirmationAsync(window, "Блокировка игрока", "Подтвердить", () => ChoosePlayerMenuItem(menu, "ban"));
        await ObserveAsync(() => !online.Items.Contains("Alex") && item.Session.Console.Contains("Fixture received ban Alex"), () => view.Message);
        menu = await OpenMenuAsync(window, "PlayerModeration");
        await ChooseSavedPlayerAsync(window, menu, "bans", "Блокировки игроков", "Снять блокировку", "Alex");
        await ObserveAsync(() => !view.Busy && item.Session.Console.Contains("Fixture received pardon Alex"), () => view.Message);
        await item.Session.SendAsync("report-second-player-join");
        await ObserveAsync(() => online.Items.Contains("Alex"), () => view.Message);
        online.SelectedItem = "PlayerOne";
        menu = await OpenMenuAsync(window, "PlayerModeration");
        await RespondToConfirmationAsync(window, "Отключение игрока", "Подтвердить", () => ChoosePlayerMenuItem(menu, "kick"));
        await ObserveAsync(() => item.Session.Console.Any(line => line == "Fixture received kick PlayerOne") &&
            !online.Items.Contains("PlayerOne") && online.Items.Contains("Alex") && !gameMode.IsEnabled && !add.IsEnabled,
            () => "Disconnect affected the wrong player or left the controls enabled.");
        Console.WriteLine("Live player controls verified game modes, operator grants and revocations, bans, pardons and disconnect.");

        static void ChooseMode(ContextMenu menu, string mode)
        {
            var choice = menu.Items.OfType<MenuItem>().Single(option => Equals(option.Tag, mode));
            Check(choice.IsVisible && choice.IsEnabled, $"Game mode {mode} cannot be chosen.");
            choice.RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent, choice));
            menu.IsOpen = false;
        }
    }

    static async Task CheckStoppedModerationAsync(MainWindow window, Dashboard view, string working)
    {
        var banned = Path.Combine(working, "banned-players.json");
        var ops = Path.Combine(working, "ops.json");
        File.WriteAllText(banned, """[{"name":"Denied","reason":"fixture"},{"name":"AnotherDenied","reason":"keep"}]""");
        File.WriteAllText(ops, """[{"name":"OldOp","level":4},{"name":"OtherOp","level":3}]""");
        var menu = await OpenMenuAsync(window, "PlayerModeration");
        Check(menu.Items.OfType<MenuItem>().Where(option => option.Tag is "kick" or "ban" or "operator").All(option => !option.IsEnabled),
            "Stopped servers offered commands for a live player.");
        await ChooseSavedPlayerAsync(window, menu, "bans", "Блокировки игроков", "Снять блокировку", "Denied");
        Check(!view.Busy && new PlayerAccessList(working, "1.21.11", PlayerAccessKind.Bans).Names.SequenceEqual(["AnotherDenied"]) &&
            File.ReadAllText(banned).Contains("\"keep\"", StringComparison.Ordinal), "Offline pardon did not preserve the adjacent ban.");
        menu = await OpenMenuAsync(window, "PlayerModeration");
        await ChooseSavedPlayerAsync(window, menu, "operators", "Операторы сервера", "Снять права", "OldOp");
        Check(new PlayerAccessList(working, "1.21.11", PlayerAccessKind.Operators).Names.SequenceEqual(["OtherOp"]),
            "Offline operator removal modified the wrong profile.");
        Console.WriteLine("The shield menu opened on a stopped server and removed entries in the nested settings directory.");
    }

    static Task ChooseSavedPlayerAsync(MainWindow window, ContextMenu menu, string tag, string title, string answer, string name) =>
        RespondToConfirmationAsync(window, title, answer, () => ChoosePlayerMenuItem(menu, tag), () =>
        {
            var dialog = Application.Current.Windows.OfType<FormDialog>().Single(form => form.IsVisible && form.Title == title);
            Descendants(dialog).OfType<ComboBox>().Single().SelectedItem = name;
        });

    static void ChoosePlayerMenuItem(ContextMenu menu, string tag)
    {
        var choice = menu.Items.OfType<MenuItem>().Single(option => Equals(option.Tag, tag));
        Check(choice.IsVisible && choice.IsEnabled, $"Player menu action {tag} cannot be chosen.");
        menu.IsOpen = false;
        choice.RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent, choice));
    }

    static async Task RespondToConfirmationAsync(MainWindow window, string title, string answer, Action request, Action? beforeAnswer = null)
    {
        var response = window.Dispatcher.InvokeAsync(() =>
        {
            var modal = Application.Current.Windows.OfType<FormDialog>().Single(dialog => dialog.IsVisible && dialog.Title == title);
            try
            {
                beforeAnswer?.Invoke();
                Click(Descendants(modal).OfType<Button>().Single(button => Equals(button.Content, answer)));
            }
            finally { if (modal.IsVisible) modal.Close(); }
        }, DispatcherPriority.ApplicationIdle);
        request();
        await response.Task;
    }

    static async Task ObserveAsync(Func<bool> current, Func<string> error, int seconds = 8)
    {
        var deadline = DateTime.UtcNow.AddSeconds(seconds);
        while (!current() && DateTime.UtcNow < deadline) await Task.Delay(50);
        Check(current(), error());
    }

    static MainWindow NewWindow(Storage storage) => new(storage)
    {
        ShowActivated = false,
        ShowInTaskbar = false,
        WindowStartupLocation = WindowStartupLocation.Manual,
        Left = -4096
    };

    static void CreateServer(Storage storage, string name, string loader, string version, int java, int port)
    {
        var server = new Server { Name = name };
        var root = storage.Root(server);
        Directory.CreateDirectory(root);
        File.WriteAllText(Path.Combine(root, "server.properties"), $"server-ip=127.0.0.1\nserver-port={port}\n");
        File.WriteAllBytes(Path.Combine(root, "server.jar"), []);
        var recipe = new Installer.Recipe(version, loader, "", java, "server.jar");
        File.WriteAllText(Path.Combine(root, Installer.RecipeFile), System.Text.Json.JsonSerializer.Serialize(recipe));
        storage.Servers.Add(server);
    }

    static async Task SettleAsync(MainWindow window)
    {
        var limit = DateTime.UtcNow.AddSeconds(8);
        var view = (Dashboard)window.DataContext;
        while (view.Busy && DateTime.UtcNow < limit) await Task.Delay(40);
        Check(!view.Busy, "The window did not finish loading.");
        await LayoutAsync(window);
    }

    static async Task LayoutAsync(MainWindow window)
    {
        await window.Dispatcher.InvokeAsync(window.UpdateLayout, DispatcherPriority.ApplicationIdle);
    }

    static void SelectServerSection(TabControl tabs, string name)
    {
        var navigation = UIElementAutomationPeer.CreatePeerForElement(tabs);
        var child = navigation.GetChildren().Single(item => item.GetName() == name);
        var selection = (ISelectionItemProvider)child.GetPattern(PatternInterface.SelectionItem);
        selection.Select();
        Check(tabs.SelectedItem is TabItem selected && Equals(selected.Header, name),
            $"The '{name}' navigation icon did not select its section.");
    }

    static async Task CheckControlThemeAsync(MainWindow window, Button button)
    {
        var outline = (Border)button.Template.FindName("Outline", button);
        var symbol = (ContentControl)button.Template.FindName("Symbol", button);
        var glyph = Descendants(symbol).OfType<System.Windows.Shapes.Path>().Single();
        Check(outline.CornerRadius.TopLeft >= 10 && glyph.Data == ControlAppearance.GetIcon(button) &&
            glyph.Stroke == button.Foreground, "The button did not render its rounded outline and shared icon.");
        var scale = (ScaleTransform)outline.RenderTransform;
        var tint = (Border)button.Template.FindName("Tint", button);
        Check(VisualStateManager.GoToState(button, "MouseOver", true), "The themed hover state is unavailable.");
        await ObserveAsync(() => tint.Opacity >= 0.99, () => "The button did not highlight on hover.");
        Check(VisualStateManager.GoToState(button, "Pressed", true), "The themed press state is unavailable.");
        await ObserveAsync(() => Math.Abs(scale.ScaleX - 0.985) < 0.001, () => "The press animation did not reach its target.");
        Check(VisualStateManager.GoToState(button, "Normal", false), "The themed default state is unavailable.");
        await LayoutAsync(window);
        await ObserveAsync(() => Math.Abs(scale.ScaleX - 1) < 0.001 && tint.Opacity < 0.001,
            () => "The control did not return to its original size and tint.");
    }

    static async Task<ContextMenu> OpenMenuAsync(MainWindow window, string element)
    {
        var button = (Button)window.FindName(element);
        Click(button);
        await LayoutAsync(window);
        Check(button.ContextMenu.IsOpen && button.ContextMenu.PlacementTarget == button &&
            button.ContextMenu.DataContext == window.DataContext, "The action menu did not open with the server context.");
        return button.ContextMenu;
    }

    static async Task CheckServerOverviewAsync(MainWindow window, TabControl tabs, ServerView item)
    {
        const string longName = "TerraFirmaGreg-Modern-0.13.19-serverpack — сервер с очень длинным названием для проверки";
        var width = window.Width;
        var height = window.Height;
        var name = item.Model.Name;
        try
        {
            item.Model.Name = longName;
            item.RefreshFiles();
            window.Width = window.MinWidth;
            window.Height = window.MinHeight;
            await LayoutAsync(window);
            var panel = (Panel)tabs.Template.FindName("NavigationItems", tabs);
            var nextLeft = 0d;
            Check(tabs.Items.OfType<TabItem>().All(tab => !Equals(tab.Header, "Файлы")), "The file-editor tab was still in navigation.");
            foreach (var tab in tabs.Items.OfType<TabItem>())
            {
                var icon = (ContentControl)tab.Template.FindName("NavigationIcon", tab);
                var shape = Descendants(icon).OfType<System.Windows.Shapes.Path>().Single();
                var left = tab.TranslatePoint(new Point(), panel).X;
                Check(tab.ActualWidth >= 44 && left >= nextLeft && icon.IsVisible &&
                    shape.Data == ControlAppearance.GetIcon(tab) && Equals(tab.ToolTip, tab.Header) &&
                    Equals(AutomationProperties.GetName(tab), tab.Header) && !Descendants(tab).OfType<TextBlock>().Any(),
                    $"Navigation for '{tab.Header}' lacks its icon or label, has visible text, or overlaps.");
                nextLeft = left + tab.ActualWidth;
            }
            var overview = (TabItem)tabs.SelectedItem;
            var selectedIcon = (ContentControl)overview.Template.FindName("NavigationIcon", overview);
            Check(selectedIcon.Foreground == window.FindResource("Accent"), "The active navigation icon did not use the accent color.");
            SelectServerSection(tabs, "Журналы");
            await LayoutAsync(window);
            var scroll = (ScrollViewer)tabs.Template.FindName("NavigationScroll", tabs);
            var logs = (TabItem)tabs.SelectedItem;
            Check(logs.TranslatePoint(new Point(logs.ActualWidth, 0), scroll).X <= scroll.ViewportWidth + 1,
                "The final navigation item was clipped after selection.");
            SelectServerSection(tabs, "Обзор");
            await LayoutAsync(window);
            var title = (TextBlock)window.FindName("ServerTitle");
            var start = (Button)window.FindName("ServerPower");
            var more = (Button)window.FindName("ServerActions");
            var root = (FrameworkElement)window.Content;
            var metricLabels = Descendants(window).OfType<TextBlock>().Where(label => label.IsVisible)
                .Select(label => label.Text).ToHashSet(StringComparer.Ordinal);
            Check(metricLabels.IsSupersetOf(["Процессор", "Память", "TPS", "Время работы"]),
                "The overview did not expose all four resource metrics.");
            double Left(FrameworkElement control) => control.TranslatePoint(new Point(), root).X;
            Check(title.IsVisible && title.Text == longName && Equals(title.ToolTip, longName) &&
                Left(title) + title.ActualWidth < Left(start) && Left(start) + start.ActualWidth <= Left(more) &&
                Left(more) + more.ActualWidth <= root.ActualWidth, "Long server names overlapped header controls.");
            Check(start.IsVisible && start.IsEnabled && Equals(start.Content, "Запустить") &&
                ((TextBox)window.FindName("OverviewOutput")).IsVisible,
                "The overview did not show the start control and console preview.");
            var menu = await OpenMenuAsync(window, "ServerActions");
            string[] visible = menu.Items.OfType<MenuItem>().Where(x => x.IsVisible).Select(x => (string)x.Header).ToArray();
            Check(visible.SequenceEqual(new[] { "Открыть папку", "Повторить анализ", "Удалить сервер…" }),
                "Irrelevant actions appeared for a stopped server with a recognized entry.");
            var menuViewport = (ScrollViewer)menu.Template.FindName("MenuScroll", menu);
            Check(menu.RenderTransform.Value.IsIdentity && menuViewport.ViewportHeight > 0 &&
                menu.Items.OfType<MenuItem>().Where(item => item.IsVisible).All(row =>
                    row.TranslatePoint(new Point(0, row.ActualHeight), menuViewport).Y <= menuViewport.ViewportHeight + 1),
                "The action menu shifted or clipped its rows on open.");
            var refresh = menu.Items.OfType<MenuItem>().Single(x => Equals(x.Header, "Повторить анализ"));
            menu.IsOpen = false;
            refresh.RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent, refresh));
            var view = (Dashboard)window.DataContext;
            await ObserveAsync(() => !view.Busy && view.Message == "Анализ завершён.", () => view.Message);
            tabs.SelectedItem = window.FindName("LaunchTab");
            await LayoutAsync(window);
            var analysis = (Expander)window.FindName("PackAnalysis");
            Check(analysis.IsVisible && !analysis.IsExpanded, "The detailed analysis was not discoverable or was expanded by default.");
            var detailsToggle = (ToggleButton)analysis.Template.FindName("HeaderToggle", analysis);
            ((IToggleProvider)new ToggleButtonAutomationPeer(detailsToggle).GetPattern(PatternInterface.Toggle)).Toggle();
            await LayoutAsync(window);
            Check(analysis.IsExpanded && Descendants(analysis).OfType<TextBlock>().Any(x => x.IsVisible && x.Text == item.PackSummary),
                "Expanding the launch analysis did not reveal its findings.");
            analysis.IsExpanded = false;
            var javaMenu = await OpenMenuAsync(window, "JavaChoices");
            var javaOptions = (ScrollViewer)javaMenu.Template.FindName("MenuScroll", javaMenu);
            var lastJava = javaMenu.Items.OfType<MenuItem>().Last();
            Check(lastJava.IsVisible && lastJava.TranslatePoint(new Point(0, lastJava.ActualHeight), javaOptions).Y <= javaOptions.ViewportHeight + 1,
                "The last Java option fell outside the menu viewport.");
            var javaField = (TextBox)window.FindName("JavaVersion");
            var previousJava = javaField.Text;
            javaMenu.IsOpen = false;
            lastJava.RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent, lastJava));
            Check(javaField.Text == "25", "Choosing a Java version did not update the launch settings.");
            Click(Descendants(window).OfType<Button>().Single(button => button.IsVisible && Equals(button.Content, "Автоподбор")));
            Check(javaField.Text == "", "Automatic selection did not restore the recommended Java setting.");
            javaField.Text = previousJava;
            foreach (var (section, footer, scroller) in new[]
            {
                ("Запуск и Java", "SaveLaunch", "LaunchScroll"),
                ("Мир и сеть", "SaveWorld", "WorldScroll"),
                ("Планировщик", "SaveSchedule", "ScheduleScroll")
            })
            {
                SelectServerSection(tabs, section);
                await LayoutAsync(window);
                var save = (Button)window.FindName(footer);
                var body = (ScrollViewer)window.FindName(scroller);
                body.ScrollToEnd();
                await LayoutAsync(window);
                var bodyBottom = body.TranslatePoint(new Point(0, body.ActualHeight), root).Y;
                var saveTop = save.TranslatePoint(new Point(), root).Y;
                Check(save.IsVisible && save.ActualHeight >= 36 && saveTop >= bodyBottom &&
                    saveTop + save.ActualHeight < root.ActualHeight, $"The save action for {section} clipped or scrolled with its settings.");
            }
        }
        finally
        {
            tabs.SelectedIndex = 0;
            item.Model.Name = name;
            item.RefreshFiles();
            window.Width = width;
            window.Height = height;
        }
    }

    static Button? VisibleTile(MainWindow window, string name) => Descendants(window).OfType<Button>()
        .SingleOrDefault(b => b.IsVisible && b.Tag is ServerView v && v.Name == name);

    static Button TileAction(MainWindow window, string id, string name) => Descendants(window).OfType<Button>()
        .Single(b => b.IsVisible && AutomationProperties.GetAutomationId(b) == id && b.DataContext is ServerView v && v.Name == name);

    static void Click(Button button) => button.RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent, button));

    static IEnumerable<DependencyObject> Descendants(DependencyObject node)
    {
        for (var i = 0; i < VisualTreeHelper.GetChildrenCount(node); i++)
        {
            var child = VisualTreeHelper.GetChild(node, i);
            yield return child;
            foreach (var descendant in Descendants(child)) yield return descendant;
        }
    }

    static void Check(bool valid, string message)
    {
        if (!valid) throw new InvalidOperationException(message);
    }

    static void CheckRoundedWindow(Window window)
    {
        var surface = (WindowSurface)window.Content;
        var outline = Descendants(window).OfType<Border>().Single(b => b.Style == window.FindResource("WindowOutline"));
        double radius = window is FormDialog ? 26 : 32;
        var handle = new System.Windows.Interop.WindowInteropHelper(window).Handle;
        Check(window.AllowsTransparency && handle != 0 && (GetWindowLong(handle, -20) & 0x00080000) != 0,
            "The window cannot display transparent pixels on the desktop.");
        var region = CreateRectRgn(0, 0, 0, 0);
        try
        {
            bool maximized = window.WindowState == WindowState.Maximized;
            var regionType = GetWindowRgn(handle, region);
            Check(region != 0 && regionType == 3,
                $"Windows did not apply the rounded native region ({window.WindowState}, type {regionType}).");
            GetRgnBox(region, out var bounds);
            if (maximized)
            {
                Check(GetWindowRect(handle, out var frame), "Could not read the maximized window position.");
                var topLeft = surface.PointToScreen(new Point());
                var bottomRight = surface.PointToScreen(new Point(surface.ActualWidth, surface.ActualHeight));
                Check(Math.Abs(topLeft.X - frame.Left - bounds.Left) <= 1 &&
                    Math.Abs(topLeft.Y - frame.Top - bounds.Top) <= 1 &&
                    Math.Abs(bottomRight.X - frame.Left - bounds.Right) <= 1 &&
                    Math.Abs(bottomRight.Y - frame.Top - bounds.Bottom) <= 1,
                    "The maximized frame is trimmed by the work area before its rounded corners can be drawn.");
            }
            var dpi = VisualTreeHelper.GetDpi(window);
            int insetX = (int)Math.Round(radius / 6 * dpi.DpiScaleX), insetY = (int)Math.Round(radius / 6 * dpi.DpiScaleY);
            int nativeLeft = bounds.Left + insetX, nativeRight = bounds.Right - 1 - insetX;
            int nativeTop = bounds.Top + insetY, nativeBottom = bounds.Bottom - 1 - insetY;
            int nativeMidX = (bounds.Left + bounds.Right) / 2, nativeMidY = (bounds.Top + bounds.Bottom) / 2;
            Check(!PtInRegion(region, nativeLeft, nativeTop) && !PtInRegion(region, nativeRight, nativeTop) &&
                !PtInRegion(region, nativeLeft, nativeBottom) && !PtInRegion(region, nativeRight, nativeBottom) &&
                PtInRegion(region, nativeMidX, nativeTop) && PtInRegion(region, nativeMidX, nativeBottom) &&
                PtInRegion(region, nativeLeft, nativeMidY) && PtInRegion(region, nativeRight, nativeMidY),
                $"Windows must cut out all four outer corners and keep the straight edges ({window.WindowState}).");
        }
        finally { if (region != 0) DeleteObject(region); }
        Check(outline.IsVisible && outline.CornerRadius == new CornerRadius(radius) && surface.Clip is RectangleGeometry clip &&
            clip.RadiusX == radius && clip.RadiusY == radius && clip.Rect.Size == surface.RenderSize,
            "The outline and the rounded content clip do not match the current window size.");

        // Test the actual visual tree. The off-screen windows can be culled by the desktop compositor.
        bool Hit(double x, double y) => VisualTreeHelper.HitTest(surface, new Point(x, y)) is not null;
        double width = surface.ActualWidth, height = surface.ActualHeight;
        double left = radius / 5, right = width - left, top = radius / 5, bottom = height - top;
        Check(!Hit(left, top) && !Hit(right, top) && !Hit(left, bottom) && !Hit(right, bottom) &&
            Hit(width / 2, top) && Hit(left, height / 2) &&
            window.Background is SolidColorBrush { Color.A: 0 }, "The visual surface must clip all four transparent corners and keep its edges.");
        var captionButtons = Descendants(window).OfType<Button>().Where(button => button.IsVisible &&
            System.Windows.Shell.WindowChrome.GetIsHitTestVisibleInChrome(button)).ToArray();
        Check(captionButtons.Length == (window is FormDialog ? 1 : 5) && captionButtons.All(button =>
        {
            var origin = button.TranslatePoint(new Point(), surface);
            return origin.X >= 28 && origin.Y >= 9 && origin.X + button.ActualWidth <= width - 28 &&
                origin.Y + button.ActualHeight < (window is FormDialog ? 50 : 56);
        }), "Caption actions encroached on the rounded corners or extended past their header.");
        if (window is MainWindow main)
        {
            var controls = ((Panel)main.FindName("WindowControls")).Children.Cast<Button>().ToArray();
            Check(controls.Select(AutomationProperties.GetName).SequenceEqual(["Закрыть", "Свернуть", "Развернуть или восстановить"]) &&
                controls.All(control => control.TranslatePoint(new Point(), surface).X < width / 2) &&
                controls.Select(control => ((SolidColorBrush)((System.Windows.Shapes.Ellipse)control.Template.FindName("Circle", control)).Fill).Color)
                    .SequenceEqual([Color.FromRgb(255, 95, 87), Color.FromRgb(255, 189, 46), Color.FromRgb(40, 200, 64)]),
                "The colored close, minimize and maximize controls were not in order on the left.");
            var status = (TextBlock)main.FindName("WindowStatusText");
            var licenses = Descendants(main).OfType<Button>().Single(button => Equals(button.Content, "Лицензии"));
            var statusLeft = status.TranslatePoint(new Point(), surface).X;
            var licensesEnd = licenses.TranslatePoint(new Point(licenses.ActualWidth, licenses.ActualHeight), surface);
            Check(statusLeft >= 28 && licensesEnd.X <= width - 28 && licensesEnd.Y <= height - 8,
                "The footer text or licenses action encroached on the rounded corners.");
        }
    }

    static async Task CheckWindowStateCornersAsync(MainWindow window)
    {
        var caption = Descendants(window).OfType<Button>().Single(b => AutomationProperties.GetName(b) == "Развернуть или восстановить");
        Click(caption);
        await ObserveAsync(() => window.WindowState == WindowState.Maximized, () => "The maximize caption button did not work.");
        await LayoutAsync(window);
        CheckRoundedWindow(window);
        var minimize = Descendants(window).OfType<Button>().Single(button => AutomationProperties.GetName(button) == "Свернуть");
        Click(minimize);
        await ObserveAsync(() => window.WindowState == WindowState.Minimized, () => "The minimize caption button did not work.");
        await LayoutAsync(window);
        window.WindowState = WindowState.Maximized;
        await LayoutAsync(window);
        CheckRoundedWindow(window);
        Click(caption);
        await ObserveAsync(() => window.WindowState == WindowState.Normal, () => "The restore caption button did not work.");
        await LayoutAsync(window);
        CheckRoundedWindow(window);
        (double width, double height) = (window.Width, window.Height);
        window.Width = window.MinWidth;
        window.Height = window.MinHeight;
        await LayoutAsync(window);
        CheckRoundedWindow(window);
        window.Width = width;
        window.Height = height;
        await LayoutAsync(window);
        Console.WriteLine("Rounded native and visual frames keep the header actions and footer clear through maximize, restore and minimum size.");
    }

    [DllImport("gdi32.dll")] static extern nint CreateRectRgn(int left, int top, int right, int bottom);
    [DllImport("user32.dll")] static extern int GetWindowRgn(nint window, nint region);
    [DllImport("user32.dll")] static extern bool GetWindowRect(nint window, out RegionBounds bounds);
    [DllImport("gdi32.dll")] static extern int GetRgnBox(nint region, out RegionBounds bounds);
    [DllImport("gdi32.dll")] static extern bool PtInRegion(nint region, int x, int y);
    [DllImport("gdi32.dll")] static extern bool DeleteObject(nint handle);
    [DllImport("user32.dll", EntryPoint = "GetWindowLongW")] static extern int GetWindowLong(nint window, int index);

    [StructLayout(LayoutKind.Sequential)]
    struct RegionBounds
    {
        public int Left, Top, Right, Bottom;
    }
}
