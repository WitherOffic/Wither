using System.Globalization;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;

namespace WitherServerManager;

public partial class MainWindow
{
    sealed record WhitelistStamp(string Directory, string Version, (long, long) Json, (long, long) Text, (long, long) Settings);
    WhitelistStamp? whitelistLoaded;
    bool? savedWhitelistAccess;
    bool restoringWhitelistAccess;
    (ServerView Server, string Player, DateTimeOffset Started)? gameModeTarget;

    internal static string? PlayerGameModeArgument(string minecraft, string mode)
    {
        int index = Array.IndexOf(GameModes, mode);
        if (index < 0) return null;
        if (!Version.TryParse(minecraft, out var release) || release >= new Version(1, 13)) return mode;
        if ((mode == "adventure" && release < new Version(1, 3, 1)) ||
            (mode == "spectator" && release < new Version(1, 8))) return null;
        return index.ToString(CultureInfo.InvariantCulture);
    }

    void PlayerGameModeMenuOpened(object sender, RoutedEventArgs e)
    {
        if (sender is not ContextMenu menu) return;
        gameModeTarget = null;
        if (!view.Available || view.Selected is not { CanManagePlayers: true } item || item.Session.Started is not { } started ||
            OnlineList.SelectedItem is not string player || !PlayerAccessList.ValidName(player))
        {
            menu.IsOpen = false;
            return;
        }

        gameModeTarget = (item, player, started);
        foreach (var choice in menu.Items.OfType<MenuItem>())
            choice.Visibility = choice.Tag is string mode && PlayerGameModeArgument(item.Pack.Minecraft, mode) is not null
                ? Visibility.Visible : Visibility.Collapsed;
        ActionMenuOpened(sender, e);
    }

    async void PlayerGameModeClick(object sender, RoutedEventArgs e)
    {
        if (sender is not MenuItem { Tag: string mode } choice || gameModeTarget is not { } target) return;
        gameModeTarget = null;
        var (item, player, started) = target;
        if (!view.Available || view.Selected != item || !item.CanManagePlayers || item.Session.Started != started ||
            !Equals(OnlineList.SelectedItem, player) || !item.Session.Players.Contains(player, StringComparer.Ordinal))
        {
            view.Message = "Игрок или сервер уже изменился. Выберите игрока снова.";
            return;
        }
        if (PlayerGameModeArgument(item.Pack.Minecraft, mode) is not { } argument) return;
        try
        {
            await item.Session.SendAsync($"gamemode {argument} {player}");
            if (view.Selected == item) view.Message = $"{player} · {choice.Header}. Команда отправлена.";
        }
        catch (Exception ex) { Report(ex, "Изменение режима игры"); }
    }

    void LoadWhitelist(bool onlyChanged = false)
    {
        if (view.Selected is not { } item) return;
        bool? access = null;
        try
        {
            var working = item.NetworkRoot;
            var stamp = new WhitelistStamp(working, item.Pack.Minecraft, Stamp(PlayerAccessList.JsonFile),
                Stamp(PlayerAccessList.TextFile), Stamp("server.properties"));
            if (onlyChanged && whitelistLoaded == stamp) return;
            whitelistLoaded = stamp;
            var settings = JavaProperties.Read(Storage.Within(working, "server.properties"));
            access = settings.Get("white-list", "false").Trim().Equals("true", StringComparison.OrdinalIgnoreCase);
            SetWhitelistAccess(access);
            var list = new PlayerAccessList(working, item.Pack.Minecraft);
            var selected = AllowedList.SelectedItem as string;
            AllowedList.ItemsSource = list.Names;
            AllowedList.SelectedItem = selected;
            WhitelistHint.Text = list.MigrationPending ? "Сначала запустите сервер для переноса старого списка." : "";

            (long, long) Stamp(string name)
            {
                var file = new FileInfo(Path.Combine(working, name));
                return file.Exists ? (file.LastWriteTimeUtc.Ticks, file.Length) : (0, 0);
            }
        }
        catch (Exception ex)
        {
            SetWhitelistAccess(access);
            AllowedList.ItemsSource = Array.Empty<string>();
            WhitelistHint.Text = "Не удалось прочитать белый список.";
            Report(ex, "Белый список");
        }
        finally { RefreshWhitelistTarget(); }
    }

