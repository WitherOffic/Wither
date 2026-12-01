using System.IO;
using System.IO.Compression;
using WitherServerManager;

internal static class LaunchMetadataChecks
{
    internal static void Run(Storage storage)
    {
        var root = Directory.CreateDirectory(Path.Combine(storage.Home, "launch-metadata-" + Guid.NewGuid().ToString("N"))).FullName;
        var work = Directory.CreateDirectory(Path.Combine(root, "Server pack")).FullName;
        WriteVersionedJar(Path.Combine(root, "paper-26.1.jar"), "io.papermc.fixture.Main", "26.1", 25);
        Directory.CreateDirectory(Path.Combine(root, "libraries/net/neoforged/neoforge/26.1.0.8"));
        WriteVersionedJar(Path.Combine(work, "forge-1.7.10.jar"), "net.minecraftforge.fixture.ServerMain", "1.7.10", 8);
        File.WriteAllText(Path.Combine(root, Installer.RecipeFile), """
            {"Minecraft":"26.1","Loader":"Paper","LoaderVersion":"1","Java":25,"Entry":"paper-26.1.jar"}
            """);
        WriteVersionedJar(Path.Combine(root, "other-spigot-1.12.2.jar"), "org.bukkit.craftbukkit.fixture.Main", "1.12.2", 8);
        Check(PackInspector.Inspect(root) is { Java: 25, Loader: "Paper", Entry.File: "paper-26.1.jar" },
            "A neighboring JAR replaced the known launch file of a managed installation.");
        var script = Path.Combine(root, "start.bat");
        File.WriteAllText(script, "cd \"Server pack\"\njava -jar forge-1.7.10.jar nogui\n");
        Check(PackInspector.Inspect(root) is { Java: 8, Minecraft: "1.7.10", Loader: "Forge",
            Entry: { Kind: EntryKind.Jar, File: "forge-1.7.10.jar", WorkingFolder: "Server pack" } },
            "The selected Forge JAR inherited metadata from a different JAR, old recipe or library tree.");

        File.WriteAllText(script, "cd \"Server pack\"\njava -cp forge-1.7.10.jar net.minecraftforge.fixture.ServerMain nogui\n");
        Check(PackInspector.Inspect(root) is { Java: 8, Entry: { Kind: EntryKind.ClassPath, File: "net.minecraftforge.fixture.ServerMain" } },
            "A JAR outside the class path raised the minimum Java version.");

        const string loaderArgs = "libraries/net/minecraftforge/forge/1.20.1-47.4.13/win_args.txt";
        var arguments = Path.Combine(work, loaderArgs);
        Directory.CreateDirectory(Path.GetDirectoryName(arguments)!);
        File.WriteAllText(arguments, "# Forge launch fixture\n");
        File.WriteAllText(script, $"cd \"Server pack\"\njava @{loaderArgs} nogui\n");
        Check(PackInspector.Inspect(root) is { Java: 17, Minecraft: "1.20.1", Loader: "Forge", LoaderVersion: "47.4.13",
            Entry.Kind: EntryKind.Arguments }, "The selected Forge arguments inherited a neighboring runtime.");

        var game = Directory.CreateDirectory(Path.Combine(work, "game files")).FullName;
        WriteVersionedJar(Path.Combine(game, "base.jar"), "net.minecraft.bundler.Main", "1.20.1", 17);
        WriteVersionedJar(Path.Combine(game, "override.jar"), "net.minecraft.bundler.Main", "1.21.11", 21);
        foreach (var (loader, prefix, property, main) in new[]
        {
            ("Fabric", "fabric", "fabric.gameJarPath", "net.fabricmc.loader.impl.launch.server.FabricServerLauncher"),
            ("Quilt", "quilt", "loader.gameJarPath", "org.quiltmc.loader.impl.launch.server.QuiltServerLauncher")
        })
        {
            var launcher = loader.ToLowerInvariant() + "-launcher.jar";
            WriteVersionedJar(Path.Combine(work, launcher), main, "", 8);
            File.WriteAllText(Path.Combine(work, prefix + "-server-launcher.properties"), "serverJar=game files/base.jar\n");
            File.WriteAllText(script, $"cd \"Server pack\"\njava -jar {launcher} nogui\n");
            Check(PackInspector.Inspect(root) is { Java: 17, Minecraft: "1.20.1" } profile &&
                profile.Loader == loader && profile.JavaEvidence.Contains("base.jar", StringComparison.Ordinal),
                $"{loader} did not inspect its configured game JAR.");
            File.WriteAllText(script, $"cd \"Server pack\"\njava \"-D{property}=game files/override.jar\" -jar {launcher} nogui\n");
            Check(PackInspector.Inspect(root) is { Java: 21, Minecraft: "1.21.11" } configured && configured.Loader == loader,
                $"{loader} ignored the explicit game JAR override.");
        }
        var ambiguous = Directory.CreateDirectory(Path.Combine(storage.Home, "ambiguous-jars-" + Guid.NewGuid().ToString("N"))).FullName;
        WriteVersionedJar(Path.Combine(ambiguous, "paper-26.1.jar"), "io.papermc.fixture.Main", "26.1", 25);
        WriteVersionedJar(Path.Combine(ambiguous, "minecraft_server.1.12.2.jar"), "net.minecraft.server.Main", "1.12.2", 8);
        Check(PackInspector.Inspect(ambiguous) is { Entry: null, Java: 0, JarChoices.Length: 2 },
            "The manager guessed which of two independent server JARs to run.");
        var manual = ServerProcess.ResolveEntryFile(ambiguous, "minecraft_server.1.12.2.jar");
        Check(PackInspector.Inspect(ambiguous, inspectModJava: true, configuredEntry: manual) is
            { Java: 8, Minecraft: "1.12.2", Loader: "Vanilla", Entry.File: "minecraft_server.1.12.2.jar", JarChoices.Length: 0 },
            "The explicitly selected JAR inherited metadata from an unused JAR.");

        var fabric = Directory.CreateDirectory(Path.Combine(ambiguous, "fabric")).FullName;
        WriteVersionedJar(Path.Combine(fabric, "fabric-launcher.jar"), "net.fabricmc.loader.impl.launch.server.FabricServerLauncher", "", 8);
        WriteVersionedJar(Path.Combine(fabric, "server.jar"), "net.minecraft.bundler.Main", "1.21.11", 21);
        Check(PackInspector.Inspect(fabric) is { Java: 21, Loader: "Fabric", Entry.File: "fabric-launcher.jar", JarChoices.Length: 0 },
            "The Fabric game dependency was offered as an independent launch option.");
        var folia = Directory.CreateDirectory(Path.Combine(ambiguous, "folia")).FullName;
        var foliaJar = Path.Combine(folia, "server.jar");
        WriteVersionedJar(foliaJar, "io.papermc.paperclip.Main", "", 21);
        using (var wrapped = ZipFile.Open(foliaJar, ZipArchiveMode.Update))
        using (var listing = new StreamWriter(wrapped.CreateEntry("META-INF/versions.list").Open()))
            listing.Write("fixture\t1.21.11\t1.21.11/folia-1.21.11.jar\n");
        Check(PackInspector.Inspect(folia) is { Loader: "Folia", Java: 21, Minecraft: "1.21.11", Entry.File: "server.jar" },
            "A renamed Folia distribution was identified as Paper.");
        Console.WriteLine("Selected server JAR, class path, Forge arguments and Fabric/Quilt game references determine Java independently of neighboring files.");
        CheckMissingLauncherGame(storage);
        CheckArclight(storage);
    }

