using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Shell;

namespace WitherServerManager;

public sealed class FormDialog : Window
{
    readonly StackPanel fields = new();
    readonly WrapPanel buttons = new() { HorizontalAlignment = HorizontalAlignment.Right, Margin = new Thickness(0, 15, 0, 0) };
    readonly Button primary;
    readonly TextBlock error;
    readonly List<CheckBox> requiredChecks = [];
    Func<string?>? validate;
    Action? primaryAction;

    public FormDialog(Window owner, string title, string action, bool defaultToCancel = false, bool showCancel = true,
        string cancelText = "Отмена")
    {
        Owner = owner;
        Title = title;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        Width = 565;
        SizeToContent = SizeToContent.Height;
        MaxHeight = SystemParameters.WorkArea.Height * 0.9;
        ResizeMode = ResizeMode.NoResize;
        ShowInTaskbar = false;
        WindowStyle = WindowStyle.None;
        AllowsTransparency = true;
        Background = Brushes.Transparent;
        WindowChrome.SetWindowChrome(this, new WindowChrome
        {
            CaptionHeight = 50, CornerRadius = (CornerRadius)FindResource("DialogRegionDiameter"), GlassFrameThickness = new Thickness(0),
            ResizeBorderThickness = new Thickness(0), UseAeroCaptionButtons = false
        });

        var frame = new DockPanel();
        var caption = new DockPanel { Margin = new Thickness(30, 8, 30, 5) };
        var close = new Button { ToolTip = "Закрыть", Style = (Style)FindResource("CloseCaptionButton"),
            Margin = new Thickness(0, 0, 9, 0), VerticalAlignment = VerticalAlignment.Center };
        AutomationProperties.SetName(close, "Закрыть окно");
        WindowChrome.SetIsHitTestVisibleInChrome(close, true);
        close.Click += (_, _) => Close();
        DockPanel.SetDock(close, Dock.Left);
        caption.Children.Add(close);
        caption.Children.Add(new TextBlock { Text = title, FontSize = 13, FontWeight = FontWeights.SemiBold, Margin = new Thickness(0, 0, 10, 0),
            VerticalAlignment = VerticalAlignment.Center, TextTrimming = TextTrimming.CharacterEllipsis, TextWrapping = TextWrapping.NoWrap,
            Foreground = (Brush)FindResource("Ink") });
        var titleBar = new Grid { Height = 50, Background = (Brush)FindResource("ShellChrome") };
        titleBar.Children.Add(caption);
        titleBar.Children.Add(new Border { Style = (Style)FindResource("FrameDivider"), VerticalAlignment = VerticalAlignment.Bottom });
        DockPanel.SetDock(titleBar, Dock.Top);
        frame.Children.Add(titleBar);

        var panel = new DockPanel { Margin = new Thickness(30, 15, 30, 22) };
        error = new TextBlock { Foreground = (System.Windows.Media.Brush)FindResource("Warn"),
            Visibility = Visibility.Collapsed, Margin = new Thickness(0, 8, 0, 0) };
        AutomationProperties.SetLiveSetting(error, AutomationLiveSetting.Polite);
        primary = new Button { Content = action, IsDefault = !defaultToCancel, IsCancel = !showCancel, Style = (Style)FindResource("Primary") };
        ControlAppearance.SetIcon(primary, (System.Windows.Media.Geometry)FindResource("IconCheck"));
        primary.Click += (_, _) => { if (CanSubmitPrimary) Submit(primaryAction); };
        buttons.Children.Add(primary);
        if (showCancel) buttons.Children.Add(new Button { Content = cancelText, IsDefault = defaultToCancel, IsCancel = true, Margin = new Thickness(0) });
        DockPanel.SetDock(buttons, Dock.Bottom);
        panel.Children.Add(buttons);
        DockPanel.SetDock(error, Dock.Bottom);
        panel.Children.Add(error);
        panel.Children.Add(new ScrollViewer { Content = fields, VerticalScrollBarVisibility = ScrollBarVisibility.Auto });
        frame.Children.Add(panel);
        var surface = new WindowSurface { Background = (Brush)FindResource("Base"), CornerRadius = (CornerRadius)FindResource("DialogCorners") };
        surface.Children.Add(frame);
        surface.Children.Add(new Border { Style = (Style)FindResource("WindowOutline") });
        Content = surface;
        ContentRendered += (_, _) => ControlAppearance.Reveal(frame, 210);
    }