    void SetWhitelistAccess(bool? enabled)
    {
        savedWhitelistAccess = enabled;
        restoringWhitelistAccess = true;
        try { WhitelistAccess.SetCurrentValue(System.Windows.Controls.Primitives.ToggleButton.IsCheckedProperty, enabled); }
        finally { restoringWhitelistAccess = false; }
    }

    async void WhitelistAccessChanged(object sender, RoutedEventArgs e)
    {
        if (restoringWhitelistAccess || sender is not CheckBox { IsChecked: bool enabled }) return;
        var previous = savedWhitelistAccess;
        SetWhitelistAccess(previous);
        if (previous is bool saved && saved != enabled) await ChangeWhitelistAsync(enabled ? "on" : "off", "");
    }

    void WhitelistTargetChanged(object sender, RoutedEventArgs e) => RefreshWhitelistTarget();

    (string Name, DateTimeOffset? Session) WhitelistTarget()
    {
        var name = PlayerName.Text.Trim();
        if (name.Length > 0) return (name, null);
        if (view.Selected is { CanManagePlayers: true } item && item.Session.Started is { } started &&
            OnlineList.SelectedItem is string online && item.Session.Players.Contains(online, StringComparer.Ordinal))
            return (online, started);
        return ("", null);
    }

    void RefreshWhitelistTarget()
    {
        if (WhitelistNameHint is null || PlayerName is null || AllowedList is null || AddWhitelistPlayer is null || OnlineList is null) return;
        var (name, session) = WhitelistTarget();
        bool exists = AllowedList.Items.OfType<string>().Contains(name, StringComparer.OrdinalIgnoreCase);
        bool valid = PlayerAccessList.ValidName(name);
        AddWhitelistPlayer.Tag = valid && !exists ? name : null;
        AddWhitelistPlayer.ToolTip = exists ? $"{name} уже в белом списке" :
            valid ? $"Добавить {name} в белый список (Enter)" :
            name.Length == 0 ? "Введите имя или выберите игрока на сервере" : "Укажите корректное имя игрока Java Edition";
        WhitelistNameHint.Text = session is not null ? $"Выбран {name}" : "Имя игрока";
    }

    async void AddWhitelistPlayerClick(object sender, RoutedEventArgs e) => await AddWhitelistAsync();

    Task AddWhitelistAsync()
    {
        var (name, session) = WhitelistTarget();
        if (!PlayerAccessList.ValidName(name) || AllowedList.Items.OfType<string>().Contains(name, StringComparer.OrdinalIgnoreCase))
            return Task.CompletedTask;
        return ChangeWhitelistAsync("add", name, selectedSession: session);
    }

    async void RemoveWhitelistPlayerClick(object sender, RoutedEventArgs e)
    {
        if (AllowedList.SelectedItem is string player) await ChangeWhitelistAsync("remove", player);
    }

    async void WhitelistNameKey(object sender, KeyEventArgs e)
    {
        if (e.Key != Key.Enter || !AddWhitelistPlayer.IsEnabled) return;
        e.Handled = true;
        await AddWhitelistAsync();
    }