    static void CheckArclight(Storage storage)
    {
        var variants = new[]
        {
            ("Forge", "1.20.1", "47.3.22", "net/minecraftforge/forge/1.20.1-47.3.22", "forge", ""),
            ("NeoForge", "1.21.1", "21.1.192", "net/neoforged/neoforge/21.1.192", "neoforge",
                "io.izzel.arclight.boot.neoforge.application.Main_Neoforge")
        };
        foreach (var (platform, minecraft, build, library, key, launcher) in variants)
        {
            var source = Directory.CreateDirectory(Path.Combine(storage.Home, $"arclight-{platform}-{Guid.NewGuid():N}")).FullName;
            const string name = "renamed-1.16.5.jar";
            var file = Path.Combine(source, name);
            WriteVersionedJar(file, "io.izzel.arclight.server.Launcher", "", 8);
            using (var zip = ZipFile.Open(file, ZipArchiveMode.Update))
            {
                using (var profile = new StreamWriter(zip.CreateEntry("META-INF/installer.json").Open()))
                    profile.Write($$$"""{"installer":{"minecraft":"{{{minecraft}}}","{{{key}}}":"{{{build}}}"}}""");
                if (launcher.Length == 0) zip.CreateEntry("io/izzel/arclight/boot/application/Main_Forge.class");
                else
                {
                    using var config = new StreamWriter(zip.CreateEntry("arclight-server-launch.properties").Open());
                    config.WriteLine($"launch.mainClass={launcher}");
                }
            }
            var launchFile = $"libraries/{library}/win_args.txt";
            var args = Path.Combine(source, launchFile);
            Directory.CreateDirectory(Path.GetDirectoryName(args)!);
            File.WriteAllText(args, "# Generated arguments fixture\n");
            File.WriteAllText(Path.Combine(source, "user_jvm_args.txt"), "-Xms256M\n-Xmx768M\n");
            var start = Path.Combine(source, "run.bat");
            File.WriteAllText(start, $"@echo off\njava @user_jvm_args.txt @{launchFile} %*\npause\n");
            var pack = PackInspector.Inspect(source);
            Check(pack is { Loader: "Arclight", Entry: { Kind: EntryKind.Jar, File: name, UseUserJvmFile: true }, Bootstrap: null } &&
                pack.Minecraft == minecraft && pack.Java == PackInspector.JavaFor(minecraft) &&
                pack.Findings.Contains($"Arclight · {platform} {build}."), "A generated platform script or a misleading filename hid Arclight.");
            var manual = ServerProcess.ResolveEntryFile(source, launchFile);
            Check(PackInspector.Inspect(source, inspectModJava: true, configuredEntry: manual) is { Entry.Kind: EntryKind.Arguments } selected &&
                selected.Loader == platform, "An explicit launch file was overridden by Arclight detection.");

            File.Move(start, Path.Combine(source, "stock.txt"));
            Check(PackInspector.Inspect(source) is { Loader: "Arclight", Entry: { Kind: EntryKind.Jar, UseUserJvmFile: true } },
                "A generated argument file hid Arclight in the absence of a script.");
            File.WriteAllText(start, $"@echo off\njava -Xmx3G @{launchFile} nogui\npause\n");
            Check(PackInspector.Inspect(source) is { Entry: { Kind: EntryKind.Arguments, Jvm: ["-Xmx3G"] } },
                "A custom launcher with JVM options was ignored.");
        }
        Check(ServerIssue.FromOutput("[FATAL] Mixin apply failed mixins.arclight.core.json:server.MinecraftServerMixin: InvalidInjectionException") is
            { Kind: ServerIssueKind.Logs }, "A fatal Arclight mixin failure did not offer the server log.");
        Console.WriteLine("Renamed Arclight launchers, generated Forge and NeoForge argument files, and explicit launch settings verified.");
    }

