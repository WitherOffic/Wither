using System.IO;
using System.IO.Compression;
using WitherServerManager;

internal static class BootstrapChecks
{
    internal static string Fixture(string parent)
    {
        var root = Path.Combine(parent, "Серверная сборка");
        Directory.CreateDirectory(root);
        using (var jar = ZipFile.Open(Path.Combine(root, "forge-1.16.5-36.2.42-installer.jar"), ZipArchiveMode.Create))
        {
            Write(jar, "META-INF/MANIFEST.MF", "Manifest-Version: 1.0\r\nMain-Class: net.minecraftforge.installer.SimpleInstaller\r\n\r\n");
            Write(jar, "install_profile.json", """
                {"minecraft":"1.16.5","version":"1.16.5-forge-36.2.42","path":"net.minecraftforge:forge:1.16.5-36.2.42"}
                """);
        }
        File.WriteAllText(Path.Combine(root, "run.bat"), "@echo off\r\njava -jar forge-1.16.5-36.2.42-installer.jar --installServer\r\n");
        File.WriteAllText(Path.Combine(root, "server.properties"), "motd=Imported fixture\nserver-ip=0.0.0.0\nserver-port=25581\n");
        Directory.CreateDirectory(Path.Combine(root, "mods"));
        return root;
    }

    internal static (string Root, string Work, string Arguments) MissingLibrariesFixture(string parent)
    {
        var root = Path.Combine(parent, "Перенос сервера");
        var work = Path.Combine(root, "Игровой мир");
        const string relative = "libraries/net/neoforged/neoforge/21.1.268/unix_args.txt";
        var args = Path.Combine(work, relative);
        Directory.CreateDirectory(Path.GetDirectoryName(args)!);
        File.WriteAllText(Path.Combine(root, "run.sh"), $"cd 'Игровой мир'\nexec java @user_jvm_args.txt @{relative} \"$@\"\n");
        File.WriteAllText(Path.Combine(work, "server.properties"), "motd=Transfer fixture\nserver-port=25582\n");
        File.WriteAllText(Path.Combine(work, "user_jvm_args.txt"), "-Xms512M -Xmx2G -DextraJvmOption=not_copied");
        File.WriteAllText(args, """
            -p libraries/bootstrap.jar:libraries/modhandler.jar
            -DlibraryDirectory=libraries
            -DlegacyClassPath=libraries/patched.jar
            cpw.mods.bootstraplauncher.BootstrapLauncher
            --launchTarget forgeserver
            --fml.neoForgeVersion 21.1.268
            --fml.mcVersion 1.21.1
            """);
        return (root, work, args);
    }

    internal static async Task RunAsync(Storage storage)
    {
        var wrapper = Path.Combine(storage.Home, "bootstrap-payload");
        var root = Fixture(Path.Combine(wrapper, "Дистрибутив"));
        var archive = Path.Combine(storage.Home, "bootstrap.zip");
        ZipFile.CreateFromDirectory(wrapper, archive);
        var server = await storage.ImportAsync(archive);
        var imported = storage.Root(server);
        Check(PackInspector.Inspect(imported) is { Kind: PackKind.Incomplete, Entry: null, Java: 8,
            Bootstrap: { Minecraft: "1.16.5", Loader: "Forge", Version: "36.2.42" } },
            "A BAT that only invokes an installer was classified as a running server.");
        File.WriteAllText(Path.Combine(imported, "options.txt"), "graphicsMode:1");
        Check(PackInspector.Inspect(imported).Bootstrap is null, "Client options did not block server preparation.");
        File.Delete(Path.Combine(imported, "options.txt"));
        var jar = Path.Combine(imported, "my-server.jar");
        using (var zip = ZipFile.Open(jar, ZipArchiveMode.Create))
            Write(zip, "META-INF/MANIFEST.MF", "Manifest-Version: 1.0\r\nMain-Class: net.minecraftforge.server.ServerMain\r\n\r\n");
        Check(PackInspector.Inspect(imported) is { Bootstrap: null, Entry: { Kind: EntryKind.Jar, File: "my-server.jar" } },
            "An existing Forge server did not take priority over the installer script.");
        File.Delete(jar);
        File.Copy(Path.Combine(root, "forge-1.16.5-36.2.42-installer.jar"),
            Path.Combine(imported, "forge-1.16.5-36.2.41-installer.jar"));
        Check(PackInspector.Inspect(imported).Bootstrap?.Version == "36.2.42", "A filename alone changed the pinned installer version.");
        Check(LoaderBootstrap.IncludePayload("world/region/r.0.0.mca") && LoaderBootstrap.IncludePayload("scripts/start.js") &&
            !LoaderBootstrap.IncludePayload("libraries/net/dependency.jar") && !LoaderBootstrap.IncludePayload("run.BAT") &&
            !LoaderBootstrap.IncludePayload("user_jvm_args.txt") && !LoaderBootstrap.IncludePayload(Installer.RecipeFile),
            "Prepared copies did not isolate original launcher files from the official installation.");
        Console.WriteLine("Nested bootstrap ZIP detection, BAT installer classification, client and ready-server exclusions verified.");
        await CheckMissingLibrariesAsync(storage);
    }

