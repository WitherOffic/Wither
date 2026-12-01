using System.IO;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;

namespace WitherServerManager;

public partial class MainWindow
{
    sealed class ConsoleReading
    {
        public ConsoleFrame Frame = ConsoleFrame.Empty;
        public bool Following = true;
        public bool Important;
        public bool SearchOpen;
        public string Query = "";
        public string FindStatus = "";
        public int SelectionStart;
        public int SelectionLength;
        public double VerticalOffset;
        public double HorizontalOffset;
    }

    readonly Dictionary<ServerView, ConsoleReading> consoleReadings = new();
    ConsoleFrame overviewFrame = ConsoleFrame.Empty;
    ServerView? overviewServer;
    ConsoleReading? shownConsole;
    bool renderingConsole;

    void CloseConsoleView()
    {
        if (shownConsole is { } previous)
        {
            previous.Query = ConsoleSearch.Text;
            previous.FindStatus = ConsoleFindStatus.Text;
            previous.SelectionStart = ConsoleText.SelectionStart;
            previous.SelectionLength = ConsoleText.SelectionLength;
            previous.VerticalOffset = ConsoleText.VerticalOffset;
            previous.HorizontalOffset = ConsoleText.HorizontalOffset;
            if (previous.Following) previous.Frame = ConsoleFrame.Empty;
        }
        shownConsole = null;
        ConsoleText.Clear();
        ConsoleSearch.Clear();
        ConsoleFindStatus.Text = "";
        SetConsoleSearchVisible(false);
        CommandInput.Clear();
    }

    void RefreshConsole()
    {
        if (view.Selected is not { } item) return;
        if (Tabs.SelectedItem == PlayersTab) LoadWhitelist(onlyChanged: true);
        if (Tabs.SelectedItem == OverviewTab)
        {
            var output = item.Session.ConsoleView();
            if (overviewServer == item && output.SameOutput(overviewFrame)) return;
            overviewServer = item;
            overviewFrame = output;
            OverviewOutput.Text = string.Join(Environment.NewLine, output.Lines.TakeLast(60));
            OverviewOutput.ScrollToEnd();
            return;
        }
        if (Tabs.SelectedItem != ConsoleTab) return;
        if (!consoleReadings.TryGetValue(item, out var reading))
            consoleReadings.Add(item, reading = new());

        var latest = item.Session.ConsoleView();
        renderingConsole = true;
        try
        {
            if (shownConsole != reading)
            {
                ConsoleSearch.Text = reading.Query;
                ConsoleMode.SelectedIndex = reading.Important ? 1 : 0;
                ConsoleFindStatus.Text = reading.FindStatus;
                if (reading.Following) reading.Frame = latest;
                ConsoleText.Text = ConsoleOutput(reading.Frame, reading.Important);
                if (reading.Following) ConsoleText.ScrollToEnd();
                else
                {
                    ConsoleText.Select(reading.SelectionStart, reading.SelectionLength);
                    ConsoleText.ScrollToVerticalOffset(reading.VerticalOffset);
                    ConsoleText.ScrollToHorizontalOffset(reading.HorizontalOffset);
                }
                shownConsole = reading;
                SetConsoleSearchVisible(reading.SearchOpen);
            }
            else if (reading.Following && !latest.SameOutput(reading.Frame))
            {
                if (reading.Important)
                {
                    var output = ConsoleOutput(latest, important: true);
                    if (ConsoleText.Text != output) ConsoleText.Text = output;
                }
                else RenderLiveOutput(reading.Frame, latest);
                ConsoleFindStatus.Text = "";
                reading.Frame = latest;
                ConsoleText.ScrollToEnd();
            }
        }
        finally { renderingConsole = false; }

        ConsoleFollow.Tag = reading.Following ? "Live" : "Paused";
        var pending = latest.NewLinesSince(reading.Frame);
        var hasUpdates = !reading.Following && !latest.SameOutput(reading.Frame);
        if (hasUpdates && reading.Important)
        {
            pending = pending is int count
                ? latest.Lines.TakeLast(count).Count(line => ConsoleFrame.ImportantLine(line) is not null) : null;
            hasUpdates = pending is int visible ? visible > 0 : ConsoleOutput(latest, important: true) != ConsoleText.Text;
        }
        ConsoleNotice.Text = reading.Following ? "" :
            !hasUpdates ? "Просмотр на паузе" :
            pending is > 0 ? $"Новых строк: {pending:N0}" : "Есть новый вывод";
        if (hasUpdates && ConsoleLatest.Visibility != Visibility.Visible)
        {
            ConsoleLatest.Visibility = Visibility.Visible;
            ControlAppearance.Reveal(ConsoleLatest);
        }
        else if (!hasUpdates) ConsoleLatest.Visibility = Visibility.Collapsed;
    }

