using System.Globalization;
using System.IO;
using System.Net;
using System.Windows;
using System.Windows.Controls;

namespace WitherServerManager;

public partial class MainWindow
{
    const string SpawnProtectionKey = "spawn-protection";
    const int DefaultSpawnRadius = 16;
    const int DefaultChunkDistance = 10, MinimumChunkDistance = 3, MaximumChunkDistance = 32;
    static readonly string[] GameModes = ["survival", "creative", "adventure", "spectator"];
    static readonly string[] Difficulties = ["peaceful", "easy", "normal", "hard"];
    WorldDraft? worldDraft;
    int spawnRadius;
    int? viewDistance, simulationDistance;
    bool supportsSimulation;
    bool updatingNetworkAccess, explicitNetworkAccess;

    sealed record WorldForm(string Motd, string Port, string Slots, string Host, string? GameMode, string? Difficulty, bool? Pvp,
        int SpawnProtection, bool AutomaticPort, bool? OnlineMode, bool? Hardcore, WorldRules Rules);
    sealed record WorldRules(int? ViewDistance, int? SimulationDistance, bool? AllowFlight, bool? ForceGameMode);
    sealed record WorldDraft(string Root, string Relative, JavaProperties File, WorldForm Initial);

    void LoadWorldSettings(string? feedback = null)
    {
        if (view.Selected is not { } item) return;
        worldDraft = null;
        SaveWorld.IsEnabled = false;
        WorldFields.Visibility = Visibility.Collapsed;
        WorldFile.ToolTip = null;
        try
        {
            var relative = item.WorkingRelative("server.properties");
            var path = Storage.Within(item.Root, relative);
            var file = JavaProperties.Read(path);
            WorldFile.ToolTip = relative;
            WorldMotd.Text = file.Get("motd", "A Minecraft Server");
            WorldPort.Text = file.Get("server-port", "25565").Trim();
            WorldSlots.Text = file.Get("max-players", "20").Trim();
            WorldHost.Text = file.Get("server-ip", "").Trim();
            UpdateNetworkAccess();
            explicitNetworkAccess = false;
            bool supportsAutomaticPort = SupportsWorldAutomaticPort();
            WorldAutoPort.IsEnabled = supportsAutomaticPort;
            WorldAutoPort.IsChecked = supportsAutomaticPort && int.TryParse(WorldPort.Text, out int currentPort) &&
                item.Model.AutomaticPort == new AutomaticLocalPort(Path.GetRelativePath(item.Root, item.NetworkRoot), WorldHost.Text, currentPort);
            SelectWorldOption(WorldGameMode, file.Get("gamemode", "survival"));
            SelectWorldOption(WorldDifficulty, file.Get("difficulty", "easy"));
            WorldPvp.IsChecked = bool.TryParse(file.Get("pvp", "true"), out var pvp) ? pvp : null;
            WorldOnlineMode.IsChecked = bool.TryParse(file.Get("online-mode", "true"), out var online) ? online : null;
            WorldHardcore.IsChecked = bool.TryParse(file.Get("hardcore", "false"), out var hardcore) ? hardcore : null;
            var radius = ReadSpawnProtection(file);
            SetSpawnRadius(radius > 0 ? radius : item.Model.LastSpawnProtectionRadius > 0 ? item.Model.LastSpawnProtectionRadius : DefaultSpawnRadius);
            WorldSpawnProtection.IsChecked = radius > 0;
            var simulation = file.Get("simulation-distance");
            supportsSimulation = Version.TryParse(item.Pack.Minecraft, out var minecraft) ? minecraft >= new Version(1, 18) : simulation is not null;
            SimulationDistanceRow.Visibility = supportsSimulation ? Visibility.Visible : Visibility.Collapsed;
            SetWorldDistances(ReadChunkDistance(file.Get("view-distance")),
                supportsSimulation ? ReadChunkDistance(simulation) : null);
            WorldAllowFlight.IsChecked = bool.TryParse(file.Get("allow-flight", "false"), out var flight) ? flight : null;
            WorldForceGameMode.IsChecked = bool.TryParse(file.Get("force-gamemode", "false"), out var force) ? force : null;
            worldDraft = new(item.NetworkRoot, relative, file, ReadWorldForm());
            WorldFields.Visibility = Visibility.Visible;
            WorldFeedback.Text = feedback ?? (File.Exists(path) ? "Изменения применятся при следующем запуске." :
                "Файл ещё не создан. Здесь показаны стандартные значения Minecraft.");
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            WorldFeedback.Text = ex.Message;
        }
    }

