using System.Globalization;
using System.IO;
using System.Net;
using System.Windows;
using System.Windows.Controls;

namespace WitherServerManager;

public partial class MainWindow
{
    const string MinecraftEulaUrl = "https://www.minecraft.net/eula";

    internal async Task AddPreparedServerAsync(Func<Func<Server, string, CancellationToken, Task>, Task<Server>> prepare,
        CancellationToken ct)
    {
        bool start = false;
        var server = await prepare((model, root, token) => ConfigureNewServerAsync(model, root, token, () => start = true));
        var added = await AddViewAsync(server, select: true);
        Tabs.SelectedIndex = 0;
        if (start) await LaunchAfterSetupAsync(added, ct);
        else view.Message = "Сервер подготовлен.";
    }

    async Task LaunchAfterSetupAsync(ServerView item, CancellationToken ct)
    {
        view.Message = $"Запускаю «{item.Name}»…";
        try
        {
            ct.ThrowIfCancellationRequested();
            await LaunchAsync(item, interactive: true, ct);
        }
        catch (OperationCanceledException) when (ct.IsCancellationRequested) { view.Message = "Сервер добавлен. Запуск отменён."; }
        catch (Exception ex) { Report(ex, "Запуск добавленного сервера"); }
    }

    async Task ConfigureNewServerAsync(Server server, string root, CancellationToken ct, Action? requestLaunch)
    {
        view.TransferPercent = null;
        view.Message = "Определение настроек сборки…";
        var pack = await Task.Run(() => PackInspector.Inspect(root), ct);
        ct.ThrowIfCancellationRequested();

        var canCancel = view.CanCancel;
        view.CanCancel = false;
        try
        {
            view.Message = "Первичная настройка сервера…";
            if (pack.JarChoices.Length > 0 && ChooseServerJar(pack, importing: true) is { } choice)
            {
                server.Entry = choice.File;
                pack = await Task.Run(() => InspectServer(root, server), ct);
            }
            var dialog = new FormDialog(this, "Первичная настройка", "Добавить сервер", cancelText: "Пропустить");
            var form = new ServerSetupForm(server, pack);
            if (pack.ManagedEntryRecovery is { } repair)
                form.WaitHint.Text = repair.Loader is "Forge" or "NeoForge" ? "При запуске менеджер восстановит недостающие файлы загрузчика."
                    : $"При запуске менеджер восстановит «{repair.Entry}».";
            if (pack.LibraryRepair is { } loaderRepair)
                form.WaitHint.Text = loaderRepair.RestoreArguments
                    ? "При запуске менеджер восстановит файл аргументов и недостающие библиотеки."
                    : "При запуске менеджер восстановит недостающие библиотеки загрузчика.";
            dialog.Add(form);
            var name = form.ServerNameInput;

            if (pack.Kind == PackKind.Server && pack.Entry is { } entry && pack.PreparationProblem is null)
            {
                var working = entry.WorkingFolder == "." ? root : Storage.Within(root, entry.WorkingFolder);
                var path = Storage.Within(working, "server.properties");
                JavaProperties? settings = null;
                try { settings = JavaProperties.Read(path); }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException)
                {
                    form.WaitHint.Text = $"Настройки мира недоступны. {ex.Message}";
                }
                if (settings is not null)
                {
                    bool launch = false;
                    string? approvedScript = null;
                    if (requestLaunch is not null && pack.Java > 0)
                    {
                        try
                        {
                            approvedScript = await AttachInitialLaunchAsync(dialog, form, server, root, working, entry, ct);
                            dialog.PreferAction("Добавить и запустить", () => launch = true);
                        }
                        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
                        {
                            form.WaitHint.Text = ex.Message;
                        }
                    }
                    var folders = CatalogueNetworkFolders();
                    var reservedPorts = await Task.Run(() => ReadCataloguePorts(folders, ct), ct);
                    ct.ThrowIfCancellationRequested();
                    if (ConfigureNewWorld(dialog, form, server, path, settings, pack, reservedPorts, ct) && launch)
                    {
                        if (!ServerFiles.AcceptedEula(working)) ServerFiles.AcceptEula(working);
                        server.EulaApproved = true;
                        if (approvedScript is not null) server.ScriptApproval = approvedScript;
                        requestLaunch!();
                    }
                    return;
                }
            }
            else
            {
                form.WaitHint.Text = pack.JarChoices.Length > 0 ? "Файл можно выбрать позже по кнопке «Запустить»." :
                    pack.Kind is PackKind.Client or PackKind.ClientPack || pack.Bootstrap is not null
                    ? "Настройки мира будут доступны после подготовки серверной сборки."
                    : "Настройки мира будут доступны, когда появится рабочий файл запуска.";
            }

            dialog.Validate(() => string.IsNullOrWhiteSpace(name.Text) ? "Укажите имя сервера." : null);
            if (dialog.ShowDialog() == true) server.Name = name.Text.Trim();
        }
        finally { view.CanCancel = canCancel; }
    }

    LaunchJarChoice? ChooseServerJar(PackInfo pack, bool importing)
    {
        var dialog = new FormDialog(this, "Файл запуска", importing ? "Продолжить настройку" : "Запустить",
            cancelText: importing ? "Выбрать позже" : "Отмена");
        var choice = dialog.Choice("Выберите серверный JAR", pack.JarChoices.Cast<object>().ToArray());
        choice.SelectedIndex = -1;
        dialog.Require(choice);
        return dialog.ShowDialog() == true ? choice.SelectedItem as LaunchJarChoice : null;
    }

    string[] CatalogueNetworkFolders(Server? except = null) => view.Servers
        .Where(item => item.Model != except && (item.IsRunning || item.Pack.Entry is not null || item.HasManualLaunch))
        .Select(item => item.NetworkRoot).Distinct(StringComparer.OrdinalIgnoreCase).ToArray();

    async Task<string?> AttachInitialLaunchAsync(FormDialog dialog, ServerSetupForm form, Server server, string root,
        string working, LaunchEntry entry, CancellationToken ct)
    {
        string? digest = null;
        if (ServerProcess.ScriptToExecute(entry, server, working) is { } script)
        {
            var preview = await ServerProcess.ReadBatchReviewAsync(Storage.Within(root, script), ct);
            form.BatchPreview.Header = $"Сценарий запуска · {Path.GetFileName(script)}";
            form.BatchText.Text = preview.Text;
            form.BatchPreview.Visibility = Visibility.Visible;
            dialog.Require(form.BatchInput);
            digest = preview.Digest;
        }
        form.OpenTerms.Click += (_, _) => Open(MinecraftEulaUrl);
        form.LaunchOptions.Visibility = Visibility.Visible;
        dialog.Require(form.EulaInput);
        return digest;
    }

    static HashSet<int> ReadCataloguePorts(string[] folders, CancellationToken ct)
    {
        var ports = new HashSet<int>();
        foreach (var folder in folders)
        {
            ct.ThrowIfCancellationRequested();
            try { ports.Add(ServerFiles.Port(folder)); }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
        }
        return ports;
    }

    static bool ConfigureNewWorld(FormDialog dialog, ServerSetupForm form, Server server, string path, JavaProperties settings, PackInfo pack,
        IReadOnlySet<int> reservedPorts, CancellationToken ct)
    {
        form.WorldOptions.Visibility = Visibility.Visible;
        var name = form.ServerNameInput;
        var initialHost = settings.Get("server-ip", "").Trim();
        var storedPort = settings.Get("server-port", "25565").Trim();
        var validPort = int.TryParse(storedPort, NumberStyles.None, CultureInfo.InvariantCulture, out var importedPort) &&
            importedPort is > 0 and <= 65535;
        var initialPort = validPort ? importedPort : ServerFiles.DefaultGamePort;
        var suggestedPort = ServerFiles.FindFreeGamePort(initialPort, reservedPorts, IPAddress.Loopback);
        var port = form.PortInput;
        port.Text = (suggestedPort ?? initialPort).ToString(CultureInfo.InvariantCulture);
        if (suggestedPort is null) form.PortHint.Text = "Не удалось подобрать свободный порт. Проверьте его перед запуском.";
        else if (suggestedPort != initialPort) form.PortHint.Text = $"Порт {initialPort} недоступен или используется в каталоге. Подставлен {suggestedPort}.";
        var automatic = form.AutomaticPortInput;
        void UpdateAutomaticPort()
        {
            automatic.IsEnabled = form.AccessInput.SelectedIndex != 1 && ServerProcess.SupportsAutomaticPort(pack.Entry);
            if (!automatic.IsEnabled) automatic.IsChecked = false;
        }
        UpdateAutomaticPort();
        automatic.IsChecked = automatic.IsEnabled;
        form.AccessInput.SelectionChanged += (_, _) => UpdateAutomaticPort();
        bool portEdited = false;
        port.TextChanged += (_, _) =>
        {
            portEdited = true;
            automatic.IsChecked = false;
            form.PortHint.Text = "";
        };

        var mode = form.ModeInput;
        var initialMode = SelectInitialChoice(mode, settings.Get("gamemode", "survival"), GameModes, 0);
        var difficulty = form.DifficultyInput;
        var initialDifficulty = SelectInitialChoice(difficulty, settings.Get("difficulty", "easy"), Difficulties, 1);
        var pvp = form.PvpInput;
        var initialPvp = settings.Get("pvp", "true").Trim().Equals("true", StringComparison.OrdinalIgnoreCase);
        pvp.IsChecked = initialPvp;
        var spawn = form.SpawnInput;
        var radius = ReadSpawnProtection(settings);
        spawn.IsChecked = radius > 0;

        var selectedPort = initialPort;
        dialog.Validate(() =>
        {
            if (string.IsNullOrWhiteSpace(name.Text)) return "Укажите имя сервера.";
            try { selectedPort = int.Parse(WorldNumber(port.Text, "Порт", 65535), CultureInfo.InvariantCulture); }
            catch (FormatException ex) { return ex.Message; }
            if (!portEdited || automatic.IsEnabled && automatic.IsChecked == true)
                selectedPort = ServerFiles.FindFreeGamePort(selectedPort, reservedPorts,
                    form.AccessInput.SelectedIndex == 1 ? null : IPAddress.Loopback) ?? selectedPort;
            return null;
        });
        if (dialog.ShowDialog() != true) return false;
        ct.ThrowIfCancellationRequested();

        var local = form.AccessInput.SelectedIndex != 1;
        var host = local ? "127.0.0.1" : "";
        var changes = new Dictionary<string, string>(StringComparer.Ordinal);
        if (host != initialHost) changes["server-ip"] = host;
        if (!validPort || selectedPort != initialPort) changes["server-port"] = selectedPort.ToString(CultureInfo.InvariantCulture);
        if (mode.SelectedIndex >= 0 && mode.SelectedIndex != initialMode)
            changes["gamemode"] = EncodeWorldChoice(pack, settings.Get("gamemode"), GameModes, mode.SelectedIndex);
        if (difficulty.SelectedIndex >= 0 && difficulty.SelectedIndex != initialDifficulty)
            changes["difficulty"] = EncodeWorldChoice(pack, settings.Get("difficulty"), Difficulties, difficulty.SelectedIndex);
        if (pvp.IsChecked != initialPvp) changes["pvp"] = pvp.IsChecked == true ? "true" : "false";
        if (spawn.IsChecked != (radius > 0))
            changes[SpawnProtectionKey] = spawn.IsChecked == true ? DefaultSpawnRadius.ToString(CultureInfo.InvariantCulture) : "0";
        if (changes.Count > 0) settings.Write(path, changes);

        server.Name = name.Text.Trim();
        if (radius > 0 && spawn.IsChecked == false) server.LastSpawnProtectionRadius = radius;
        server.NetworkApproval = local ? "" : ServerFiles.NetworkSignature(host, selectedPort);
        server.AutomaticPort = automatic.IsEnabled && automatic.IsChecked == true
            ? new(pack.Entry!.WorkingFolder, host, selectedPort) : null;
        return true;
    }

    static int SelectInitialChoice(ComboBox box, string value, string[] choices, int fallback)
    {
        value = value.Trim();
        var index = int.TryParse(value, out var numeric) ? numeric : Array.IndexOf(choices, value.ToLowerInvariant());
        box.SelectedIndex = index >= 0 && index < choices.Length ? index : fallback;
        return box.SelectedIndex;
    }
}