    static async Task CheckMissingLibrariesAsync(Storage storage)
    {
        var source = MissingLibrariesFixture(Path.Combine(storage.Home, "missing-library-payload"));
        var archive = Path.Combine(storage.Home, "missing-library.zip");
        ZipFile.CreateFromDirectory(source.Root, archive);
        var imported = storage.Root(await storage.ImportAsync(archive));
        var pack = PackInspector.Inspect(imported);
        Check(pack is { Kind: PackKind.Incomplete, Entry: null, Java: 21,
            Bootstrap: { Loader: "NeoForge", Minecraft: "1.21.1", Version: "21.1.268", RepairsLibraries: true,
                WorkingFolder: "Игровой мир", Heap: { Min: 512, Max: 2048 } } } &&
            pack.Findings.Any(finding => finding.Contains("bootstrap.jar", StringComparison.Ordinal)),
            "A nested Linux server with missing libraries could not be prepared from its exact version.");

        var text = File.ReadAllText(source.Arguments);
        File.WriteAllText(source.Arguments, text.Replace("--fml.mcVersion 1.21.1", "--fml.mcVersion 1.21.2"));
        Check(PackInspector.Inspect(source.Root).Bootstrap is null, "Conflicting version metadata offered a new installation.");
        File.WriteAllText(source.Arguments, text.Replace("libraries/bootstrap.jar", "../outside.jar"));
        Check(PackInspector.Inspect(source.Root).Bootstrap is null, "A path outside the pack offered a new installation.");
        File.WriteAllText(source.Arguments, text);
        File.WriteAllText(Path.Combine(source.Root, "options.txt"), "client settings");
        Check(PackInspector.Inspect(source.Root).Bootstrap is null, "A client profile was treated as a damaged dedicated server.");
        File.Delete(Path.Combine(source.Root, "options.txt"));
        foreach (var name in new[] { "bootstrap.jar", "modhandler.jar", "patched.jar" })
            File.WriteAllText(Path.Combine(source.Work, "libraries", name), "");
        Check(PackInspector.Inspect(source.Root) is { Kind: PackKind.Server, Bootstrap: null, Entry.Kind: EntryKind.Arguments },
            "A complete set of libraries still requested repair.");
        var shim = Path.Combine(storage.Home, "missing-forge-shim");
        var known = Path.Combine(shim, "libraries/net/minecraftforge/forge/1.21.11-61.2.4/win_args.txt");
        Directory.CreateDirectory(Path.GetDirectoryName(known)!);
        File.WriteAllText(known, "-Djava.net.preferIPv6Addresses=system -jar forge-1.21.11-61.2.4-shim.jar");
        Check(PackInspector.Inspect(shim) is { Kind: PackKind.Server, Entry.Kind: EntryKind.Arguments, Bootstrap: null,
            LibraryRepair.Recipe: { Loader: "Forge", Minecraft: "1.21.11", Version: "61.2.4", RepairsLibraries: true } },
            "The missing Forge shim did not resolve to its precise version.");
        var alternative = Path.Combine(shim, "libraries/net/minecraftforge/forge/1.21.11-61.2.3/win_args.txt");
        Directory.CreateDirectory(Path.GetDirectoryName(alternative)!);
        File.WriteAllText(alternative, "-jar forge-1.21.11-61.2.3-shim.jar");
        Check(PackInspector.Inspect(shim) is { Bootstrap: null, LibraryRepair: null }, "A pack with two candidate loader builds silently chose one for repair.");
        var standard = StandardLibrariesFixture(Path.Combine(storage.Home, "official-layout"));
        var launch = PackInspector.Inspect(standard.Root);
        Check(launch is { Kind: PackKind.Server, Java: 21, Bootstrap: null,
            Entry: { Kind: EntryKind.Arguments, WorkingFolder: "Игровой мир" },
            LibraryRepair.Recipe: { Loader: "NeoForge", Version: "21.1.268", WorkingFolder: "Игровой мир" } } &&
            PackInspector.MissingLibrariesForRepair(standard.Work, launch.LibraryRepair!) is { Length: 3 },
            "A standard nested argument file did not offer to repair missing libraries at launch.");
        File.AppendAllText(standard.Arguments, "\n# A subsequent edit\n");
        Check(PackInspector.MissingLibrariesForRepair(standard.Work, launch.LibraryRepair!) is null,
            "A changed argument file remained eligible for the previous plan.");
        File.Move(standard.Arguments, standard.Arguments + ".previous");
        var lost = await storage.ImportAsync(standard.Root);
        var lostRoot = storage.Root(lost);
        var restored = PackInspector.Inspect(lostRoot);
        Check(restored is { Kind: PackKind.Server, Java: 21, Bootstrap: null,
            Entry: { Kind: EntryKind.Arguments, WorkingFolder: "Игровой мир", OriginalScript: "run.sh" },
            LibraryRepair: { RestoreArguments: true, Recipe.Version: "21.1.268" } } &&
            File.Exists(Path.Combine(lostRoot, "Игровой мир", "user_jvm_args.txt")),
            "The missing argument file prevented recognition of the versioned launcher or its working directory.");
        lost.Entry = "run.sh";
        Check(new ServerProcess(storage, lost).Resolve(restored) == restored.Entry, "A configured launch script lost its repair plan.");
        lost.Entry = "";
        var alternate = Path.Combine(lostRoot, "start.bat");
        File.WriteAllText(alternate, "cd \"Игровой мир\"\r\njava @libraries/net/neoforged/neoforge/21.1.267/win_args.txt %*\r\n");
        Check(PackInspector.Inspect(lostRoot).LibraryRepair is null, "Two different versions offered automatic restoration.");
        File.WriteAllText(alternate, "cd \"Игровой мир\"\r\njava @libraries/net/neoforged/neoforge/21.1.268/win_args.txt %*\r\n");
        Check(PackInspector.Inspect(lostRoot).LibraryRepair is { RestoreArguments: true }, "Matching Windows and Linux launchers were treated as conflicting.");
        var partial = Directory.CreateDirectory(Path.Combine(storage.Home, "missing-shim-arguments")).FullName;
        File.WriteAllText(Path.Combine(partial, "run.bat"),
            "@echo off\r\njava @user_jvm_args.txt @libraries/net/minecraftforge/forge/1.21.11-61.2.4/win_args.txt %*\r\npause\r\n");
        LaunchMetadataChecks.WriteVersionedJar(Path.Combine(partial, "forge-1.21.11-61.2.4-shim.jar"),
            "net.minecraftforge.bootstrap.shim.Main", "1.21.11", 21);
        Check(PackInspector.Inspect(partial).LibraryRepair is { RestoreArguments: true, Recipe.Loader: "Forge" },
            "An existing shim prevented repair of the argument file needed to finish its installation.");
        LaunchMetadataChecks.WriteVersionedJar(Path.Combine(partial, "paper.jar"), "io.papermc.fixture.Main", "1.21.11", 21);
        Check(PackInspector.Inspect(partial).LibraryRepair is null, "A competing standalone launcher triggered automatic recovery.");
        Console.WriteLine("Incomplete Unix and Windows loader layouts offered exact repair, preserved memory settings and rejected conflicting evidence.");
    }