    async Task ChangeWhitelistAsync(string action, string name, DateTimeOffset? selectedSession = null)
    {
        if (!view.Available || view.Selected is not { } item) return;
        bool needsName = action is "add" or "remove";
        if (needsName && !PlayerAccessList.ValidName(name))
        { view.Message = "Укажите корректное имя игрока Java Edition."; return; }

        var running = item.Session.Running;
        if (selectedSession is { } expected && (!item.CanManagePlayers || item.Session.Started != expected)) return;
        var working = item.NetworkRoot;
        bool lookup = false;
        bool? expectedOnlineMode = null;
        Guid? uuid = null;
        try
        {
            if (!running && action == "add")
            {
                var (file, migration) = PlayerAccessList.Detect(working, item.Pack.Minecraft);
                if (migration) throw new IOException("Сначала запустите сервер и дождитесь переноса старого белого списка.");
                if (file != PlayerAccessList.TextFile)
                {
                    expectedOnlineMode = lookup = UsesOnlineProfiles(working);
                    if (!lookup) uuid = PlayerAccessList.OfflineUuid(name);
                }
            }
            if (action != "add" && !Confirm("Белый список", action switch
            {
                "off" => "Выключить ограничение доступа по белому списку?",
                "on" => "Включить ограничение доступа по белому списку?",
                _ => $"Убрать {name} из белого списка?"
            })) return;

            if (view.Selected != item || item.Session.Running != running || item.NetworkRoot != working)
                throw new IOException("Состояние сервера изменилось. Повторите действие.");
            if (selectedSession is { } started && (!item.CanManagePlayers || item.Session.Started != started ||
                !Equals(OnlineList.SelectedItem, name) || !item.Session.Players.Contains(name, StringComparer.Ordinal)))
                throw new IOException("Выбранный игрок отключился или выбор изменился.");
            await UpdateWhitelistAsync(item, action, name, uuid, lookup, expectedOnlineMode);
        }
        catch (Exception ex) { Report(ex, "Белый список"); }
    }

    static bool UsesOnlineProfiles(string working) =>
        !ServerFiles.Get(working, "online-mode", "true").Equals("false", StringComparison.OrdinalIgnoreCase);

    internal Task UpdateWhitelistAsync(ServerView item, string action, string name, Guid? uuid = null, bool lookup = false, bool? expectedOnlineMode = null) =>
        PerformAsync("Изменение белого списка…", async token =>
        {
            var working = item.NetworkRoot;
            var editingPlayers = action is "add" or "remove";
            if (editingPlayers && !PlayerAccessList.ValidName(name)) throw new FormatException("Укажите корректное имя игрока Java Edition.");
            if (action is not ("add" or "remove" or "on" or "off")) throw new ArgumentException("Неизвестное действие белого списка.");
            if (item.Session.Running)
            {
                var (file, _) = PlayerAccessList.Detect(working, item.Pack.Minecraft);
                ServerFiles.Snapshot(storage, item.Model, item.WorkingRelative(editingPlayers ? file : "server.properties"));
                await item.Session.SendAsync("whitelist " + action + (editingPlayers ? " " + name : ""));
                view.Message = "Команда отправлена. Ответ доступен в консоли.";
                return;
            }

            if (lookup)
            {
                view.Message = "Поиск профиля Minecraft…";
                var profile = await PlayerAccessList.LookupAsync(name, token);
                (name, uuid) = (profile.Name, profile.Id);
            }
            token.ThrowIfCancellationRequested();
            if (working != item.NetworkRoot || expectedOnlineMode is { } online && UsesOnlineProfiles(working) != online)
                throw new IOException("Настройки сервера изменились. Повторите действие.");
            if (action == "on") _ = new PlayerAccessList(working, item.Pack.Minecraft);
            var changed = editingPlayers ? new PlayerAccessList(working, item.Pack.Minecraft).Edit(storage, item.Model, working, name, action == "add", uuid)
                : PlayerAccessList.SetEnabled(storage, item.Model, working, action == "on");
            if (view.Selected == item && Tabs.SelectedItem == PlayersTab) LoadWhitelist();
            view.Message = changed ? "Белый список сохранён. Изменение применится при запуске." : "Белый список уже в нужном состоянии.";
        }, cancel: lookup);
}