    static string ConsoleOutput(ConsoleFrame frame, bool important) => string.Join(Environment.NewLine,
        important ? frame.Lines.Select(ConsoleFrame.ImportantLine).OfType<string>() : frame.Lines);

    void ConsoleModeChanged(object sender, SelectionChangedEventArgs e)
    {
        if (renderingConsole || shownConsole is not { } reading) return;
        reading.Important = ConsoleMode.SelectedIndex == 1;
        reading.Query = ConsoleSearch.Text;
        reading.SelectionStart = reading.SelectionLength = 0;
        reading.VerticalOffset = reading.HorizontalOffset = 0;
        reading.FindStatus = "";
        shownConsole = null;
        RefreshConsole();
    }

    void RenderLiveOutput(ConsoleFrame previous, ConsoleFrame latest)
    {
        if (latest.NewLinesSince(previous) is not (> 0 and var added) ||
            latest.Lines.Length - added is not (> 0 and var keep) || keep > previous.Lines.Length)
        {
            ConsoleText.Text = string.Join(Environment.NewLine, latest.Lines);
            return;
        }

        ConsoleText.BeginChange();
        try
        {
            int removed = previous.Lines.Length - keep;
            if (removed > 0)
            {
                int characters = previous.Lines.Take(removed).Sum(line => line.Length + Environment.NewLine.Length);
                ConsoleText.Select(0, characters);
                ConsoleText.SelectedText = "";
            }
            ConsoleText.AppendText(Environment.NewLine + string.Join(Environment.NewLine, latest.Lines, keep, added));
        }
        finally { ConsoleText.EndChange(); }
    }

    void ToggleConsoleFollow(object sender, RoutedEventArgs e)
    {
        if (shownConsole is not { } reading) return;
        reading.Following = !reading.Following;
        if (reading.Following)
        {
            ConsoleText.Select(0, 0);
            ConsoleFindStatus.Text = "";
            ConsoleText.ScrollToEnd();
        }
        RefreshConsole();
    }

    void PauseConsoleReading()
    {
        if (renderingConsole || !ConsoleText.IsVisible || shownConsole is not { Following: true } reading) return;
        reading.Following = false;
        RefreshConsole();
    }

    void ConsoleSelectionChanged(object sender, RoutedEventArgs e)
    {
        var selected = ConsoleText.SelectionLength > 0;
        if (ConsoleCopy is not null) ConsoleCopy.IsEnabled = selected;
        if (selected) PauseConsoleReading();
    }

    void ConsoleScrollChanged(object sender, ScrollChangedEventArgs e)
    {
        if (e.VerticalChange < 0 && e.ExtentHeightChange == 0 && e.ViewportHeightChange == 0)
            PauseConsoleReading();
    }

    void ConsolePreviewKey(object sender, KeyEventArgs e)
    {
        if (e.Key == Key.F && Keyboard.Modifiers == ModifierKeys.Control)
        {
            SetConsoleSearchVisible(true, focus: true);
            e.Handled = true;
        }
        else if (e.Key == Key.Escape && ConsoleSearchPanel.IsVisible)
        {
            SetConsoleSearchVisible(false, focus: true);
            e.Handled = true;
        }
    }

    void ToggleConsoleSearch(object sender, RoutedEventArgs e) =>
        SetConsoleSearchVisible(ConsoleSearchPanel.Visibility != Visibility.Visible, focus: true);