    static int ReadSpawnProtection(JavaProperties file) =>
        int.TryParse(file.Get(SpawnProtectionKey, ""), NumberStyles.Integer, CultureInfo.InvariantCulture, out var configured)
            ? configured : DefaultSpawnRadius;

    static void SelectWorldOption(ComboBox box, string value)
    {
        value = value.Trim();
        if (int.TryParse(value, NumberStyles.None, CultureInfo.InvariantCulture, out var index) && index < box.Items.Count)
            box.SelectedIndex = index;
        else
            box.SelectedValue = value.ToLowerInvariant();
    }

    WorldForm ReadWorldForm() => new(WorldMotd.Text, WorldPort.Text, WorldSlots.Text, WorldHost.Text,
        WorldGameMode.SelectedValue as string, WorldDifficulty.SelectedValue as string, WorldPvp.IsChecked,
        WorldSpawnProtection.IsChecked == true ? spawnRadius : 0, WorldAutoPort.IsChecked == true,
        WorldOnlineMode.IsChecked, WorldHardcore.IsChecked,
        new(viewDistance, simulationDistance, WorldAllowFlight.IsChecked, WorldForceGameMode.IsChecked));

    void WorldNetworkChanged(object sender, RoutedEventArgs e)
    {
        if (WorldAutoPort is null || WorldHost is null) return;
        if (sender == WorldHost)
        {
            if (!updatingNetworkAccess) explicitNetworkAccess = false;
            UpdateNetworkAccess();
        }
        bool supportsAutomaticPort = SupportsWorldAutomaticPort();
        WorldAutoPort.IsEnabled = supportsAutomaticPort;
        if (!supportsAutomaticPort || worldDraft is not null && sender == WorldPort) WorldAutoPort.IsChecked = false;
        WorldSettingsChanged(sender, e);
    }

    void UpdateNetworkAccess()
    {
        if (WorldNetworkAccess is null || WorldNetworkHint is null) return;
        var host = WorldHost.Text.Trim();
        var shared = !host.Equals("localhost", StringComparison.OrdinalIgnoreCase) && ServerFiles.LocalBindAddress(host) is null;
        var previous = updatingNetworkAccess;
        updatingNetworkAccess = true;
        try { WorldNetworkAccess.IsChecked = shared; }
        finally { updatingNetworkAccess = previous; }
        WorldNetworkHint.Text = shared
            ? "Игроки могут подключаться по сети. Для доступа через Интернет может понадобиться проброс порта."
            : "Подключение доступно только на этом компьютере.";
    }

    void WorldNetworkAccessChanged(object sender, RoutedEventArgs e)
    {
        if (updatingNetworkAccess || worldDraft is null || WorldNetworkAccess.IsChecked is not bool enabled) return;
        updatingNetworkAccess = true;
        try { WorldHost.Text = enabled ? "" : "127.0.0.1"; }
        finally { updatingNetworkAccess = false; }
        explicitNetworkAccess = enabled;
        UpdateNetworkAccess();
        WorldSettingsChanged(sender, e);
    }

    bool SupportsWorldAutomaticPort() => view.Selected is { } item && !item.HasManualLaunch &&
        ServerProcess.SupportsAutomaticPort(item.Pack.Entry) && ServerFiles.LocalBindAddress(WorldHost.Text) is not null;

    void ChangeSpawnRadius(object sender, RoutedEventArgs e)
    {
        if (!view.CanEdit || WorldSpawnProtection.IsChecked != true) return;
        var delta = sender == IncreaseSpawnRadius ? 1 : -1;
        SetSpawnRadius((int)Math.Clamp((long)spawnRadius + delta, 1, int.MaxValue));
        WorldSettingsChanged(sender, e);
    }

    void SetSpawnRadius(int radius)
    {
        spawnRadius = radius;
        WorldSpawnRadius.Text = radius.ToString(CultureInfo.CurrentCulture);
        DecreaseSpawnRadius.IsEnabled = radius > 1;
        IncreaseSpawnRadius.IsEnabled = radius < int.MaxValue;
    }

    static int? ReadChunkDistance(string? value) => value is null ? DefaultChunkDistance :
        int.TryParse(value, NumberStyles.Integer, CultureInfo.InvariantCulture, out var chunks) ? chunks : null;