    public void Hint(string text)
    {
        fields.Children.Add(new TextBlock { Text = text, Margin = new Thickness(0, 0, 0, 9), Style = (Style)FindResource("Hint") });
    }

    public TextBox Text(string name, string value = "", bool multiline = false)
    {
        Label(name);
        var text = new TextBox { Text = value, Margin = new Thickness(0, 0, 0, 10), AcceptsReturn = multiline };
        System.Windows.Automation.AutomationProperties.SetName(text, name);
        if (multiline)
        {
            text.Height = 260;
            text.FontFamily = (FontFamily)FindResource("ConsoleFont");
            text.HorizontalScrollBarVisibility = ScrollBarVisibility.Auto;
            text.VerticalScrollBarVisibility = ScrollBarVisibility.Auto;
        }
        fields.Children.Add(text);
        return text;
    }

    public ComboBox Choice(string name, object[] values, bool editable = false)
    {
        var label = Label(name);
        var combo = new ComboBox { ItemsSource = values, IsEditable = editable, SelectedIndex = values.Length > 0 ? 0 : -1,
            Margin = new Thickness(0, 0, 0, 10), MinHeight = 32 };
        label.SetBinding(VisibilityProperty, new System.Windows.Data.Binding(nameof(Visibility)) { Source = combo });
        System.Windows.Automation.AutomationProperties.SetName(combo, name);
        fields.Children.Add(combo);
        return combo;
    }

    public CheckBox Check(string label)
    {
        var box = new CheckBox { Content = label, Margin = new Thickness(0, 3, 0, 9) };
        fields.Children.Add(box);
        return box;
    }

    public void Link(string label, Action open)
    {
        var button = new Button { Content = label, HorizontalAlignment = HorizontalAlignment.Left, Margin = new Thickness(0, 0, 0, 9) };
        ControlAppearance.SetIcon(button, (System.Windows.Media.Geometry)FindResource("IconLink"));
        button.Click += (_, _) => open();
        fields.Children.Add(button);
    }

    ComboBox? requiredChoice;
    bool CanSubmitPrimary => (requiredChoice is null || requiredChoice.SelectedIndex >= 0) && requiredChecks.All(box => box.IsChecked == true);

    internal void Require(ComboBox choice)
    {
        requiredChoice = choice;
        choice.SelectionChanged += (_, _) => primary.IsEnabled = CanSubmitPrimary;
        primary.IsEnabled = CanSubmitPrimary;
    }

    public void Require(CheckBox box)
    {
        requiredChecks.Add(box);
        void Update(object? sender, RoutedEventArgs args) => primary.IsEnabled = CanSubmitPrimary;
        box.Checked += Update;
        box.Unchecked += Update;
        box.Indeterminate += Update;
        primary.IsEnabled = CanSubmitPrimary;
    }

    internal void Validate(Func<string?> check) => validate = check;

    internal void Add(UIElement element) => fields.Children.Add(element);

    internal void PreferAction(string label, Action accept)
    {
        var addOnly = new Button { Content = primary.Content };
        addOnly.Click += (_, _) => Submit(null);
        buttons.Children.Remove(primary);
        if (buttons.Children.Count != 0 && buttons.Children[0] is Button cancel) cancel.Margin = new Thickness(0, 0, 8, 0);
        buttons.Children.Add(addOnly);
        primary.Content = label;
        primary.Margin = new Thickness(0);
        primaryAction = accept;
        ControlAppearance.SetIcon(primary, (System.Windows.Media.Geometry)FindResource("IconPlay"));
        buttons.Children.Add(primary);
    }

    void Submit(Action? accept)
    {
        if (validate?.Invoke() is { } message)
        {
            error.Text = message;
            error.Visibility = Visibility.Visible;
            return;
        }
        accept?.Invoke();
        DialogResult = true;
    }

    TextBlock Label(string title)
    {
        var label = new TextBlock { Text = title, Margin = new Thickness(0, 0, 0, 5) };
        fields.Children.Add(label);
        return label;
    }
}
