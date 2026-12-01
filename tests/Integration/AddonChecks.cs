using System.IO;
using System.IO.Compression;
using WitherServerManager;

internal static class AddonChecks
{
    internal static void WriteJar(string path, string entryName, string content)
    {
        using var jar = ZipFile.Open(path, ZipArchiveMode.Create);
        using var writer = new StreamWriter(jar.CreateEntry(entryName).Open());
        writer.Write(content);
    }

    internal static void Run(Storage storage)
    {
        var server = new Server { Name = "Addon fixture" };
        var working = Directory.CreateDirectory(Path.Combine(storage.Root(server), "рабочая папка")).FullName;
        var source = Directory.CreateDirectory(Path.Combine(storage.Home, "addons-" + Guid.NewGuid().ToString("N"))).FullName;
        var plugin = Path.Combine(source, "local-plugin.jar");
        var client = Path.Combine(source, "local-client.jar");
        var forge = Path.Combine(source, "forge.jar");
        WriteJar(plugin, "paper-plugin.yml", "name: 'Local plugin' # comment\nversion: \"1.7\"\nwebsite: 'https://example.com/plugin'\n");
        WriteJar(client, "fabric.mod.json", "{\"name\":\"For clients\",\"version\":\"2\",\"environment\":\"client\"}");
        WriteJar(forge, "META-INF/mods.toml", "modLoader=\"javafml\"\n[[mods]]\ndisplayName=\"Legacy mod\"\nversion=\"4\"\n");
        var bytes = File.ReadAllBytes(plugin);
        using (var pending = AddonImport.Prepare(storage, [plugin, client, forge], default))
        {
            Check(pending.Files.Any(mod => mod is { Plugin: true, Format: "Paper", Name: "Local plugin", Version: "1.7", HasPage: true }),
                "Paper plugin metadata was not recognized.");
            Check(pending.Install(storage, server, working, allDisabled: false, default) == (2, 1), "Addon destinations were incorrect.");
        }
        var list = ServerFiles.Mods(working);
        Check(list.Any(mod => mod is { Plugin: false, Name: "For clients", Enabled: false }) &&
            bytes.SequenceEqual(File.ReadAllBytes(plugin)) && bytes.SequenceEqual(File.ReadAllBytes(Path.Combine(working, "plugins", "local-plugin.jar"))) &&
            ServerFiles.Mods(storage.Root(server)).Count == 0, "Import changed a source or used the wrong working folder.");
        ServerFiles.ToggleMod(storage, server, working, list.Single(entry => entry.Plugin));
        var activePlugin = Path.Combine(working, "plugins", "local-plugin.jar");
        var disabledPlugin = activePlugin + ".disabled";
        var changes = Path.Combine(storage.Data, "backups", server.Id, "changes");
        Check(!File.Exists(activePlugin) && bytes.SequenceEqual(File.ReadAllBytes(disabledPlugin)) && !Directory.Exists(changes),
            "Disabling a plugin did not rename it in place.");
        using (var again = AddonImport.Prepare(storage, [plugin], default))
        {
            try { again.Install(storage, server, working, allDisabled: false, default); throw new InvalidOperationException("Existing disabled JAR was duplicated."); }
            catch (IOException) { }
        }
        File.WriteAllText(activePlugin, "Existing file");
        try
        {
            ServerFiles.ToggleMod(storage, server, working, ServerFiles.Mods(working).Single(entry => entry.Plugin && !entry.Enabled));
            throw new InvalidOperationException("Enabling a disabled JAR overwrote its active destination.");
        }
        catch (IOException) { }
        Check(File.ReadAllText(activePlugin) == "Existing file" && bytes.SequenceEqual(File.ReadAllBytes(disabledPlugin)),
            "The destination conflict changed one of the files.");
        File.Delete(activePlugin);
        ServerFiles.ToggleMod(storage, server, working, ServerFiles.Mods(working).Single(entry => entry.Plugin));
        Check(!File.Exists(disabledPlugin) && bytes.SequenceEqual(File.ReadAllBytes(activePlugin)) && !Directory.Exists(changes),
            "Enabling a plugin did not restore its original path and contents.");
        var legacyFolder = Directory.CreateDirectory(Path.Combine(working, "disabled-mods")).FullName;
        var legacyMod = Path.Combine(legacyFolder, "legacy.JAR");
        File.Copy(forge, legacyMod);
        var oldEntry = ServerFiles.Mods(working).Single(entry => entry.File == "legacy.JAR");
        Check(!oldEntry.Enabled && oldEntry.InLegacyDisabledFolder, "The old disabled folder was not recognized.");
        ServerFiles.ToggleMod(storage, server, working, oldEntry);
        var migrated = Path.Combine(working, "mods", "legacy.JAR");
        Check(!File.Exists(legacyMod) && File.ReadAllBytes(forge).SequenceEqual(File.ReadAllBytes(migrated)),
            "Enabling the legacy disabled mod did not preserve its original extension.");
        ServerFiles.ToggleMod(storage, server, working, ServerFiles.Mods(working).Single(entry => entry.File == "legacy.JAR"));
        Check(File.Exists(migrated + ".disabled") && !File.Exists(migrated) && !Directory.Exists(changes),
            "The migrated mod was not disabled in place.");
        var broken = Path.Combine(source, "broken.jar");
        File.WriteAllText(broken, "This is not a ZIP");
        try { using var rejected = AddonImport.Prepare(storage, [plugin, broken], default); throw new InvalidOperationException("Invalid JAR accepted."); }
        catch (IOException) { }
        Check(!Directory.EnumerateDirectories(Path.Combine(storage.Data, "cache"), "addons-*").Any() && File.Exists(broken),
            "Temporary files or source files were mishandled on error.");
        Console.WriteLine("Local addon validation, nested destinations, in-place toggles and legacy compatibility verified.");
    }

    static void Check(bool value, string message)
    {
        if (!value) throw new InvalidOperationException(message);
    }
}
