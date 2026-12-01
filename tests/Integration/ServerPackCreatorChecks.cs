using System.IO;
using System.IO.Compression;
using System.Text.Json;
using WitherServerManager;

internal static class ServerPackCreatorChecks
{
    internal static string Create(string parent, string family = "Fabric", string minecraft = "1.20.1", string build = "0.16.14",
        bool manifest = true, bool variables = true)
    {
        var root = Directory.CreateDirectory(Path.Combine(parent, "Серверный пакет")).FullName;
        if (manifest)
            File.WriteAllText(Path.Combine(root, "manifest.json"),
                JsonSerializer.Serialize(new { minecraftVersion = minecraft, modloader = family, modloaderVersion = build,
                    serverPackCreatorVersion = "8.0.0", files = new[] { "mods", "config", "world" } }));
        if (variables) File.WriteAllText(Path.Combine(root, "variables.txt"), $"""
            # Typical ServerPackCreator initialization settings.
            MINECRAFT_VERSION="{minecraft}"
            MODLOADER={family}
            MODLOADER_VERSION='{build}'
            JAVA_ARGS="-Xms256M -Xmx1536M -javaagent:original-source-only.jar"
            JAVA="Z:/local-java.exe"
            JABBA_INSTALL_URL="https://example.invalid/ignored"
            """);
        if (variables)
        {
            File.WriteAllText(Path.Combine(root, "start.bat"), "@echo off\r\npowershell -File start.ps1\r\n");
            File.WriteAllText(Path.Combine(root, "start.ps1"), "Set-Content bootstrap-executed.txt 'The source script ran'\n");
        }
        Directory.CreateDirectory(Path.Combine(root, "mods"));
        var config = Directory.CreateDirectory(Path.Combine(root, "config")).FullName;
        File.WriteAllText(Path.Combine(config, "pack.cfg"), "server settings");
        var world = Directory.CreateDirectory(Path.Combine(root, "world", "region")).FullName;
        File.WriteAllText(Path.Combine(world, "placeholder.txt"), "saved data");
        File.WriteAllText(Path.Combine(root, "server.properties"), "server-port=25586\nserver-ip=0.0.0.0\n");
        return root;
    }

    internal static async Task RunAsync(Storage storage)
    {
        var wrapper = Path.Combine(storage.Home, "spc-archive");
        var root = Create(Path.Combine(wrapper, "обёртка"));
        var path = Path.Combine(storage.Home, "spc.zip");
        ZipFile.CreateFromDirectory(wrapper, path);
        var model = await storage.ImportAsync(path);
        var imported = storage.Root(model);
        Check(PackInspector.FindRoot(wrapper) == root && PackInspector.Inspect(imported) is { Kind: PackKind.Incomplete, Entry: null, Java: 17,
            Bootstrap: { Minecraft: "1.20.1", Loader: "Fabric", Version: "0.16.14", FromServerPackCreator: true, Heap: { Min: 256, Max: 1536 } } },
            "A nested ServerPackCreator ZIP or its pinned JVM hints were not recognized.");
        File.AppendAllText(Path.Combine(imported, "variables.txt"), "\nMODLOADER_VERSION=0.17.0\n");
        Check(PackInspector.Inspect(imported) is { Bootstrap: null, PreparationProblem: not null, Entry: null },
            "Conflicting declarations should leave the bootstrap unavailable.");
        File.Copy(Path.Combine(root, "variables.txt"), Path.Combine(imported, "variables.txt"), overwrite: true);
        var variables = Path.Combine(imported, "variables.txt");
        File.WriteAllText(variables, File.ReadAllText(variables).Replace("0.16.14", "0.17.0", StringComparison.Ordinal));
        Check(PackInspector.Inspect(imported).PreparationProblem?.Contains("различаются", StringComparison.Ordinal) == true,
            "Manifest and script version drift needs an actionable issue.");
        File.WriteAllText(Path.Combine(imported, "manifest.json"),
            """{"manifestType":"minecraftModpack","minecraft":{"version":"1.20.1","modLoaders":[{"id":"fabric-0.16.14"}]},"files":[]}""");
        File.Delete(Path.Combine(imported, "start.bat"));
        Check(PackInspector.Inspect(imported) is { Kind: PackKind.ClientPack, Bootstrap: null },
            "A known CurseForge client manifest was replaced by server-package hints.");
        var old = Create(Path.Combine(storage.Home, "old"), "Forge", "1.16.5", "36.2.42", manifest: false);
        var current = Create(Path.Combine(storage.Home, "current"), "NeoForge", "1.21.11", "21.11.48", variables: false);
        Check(PackInspector.Inspect(old) is { Java: 8, Bootstrap.Loader: "Forge" } &&
            PackInspector.Inspect(current) is { Java: 21, Bootstrap: { Loader: "NeoForge", Heap: null } },
            "A server pack needed both descriptions, or got the wrong runtime.");
        Console.WriteLine("ServerPackCreator ZIP, legacy variables, current manifest, JVM hints and conflict handling verified.");
    }

