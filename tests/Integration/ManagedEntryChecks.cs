using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Text.Json;
using WitherServerManager;

internal static class ManagedEntryChecks
{
    internal static async Task RunAsync(Storage storage)
    {
        var outer = Path.Combine(storage.Home, "managed-fixtures");
        foreach (var recipe in new Installer.Recipe[]
        {
            new("1.20.1", "Vanilla", "", 17, "server.jar"),
            new("1.21.11", "Paper", "132", 21, "server.jar"),
            new("1.21.11", "Purpur", "2568", 21, "server.jar"),
            new("1.21.11", "Folia", "14", 21, "server.jar"),
            new("1.21.11", "Fabric", "0.20.1", 21, "fabric-server-launch.jar"),
            new("1.20.1", "Quilt", "0.20.0-beta.9", 17, "quilt-server-launch.jar"),
            new("1.20.1", "Forge", "47.4.28", 17, "libraries/net/minecraftforge/forge/1.20.1-47.4.28/win_args.txt"),
            new("1.21.1", "NeoForge", "21.1.268", 21, "libraries/net/neoforged/neoforge/21.1.268/win_args.txt"),
            new("1.16.5", "Forge", "36.2.42", 8, "forge-1.16.5-36.2.42.jar"),
        })
        {
            var wrapper = Path.Combine(outer, recipe.Loader + "-" + recipe.Minecraft);
            var source = Directory.CreateDirectory(Path.Combine(wrapper, "Перенесённый сервер")).FullName;
            var metadata = Path.Combine(source, Installer.RecipeFile);
            File.WriteAllText(metadata, JsonSerializer.Serialize(recipe));
            var archive = wrapper + ".zip";
            ZipFile.CreateFromDirectory(wrapper, archive);
            var server = await storage.ImportAsync(archive);
            var imported = storage.Root(server);
            var pack = PackInspector.Inspect(imported);
            var kind = recipe.Entry.EndsWith(".txt", StringComparison.Ordinal) ? EntryKind.Arguments : EntryKind.Jar;
            Check(pack is { Kind: PackKind.Server, Entry: { } } && pack.Entry.Kind == kind && pack.Entry.File == recipe.Entry &&
                pack.ManagedEntryRecovery == recipe && pack.Java == recipe.Java && server.Folder == "Перенесённый сервер",
                "A missing managed launch JAR did not retain its exact coordinates and working directory.");
            var session = new ServerProcess(storage, server);
            server.Entry = recipe.Entry;
            Check(session.Resolve(pack) == pack.Entry, "A missing launcher selected explicitly could not be restored.");
            try
            {
                await session.StartAsync(pack, new JavaManager(storage));
                throw new InvalidOperationException("A managed repair skipped Minecraft EULA.");
            }
            catch (IOException ex) when (ex.Message.Contains("Minecraft EULA", StringComparison.Ordinal)) { }
            Check(!Path.Exists(Path.Combine(imported, recipe.Entry)), "A preflight without startup consent downloaded a JAR.");

            var alternate = Path.Combine(source, "paper-26.1.jar");
            LaunchMetadataChecks.WriteVersionedJar(alternate, "io.papermc.fixture.Main", "26.1", 25);
            File.WriteAllText(Path.Combine(source, "start.sh"), "java -jar paper-26.1.jar nogui\n");
            Check(PackInspector.Inspect(source) is { ManagedEntryRecovery: null, Entry.File: "paper-26.1.jar" },
                "A managed repair displaced a valid launch script.");
            File.Delete(Path.Combine(source, "start.sh"));
            File.WriteAllText(Path.Combine(source, "options.txt"), "client fixture");
            Check(PackInspector.Inspect(source).ManagedEntryRecovery is null, "Client files triggered managed server repair.");
            File.Delete(Path.Combine(source, "options.txt"));
            var changed = Path.Combine(imported, recipe.Entry);
            Directory.CreateDirectory(Path.GetDirectoryName(changed)!);
            File.WriteAllText(changed, "Already present");
            try
            {
                await new Installer(storage, new JavaManager(storage)).RestoreManagedEntryAsync(server, recipe, null, default);
                throw new InvalidOperationException("A changed server was sent for repair.");
            }
            catch (IOException ex) when (ex.Message.Contains("изменился", StringComparison.Ordinal)) { }
            Check(File.ReadAllText(changed) == "Already present", "A managed repair replaced an existing file.");
            File.WriteAllText(metadata, JsonSerializer.Serialize(recipe with { Entry = "../server.jar" }));
            Check(PackInspector.Inspect(source).ManagedEntryRecovery is null, "A path outside the pack became a managed repair target.");
            if (kind == EntryKind.Arguments) CheckGeneratedFallback(source, recipe);
        }
        Console.WriteLine("Managed entries retained exact versions and normal startup consent. Existing files, alternate scripts and external paths were protected.");
    }

