using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Threading;
using Microsoft.Win32;

namespace WitherSetup;

public partial class SetupWindow : Window
{
    readonly SetupPaths paths;
    InstalledWither? installed;
    string? detectionError;
    bool checkingInstalled, validatingTarget, probesClosed;
    CancellationTokenSource? portableProbe;
    readonly SemaphoreSlim portableProbeSlot = new(1, 1);
    Func<SetupPaths, string, string, PortableSource>? inspectPortableFixture;
    bool IsUpgrade => installed is not null && installed.Version < SetupPayload.Version;
    bool CanForce => installed is not null && installed.Version <= SetupPayload.Version;
    bool maintaining, confirmingMaintenance;
    CancellationTokenSource? activeInstall;
    SetupProgressMailbox? activeProgress;
    bool installCommitting;
    Func<SetupPaths, SetupOptions, IProgress<SetupProgress>?, CancellationToken, SetupResult>? executeFixture;
    readonly string[] steps = ["Старт", "Установка", "Перенос", "Прогресс", "Готово"];
    readonly string[] art = ["Твоё приключение", "Твоё место", "Твои миры", "Почти у цели", "Увидимся в игре"];
    readonly string[] tag = ["ПАРЯЩИЕ ОСТРОВА", "ТОЛЬКО ДЛЯ ТЕБЯ", "БЕРЕЖНЫЙ ПЕРЕНОС", "ЗАВЕРШАЕМ НАСТРОЙКУ", "ДОБРО ПОЖАЛОВАТЬ"];
    readonly string[] artSub = ["Minecraft · лаунчер и серверы", "Файлы программы отдельно от миров", "Portable-версия останется нетронутой",
        "Готовим Wither для первого запуска", "Выбирай сборку, всё готово к старту"];
    readonly Brush accent = BrushAt("#E8C1FF"), mute = BrushAt("#CBBBD7");
    string installPath, portablePath = "";
    bool desktop = true, migrate, launch = true, busy, failure, discoverPortable = true;
    int page;
    SetupResult? result;
    ProgressBar? bar;
    TextBlock? status, percent;

    public SetupWindow() : this(SetupPaths.Current(), deferInspection: true) { }

    SetupWindow(SetupPaths paths, bool deferInspection = false)
    {
        this.paths = paths;
        installPath = paths.DefaultInstall;
        checkingInstalled = deferInspection;
        if (!deferInspection) ApplyInstalled(InspectInstalled(paths));
        InitializeComponent();
        SetupMotion.Attach(this);
        Render(0);
        if (deferInspection)
        {
            // Paint the window, including a usable Close button, before doing disk or registry IO.
            ContentRendered += CheckInstalled;
        }
    }

    async void CheckInstalled(object? sender, EventArgs e)
    {
        ContentRendered -= CheckInstalled;
        var found = await Task.Run(() => InspectInstalled(paths));
        if (probesClosed) return;
        ApplyInstalled(found);
        checkingInstalled = false;
        Render(0);
    }

    static (InstalledWither? Installed, string? Error) InspectInstalled(SetupPaths paths)
    {
        try { return (SetupEngine.InspectInstalled(paths), null); }
        catch (Exception ex) when (Expected(ex)) { return (null, ex.Message); }
    }

    void ApplyInstalled((InstalledWither? Installed, string? Error) detected)
    {
        (installed, detectionError) = detected;
        if (installed is not null) installPath = installed.Folder;
    }

    protected override void OnClosed(EventArgs e)
    {
        probesClosed = true;
        CancelPortableProbe();
        base.OnClosed(e);
    }