    void ChangeWorldDistance(object sender, RoutedEventArgs e)
    {
        if (!view.CanEdit || worldDraft is null) return;
        var simulation = sender == DecreaseSimulationDistance || sender == IncreaseSimulationDistance;
        if (simulation && !supportsSimulation) return;
        var current = simulation ? simulationDistance : viewDistance;
        int delta = sender == IncreaseSimulationDistance || sender == IncreaseViewDistance ? 1 : -1;
        int next = current is int value ? (int)Math.Clamp((long)value + delta, MinimumChunkDistance, MaximumChunkDistance) : DefaultChunkDistance;
        SetWorldDistances(simulation ? viewDistance : next, simulation ? next : simulationDistance);
        WorldSettingsChanged(sender, e);
    }

    void ReduceChunkDistances(object sender, RoutedEventArgs e)
    {
        if (!view.CanEdit || worldDraft is null) return;
        SetWorldDistances(viewDistance > 8 ? 8 : viewDistance, simulationDistance > 6 ? 6 : simulationDistance);
        WorldSettingsChanged(sender, e);
    }

    void SetWorldDistances(int? view, int? simulation)
    {
        viewDistance = view;
        simulationDistance = simulation;
        Show(WorldViewDistance, DecreaseViewDistance, IncreaseViewDistance, view);
        Show(WorldSimulationDistance, DecreaseSimulationDistance, IncreaseSimulationDistance, simulation);
        ReduceDistances.IsEnabled = view > 8 || simulation > 6;

        static void Show(TextBlock text, Button decrease, Button increase, int? value)
        {
            text.Text = value?.ToString(CultureInfo.CurrentCulture) ?? "—";
            decrease.IsEnabled = value is null || value > MinimumChunkDistance;
            increase.IsEnabled = value is null || value < MaximumChunkDistance;
        }
    }

    void WorldSettingsChanged(object sender, RoutedEventArgs e)
    {
        if (worldDraft is not { } draft) return;
        var changed = ReadWorldForm() != draft.Initial || explicitNetworkAccess;
        SaveWorld.IsEnabled = changed;
        WorldFeedback.Text = changed ? "Есть несохранённые изменения." :
            "Изменения применятся при следующем запуске.";
    }

    void ReloadWorldClick(object sender, RoutedEventArgs e)
    {
        if (worldDraft is { } draft && ReadWorldForm() != draft.Initial &&
            !Confirm("Перечитать настройки", "Загрузить версию с диска и отбросить изменения в форме?")) return;
        if (view.Selected is { } item)
        {
            try { item.RefreshFiles(); }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { WorldFeedback.Text = ex.Message; return; }
        }
        LoadWorldSettings();
    }

    void SaveWorldClick(object sender, RoutedEventArgs e)
    {
        if (!view.CanEdit || view.Selected is not { } item || worldDraft is not { } draft) return;
        try
        {
            var edited = ReadWorldForm();
            var changes = WorldChanges(item, draft, edited);
            var automaticPort = edited.AutomaticPort && ServerFiles.LocalBindAddress(edited.Host) is not null
                ? new AutomaticLocalPort(Path.GetRelativePath(item.Root, draft.Root), edited.Host.Trim(),
                    int.Parse(WorldNumber(edited.Port, "Порт", 65535), CultureInfo.InvariantCulture)) : null;
            var approval = explicitNetworkAccess && WorldNetworkAccess.IsChecked == true
                ? ServerFiles.NetworkSignature(edited.Host.Trim(), int.Parse(WorldNumber(edited.Port, "Порт", 65535), CultureInfo.InvariantCulture))
                : changes.ContainsKey("server-ip") || changes.ContainsKey("server-port") ? "" : item.Model.NetworkApproval;
            if (changes.Count == 0 && automaticPort == item.Model.AutomaticPort && approval == item.Model.NetworkApproval)
            {
                LoadWorldSettings();
                return;
            }
            SessionProtocol.RequireStopped(storage, item.Model);
            if (ServerRestore.IsPending(storage, item.Model)) throw new IOException("Сначала завершите восстановление сервера.");
            var path = Storage.Within(item.Root, draft.Relative);
            RequireCurrentWorld(item, draft, path);
            bool snapshot = false;
            if (changes.Count > 0)
            {
                snapshot = ServerFiles.Snapshot(storage, item.Model, draft.Relative) is not null;
                if (changes.TryGetValue(SpawnProtectionKey, out var protection) && protection == "0")
                    RememberSpawnRadius(item.Model);
                RequireCurrentWorld(item, draft, path);
                draft.File.Write(path, changes);
            }
            ServerFiles.SaveAutomaticPort(storage, item.Model, automaticPort, approval);
            storage.Log($"{item.Name}: сохранены настройки в {draft.Relative}.");
            item.RefreshFiles();
            LoadWorldSettings(snapshot ? "Настройки сохранены. Предыдущий файл добавлен в резервные копии." : "Настройки сохранены.");
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or FormatException or InvalidDataException)
        {
            WorldFeedback.Text = ex.Message;
        }
    }