    static void CheckGeneratedFallback(string root, Installer.Recipe recipe)
    {
        File.WriteAllText(Path.Combine(root, Installer.RecipeFile), JsonSerializer.Serialize(recipe));
        var win = Path.Combine(root, recipe.Entry);
        Directory.CreateDirectory(Path.GetDirectoryName(win)!);
        var module = Path.Combine(root, "libraries", "module.jar");
        File.WriteAllBytes(module, []);
        var buildFlag = recipe.Loader == "Forge" ? "--fml.forgeVersion" : "--fml.neoForgeVersion";
        var target = recipe.Loader == "Forge" ? "forgeserver" : "neoforgeserver";
        var content = $"-p libraries/module.jar\ncpw.mods.bootstraplauncher.BootstrapLauncher\n--launchTarget {target}\n" +
            $"{buildFlag} {recipe.LoaderVersion}\n--fml.mcVersion {recipe.Minecraft}\n";
        File.WriteAllText(Path.Combine(Path.GetDirectoryName(win)!, "unix_args.txt"), content);
        Check(PackInspector.Inspect(root) is { ManagedEntryRecovery: null, Bootstrap: null, Entry: { } alternate } &&
            PackInspector.IsUnixLoaderArguments(alternate.File), "A complete Unix launch requested an unnecessary repair.");
        File.WriteAllText(win, content);
        File.Delete(module);
        Check(PackInspector.Inspect(root) is { ManagedEntryRecovery: not null, Bootstrap: null, Entry.File: var file } &&
            file == recipe.Entry, "An exact existing argument file with missing libraries did not request automatic repair.");
    }