    static void CheckMissingLauncherGame(Storage storage)
    {
        foreach (var (family, main, group, artifact, build) in new[]
        {
            ("Fabric", "net.fabricmc.loader.impl.launch.server.FabricServerLauncher", "net/fabricmc", "fabric-loader", "0.20.1"),
            ("Quilt", "org.quiltmc.loader.impl.launch.server.QuiltServerLauncher", "org/quiltmc", "quilt-loader", "0.20.0-beta.9")
        })
        {
            var root = Directory.CreateDirectory(Path.Combine(storage.Home, $"missing-{family}-{Guid.NewGuid():N}")).FullName;
            const string minecraft = "1.21.11";
            string mappings = $"libraries/net/fabricmc/intermediary/{minecraft}/intermediary-{minecraft}.jar";
            string loader = $"libraries/{group}/{artifact}/{build}/{artifact}-{build}.jar";
            foreach (var local in new[] { mappings, loader })
            {
                var absolute = Path.Combine(root, local);
                Directory.CreateDirectory(Path.GetDirectoryName(absolute)!);
                File.WriteAllText(absolute, "");
            }
            var launch = Path.Combine(root, "renamed-launch-1.20.1.jar");
            WriteVersionedJar(launch, main, "", 8, $"{mappings} \r\n {loader.Insert(13, "\r\n ")}");
            var settings = Path.Combine(root, family.ToLowerInvariant() + "-server-launcher.properties");
            File.WriteAllText(settings, "serverJar=game files/base.jar\n");
            var pack = PackInspector.Inspect(root);
            Check(pack is { Kind: PackKind.Server, Minecraft: minecraft, Java: 21, Entry: not null } &&
                pack.Loader == family && pack.LoaderVersion == build &&
                PackInspector.MissingLauncherGame(root, root, pack.Entry, "") ==
                    new LauncherGameDownload(minecraft, Path.Combine("game files", "base.jar")) &&
                !Directory.Exists(Path.Combine(root, "game files")), "The exact game version and target were not obtained from the installed launcher.");
            var property = family == "Fabric" ? "fabric.gameJarPath" : "loader.gameJarPath";
            Check(PackInspector.MissingLauncherGame(root, root, pack.Entry!, $"-D{property}=alternative.jar") ==
                new LauncherGameDownload(minecraft, "alternative.jar") &&
                PackInspector.MissingLauncherGame(root, root, pack.Entry!, $"-D{property}=../outside.jar") is null &&
                PackInspector.MissingLauncherGame(root, root, pack.Entry!, $"-D{property}.server=alternative.jar") is null &&
                PackInspector.MissingLauncherGame(root, root, pack.Entry!, "@custom.args") is null,
                "JVM overrides were ignored or an external/opaque path became a download destination.");
            Directory.CreateDirectory(Path.Combine(root, "game files"));
            File.WriteAllText(Path.Combine(root, "game files", "base.jar"), "Existing jar");
            Check(PackInspector.MissingLauncherGame(root, root, pack.Entry!, "") is null, "An existing game file was scheduled for replacement.");
            File.Move(Path.Combine(root, loader), Path.Combine(root, loader + ".moved"));
            Check(PackInspector.MissingLauncherGame(root, root, pack.Entry!, $"-D{property}=alternative.jar") is null,
                "A damaged launcher was treated as if it only needed Minecraft.");
            var repair = PackInspector.MissingLauncherLibraries(root, root, pack.Entry!);
            Check(repair is { Minecraft: minecraft, Files: [var missing] } && repair.Loader == family && repair.Version == build &&
                missing.MavenPath == loader["libraries/".Length..] && missing.RelativeFile == loader.Replace('/', Path.DirectorySeparatorChar),
                "The damaged installed launcher did not identify its exact missing library.");
            var external = Path.Combine(root, "foreign.jar");
            WriteVersionedJar(external, main, "", 8, $"{loader} {mappings} https://example.invalid/lib.jar");
            Check(PackInspector.MissingLauncherLibraries(root, root, new(EntryKind.Jar, "foreign.jar", [], [])) is null,
                "The manager offered automatic library repair for a manifest containing an external reference.");
            File.Move(Path.Combine(root, loader + ".moved"), Path.Combine(root, loader));
            var other = mappings.Replace(minecraft, "1.20.1");
            Directory.CreateDirectory(Path.GetDirectoryName(Path.Combine(root, other))!);
            File.WriteAllText(Path.Combine(root, other), "");
            var ambiguous = Path.Combine(root, "ambiguous.jar");
            WriteVersionedJar(ambiguous, main, "", 8, $"{loader} {mappings} {other}");
            Check(PackInspector.MissingLauncherGame(root, root,
                new(EntryKind.Jar, "ambiguous.jar", [], ["nogui"]), $"-D{property}=alternative.jar") is null,
                "Conflicting mappings scheduled a download for an arbitrary version.");
        }
        Console.WriteLine("Installed Fabric and Quilt launchers supplied exact game and library versions and bounded download destinations.");
    }

    internal static void WriteVersionedJar(string path, string main, string version, int java, string classPath = "", int dataVersion = 0)
    {
        using var jar = ZipFile.Open(path, ZipArchiveMode.Create);
        using (var manifest = new StreamWriter(jar.CreateEntry("META-INF/MANIFEST.MF").Open()))
        {
            manifest.Write($"Manifest-Version: 1.0\r\nMain-Class: {main}\r\n");
            if (classPath.Length > 0) manifest.Write("Class-Path: " + classPath + "\r\n");
            manifest.Write("\r\n");
        }
        if (version.Length != 0)
        {
            using var metadata = new StreamWriter(jar.CreateEntry("version.json").Open());
            metadata.Write(System.Text.Json.JsonSerializer.Serialize(new { id = version, javaVersion = java, world_version = dataVersion }));
        }
        using var entry = jar.CreateEntry(main.Replace('.', '/') + ".class").Open();
        entry.Write([0xca, 0xfe, 0xba, 0xbe, 0, 0, 0, checked((byte)(java + 44))]);
    }

    static void Check(bool condition, string message)
    {
        if (!condition) throw new InvalidOperationException(message);
    }
}