    internal static async Task PrepareLiveAsync(Storage storage, JavaManager java, string family, string minecraft, string build, bool legacy,
        IProgress<string> progress)
    {
        var source = Create(Path.Combine(storage.Home, "spc-payload"), family, minecraft, build, manifest: !legacy, variables: legacy);
        using (var launcher = ZipFile.Open(Path.Combine(source, "server.jar"), ZipArchiveMode.Create))
        {
            using var writer = new StreamWriter(launcher.CreateEntry("META-INF/MANIFEST.MF").Open());
            writer.Write("Manifest-Version: 1.0\r\nMain-Class: net.neoforged.serverstarterjar.Main\r\n\r\n");
        }
        var imported = await storage.ImportAsync(source);
        var root = storage.Root(imported);
        var info = PackInspector.Inspect(root);
        Check(info.Bootstrap is { FromServerPackCreator: true } && info.Entry is null, "A hosting wrapper took priority over server preparation.");
        var server = await new Installer(storage, java).PrepareBootstrapAsync(root, info.Bootstrap!, $"Integration {family} {minecraft}", progress, default);
        var prepared = storage.Root(server);
        var verified = PackInspector.Inspect(prepared);
        Check(verified is { Kind: PackKind.Server, Entry: not null, Bootstrap: null } && verified.Loader == family &&
            verified.Minecraft == minecraft && verified.LoaderVersion == build, "The pinned official server could not be inspected after preparation.");
        var persisted = new Storage(storage.Home).Servers.Single(item => item.Id == server.Id);
        Check(persisted.MinRam == (legacy ? 256 : 0) && persisted.MaxRam == (legacy ? 1536 : 0) &&
            persisted.Jvm.Length == 0 && ServerFiles.BindHost(prepared) == "127.0.0.1" && ServerFiles.Port(prepared) == 25586 &&
            File.ReadAllText(Path.Combine(prepared, "world", "region", "placeholder.txt")) == "saved data" &&
            File.ReadAllText(Path.Combine(prepared, "config", "pack.cfg")) == "server settings", "Settings or payload were not persisted in the separate server.");
        Check(File.Exists(Path.Combine(root, "server.jar")) && !File.Exists(Path.Combine(prepared, "start.ps1")) &&
            !File.Exists(Path.Combine(prepared, "variables.txt")) && !File.Exists(Path.Combine(prepared, "bootstrap-executed.txt")) &&
            !File.Exists(Path.Combine(root, "bootstrap-executed.txt")), "A source program was copied as launch entry or executed.");
        Console.WriteLine($"Official {family} {build} prepared from a ServerPackCreator {(legacy ? "variables file" : "manifest")} for Minecraft {minecraft}.");
    }

    static void Check(bool value, string description)
    {
        if (!value) throw new InvalidOperationException(description);
    }
}