    internal static void VerifyScreens()
    {
        var window = new SetupWindow(SetupPaths.Current() with { RegistryKey = @"Software\Wither.Setup.Tests\" + Guid.NewGuid().ToString("N") })
        {
            discoverPortable = false, Opacity = 0, ShowActivated = false, ShowInTaskbar = false,
            WindowStartupLocation = WindowStartupLocation.Manual, Top = -16000, Left = -16000
        };
        window.Show();
        try
        {
        for (int step = 0; step < 5; step++)
        {
            window.Render(step);
            foreach (var size in new[] { new Size(720, 525), new Size(940, 620), new Size(1060, 610), new Size(1440, 880) })
            {
                window.Width = size.Width;
                window.Height = size.Height;
                window.UpdateLayout();
                if (size.Width == 1060 && size.Height == 610 &&
                    Environment.GetEnvironmentVariable("WITHER_WPF_SETUP_CAPTURE_DIR") is { Length: >0 } output &&
                    window.Content is System.Windows.Media.Visual visual)
                {
                    Directory.CreateDirectory(output);
                    var bitmap = new System.Windows.Media.Imaging.RenderTargetBitmap(1060, 610, 96, 96,
                        System.Windows.Media.PixelFormats.Pbgra32);
                    var plate = new System.Windows.Media.DrawingVisual();
                    using (var draw = plate.RenderOpen())
                    {
                        var bounds = new Rect(0, 0, 1060, 610);
                        draw.DrawRectangle(window.Background, null, bounds);
                        draw.DrawRectangle(new System.Windows.Media.VisualBrush(visual), null, bounds);
                    }
                    bitmap.Render(plate);
                    var png = new System.Windows.Media.Imaging.PngBitmapEncoder();
                    png.Frames.Add(System.Windows.Media.Imaging.BitmapFrame.Create(bitmap));
                    using var frame = File.Create(Path.Combine(output, $"setup-{step+1}.png"));
                    png.Save(frame);
                }
                if (window.Stepper.Children.Count != 5 || window.OptionsPanel.Children.Count == 0 ||
                    string.IsNullOrWhiteSpace(window.PageTitle.Text) ||
                    window.ContinueButton.ActualWidth <= 0 || window.ContinueButton.ActualHeight <= 0 ||
                    window.ContinueButton.TranslatePoint(new Point(window.ContinueButton.ActualWidth, window.ContinueButton.ActualHeight), window) is var edge &&
                    (edge.X > window.ActualWidth || edge.Y > window.ActualHeight))
                    throw new InvalidOperationException($"Не отрисовался шаг установки {step + 1}, размер {size}.");
            }
        }
        }
        finally { window.Close(); }
    }

    internal static void VerifyInstalledScreen(SetupPaths paths, bool canUpgrade)
    {
        var window = new SetupWindow(paths) { discoverPortable = false };
        if ((string)window.ContinueButton.Content != (canUpgrade ? "Обновить" : "Закрыть"))
            throw new InvalidOperationException("Incorrect action for installed Wither");
        if (window.installed is not null)
        {
            var maintenance = window.OptionsPanel.Children.OfType<WrapPanel>().SelectMany(p => p.Children.OfType<Button>()).ToArray();
            if (!maintenance.Any(b => AutomationProperties.GetAutomationId(b) == "SetupUninstall") ||
                maintenance.Any(b => AutomationProperties.GetAutomationId(b) == "SetupForceUpdate") != window.CanForce)
                throw new InvalidOperationException("Maintenance buttons did not match the installed version.");
        }
        if (canUpgrade)
        {
            string transition = $"{window.installed!.Version} → {SetupPayload.Version}";
            if (!window.OptionsPanel.Children.OfType<Border>().Any(b => b.Child is TextBlock t && t.Text == transition) ||
                window.BackButton.Visibility != Visibility.Visible || (string)window.BackButton.Content != "Не сейчас")
                throw new InvalidOperationException("Upgrade did not display both versions and the decline action");
            window.BackButton.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        }
    }

    internal static async Task VerifyPortableScreenAsync(SetupPaths paths, string valid, string invalid)
    {
        var window = new SetupWindow(paths) { discoverPortable = false };
        window.Render(2);
        if (!window.ContinueButton.IsEnabled ||
            !window.OptionsPanel.Children.OfType<TextBlock>().Any(x => x.Text.Contains("не найдена автоматически")))
            throw new InvalidOperationException("Fresh installation must remain available when no portable is discovered");
        var picker = window.OptionsPanel.Children.OfType<StackPanel>().Single();
        var box = picker.Children.OfType<DockPanel>().Single().Children.OfType<TextBox>().Single();
        var choice = (RadioButton)window.OptionsPanel.Children.OfType<Border>().Last().Child;
        choice.IsChecked = true;
        if (window.ContinueButton.IsEnabled)
            throw new InvalidOperationException("Migration allowed without selecting portable");

        var dispatcherThread = Environment.CurrentManagedThreadId;
        using var release = new ManualResetEventSlim();
        var started = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        window.inspectPortableFixture = (context, input, target) =>
        {
            if (Environment.CurrentManagedThreadId == dispatcherThread)
                throw new Exception("Path validation stalled the WPF dispatcher.");
            if (input == invalid)
            {
                started.TrySetResult();
                if (!release.Wait(TimeSpan.FromSeconds(4))) throw new TimeoutException("Path validation blocked navigation.");
            }
            return SetupEngine.InspectPortable(context, input, target);
        };
        try
        {
            box.Text = invalid;
            await started.Task.WaitAsync(TimeSpan.FromSeconds(5));
            if (window.ContinueButton.IsEnabled)
                throw new InvalidOperationException("Migration enabled before validation finished.");
            box.Text = valid;
            if (window.ContinueButton.IsEnabled)
                throw new InvalidOperationException("Replacing a pending path allowed early migration.");
        }
        finally { release.Set(); }

        var until = Stopwatch.StartNew();
        while (!window.ContinueButton.IsEnabled && until.Elapsed < TimeSpan.FromSeconds(5)) await Task.Delay(25);
        if (!window.ContinueButton.IsEnabled ||
            !window.OptionsPanel.Children.OfType<TextBlock>().Any(x => x.Text.Contains(SetupPayload.Version.ToString(3)) && x.Text.Contains(valid)))
            throw new InvalidOperationException("Latest verified portable did not show version and path.");

        box.Text = invalid;
        while (window.portableProbe is not null && until.Elapsed < TimeSpan.FromSeconds(8)) await Task.Delay(25);
        if (window.ContinueButton.IsEnabled || !window.OptionsPanel.Children.OfType<TextBlock>().Any(x => x.Text.Contains("не распознала")))
            throw new InvalidOperationException("Migration allowed for invalid Wither EXE.");
        window.Close();
    }

    internal static async Task VerifyInstallCancelAsync()
    {
        var window = new SetupWindow(SetupPaths.Current() with
        { RegistryKey = @"Software\Wither.Setup.Tests" + Guid.NewGuid().ToString("N") });
        window.discoverPortable = false;
        var started = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        var finished = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        try
        {
            window.executeFixture = (_, _, reporter, ct) =>
            {
                reporter?.Report(new(47, "Copying fixture"));
                started.TrySetResult();
                if (!ct.WaitHandle.WaitOne(TimeSpan.FromSeconds(5)))
                    throw new TimeoutException("The cancel action did not reach the installation worker.");
                ct.ThrowIfCancellationRequested();
                throw new InvalidOperationException("Cancellation token did not throw.");
            };
            window.Render(2);
            var canceled = window.ContinueAsync(force: false);
            await started.Task.WaitAsync(TimeSpan.FromSeconds(5));
            if (window.BackButton.Visibility != Visibility.Visible || !window.BackButton.IsEnabled ||
                (string)window.BackButton.Content != "Отменить")
                throw new InvalidOperationException("No cancel action while staged copy was running.");
            window.BackButton.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            await canceled.WaitAsync(TimeSpan.FromSeconds(5));
            if (window.page != 2 || !window.ContinueButton.IsEnabled || window.busy || window.activeInstall is not null ||
                !window.ErrorNotice.Text.Contains("отменена"))
                throw new InvalidOperationException("Cancel did not return to a retryable setup screen.");

            window.executeFixture = (_, _, reporter, ct) =>
            {
                reporter?.Report(new(86, "Commit fixture"));
                if (!finished.Task.Wait(TimeSpan.FromSeconds(5)))
                    throw new TimeoutException("The commit fixture was not released.");
                ct.ThrowIfCancellationRequested();
                return new("fixture", false);
            };
            var retried = window.ContinueAsync(force: false);
            var wait = Stopwatch.StartNew();
            while (!window.installCommitting && wait.Elapsed < TimeSpan.FromSeconds(4)) await Task.Delay(20);
            if (!window.installCommitting || window.BackButton.IsEnabled)
                throw new InvalidOperationException("Cancel was not disabled on entering commit.");
            finished.TrySetResult();
            await retried.WaitAsync(TimeSpan.FromSeconds(5));
            if (window.page != 4) throw new InvalidOperationException("Retry did not complete successfully.");
        }
        finally
        {
            finished.TrySetResult();
            window.activeInstall?.Cancel();
            window.Close();
        }
    }

    protected override void OnClosing(CancelEventArgs e)
    {
        if (busy) e.Cancel = true;
        base.OnClosing(e);
    }

    void Render(int index)
    {
        CancelPortableProbe();
        bool entering = index != page;
        page = index;
        failure = false;
        ErrorNotice.Visibility = Visibility.Collapsed;
        OptionsPanel.Children.Clear();
        Stepper.Children.Clear();
        for (int i = 0; i < steps.Length; i++)
        {
            var line = new StackPanel { Margin = new Thickness(0, 0, 7, 0) };
            line.Children.Add(new Border { Height = 2, Background = i == page ? accent : BrushAt(i < page ? "#9970B9" : "#544163"),
                CornerRadius = new CornerRadius(1), Margin = new Thickness(0, 0, 0, 8) });
            line.Children.Add(new TextBlock { Text = $"{i + 1}. {steps[i]}", Foreground = i == page ? accent : mute, FontSize = 10,
                FontWeight = i == page ? FontWeights.Bold : FontWeights.Normal });
            Stepper.Children.Add(line);
        }
        ArtLabel.Text = tag[page]; ArtHeading.Text = art[page]; ArtDetail.Text = artSub[page];
        FooterStatus.Text = $"Wither {SetupPayload.Version} · только для текущего пользователя";
        BackButton.Visibility = page is 1 or 2 || (page == 0 && IsUpgrade) || (page == 3 && !maintaining)
            ? Visibility.Visible : Visibility.Collapsed;
        BackButton.IsEnabled = true;
        BackButton.Content = page == 0 ? "Не сейчас" : page == 3 ? "Отменить" : "Назад";
        ContinueButton.IsDefault = page != 0 || !IsUpgrade;
        ContinueButton.IsEnabled = page != 3;
        CloseButton.IsEnabled = page != 3;
        ContinueButton.Content = new[] { "Начать", "Далее", "Установить", "Устанавливаем…", "Готово" }[page];

        switch (page)
        {
            case 0:
                if (checkingInstalled)
                {
                    SetCopy("01 / ПРОВЕРКА УСТАНОВКИ", "Проверяем Wither…", "Ищем существующую установку. Это займёт немного времени.");
                    ContinueButton.Content = "Проверяем…";
                    ContinueButton.IsEnabled = false;
                    break;
                }
                if (detectionError is not null)
                {
                    SetCopy("01 / ПРОВЕРКА УСТАНОВКИ", "Не удалось проверить Wither",
                        "Установщик не будет перезаписывать файлы, пока не подтвердит существующую установку.");
                    Error(detectionError);
                    ContinueButton.Content = "Закрыть";
                    break;
                }
                if (installed is { } current)
                {
                    ArtHeading.Text = "Тот же Wither";
                    ArtDetail.Text = "Настройки, сборки и миры останутся на месте";
                    SetCopy("01 / УСТАНОВЛЕННЫЙ WITHER", IsUpgrade ? "Версия устарела. Обновить?" :
                        current.Version == SetupPayload.Version ? "Wither уже обновлён" : "Установлена более новая версия",
                        IsUpgrade ? "Заменим только файлы программы в установленной папке. Твои данные и ярлыки не изменятся." :
                        CanForce ? "Можно переустановить файлы программы. Данные и ярлыки останутся на месте." :
                        "Ничего не изменено. Установщик не заменит более новую версию.");
                    OptionsPanel.Children.Add(Pill(IsUpgrade ? $"{current.Version} → {SetupPayload.Version}" :
                        $"Установлено: {current.Version} · установщик: {SetupPayload.Version}"));
                    OptionsPanel.Children.Add(new TextBlock { Text = current.Folder, Foreground = mute, TextWrapping = TextWrapping.Wrap, FontSize = 12 });
                    var maintenance = new WrapPanel { Margin = new Thickness(0, 10, 0, 0) };
                    if (CanForce) maintenance.Children.Add(MaintenanceButton("Обновить принудительно", "SetupForceUpdate", ForceUpdateClick));
                    maintenance.Children.Add(MaintenanceButton("Удалить Wither", "SetupUninstall", UninstallClick, destructive: true));
                    OptionsPanel.Children.Add(maintenance);
                    ContinueButton.Content = IsUpgrade ? "Обновить" : "Закрыть";
                    break;
                }
                SetCopy("01 / НАЧАЛО", "Добро пожаловать\nв Wither",
                    "Лаунчер Minecraft и управление серверами в одном приложении. Установи Wither для своего аккаунта Windows.");
                var pills = new WrapPanel();
                pills.Children.Add(Pill("Без прав администратора"));
                pills.Children.Add(Pill("Обновления в один клик"));
                OptionsPanel.Children.Add(pills);
                break;
            case 1:
                SetCopy("02 / ПАПКА И ЯРЛЫКИ", "Куда установить?",
                    "Здесь будет сама программа. Сборки, миры и настройки хранятся отдельно.");
                OptionsPanel.Children.Add(PathPicker("Папка программы", installPath, path => installPath = path).Group);
                AddCheck(OptionsPanel, "Ярлык на рабочем столе", desktop, x => desktop = x);
                OptionsPanel.Children.Add(new TextBlock
                {
                    Text = $"Ярлык в меню «Пуск» создаётся автоматически.\nДанные: {paths.Data}",
                    Foreground = mute, FontSize = 11, Margin = new Thickness(0, 6, 0, 0)
                });
                break;
            case 2:
                SetCopy("03 / СУЩЕСТВУЮЩИЕ ДАННЫЕ", "Есть portable-версия?",
                    "Можно начать без переноса или скопировать свои сборки и миры. Исходная папка останется на месте.");
                AddPortableOptions();
                break;
            case 3:
                SetCopy(maintaining ? "ОБНОВЛЕНИЕ" : "04 / УСТАНОВКА", maintaining ? "Обновляем Wither" : "Устанавливаем Wither",
                    maintaining ? "Заменяем файлы программы. Твои данные остаются на месте." :
                    "Подготавливаем программу и ярлыки. Игровые данные хранятся отдельно.");
                if (maintaining) ContinueButton.Content = "Обновляем…";
                var progressHead = new DockPanel { Margin = new Thickness(0, 4, 0, 8) };
                percent = new TextBlock { Text = "0%", Foreground = accent, FontWeight = FontWeights.Bold };
                DockPanel.SetDock(percent, Dock.Right);
                progressHead.Children.Add(percent);
                status = new TextBlock { Text = "Проверяем файлы…" };
                progressHead.Children.Add(status);
                OptionsPanel.Children.Add(progressHead);
                bar = new ProgressBar { Height = 8, Maximum = 100, Foreground = accent, Background = BrushAt("#463454") };
                AutomationProperties.SetName(bar, "Прогресс установки");
                OptionsPanel.Children.Add(bar);
                break;
            case 4:
                SetCopy(maintaining ? "ОБНОВЛЕНИЕ ЗАВЕРШЕНО" : "05 / УСТАНОВКА ЗАВЕРШЕНА", maintaining ? $"Wither {SetupPayload.Version} установлен" : "Wither готов",
                    maintaining ? "Настройки, сборки, миры и ярлыки сохранены." :
                    "Открой приложение из меню «Пуск». Обновление не затрагивает миры и настройки.");
                OptionsPanel.Children.Add(new TextBlock { Text = result?.Imported == true ?
                    "✓  Данные из portable скопированы. Оригиналы на месте." : maintaining ? "✓  Готово к запуску." : "✓  Готово к первому запуску.",
                    Foreground = BrushAt("#A6E3BA"), FontWeight = FontWeights.SemiBold, Margin = new Thickness(0, 0, 0, 11) });
                if (result?.RecoveryFolder is { } recovery)
                    OptionsPanel.Children.Add(new TextBlock
                    {
                        Text = $"Windows не дала убрать старые служебные файлы. Они оставлены отдельно: {recovery}",
                        Foreground = BrushAt("#FFD0AE"), TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 0, 0, 10)
                    });
                AddCheck(OptionsPanel, "Запустить Wither после завершения", launch, x => launch = x);
                break;
        }
        if (entering)
        {
            ContentBlock.BeginAnimation(OpacityProperty, null);
            ContentBlock.RenderTransform = Transform.Identity;
            SetupMotion.Reveal(ContentBlock,this,.83,175);
        }
    }

    void AddPortableOptions()
    {
        var clean = AddChoice("Продолжить без переноса", "Данные установленной версии не меняются.", !migrate);
        var transfer = AddChoice("Скопировать данные из portable", "Останови запущенные игры и серверы, затем выйди из portable через трей.", migrate);
        var resultLine = new TextBlock { FontSize = 12, Margin = new Thickness(0, 3, 0, 5) };
        AutomationProperties.SetLiveSetting(resultLine, AutomationLiveSetting.Polite);
        var candidates = new ComboBox { Margin = new Thickness(0, 3, 0, 6), MinHeight = 28, DisplayMemberPath = nameof(PortableSource.Folder) };
        AutomationProperties.SetName(candidates, "Найденные портативные версии Wither");

        bool searching = discoverPortable && string.IsNullOrWhiteSpace(portablePath);
        var (picker, pathBox) = PathPicker("Папка портативной версии", portablePath);
        pathBox.TextChanged += (_, _) => { portablePath = pathBox.Text; Refresh(); };
        OptionsPanel.Children.Add(resultLine);
        OptionsPanel.Children.Add(candidates);
        OptionsPanel.Children.Add(picker);
        clean.Checked += (_, _) => { migrate = false; ClearError(); Refresh(); };
        transfer.Checked += (_, _) => { migrate = true; ClearError(); Refresh(); };
        candidates.SelectionChanged += (_, _) =>
        {
            if (candidates.SelectedItem is PortableSource selected) pathBox.Text = selected.Folder;
        };
        Refresh();
        if (searching) _ = DiscoverAsync();

        void Refresh()
        {
            picker.Visibility = migrate ? Visibility.Visible : Visibility.Collapsed;
            candidates.Visibility = migrate && candidates.Items.Count > 1 ? Visibility.Visible : Visibility.Collapsed;
            resultLine.Foreground = mute;
            CancelPortableProbe();
            ContinueButton.IsEnabled = !migrate;
            if (string.IsNullOrWhiteSpace(portablePath))
            {
                resultLine.Text = searching ? "Проверяем, есть ли портативный Wither…" :
                    candidates.Items.Count > 1 ? "Найдено несколько копий. Выбери нужную для переноса." :
                    "Портативная версия не найдена автоматически. Если она есть, укажи её папку вручную.";
                return;
            }
            resultLine.Text = "Проверяем выбранную папку…";
            var probe = new CancellationTokenSource();
            portableProbe = probe;
            _ = ValidatePortableAsync(probe, portablePath, installPath, migrate, resultLine);
        }

        async Task ValidatePortableAsync(CancellationTokenSource probe, string input, string target, bool needsMigration, TextBlock line)
        {
            using (probe)
            {
                var token = probe.Token;
                try
                {
                    await Task.Delay(TimeSpan.FromMilliseconds(175), token);
                    await portableProbeSlot.WaitAsync(token);
                    (PortableSource? Source, string? Error) detected;
                    try
                    {
                        detected = await Task.Run(() =>
                        {
                            var found = (inspectPortableFixture ?? SetupEngine.InspectPortable)(paths, input, target);
                            if (!needsMigration) return (found, (string?)null);
                            try
                            {
                                SetupEngine.RequireEmptyImportDestination(paths);
                                return (found, (string?)null);
                            }
                            catch (Exception ex) when (Expected(ex)) { return (found, ex.Message); }
                        }, token);
                    }
                    finally { portableProbeSlot.Release(); }
                    if (!IsCurrent()) return;
                    line.Text = $"✓ Портативный Wither {detected.Source!.Version} найден.\n{detected.Source.Folder}";
                    line.Foreground = BrushAt(detected.Error is null ? "#A6E3BA" : "#FFD0AE");
                    if (detected.Error is not null) line.Text += "\n" + detected.Error;
                    ContinueButton.IsEnabled = !needsMigration || detected.Error is null;
                }
                catch (OperationCanceledException) when (token.IsCancellationRequested) { }
                catch (Exception ex) when (Expected(ex))
                {
                    if (!IsCurrent()) return;
                    line.Text = ex.Message;
                    line.Foreground = BrushAt("#FFD0AE");
                }
                finally
                {
                    if (ReferenceEquals(portableProbe, probe)) portableProbe = null;
                }

                bool IsCurrent() => !token.IsCancellationRequested && ReferenceEquals(portableProbe, probe) &&
                    !probesClosed && page == 2 && OptionsPanel.Children.Contains(picker);
            }
        }

        async Task DiscoverAsync()
        {
            var target = installPath;
            var userProfile = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
            var desktopPath = paths.Desktop;
            try
            {
                var found = await Task.Run(() => SetupEngine.FindPortable(paths, target, AppContext.BaseDirectory, desktopPath,
                    string.IsNullOrEmpty(userProfile) ? "" : Path.Combine(userProfile, "Downloads")));
                if (page != 2 || !OptionsPanel.Children.Contains(picker)) return;
                searching = false;
                candidates.ItemsSource = found;
                if (found.Count == 1 && string.IsNullOrWhiteSpace(portablePath))
                    pathBox.Text = found[0].Folder;
                else Refresh();
            }
            catch (Exception ex) when (Expected(ex))
            {
                if (page != 2 || !OptionsPanel.Children.Contains(picker)) return;
                searching = false;
                Refresh();
            }
        }
    }

    void CancelPortableProbe()
    {
        var previous = portableProbe;
        portableProbe = null;
        previous?.Cancel();
    }

    async Task ValidateInstallFolderAsync()
    {
        string entered = installPath;
        validatingTarget = true;
        ContinueButton.IsEnabled = false;
        ContinueButton.Content = "Проверяем…";
        try
        {
            string target = await Task.Run(() => SetupEngine.ValidateTarget(paths, entered));
            if (!probesClosed && page == 1 && string.Equals(entered, installPath, StringComparison.Ordinal))
            {
                installPath = target;
                Render(2);
            }
        }
        catch (Exception ex) when (Expected(ex))
        {
            if (!probesClosed && page == 1 && string.Equals(entered, installPath, StringComparison.Ordinal))
                Error(ex.Message);
        }
        finally
        {
            validatingTarget = false;
            if (!probesClosed && page == 1)
            {
                ContinueButton.IsEnabled = true;
                ContinueButton.Content = "Далее";
            }
        }
    }

    RadioButton AddChoice(string title, string note, bool on)
    {
        var option = new RadioButton { GroupName = "portable", IsChecked = on };
        AutomationProperties.SetName(option, title);
        var text = new StackPanel();
        text.Children.Add(new TextBlock { Text = title, FontSize = 13, FontWeight = FontWeights.Bold });
        text.Children.Add(new TextBlock { Text = note, FontSize = 11, Foreground = mute, Margin = new Thickness(0, 3, 0, 0) });
        option.Content = text;
        var card = new Border { Background = BrushAt("#2C2135"), BorderBrush = BrushAt("#584265"), BorderThickness = new Thickness(1),
            CornerRadius = new CornerRadius(10), Padding = new Thickness(8, 6, 10, 6), Margin = new Thickness(0, 0, 0, 6), Child = option };
        option.Checked += (_, _) => { card.BorderBrush = accent; card.Background = BrushAt("#392849"); };
        option.Unchecked += (_, _) => { card.BorderBrush = BrushAt("#584265"); card.Background = BrushAt("#2C2135"); };
        if (on) card.BorderBrush = accent;
        OptionsPanel.Children.Add(card);
        return option;
    }

    (StackPanel Group, TextBox Text) PathPicker(string label, string value, Action<string>? change = null)
    {
        var group = new StackPanel { Margin = new Thickness(0, 4, 0, 6) };
        group.Children.Add(new TextBlock { Text = label, FontSize = 12, FontWeight = FontWeights.SemiBold, Margin = new Thickness(0, 0, 0, 6) });
        var field = new DockPanel();
        var pick = new Button { Content = "Обзор…", Margin = new Thickness(7, 0, 0, 0) };
        var text = new TextBox { Text = value, MinHeight = 35 };
        AutomationProperties.SetName(text, label);
        text.TextChanged += (_, _) => { change?.Invoke(text.Text); ClearError(); };
        pick.Click += (_, _) =>
        {
            var dialog = new OpenFolderDialog { Title = label };
            if (Directory.Exists(text.Text)) dialog.InitialDirectory = text.Text;
            if (dialog.ShowDialog(this) == true) text.Text = dialog.FolderName;
        };
        DockPanel.SetDock(pick, Dock.Right);
        field.Children.Add(pick);
        field.Children.Add(text);
        group.Children.Add(field);
        return (group, text);
    }

    static void AddCheck(Panel target, string title, bool value, Action<bool> change)
    {
        var check = new CheckBox { Content = title, IsChecked = value };
        check.Checked += (_, _) => change(true);
        check.Unchecked += (_, _) => change(false);
        target.Children.Add(check);
    }

    static Border Pill(string value) => new()
    {
        CornerRadius = new CornerRadius(12), BorderThickness = new Thickness(1), BorderBrush = BrushAt("#574361"), Background = BrushAt("#30243B"),
        Padding = new Thickness(9, 6, 9, 6), Margin = new Thickness(0, 0, 7, 6),
        Child = new TextBlock { Text = value, FontSize = 11 }
    };
    void SetCopy(string label, string heading, string copy) { Eyebrow.Text = label; PageTitle.Text = heading; PageDetail.Text = copy; }
    void ClearError() { ErrorNotice.Visibility = Visibility.Collapsed; }
    void Error(string text) { ErrorNotice.Text = text; ErrorNotice.Visibility = Visibility.Visible; }
    void CloseClick(object sender, RoutedEventArgs e) => Close();
    void BackClick(object sender, RoutedEventArgs e)
    {
        if (busy)
        {
            if (page == 3 && activeProgress?.TryCancel() == true)
            {
                BackButton.IsEnabled = false;
                if (status is not null) status.Text = "Отменяем… Убираем временные файлы.";
            }
            return;
        }
        if (page == 0 && IsUpgrade) Close();
        else if (page > 0) Render(page - 1);
    }

    Button MaintenanceButton(string title, string id, RoutedEventHandler handler, bool destructive = false)
    {
        var button = new Button
        {
            Style = (Style)FindResource("Secondary"), Content = title, FontSize = 11, MinHeight = 28,
            Padding = new Thickness(9, 3, 9, 3), Margin = new Thickness(0, 0, 8, 4)
        };
        if (destructive) button.Foreground = BrushAt("#F4A8B1");
        AutomationProperties.SetAutomationId(button, id);
        button.Click += handler;
        return button;
    }

    async void ForceUpdateClick(object sender, RoutedEventArgs e)
    {
        if (!CanForce || busy || page != 0) return;

        await ContinueAsync(force: true);
    }

    void UninstallClick(object sender, RoutedEventArgs e)
    {
        if (busy || page != 0 || installed is null) return;
        try
        {
            if (SetupEngine.InspectInstalled(paths) != installed)
                throw new IOException("Установка изменилась. Открой установщик заново.");
            string executable = Path.Combine(installed.Folder, SetupEngine.RemoveExe);
            // The uninstaller must not hold its own installation directory as working directory.
            Process.Start(new ProcessStartInfo(executable) { UseShellExecute = false, WorkingDirectory = Path.GetTempPath() })?.Dispose();
            Close();
        }
        catch (Exception ex) when (Expected(ex)) { Error(ex.Message); }
    }

    async void ContinueClick(object sender, RoutedEventArgs e) => await ContinueAsync(force: false);

    async Task ContinueAsync(bool force)
    {
        if (busy || checkingInstalled || validatingTarget || confirmingMaintenance) return;
        try
        {
            bool upgrade = page == 0 && (force ? CanForce : IsUpgrade);
            if (page == 0 && !upgrade)
            {
                if (installed is not null || detectionError is not null) Close();
                else Render(1);
                return;
            }
            if (page == 1) { await ValidateInstallFolderAsync(); return; }
            if (page == 4)
            {
                if (launch && result is { } finished)
                    Process.Start(new ProcessStartInfo(finished.Exe) { UseShellExecute = false, WorkingDirectory = Path.GetDirectoryName(finished.Exe)! });
                Close();
                return;
            }
            if (page != 2 && !upgrade || page == 2 && !ContinueButton.IsEnabled) return;
            if (upgrade)
            {
                // No maintenance request may leave this window before explicit consent.
                confirmingMaintenance = true;
                try
                {
                    if (new ForceUpdateConfirmation(force) { Owner = this }.ShowDialog() != true) return;
                }
                finally { confirmingMaintenance = false; }
            }
            // The engine repeats all path, lock and destination checks on its worker.
            string? source = !upgrade && migrate ? portablePath : null;
            var options = new SetupOptions(installPath, desktop, source, upgrade ? installed : null, force);
            maintaining = upgrade;
            installCommitting = false;
            using var cancellation = upgrade ? null : new CancellationTokenSource();
            activeInstall = cancellation;
            Render(3);
            busy = true;
            // Publish only the latest worker sample at a bounded cadence; a
            // fast extraction should not enqueue dozens of layout/animation passes.
            var progress = new SetupProgressMailbox(cancellation);
            activeProgress = progress;
            var sampler = new DispatcherTimer(DispatcherPriority.Background) { Interval = TimeSpan.FromMilliseconds(75) };
            sampler.Tick += (_, _) => PaintProgress(progress.Take(), animate: true);
            sampler.Start();
            try
            {
                result = await Task.Run(() => (executeFixture ?? SetupEngine.Install)(paths, options, progress,
                    cancellation?.Token ?? CancellationToken.None));
                sampler.Stop();
                PaintProgress(progress.Take(), animate: false);
                if (SystemParameters.ClientAreaAnimation) await Task.Delay(160);
                Render(4);
            }
            catch (OperationCanceledException) when (cancellation?.IsCancellationRequested == true)
            {
                Render(2);
                Error("Установка отменена. Можно попробовать ещё раз.");
            }
            catch (Exception ex) when (Expected(ex))
            {
                Render(upgrade ? 0 : 2);
                failure = true;
                Error(ex.Message);
            }
            finally { sampler.Stop(); activeProgress = null; activeInstall = null; busy = false; }
        }
        catch (Exception ex) when (Expected(ex)) { Error(ex.Message); }
    }

    void PaintProgress(SetupProgress? sample, bool animate)
    {
        if (sample is not { } p || page != 3 || failure || bar is null || status is null || percent is null) return;
        var from = bar.Value;
        if (p.Percent != from)
        {
            bar.BeginAnimation(System.Windows.Controls.Primitives.RangeBase.ValueProperty, null);
            bar.Value = p.Percent;
            if (animate && SystemParameters.ClientAreaAnimation)
                bar.BeginAnimation(System.Windows.Controls.Primitives.RangeBase.ValueProperty,
                    new DoubleAnimation(from, p.Percent, TimeSpan.FromMilliseconds(100)) { FillBehavior = FillBehavior.Stop });
        }
        if (p.Percent >= 86)
        {
            installCommitting = true;
            BackButton.IsEnabled = false;
        }
        if ((installCommitting || activeInstall?.IsCancellationRequested != true) && status.Text != p.Message)
            status.Text = p.Message;
        string number = $"{p.Percent}%";
        if (percent.Text != number) percent.Text = number;
    }

    static bool Expected(Exception ex) => ex is IOException or UnauthorizedAccessException or ArgumentException or
        System.Security.SecurityException or Win32Exception or System.Runtime.InteropServices.COMException
        or InvalidOperationException or NotSupportedException;

    static Brush BrushAt(string value)
    {
        var brush = new SolidColorBrush((Color)ColorConverter.ConvertFromString(value));
        brush.Freeze();
        return brush;
    }
}
