using System.IO;
using Microsoft.Win32;

namespace WitherServerManager;

internal static class LauncherInstallLocation
{
    internal const string DiscordLinkSwitch = "--discord-link";
    internal const string Marker = ".wither-install-v1";
    internal const string MarkerPrefix = "Wither.Install.v1:";

    internal static string MaintenanceEvent(string id) => @"Local\Wither.Setup.Close." + id;

    internal static string? VerifiedInstallId(string executable)
    {
        try
        {
            if (!string.Equals(Path.GetFileName(executable), "Wither.exe", StringComparison.OrdinalIgnoreCase) ||
                Path.GetDirectoryName(executable) is not { } dir) return null;
            using var registration = Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Uninstall\Wither");
            if (registration is null || registration.GetValue("InstallLocation") is not string path ||
                !path.Equals(dir, StringComparison.OrdinalIgnoreCase) || registration.GetValue("WitherId") is not string id ||
                !Guid.TryParseExact(id, "N", out _)) return null;
            string marker = Path.Combine(dir, Marker);
            var info = new FileInfo(marker);
            return info.Exists && info.Length == MarkerPrefix.Length + 32 &&
                (info.Attributes & FileAttributes.ReparsePoint) == 0 && File.ReadAllText(marker) == MarkerPrefix + id ? id : null;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or System.Security.SecurityException) { return null; }
    }

    internal static string? VerifiedUninstaller(string executable)
    {
        if (VerifiedInstallId(executable) is null) return null;
        try
        {
            const string name = "WitherUninstall.exe";
            var file = new FileInfo(Path.Combine(Path.GetDirectoryName(executable)!, name));
            if (!file.Exists || (file.Attributes & FileAttributes.ReparsePoint) != 0) return null;
            var version = System.Diagnostics.FileVersionInfo.GetVersionInfo(file.FullName);
            return version.OriginalFilename == name && version.InternalName == name ? file.FullName : null;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or System.Security.SecurityException or System.ComponentModel.Win32Exception) { return null; }
    }

    internal static string StorageHome => Resolve(AppContext.BaseDirectory,
        Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData));

    internal static void RefreshRegisteredVersion(string executable, string version)
    {
        try
        {
            string? directory = Path.GetDirectoryName(executable);
            if (directory is null || !Path.GetFileName(executable).Equals("Wither.exe", StringComparison.OrdinalIgnoreCase)) return;
            const string subkey = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\Wither";
            using var registration = Microsoft.Win32.Registry.CurrentUser.OpenSubKey(subkey, writable: true);
            if (registration is null || registration.GetValue("InstallLocation") is not string path ||
                !path.Equals(directory, StringComparison.OrdinalIgnoreCase) || registration.GetValue("WitherId") is not string id ||
                !Guid.TryParseExact(id, "N", out _)) return;
            string marker = Path.Combine(directory, Marker);
            if (!File.Exists(marker) || new FileInfo(marker).Length != MarkerPrefix.Length + 32 ||
                File.ReadAllText(marker) != MarkerPrefix + id) return;
            RegisterDiscordProtocol(executable);
            if (registration.GetValue("DisplayVersion") as string != version) registration.SetValue("DisplayVersion", version);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or System.Security.SecurityException) { }
    }

    internal static string Resolve(string executableDirectory, string localAppData)
    {
        if (string.IsNullOrWhiteSpace(localAppData)) return executableDirectory;
        string marker = Path.Combine(executableDirectory, Marker);
        var info = new FileInfo(marker);
        if (!info.Exists) return executableDirectory;
        // Never allow a marker to redirect to a user-provided location or a different user's folder.
        if (info.Length != MarkerPrefix.Length + 32 || (info.Attributes & FileAttributes.ReparsePoint) != 0)
            throw new IOException("Повреждён файл установленной версии Wither.");
        string value = File.ReadAllText(marker);
        if (!value.StartsWith(MarkerPrefix, StringComparison.Ordinal) ||
            !Guid.TryParseExact(value[MarkerPrefix.Length..], "N", out _))
            throw new IOException("Повреждён файл установленной версии Wither.");
        return Path.Combine(localAppData, "Wither");
    }

    // Called only for a verified installed copy. Portable builds never take over this protocol.
    static void RegisterDiscordProtocol(string executable)
    {
        using var root = Registry.CurrentUser.CreateSubKey(@"Software\Classes\wither-offic");
        using var existing = root.OpenSubKey(@"shell\open\command");
        if (existing?.GetValue(null) is string earlier && earlier != Command(executable)) return;
        root.SetValue("", "URL:Wither");
        root.SetValue("URL Protocol", "");
        using var command = root.CreateSubKey(@"shell\open\command");
        if (command.GetValue(null) as string != Command(executable))
            command.SetValue("", Command(executable));
    }

    static string Command(string executable) => $"\"{executable}\" {DiscordLinkSwitch} \"%1\"";
}