    internal static (string Root, string Work, string Arguments) StandardLibrariesFixture(string parent)
    {
        var fixture = MissingLibrariesFixture(parent);
        var arguments = File.ReadAllText(fixture.Arguments)
            .Replace("libraries/bootstrap.jar", "libraries/cpw/mods/bootstraplauncher/2.0.2/bootstraplauncher-2.0.2.jar")
            .Replace("libraries/modhandler.jar", "libraries/cpw/mods/securejarhandler/3.0.8/securejarhandler-3.0.8.jar")
            .Replace("libraries/patched.jar", "libraries/net/neoforged/neoforge/21.1.268/neoforge-21.1.268-universal.jar");
        File.WriteAllText(fixture.Arguments, arguments);
        return fixture;
    }

    internal static async Task PrepareLiveAsync(Storage storage, JavaManager java, string installerFile, string loader, string minecraft, string version,
        IProgress<string> progress)
    {
        var root = Directory.CreateDirectory(Path.Combine(storage.Home, "Неполная сборка")).FullName;
        var installerName = Path.GetFileName(installerFile);
        var localInstaller = Path.Combine(root, installerName);
        File.Copy(installerFile, localInstaller);
        var script = Path.Combine(root, "run.bat");
        var originalScript = $"@echo off\r\njava -jar {installerName} --installServer\r\necho set-up-script> bootstrap-executed.txt\r\n";
        File.WriteAllText(script, originalScript);
        File.WriteAllText(Path.Combine(root, "user_jvm_args.txt"), "-Dlocal.pack.test=true");
        File.WriteAllText(Path.Combine(root, "server.properties"), "motd=Imported fixture\nserver-ip=0.0.0.0\nserver-port=25581\n");
        File.WriteAllText(Path.Combine(root, "eula.txt"), "eula=true\n");
        var world = Directory.CreateDirectory(Path.Combine(root, "world", "region")).FullName;
        File.WriteAllText(Path.Combine(world, "fixture.txt"), "Existing world data");
        var imported = await storage.ImportAsync(root);
        var source = storage.Root(imported);
        var detected = PackInspector.Inspect(source).Bootstrap;
        Check(detected == new LoaderBootstrap(minecraft, loader, version), "Official installer metadata was not recognized.");
        File.WriteAllText(localInstaller, "The external original was modified after importing.");
        var server = await new Installer(storage, java).PrepareBootstrapAsync(source, detected!, $"Integration {loader} {minecraft}", progress, default);
        var prepared = storage.Root(server);
        var info = PackInspector.Inspect(prepared);
        Check(server.Id != imported.Id && info.Kind == PackKind.Server && info.Minecraft == minecraft && info.Loader == loader &&
            info.LoaderVersion == version && info.Entry?.Kind is EntryKind.Jar or EntryKind.Arguments, "Expected server was not installed.");
        Check(ServerFiles.BindHost(prepared) == "127.0.0.1" && ServerFiles.Port(prepared) == 25581 &&
            File.ReadAllText(Path.Combine(prepared, "server.properties")).Contains("motd=Imported fixture", StringComparison.Ordinal) &&
            File.ReadAllText(Path.Combine(prepared, "world", "region", "fixture.txt")) == "Existing world data" &&
            !ServerFiles.AcceptedEula(prepared), "Payload, network binding or EULA was copied incorrectly.");
        Check(File.ReadAllText(script) == originalScript && File.ReadAllText(Path.Combine(source, "run.bat")) == originalScript &&
            File.Exists(Path.Combine(source, installerName)) && !File.Exists(Path.Combine(prepared, installerName)) &&
            !File.Exists(Path.Combine(prepared, "bootstrap-executed.txt")), "A supplied installer or BAT was run or removed.");
        Console.WriteLine($"Official {loader} {version} prepared separately for Minecraft {minecraft}.");
    }