    void RememberSpawnRadius(Server server)
    {
        var previous = server.LastSpawnProtectionRadius;
        if (previous == spawnRadius) return;
        server.LastSpawnProtectionRadius = spawnRadius;
        try { storage.Save(); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            server.LastSpawnProtectionRadius = previous;
            throw;
        }
    }

    static void RequireCurrentWorld(ServerView item, WorldDraft draft, string path)
    {
        if (!string.Equals(item.NetworkRoot, draft.Root, StringComparison.OrdinalIgnoreCase) || !draft.File.Matches(path))
            throw new IOException("Файл настроек изменился. Нажмите «Перечитать» и внесите правки снова.");
    }

    static Dictionary<string, string> WorldChanges(ServerView item, WorldDraft draft, WorldForm edited)
    {
        var initial = draft.Initial;
        var changes = new Dictionary<string, string>(StringComparer.Ordinal);
        if (edited.Motd != initial.Motd) changes["motd"] = edited.Motd.Replace("\r\n", "\n");
        if (edited.Port != initial.Port) changes["server-port"] = WorldNumber(edited.Port, "Порт", 65535);
        if (edited.Slots != initial.Slots) changes["max-players"] = WorldNumber(edited.Slots, "Лимит игроков", int.MaxValue);
        if (edited.Host != initial.Host)
        {
            var host = edited.Host.Trim();
            if (host.Length != 0 && !host.Equals("localhost", StringComparison.OrdinalIgnoreCase) && !IPAddress.TryParse(host, out _))
                throw new FormatException("Введите IP-адрес, localhost или оставьте поле адреса пустым.");
            changes["server-ip"] = host;
        }
        var options = new[]
        {
            (Key: "gamemode", New: edited.GameMode, Old: initial.GameMode, Choices: GameModes),
            (Key: "difficulty", New: edited.Difficulty, Old: initial.Difficulty, Choices: Difficulties)
        };
        foreach (var (key, selected, previous, choices) in options)
        {
            if (selected is null || selected == previous) continue;
            changes[key] = EncodeWorldChoice(item.Pack, draft.File.Get(key), choices, Array.IndexOf(choices, selected));
        }
        if (edited.Pvp != initial.Pvp && edited.Pvp is { } pvp) changes["pvp"] = pvp ? "true" : "false";
        if (edited.OnlineMode != initial.OnlineMode && edited.OnlineMode is { } online) changes["online-mode"] = online ? "true" : "false";
        if (edited.Hardcore != initial.Hardcore && edited.Hardcore is { } hardcore) changes["hardcore"] = hardcore ? "true" : "false";
        if (edited.SpawnProtection != initial.SpawnProtection)
            changes[SpawnProtectionKey] = edited.SpawnProtection.ToString(CultureInfo.InvariantCulture);
        if (edited.Rules.ViewDistance != initial.Rules.ViewDistance && edited.Rules.ViewDistance is int render)
            changes["view-distance"] = render.ToString(CultureInfo.InvariantCulture);
        if (edited.Rules.SimulationDistance != initial.Rules.SimulationDistance && edited.Rules.SimulationDistance is int simulation)
            changes["simulation-distance"] = simulation.ToString(CultureInfo.InvariantCulture);
        if (edited.Rules.AllowFlight != initial.Rules.AllowFlight && edited.Rules.AllowFlight is bool flight)
            changes["allow-flight"] = flight ? "true" : "false";
        if (edited.Rules.ForceGameMode != initial.Rules.ForceGameMode && edited.Rules.ForceGameMode is bool force)
            changes["force-gamemode"] = force ? "true" : "false";
        return changes;
    }

    static string EncodeWorldChoice(PackInfo pack, string? value, string[] choices, int index)
    {
        var legacy = Version.TryParse(pack.Minecraft, out var version) && version < new Version(1, 13);
        return legacy || int.TryParse(value, out _) ? index.ToString(CultureInfo.InvariantCulture) : choices[index];
    }

    static string WorldNumber(string value, string label, int maximum)
    {
        if (!int.TryParse(value.Trim(), NumberStyles.None, CultureInfo.InvariantCulture, out var number) || number < 1 || number > maximum)
            throw new FormatException($"{label} должен быть целым числом от 1 до {maximum}.");
        return number.ToString(CultureInfo.InvariantCulture);
    }
}
