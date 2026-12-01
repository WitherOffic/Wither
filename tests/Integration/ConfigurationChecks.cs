using System.IO;
using System.Text;
using WitherServerManager;

internal static class ConfigurationChecks
{
    internal static void Run(Storage storage)
    {
        var server = new Server { Name = "Configuration fixture" };
        var root = storage.Root(server);
        var working = Directory.CreateDirectory(Path.Combine(root, "отдельная папка")).FullName;
        const string relative = "отдельная папка/проверочный мир/serverconfig/config.toml";
        var path = Storage.Within(root, relative);
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllText(Path.Combine(working, "server.properties"), "level-name=проверочный мир\r\nserver-port=25565\r\n");
        File.WriteAllText(path, "# Проверка\r\nflag = false\r\n", Encoding.Unicode);
        var baseline = File.ReadAllBytes(path);
        var props = Path.GetRelativePath(root, Path.Combine(working, "server.properties"));
        var config = ConfigurationFile.Open(storage, server, relative);
        Check(ConfigurationFile.List(storage, server, working).Contains(Path.GetRelativePath(root, path)), "Custom world config was missed.");

        config.Save(storage, server, relative, config.Text.Replace("false", "true", StringComparison.Ordinal));
        var history = ConfigurationFile.History(storage, server, relative).Single();
        var preview = ConfigurationFile.OpenRevision(storage, server, relative, history);
        var edited = File.ReadAllBytes(path);
        var active = ConfigurationFile.Open(storage, server, relative);
        active.Restore(storage, server, relative, history, preview);
        Check(File.ReadAllBytes(path).SequenceEqual(baseline) && ConfigurationFile.History(storage, server, relative).Length == 2,
            "Restoring an individual configuration changed its bytes or omitted the replaced copy.");

        var current = ConfigurationFile.Open(storage, server, relative);
        File.WriteAllText(path, current.Text, new UnicodeEncoding(bigEndian: false, byteOrderMark: false));
        var outside = File.ReadAllBytes(path);
        Reject(() => current.Save(storage, server, relative, "flag = true\n"));
        Check(File.ReadAllBytes(path).SequenceEqual(outside), "A stale write ignored a byte-only outside change.");
        File.Delete(path);
        Check(ConfigurationFile.List(storage, server, working).Contains(Path.GetRelativePath(root, path)), "A deleted config's history was hidden.");
        ConfigurationFile.Open(storage, server, relative).Restore(storage, server, relative, history, preview);
        Check(File.ReadAllBytes(path).SequenceEqual(baseline), "The missing file was not recreated byte-for-byte.");
        Check(edited.AsSpan().StartsWith(Encoding.Unicode.Preamble), "Saving removed or changed the BOM.");

        var properties = ConfigurationFile.Open(storage, server, props);
        Reject(() => properties.Save(storage, server, props, "server\\u002dport : 65\\\r\n536\r\n"));
        Check(ServerFiles.Port(working) == 25565, "Nested properties accepted an invalid escaped port.");
        Console.WriteLine("Nested configs, BOM preservation, stale-file detection, restored deletion and Java properties validation verified.");
    }

    static void Reject(Action action)
    {
        try { action(); throw new InvalidOperationException("An invalid configuration operation succeeded."); }
        catch (IOException) { }
    }

    static void Check(bool valid, string message)
    {
        if (!valid) throw new InvalidOperationException(message);
    }
}