    internal static async Task<Server> PrepareRepairLiveAsync(Storage storage, JavaManager java, string arguments, string loader,
        string minecraft, string version, IProgress<string> progress)
    {
        var root = Path.Combine(storage.Home, "Исходный архив");
        const string folder = "Рабочая папка";
        var working = Path.Combine(root, folder);
        var coordinate = loader == "Forge" ? $"net/minecraftforge/forge/{minecraft}-{version}" : $"net/neoforged/neoforge/{version}";
        var relative = $"libraries/{coordinate}/{Path.GetFileName(arguments)}";
        var target = Path.Combine(working, relative);
        Directory.CreateDirectory(Path.GetDirectoryName(target)!);
        var content = File.ReadAllBytes(arguments);
        File.WriteAllBytes(target, content);
        File.WriteAllText(Path.Combine(root, "run.sh"), $"cd '{folder}'\nexec java @user_jvm_args.txt @{relative} \"$@\"\n");
        const string jvm = "-Xms256M -Xmx2G\n-Dfixture-only=not-copied\n";
        File.WriteAllText(Path.Combine(working, "user_jvm_args.txt"), jvm);
        File.WriteAllText(Path.Combine(working, "server.properties"), "motd=Recovery check\nserver-port=25582\nserver-ip=0.0.0.0\n");
        Directory.CreateDirectory(Path.Combine(working, "config"));
        File.WriteAllText(Path.Combine(working, "config", "custom.json"), "{}");
        Directory.CreateDirectory(Path.Combine(working, "world", "region"));
        File.WriteAllText(Path.Combine(working, "world", "region", "preserve.txt"), "World data");
        Directory.CreateDirectory(Path.Combine(working, "disabled-mods"));
        File.WriteAllText(Path.Combine(working, "disabled-mods", "preserve.jar"), "Disabled mod fixture");
        var zip = Path.Combine(storage.Home, "server-export.zip");
        ZipFile.CreateFromDirectory(root, zip);
        var imported = await storage.ImportAsync(zip);
        var original = storage.Root(imported);
        var report = PackInspector.Inspect(original).Bootstrap;
        Check(report == new LoaderBootstrap(minecraft, loader, version, Heap: new LaunchHeap(256, 2048),
            RepairsLibraries: true, WorkingFolder: folder), "The official argument file did not identify the exact repair recipe.");
        var copy = await new Installer(storage, java).PrepareBootstrapAsync(original, report!, "Repaired " + loader, progress, default);
        var repaired = storage.Root(copy);
        var pack = PackInspector.Inspect(repaired);
        Check(copy.Id != imported.Id && pack is { Bootstrap: null, Kind: PackKind.Server } && pack.Loader == loader &&
            pack.Minecraft == minecraft && pack.LoaderVersion == version && copy.MinRam == 256 && copy.MaxRam == 2048,
            "Official repair did not restore the exact launch or carry over memory settings.");
        Check(ServerFiles.Get(repaired, "motd", "") == "Recovery check" && ServerFiles.Port(repaired) == 25582 &&
            ServerFiles.BindHost(repaired) == "127.0.0.1" && !ServerFiles.AcceptedEula(repaired) &&
            File.ReadAllText(Path.Combine(repaired, "world", "region", "preserve.txt")) == "World data" &&
            File.ReadAllText(Path.Combine(repaired, "config", "custom.json")) == "{}" &&
            File.ReadAllText(Path.Combine(repaired, "disabled-mods", "preserve.jar")) == "Disabled mod fixture",
            "World files, configuration or disabled mods were lost from the prepared copy.");
        Check(content.SequenceEqual(File.ReadAllBytes(Path.Combine(original, folder, relative))) &&
            File.ReadAllText(Path.Combine(original, folder, "user_jvm_args.txt")) == jvm,
            "The imported argument files were modified.");
        Console.WriteLine($"Repaired {loader} {version}. The nested payload and memory settings were carried into a separate server.");
        return copy;
    }

    static void Write(ZipArchive jar, string name, string content)
    {
        using var writer = new StreamWriter(jar.CreateEntry(name).Open());
        writer.Write(content);
    }

    static void Check(bool value, string message)
    {
        if (!value) throw new InvalidOperationException(message);
    }
}
