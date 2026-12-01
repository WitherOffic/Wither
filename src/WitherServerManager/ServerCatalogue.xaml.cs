using System.Windows;
using System.Windows.Controls;

namespace WitherServerManager;

public partial class ServerCatalogue : UserControl
{
    public static readonly DependencyProperty TileColumnsProperty =
        DependencyProperty.Register(nameof(TileColumns), typeof(int), typeof(ServerCatalogue), new PropertyMetadata(3));

    public int TileColumns
    {
        get => (int)GetValue(TileColumnsProperty);
        private set => SetValue(TileColumnsProperty, value);
    }

    public event RoutedEventHandler? ImportRequested;
    public event RoutedEventHandler? CreateRequested;
    public event Action<ServerView>? ServerRequested;
    public event Action<ServerView>? ConsoleRequested;
    public event Action<ServerView>? ToggleRequested;

    public ServerCatalogue() => InitializeComponent();

    void ImportClick(object sender, RoutedEventArgs e) => ImportRequested?.Invoke(sender, e);
    void CreateClick(object sender, RoutedEventArgs e) => CreateRequested?.Invoke(sender, e);
    void ServerClick(object sender, RoutedEventArgs e)
    {
        if (sender is Button { Tag: ServerView server }) ServerRequested?.Invoke(server);
    }

    void ConsoleClick(object sender, RoutedEventArgs e)
    {
        if (sender is Button { DataContext: ServerView server }) ConsoleRequested?.Invoke(server);
    }

    void ToggleClick(object sender, RoutedEventArgs e)
    {
        if (sender is Button { DataContext: ServerView server }) ToggleRequested?.Invoke(server);
    }

    void ResetClick(object sender, RoutedEventArgs e)
    {
        if (DataContext is Dashboard view) view.ResetFilter();
        SearchBox.Focus();
    }

    void CatalogueWidthChanged(object sender, SizeChangedEventArgs e)
    {
        if (e.WidthChanged) TileColumns = Math.Clamp((int)((e.NewSize.Width + 14) / 325), 1, 4);
    }
}