    void SetConsoleSearchVisible(bool open, bool focus = false)
    {
        if (shownConsole is { } reading) reading.SearchOpen = open;
        var visibility = open ? Visibility.Visible : Visibility.Collapsed;
        if (visibility != ConsoleSearchPanel.Visibility)
        {
            ConsoleSearchPanel.Visibility = visibility;
            if (shownConsole is { Following: true }) ConsoleText.ScrollToEnd();
        }
        if (!focus) return;
        if (open)
        {
            ConsoleSearch.Focus();
            ConsoleSearch.SelectAll();
        }
        else ConsoleSearchToggle.Focus();
    }

    void ConsoleSearchChanged(object sender, TextChangedEventArgs e)
    {
        if (!renderingConsole && ConsoleFindStatus is not null) ConsoleFindStatus.Text = "";
    }

    void SearchConsoleClick(object sender, RoutedEventArgs e) => SearchConsole(forward: true);
    void SearchConsoleBackClick(object sender, RoutedEventArgs e) => SearchConsole(forward: false);
    void ConsoleSearchKey(object sender, KeyEventArgs e)
    {
        if (e.Key != Key.Enter) return;
        e.Handled = true;
        SearchConsole(forward: !Keyboard.Modifiers.HasFlag(ModifierKeys.Shift));
    }

    void SearchConsole(bool forward)
    {
        var needle = ConsoleSearch.Text.Trim();
        if (needle.Length == 0) return;
        var matches = new List<int>();
        var text = ConsoleText.Text;
        for (int index = 0; (index = text.IndexOf(needle, index, StringComparison.OrdinalIgnoreCase)) >= 0; index += needle.Length)
            matches.Add(index);
        if (matches.Count == 0)
        {
            ConsoleFindStatus.Text = "Совпадений нет";
            return;
        }
        int match = forward ? matches.FindIndex(offset => offset >= ConsoleText.SelectionStart + ConsoleText.SelectionLength) :
            matches.FindLastIndex(offset => offset < ConsoleText.SelectionStart);
        if (match < 0) match = forward ? 0 : matches.Count - 1;
        PauseConsoleReading();
        ConsoleText.Select(matches[match], needle.Length);
        ConsoleText.ScrollToLine(ConsoleText.GetLineIndexFromCharacterIndex(matches[match]));
        ConsoleFindStatus.Text = $"{match + 1:N0} из {matches.Count:N0}";
    }

    void OpenFullConsoleLog(object sender, RoutedEventArgs e)
    {
        if (view.Selected is not { } item) return;
        var file = storage.ServerLog(item.Model);
        if (File.Exists(file)) Open(file);
        else view.Message = "Журнал появится после первого запуска.";
    }

    void CopyConsoleSelection(object sender, RoutedEventArgs e)
    {
        if (ConsoleText.SelectedText is not { Length: > 0 } text) return;
        try { Clipboard.SetText(text); }
        catch (ExternalException ex) { Report(ex, "Не удалось скопировать выделение"); }
    }

    async void SendClick(object sender, RoutedEventArgs e) => await SendCommandAsync();
    void ShowConsoleClick(object sender, RoutedEventArgs e) => Tabs.SelectedItem = ConsoleTab;

    async void QuickCommandClick(object sender, RoutedEventArgs e)
    {
        if (sender is Button { Tag: string command }) await SendServerCommandAsync(command);
    }

    async void CommandKey(object sender, KeyEventArgs e)
    {
        if (e.Key != Key.Enter) return;
        e.Handled = true;
        await SendCommandAsync();
    }

    async Task SendCommandAsync()
    {
        if (CommandInput.Text.Trim().TrimStart('/') is { Length: > 0 } command)
            await SendServerCommandAsync(command, clearInput: true);
    }

    async Task SendServerCommandAsync(string command, bool clearInput = false)
    {
        if (!view.CanStop || view.Selected is not { Session.Running: true } item) return;
        try
        {
            if (command.Equals("stop", StringComparison.OrdinalIgnoreCase)) await StopServerAsync(item);
            else await item.Session.SendAsync(command);
            if (clearInput && view.Selected == item) CommandInput.Clear();
        }
        catch (Exception ex) { Report(ex, "Команда сервера"); }
    }
}
