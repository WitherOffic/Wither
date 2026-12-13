using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Security.Cryptography;

namespace WitherSetup;

internal static class SetupPayload
{
    internal static Version Version => new(Assembly.GetExecutingAssembly().GetName().Version!.ToString(3));
    internal static Stream Resource(string name) =>
        Assembly.GetExecutingAssembly().GetManifestResourceStream(name) ?? throw new IOException("Установочный файл неполный. Скачай WitherInstaller.exe заново.");

    internal static (string Launcher, string Uninstaller) Hashes()
    {
        using var r = new StreamReader(Resource("WitherBundle.sha256"));
        string[] hashes = r.ReadToEnd().Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
        if (hashes.Length != 2 || hashes.Any(x => x.Length != 64 || x.Any(c => !Uri.IsHexDigit(c))))
            throw new IOException("Не удалось прочитать контрольные суммы установщика.");
        return (hashes[0], hashes[1]);
    }

    internal static void Verify()
    {
        var (launcher, uninstaller) = Hashes();
        foreach (var (name, expected) in new[] { ("WitherBundle.exe", launcher), ("WitherUninstall.exe", uninstaller) })
        {
            using var data = Resource(name);
            if (!Convert.ToHexString(SHA256.HashData(data)).Equals(expected, StringComparison.OrdinalIgnoreCase))
                throw new IOException("Файлы установщика повреждены.");
        }
    }

    internal static void Extract(string stage, Action<double>? progress = null)
    {
        var (launcher, uninstaller) = Hashes();
        Write("WitherBundle.exe", Path.Combine(stage, "Wither.exe"), launcher, progress);
        Write("WitherUninstall.exe", Path.Combine(stage, "WitherUninstall.exe"), uninstaller, null);
        var info = FileVersionInfo.GetVersionInfo(Path.Combine(stage, "Wither.exe"));
        if (info.ProductName != "Wither" || !System.Version.TryParse(info.ProductVersion, out var version) || version != Version)
            throw new IOException("Версия приложения не соответствует версии установщика.");
    }

    static void Write(string resource, string path, string expected, Action<double>? progress)
    {
        using var input = Resource(resource);
        WriteVerified(input, path, expected, progress);
    }

    // One checked writer for the ordinary embedded installer payload and the isolated owned layout.
    internal static void WriteVerified(Stream input, string path, string expected, Action<double>? progress = null)
    {
        using var output = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.None);
        using var sha = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        byte[] buffer = new byte[256 * 1024];
        int n;
        long total = 0;
        while ((n = input.Read(buffer)) != 0)
        {
            output.Write(buffer, 0, n);
            sha.AppendData(buffer, 0, n);
            total += n;
            if (total % (2 * 1024 * 1024) == 0) progress?.Invoke((double)total / input.Length);
        }
        output.Flush(flushToDisk: true);
        if (!Convert.ToHexString(sha.GetHashAndReset()).Equals(expected, StringComparison.OrdinalIgnoreCase))
            throw new IOException("Контрольная сумма установочного файла не совпала.");
    }
}