    internal static async Task<(ProcessStartInfo Launch, string Label)> PrepareLiveAsync(Storage storage, JavaManager java, string source,
        string runtime, IProgress<string> progress, bool keepArguments)
    {
        var recipe = Installer.ReadRecipe(source) ?? throw new InvalidOperationException("Missing source recipe.");
        var folder = Directory.CreateDirectory(Path.Combine(storage.Home, "Перенесённый сервер")).FullName;
        var metadata = File.ReadAllBytes(Path.Combine(source, Installer.RecipeFile));
        File.WriteAllBytes(Path.Combine(folder, Installer.RecipeFile), metadata);
        const string properties = "motd=Persistent settings\nserver-ip=127.0.0.1\nserver-port=25583\n";
        File.WriteAllText(Path.Combine(folder, "server.properties"), properties);
        File.WriteAllText(Path.Combine(folder, "eula.txt"), "eula=false\n");
        const string jvmOptions = "-Dwithertest.existing=true\n";
        const string script = "REM Saved script\r\n";
        File.WriteAllText(Path.Combine(folder, "user_jvm_args.txt"), jvmOptions);
        File.WriteAllText(Path.Combine(folder, "run.bat"), script);
        var region = Directory.CreateDirectory(Path.Combine(folder, "world", "region")).FullName;
        File.WriteAllText(Path.Combine(region, "keep.txt"), "World fixture");
        byte[]? savedArguments = null;
        string? omitted = null;
        if (keepArguments)
        {
            var sourceArguments = Storage.Within(source, recipe.Entry);
            savedArguments = File.ReadAllBytes(sourceArguments);
            var args = LaunchMemory.ReadArgumentFile(sourceArguments).ToArray();
            var modules = Array.IndexOf(args, "-p");
            Check(modules >= 0 && modules + 1 < args.Length, "The live fixture has no module path.");
            omitted = args[modules + 1].Split(';')[0].Replace('\\', '/');
            Storage.CopyTree(source, folder, include: relative =>
            {
                var path = relative.Replace('\\', '/');
                return (path == "libraries" || path.StartsWith("libraries/", StringComparison.Ordinal)) && path != omitted;
            });
        }
        var additionalGame = recipe.Entry != "server.jar" && File.Exists(Path.Combine(source, "server.jar")) ?
            File.ReadAllBytes(Path.Combine(source, "server.jar")) : null;
        if (additionalGame is not null) File.WriteAllBytes(Path.Combine(folder, "server.jar"), additionalGame);
        var server = await storage.ImportAsync(folder);
        var root = storage.Root(server);
        var pack = PackInspector.Inspect(root);
        Check(pack.ManagedEntryRecovery == recipe && (omitted is null ? !File.Exists(Path.Combine(root, recipe.Entry)) :
            File.Exists(Path.Combine(root, recipe.Entry)) && !File.Exists(Path.Combine(root, omitted))), "Managed repair was not planned.");
        if (recipe.Loader is "Quilt" or "Forge" or "NeoForge") Storage.CopyTree(runtime, java.Runtime(recipe.Java));
        var version = await new Installer(storage, java).RestoreManagedEntryAsync(server, recipe, progress, default);
        Check(version == recipe.Java && File.ReadAllBytes(Path.Combine(root, Installer.RecipeFile)).SequenceEqual(metadata) &&
            File.ReadAllText(Path.Combine(root, "server.properties")) == properties && !ServerFiles.AcceptedEula(root) &&
            File.ReadAllText(Path.Combine(root, "user_jvm_args.txt")) == jvmOptions && File.ReadAllText(Path.Combine(root, "run.bat")) == script &&
            File.ReadAllText(Path.Combine(root, "world", "region", "keep.txt")) == "World fixture" &&
            (additionalGame is null || File.ReadAllBytes(Path.Combine(root, "server.jar")).SequenceEqual(additionalGame)) &&
            (omitted is null || File.Exists(Storage.Within(root, omitted)) && File.ReadAllBytes(Storage.Within(root, recipe.Entry)).SequenceEqual(savedArguments!)),
            "Managed repair changed the recipe, settings or original game JAR.");
        var restored = PackInspector.Inspect(root);
        Check(restored.ManagedEntryRecovery is null && restored.Entry is { Kind: EntryKind.Jar or EntryKind.Arguments } && restored.Loader == recipe.Loader &&
            restored.Minecraft == recipe.Minecraft && restored.LoaderVersion == recipe.LoaderVersion, "Repair restored the wrong build or a stale recipe.");
        var entry = restored.Entry!;
        if (PackInspector.MissingLauncherLibraries(root, root, entry) is { } libraries)
            await Installer.InstallMissingLauncherLibrariesAsync(root, libraries, progress, default);
        if (PackInspector.MissingLauncherGame(root, root, entry, "") is { } game)
            await Installer.InstallMissingGameAsync(game.Minecraft, Storage.Within(root, game.RelativeFile), progress, default);
        var executable = Path.Combine(runtime, "bin", "java.exe");
        Check(await JavaManager.TestAsync(executable, version, default, storage.Home), "The runtime does not match the restored JAR.");
        var start = JavaManager.ProcessInfo(executable, root);
        var entryPath = Storage.Within(root, entry.File);
        string[] target = entry.Kind == EntryKind.Arguments ? ["@" + entryPath] : ["-jar", entryPath];
        foreach (var arg in (string[])["-Xms256M", "-Xmx1024M", .. target, "nogui"])
            start.ArgumentList.Add(arg);
        return (start, $"Restored {recipe.Loader} {recipe.Minecraft} {recipe.LoaderVersion}".TrimEnd());
    }

    static void Check(bool valid, string message)
    {
        if (!valid) throw new InvalidOperationException(message);
    }
}
