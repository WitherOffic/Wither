using System.IO;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;

namespace WitherServerManager;

public partial class MainWindow
{
    sealed record ModerationTarget(ServerView Server, string Player, DateTimeOffset Started, bool? Operator);
    ModerationTarget? moderationTarget;

    void PlayerModerationMenuOpened(object sender, RoutedEventArgs e)
    {
        if (sender is not ContextMenu menu) return;
        moderationTarget = null;
        if (view.Available && view.Selected is { CanManagePlayers: true } item && item.Session.Started is { } started &&
            OnlineList.SelectedItem is string player && PlayerAccessList.ValidName(player) &&
            item.Session.Players.Contains(player, StringComparer.Ordinal))
        {
            bool? isOperator = null;
            try
            {
                var operators = new PlayerAccessList(item.NetworkRoot, item.Pack.Minecraft, PlayerAccessKind.Operators);
                if (!operators.MigrationPending)
                    isOperator = operators.Names.Contains(player, StringComparer.OrdinalIgnoreCase);
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException or System.Text.DecoderFallbackException)
            {
                Report(ex, "Список операторов");
            }
            moderationTarget = new(item, player, started, isOperator);
        }
        foreach (var choice in menu.Items.OfType<MenuItem>())
        {
            if (Equals(choice.Tag, "operator"))
            {
                choice.Header = moderationTarget?.Operator == true ? "Снять права оператора" : "Назначить оператором";
                choice.IsEnabled = moderationTarget?.Operator is not null;
            }
            else if (choice.Tag is "kick" or "ban") choice.IsEnabled = moderationTarget is not null;
        }
        ActionMenuOpened(sender, e);
    }

    bool SameModerationTarget(ModerationTarget target) =>
        view.Selected == target.Server && target.Server.CanManagePlayers && target.Server.Session.Started == target.Started &&
        Equals(OnlineList.SelectedItem, target.Player) && target.Server.Session.Players.Contains(target.Player, StringComparer.Ordinal);

    async void ModerateOnlinePlayerClick(object sender, RoutedEventArgs e)
    {
        if (sender is not MenuItem { Tag: string action } || moderationTarget is not { } target || !view.Available) return;
        moderationTarget = null;
        if (!SameModerationTarget(target))
        {
            view.Message = "Игрок или сервер уже изменился. Выберите игрока снова.";
            return;
        }

        var (command, title, question) = action switch
        {
            "kick" => ("kick", "Отключение игрока", $"Отключить {target.Player} от сервера?"),
            "ban" => ("ban", "Блокировка игрока", $"Запретить {target.Player} вход на этот сервер?"),
            "operator" when target.Operator == true => ("deop", "Права оператора", $"Снять права оператора у {target.Player}?"),
            "operator" when target.Operator == false => ("op", "Права оператора", $"Назначить {target.Player} оператором сервера?"),
            _ => ("", "", "")
        };
        if (command.Length == 0 || !Confirm(title, question)) return;
        await PerformAsync(title + "…", async _ =>
        {
            if (!SameModerationTarget(target)) throw new IOException("Игрок или сервер уже изменился. Выберите игрока снова.");
            var item = target.Server;
            if (command != "kick")
            {
                var kind = command == "ban" ? PlayerAccessKind.Bans : PlayerAccessKind.Operators;
                var list = new PlayerAccessList(item.NetworkRoot, item.Pack.Minecraft, kind);
                if (list.MigrationPending ||
                    command == "op" && list.Names.Contains(target.Player, StringComparer.OrdinalIgnoreCase) ||
                    command == "deop" && !list.HasUniqueName(target.Player))
                    throw new IOException("Список игроков изменился. Откройте меню снова.");
                ServerFiles.Snapshot(storage, item.Model, item.WorkingRelative(list.FileName));
            }
            if (!SameModerationTarget(target)) throw new IOException("Игрок отключился или сервер изменился.");
            await item.Session.SendAsync($"{command} {target.Player}");
            view.Message = "Команда отправлена. Ответ доступен в консоли.";
        });
    }

    async void OpenPlayerAccessListClick(object sender, RoutedEventArgs e)
    {
        if (!view.Available || view.Selected is not { } item || sender is not MenuItem { Tag: "bans" or "operators" } menu) return;
        bool bans = Equals(menu.Tag, "bans");
        var kind = bans ? PlayerAccessKind.Bans : PlayerAccessKind.Operators;
        var title = bans ? "Блокировки игроков" : "Операторы сервера";
        var action = bans ? "Снять блокировку" : "Снять права";
        await PerformAsync(title + "…", async _ =>
        {
            var started = item.Session.Started;
            bool running = item.Session.Running;
            var working = item.NetworkRoot;
            var version = item.Pack.Minecraft;
            var list = new PlayerAccessList(working, version, kind);
            var names = list.Names;
            bool canRemove = names.Length > 0 && !list.MigrationPending && (!running || item.CanManagePlayers && started is not null);
            var dialog = new FormDialog(this, title, canRemove ? action : "Закрыть", showCancel: canRemove);
            if (names.Length == 0) dialog.Hint(bans ? "В списке блокировок пока никого нет." : "Операторы не назначены.");
            else if (list.MigrationPending) dialog.Hint("Запустите сервер, чтобы он перенёс старый список.");
            else if (running && !canRemove) dialog.Hint("Дождитесь готовности сервера, чтобы изменить список.");
            var selected = names.Length == 0 ? null : dialog.Choice("Игрок", names);
            if (canRemove)
            {
                selected!.SelectedIndex = -1;
                dialog.Require(selected);
                dialog.Validate(() => selected.SelectedItem is string name && PlayerAccessList.ValidName(name) && list.HasUniqueName(name)
                    ? null : "Для этого имени нужна одна действительная запись в списке.");
            }
            if (dialog.ShowDialog() != true || !canRemove || selected?.SelectedItem is not string player) return;

            if (view.Selected != item || item.Session.Running != running || item.Session.Started != started ||
                item.NetworkRoot != working || item.Pack.Minecraft != version ||
                PlayerAccessList.Detect(working, version, kind) != (list.FileName, false) || !list.MatchesCurrent(working))
                throw new IOException("Состояние сервера или список изменились. Откройте список снова.");
            if (running)
            {
                ServerFiles.Snapshot(storage, item.Model, item.WorkingRelative(list.FileName));
                if (!item.CanManagePlayers || item.Session.Started != started)
                    throw new IOException("Сервер изменился. Откройте список снова.");
                await item.Session.SendAsync($"{(bans ? "pardon" : "deop")} {player}");
                view.Message = "Команда отправлена. Ответ доступен в консоли.";
            }
            else if (list.Edit(storage, item.Model, working, player, add: false))
                view.Message = bans ? $"Снята блокировка · {player}." : $"Сняты права оператора · {player}.";
        });
    }
}
