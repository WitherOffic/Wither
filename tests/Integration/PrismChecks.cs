using System.IO;
using System.IO.Compression;
using WitherServerManager;

internal static class PrismChecks
{
    internal static string Create(string parent)
    {
        var root = Directory.CreateDirectory(Path.Combine(parent, "Экспорт Prism")).FullName;
        var game = Directory.CreateDirectory(Path.Combine(root, ".minecraft")).FullName;
        File.WriteAllText(Path.Combine(root, "mmc-pack.json"), """
            {"formatVersion":1,"components":[{"uid":"net.minecraft","version":"1.21.11"},
              {"uid":"org.lwjgl3","version":"3.3.3"},{"uid":"net.fabricmc.fabric-loader","version":"0.20.1"},
              {"uid":"extra.client.component","version":"1.2"}]}
            """);
        File.WriteAllText(Path.Combine(root, "instance.cfg"), "name=Prism export\nPreLaunchCommand=fixture-only\n");
        File.WriteAllText(Path.Combine(game, "server.properties"), "server-ip=0.0.0.0\n");
        File.WriteAllText(Path.Combine(game, "run.bat"), "echo client fixture\r\n");
        File.WriteAllText(Path.Combine(game, "options.txt"), "fullscreen:false\n");
        var config = Directory.CreateDirectory(Path.Combine(game, "config")).FullName;
        File.WriteAllText(Path.Combine(config, "pack.cfg"), "sample=true\n");
        foreach (var side in new[] { "client_scripts", "server_scripts" })
        {
            var scripts = Directory.CreateDirectory(Path.Combine(game, "kubejs", side)).FullName;
            File.WriteAllText(Path.Combine(scripts, "example.js"), "// fixture\n");
        }
        var mods = Directory.CreateDirectory(Path.Combine(game, "mods")).FullName;
        foreach (var (id, side) in new[] { ("server_fixture", ",\"environment\":\"server\""), ("client_fixture", ",\"environment\":\"client\""), ("unknown_fixture", "") })
            AddonChecks.WriteJar(Path.Combine(mods, id + ".jar"), "fabric.mod.json", $$"""{"schemaVersion":1,"id":"{{id}}","version":"1.0.0"{{side}}}""");
        return root;
    }

    internal static async Task RunAsync(Storage storage)
    {
        var source = Path.Combine(storage.Home, "prism-fixture-" + Guid.NewGuid().ToString("N"));
        var root = Create(source);
        Check(PackInspector.FindRoot(source) == root, "Prism's game directory displaced the instance root.");
        var zip = Path.Combine(storage.Home, "prism-" + Guid.NewGuid().ToString("N") + ".zip");
        ZipFile.CreateFromDirectory(source, zip);
        var imported = await storage.ImportAsync(zip);
        var importedRoot = storage.Root(imported);
        var info = PackInspector.Inspect(importedRoot);
        Check(info is { Kind: PackKind.ClientPack, Minecraft: "1.21.11", Loader: "Fabric", LoaderVersion: "0.20.1", Entry: null,
            Prism: { HasServerRecipe: true, DataDirectory: ".minecraft" } }, "Prism profile was not classified independently of its game files.");
        var transferred = Path.Combine(source, "server-files");
        var profile = info.Prism!;
        Check(profile.Transfer(importedRoot, transferred, unknownMods: false, configuration: true, default) == 1 &&
            profile.ExtraComponents.SequenceEqual(["extra.client.component"]), "Known mods or extra component hints were lost.");
        Check(File.Exists(Path.Combine(transferred, "mods/server_fixture.jar")) &&
            File.Exists(Path.Combine(transferred, "config/pack.cfg")) && File.Exists(Path.Combine(transferred, "kubejs/server_scripts/example.js")) &&
            !File.Exists(Path.Combine(transferred, "mods/client_fixture.jar")) && !File.Exists(Path.Combine(transferred, "mods/unknown_fixture.jar")) &&
            !Directory.Exists(Path.Combine(transferred, "kubejs/client_scripts")) && !File.Exists(Path.Combine(transferred, "instance.cfg")) &&
            !File.Exists(Path.Combine(transferred, "server.properties")) && !File.Exists(Path.Combine(transferred, "run.bat")),
            "Profile transfer included unapproved client or launcher files.");
        var optional = Path.Combine(source, "server-with-unknown");
        Check(profile.Transfer(importedRoot, optional, unknownMods: true, configuration: false, default) == 2 &&
            File.Exists(Path.Combine(optional, "mods/unknown_fixture.jar")) && !Directory.Exists(Path.Combine(optional, "config")),
            "Optional transfer did not respect the dialog choices.");
        Console.WriteLine("Nested Prism export import, client classification, exact loader and selective payload verified.");
    }

    internal static async Task PrepareLiveAsync(Storage storage, JavaManager java, IProgress<string> progress)
    {
        var source = Create(Path.Combine(storage.Home, "prism-deployment-" + Guid.NewGuid().ToString("N")));
        var client = await storage.ImportAsync(source);
        var imported = storage.Root(client);
        var profile = PrismProfile.Read(imported);
        var server = await new Installer(storage, java).PreparePrismAsync(imported, profile, "Integration Fabric 1.21.11",
            unknownMods: false, configuration: true, progress, default);
        var root = storage.Root(server);
        Check(server.Id != client.Id && PackInspector.Inspect(root) is { Kind: PackKind.Server, Minecraft: "1.21.11", Loader: "Fabric", LoaderVersion: "0.20.1" } &&
            ServerFiles.BindHost(root) == "127.0.0.1" && !ServerFiles.AcceptedEula(root) &&
            File.Exists(Path.Combine(root, "mods/server_fixture.jar")) && !File.Exists(Path.Combine(root, "mods/client_fixture.jar")) &&
            File.Exists(Path.Combine(imported, ".minecraft/mods/client_fixture.jar")), "Prism deployment did not preserve the client and server boundaries.");
        Console.WriteLine("Official Fabric server prepared from a Prism instance with the selected payload.");
    }

    static void Check(bool value, string error)
    {
        if (!value) throw new InvalidOperationException(error);
    }
}
