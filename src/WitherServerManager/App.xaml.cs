using System.IO;
using System.Reflection;
using System.Text.Json;
using System.Windows;

namespace WitherServerManager;

public partial class App : Application
{
    FileStream? instance;
    public static string VersionLabel => $"Бета {typeof(App).Assembly.GetName().Version!.ToString(3)}";
    internal static string ExecutablePath => Assembly.GetEntryAssembly() == typeof(App).Assembly && Environment.ProcessPath is { } current
        ? current : Path.Combine(AppContext.BaseDirectory, "WitherServerManager.exe");

    protected override async void OnStartup(StartupEventArgs e)
    {
        if (e.Args.FirstOrDefault() == SessionProtocol.HostArgument)
        {
            ShutdownMode = ShutdownMode.OnExplicitShutdown;
            int result = 2;
            if (e.Args.Length == 4)
            {
                try { result = await Task.Run(() => ServerSessionHost.RunAsync(e.Args[1], e.Args[2], e.Args[3])); }
                catch (Exception ex) when (ex is IOException or JsonException or UnauthorizedAccessException or OperationCanceledException)
                { result = 1; }
            }
            Shutdown(result);
            return;
        }
        try
        {
            var config = Path.Combine(AppContext.BaseDirectory, "data", "config");
            Directory.CreateDirectory(config);
            instance = new FileStream(Path.Combine(config, "manager.lock"), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            MessageBox.Show("Этот экземпляр уже открыт или папка программы недоступна для записи.\n" + ex.Message,
                "Wither Server Manager", MessageBoxButton.OK, MessageBoxImage.Warning);
            Shutdown(1);
            return;
        }
        base.OnStartup(e);
        try
        {
            MainWindow = new MainWindow();
            MainWindow.Show();
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException)
        {
            MessageBox.Show("Не удалось открыть каталог настроек data/config.\n" + ex.Message,
                "Wither Server Manager", MessageBoxButton.OK, MessageBoxImage.Error);
            Shutdown(1);
        }
    }

    protected override void OnExit(ExitEventArgs e)
    {
        instance?.Dispose();
        base.OnExit(e);
    }
}
