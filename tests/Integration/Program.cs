using WitherServerManager;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;

try
{
    await RunScenarioAsync(args);
    return 0;
}
catch (Exception error)
{
    Console.Error.WriteLine(error);
    return 1;
}

static async Task RunScenarioAsync(string[] args)
{
    var directory = Path.GetFullPath(Environment.GetEnvironmentVariable("WITHER_TEST_STORAGE") ?? ".local-tests/wither-portable");
    var storage = new Storage(directory);
    var java = new JavaManager(storage);
    var progress = new Progress<string>(Console.WriteLine);
    void Require(bool valid, string message) { if (!valid) throw new Exception(message); }

    if (args.FirstOrDefault() == "java")
    {
        foreach (var version in args.Skip(1).Select(int.Parse))
            Console.WriteLine($"JAVA {version}: {await java.EnsureAsync(version, progress)}");
        return;
    }

    if (args.FirstOrDefault() == "ui")
    {
        await UiChecks.RunAsync(directory, args.ElementAtOrDefault(1));
        return;
    }

    if (args.FirstOrDefault() == "ui-prepare")
    {
        await UiChecks.RunOfficialPreparationAsync(directory);
        return;
    }

    if (args.FirstOrDefault() == "ui-java-recovery")
    {
        await UiChecks.RunJavaRecoveryAsync(directory, args[1], args[2]);
        return;
    }

    if (args.FirstOrDefault() == "network")
    {
        await NetworkChecks.RunAsync(directory);
        return;
    }

    if (args.FirstOrDefault() == "mod-artwork")
    {
        await ModArtworkChecks.VerifyLiveAsync(storage, args[1]);
        return;
    }

    if (args.FirstOrDefault() == "profile")
    {
        var profile = await PlayerAccessList.LookupAsync("jeb_", default);
        Require(profile.Name == "jeb_" && profile.Id == Guid.Parse("853c80ef-3c37-49fd-aa49-938b674adae6"), "Unexpected public Minecraft profile.");
        Console.WriteLine("Official Minecraft profile lookup returned the expected UUID.");
        return;
    }

    if (args.FirstOrDefault() == "player-head")
    {
        PlayerHeadChecks.Verify();
        await PlayerHeadChecks.VerifyLiveAsync(storage);
        return;
    }

    if (args.FirstOrDefault() == "prism")
    {
        await PrismChecks.PrepareLiveAsync(storage, java, progress);
        return;
    }

    if (args.FirstOrDefault() == "bootstrap")
    {
        await BootstrapChecks.PrepareLiveAsync(storage, java, args[1], args[2], args[3], args[4], progress);
        return;
    }

    if (args.FirstOrDefault() is "imported-library-repair" or "imported-arguments-repair")
    {
        await ImportedLibraryRepairChecks.RunLiveAsync(storage, java, args[1], args[2], args[3], args[4], args[5], progress,
            omitArguments: args[0] == "imported-arguments-repair");
        return;
    }

    if (args.FirstOrDefault() == "forge-starter")
    {
        await ForgeStarterChecks.RunLiveAsync(storage, java, args[1]);
        return;
    }

    if (args.FirstOrDefault() == "launcher-game")
    {
        var (start, label) = await LauncherGameChecks.PrepareLiveAsync(storage, java, args[1], args[2], args[3], progress, args[4..]);
        using var launchPaths = JavaLaunchPaths.Prepare(start, storage.Home);
        await ProbeAsync(start, label);
        return;
    }

    if (args.FirstOrDefault() == "arclight")
    {
        var variant = args[1];
        var source = Path.GetFullPath(args[2]);
        var expectedGame = args.ElementAtOrDefault(4) ?? "1.21.1";
        int expectedJava = PackInspector.JavaFor(expectedGame);
        var archivePath = Path.Combine(storage.Home, $"Arclight-{variant}.zip");
        using (var archive = ZipFile.Open(archivePath, ZipArchiveMode.Create))
            archive.CreateEntryFromFile(source, "Сборка/renamed-1.20.1.jar");
        var server = await storage.ImportAsync(archivePath);
        var root = storage.Root(server);
        var info = PackInspector.Inspect(root);
        Require(info is { Loader: "Arclight", Entry: { Kind: EntryKind.Jar, File: "renamed-1.20.1.jar" } } &&
            info.Minecraft == expectedGame && info.Java == expectedJava &&
            info.Findings.Any(line => line.StartsWith($"Arclight · {variant} ", StringComparison.Ordinal)), "Unexpected Arclight launch profile.");
        var entry = info.Entry!;
        var runtime = args.Length > 3 ? Path.GetFullPath(args[3]) : await java.EnsureAsync(info.Java, progress);
        Require(await JavaManager.TestAsync(runtime, info.Java, default, storage.Home), "Arclight test runtime does not match the selected Java version.");
        var start = JavaManager.ProcessInfo(runtime, root);
        foreach (var flag in new[] { "-Xms256M", "-Xmx1024M", "-jar", Path.Combine(root, entry.File) }.Concat(entry.Arguments))
            start.ArgumentList.Add(flag);
        using var launchPaths = JavaLaunchPaths.Prepare(start, storage.Home);
        await ProbeAsync(start, $"Arclight {variant} {info.Minecraft}");
        Require(PackInspector.Inspect(root) is { Loader: "Arclight", Entry.File: "renamed-1.20.1.jar" } after && after.Java == expectedJava,
            "Arclight dependencies replaced the selected server after launch.");
        return;
    }

    if (args.FirstOrDefault() == "world-choice")
    {
        var start = await WorldChoiceChecks.PrepareLiveAsync(storage, args[1], args[2], args[3], args.ElementAtOrDefault(4));
        var work = start.WorkingDirectory;
        var originalJar = start.ArgumentList[3];
        using (JavaLaunchPaths.Prepare(start, storage.Home)) await ProbeAsync(start, "Vanilla 1.20.1 selected by world");
        Require(File.Exists(originalJar) && !Directory.EnumerateFiles(work).Any(JavaLaunchPaths.IsFileAlias),
            "The Unicode JAR was deleted or an alias survived after the process exited.");
        return;
    }

    if (args.FirstOrDefault() == "managed-repair")
    {
        var (start, label) = await ManagedEntryChecks.PrepareLiveAsync(storage, java, args[1], args[2], progress,
            keepArguments: args.ElementAtOrDefault(3) == "library");
        using var launchPaths = JavaLaunchPaths.Prepare(start, storage.Home);
        await ProbeAsync(start, label);
        return;
    }

    if (args.FirstOrDefault() == "launcher-game-process")
    {
        await LauncherGameChecks.CheckStartupAsync(storage, java, args[1], progress);
        return;
    }

    if (args.FirstOrDefault() == "serverpackcreator")
    {
        await ServerPackCreatorChecks.PrepareLiveAsync(storage, java, args[1], args[2], args[3], args.ElementAtOrDefault(4) == "legacy", progress);
        return;
    }

    if (args.FirstOrDefault() == "import")
    {
        await ImportChecks.RunAsync(storage);
        await TarImportChecks.RunAsync(new Storage(Path.Combine(directory, "tar-import")));
        return;
    }

    if (args.FirstOrDefault() == "sessions")
    {
        await SessionChecks.RunAsync(directory, args[1]);
        return;
    }

    if (args.FirstOrDefault() == "single-file")
    {
        await SessionChecks.RunSingleFileAsync(storage, args[1], args[2], args.ElementAtOrDefault(3));
        return;
    }

    if (args.FirstOrDefault() == "memory")
    {
        await MemoryChecks.RunLiveAsync(storage, java, args[1], args.ElementAtOrDefault(2));
        return;
    }

    if (args.FirstOrDefault() == "backup-recovery")
    {
        await UiChecks.OnUiThreadAsync(() => BackupRecoveryChecks.RunAsync(directory, args[1]), 100);
        return;
    }

    if (args.FirstOrDefault() == "backup-crash-client")
    {
        await BackupRecoveryChecks.RunClientAsync(storage, args[1], args[2]);
        return;
    }

    if (args.FirstOrDefault() == "session-client")
    {
        await SessionChecks.RunClientAsync(storage, args[1]);
        return;
    }

    if (args.FirstOrDefault() is "install" or "bootstrap-repair")
    {
        var family = args[1];
        var version = args[2];
        var build = args.ElementAtOrDefault(3) ?? "";
        var installer = new Installer(storage, java);
        var server = args[0] == "bootstrap-repair"
            ? await BootstrapChecks.PrepareRepairLiveAsync(storage, java, args[4], family, version, build, progress)
            : storage.Servers.FirstOrDefault(s => s.Name == $"Integration {family} {version}") ??
                await installer.CreateAsync($"Integration {family} {version}", version, family, build, progress);
        var root = storage.Root(server);
        var info = PackInspector.Inspect(root);
        Console.WriteLine($"{info.Description}: {info.Loader} {info.LoaderVersion}, Minecraft {info.Minecraft}, Java {info.Java}, {info.Entry}");
        Require(info.Minecraft == version && info.Loader == family && info.Entry is not null, $"{family} was not identified.");
        Require(!ServerFiles.AcceptedEula(root), "Deployment accepted the EULA.");
        if (family == "Folia")
        {
            var loose = Directory.CreateDirectory(Path.Combine(directory, "folia-unmanaged-" + Guid.NewGuid().ToString("N"))).FullName;
            File.Copy(Path.Combine(root, "server.jar"), Path.Combine(loose, "server.jar"));
            Require(PackInspector.Inspect(loose) is { Loader: "Folia", Entry: { Kind: EntryKind.Jar } } imported &&
                imported.Minecraft == version && imported.Java == info.Java, "A standalone Folia JAR was not recognized with a generic name.");
        }
        var executable = await java.EnsureAsync(info.Java, progress);
        var psi = JavaManager.ProcessInfo(executable, root);
        var launcher = info.Entry!;
        psi.ArgumentList.Add("-Xms256M");
        psi.ArgumentList.Add("-Xmx2048M");
        if (launcher.Kind == EntryKind.Jar)
        {
            psi.ArgumentList.Add("-jar");
            psi.ArgumentList.Add(launcher.File);
        }
        else if (launcher.Kind == EntryKind.Arguments) psi.ArgumentList.Add("@" + launcher.File);
        else throw new IOException("Unexpected loader entry.");
        psi.ArgumentList.Add("nogui");
        using var launchPaths = JavaLaunchPaths.Prepare(psi, storage.Home);
        await ProbeAsync(psi, $"{family} {version}");
        return;
    }

    if (args.FirstOrDefault() == "mrpack")
    {
        var path = Path.Combine(directory, $"sample-{Guid.NewGuid():N}.mrpack");
        using (var zip = ZipFile.Open(path, ZipArchiveMode.Create))
        {
            Write("modrinth.index.json", """
                {"formatVersion":1,"game":"minecraft","versionId":"sample","name":"Sample pack",
                 "dependencies":{"minecraft":"1.21.11","fabric-loader":"0.20.1"},
                 "files":[{"path":"mods/client-only.jar","env":{"server":"unsupported"},"downloads":[]},
                          {"path":"mods/optional.jar","env":{"server":"optional"},"downloads":[]}]}
                """);
            Write("overrides/config/example.properties", "example=general");
            Write("server-overrides/config/example.properties", "example=server");
            Write("client-overrides/options.txt", "client");
            void Write(string entry, string text)
            {
                using var stream = zip.CreateEntry(entry).Open();
                using var writer = new StreamWriter(stream);
                writer.Write(text);
            }
        }
        var imported = await storage.ImportAsync(path);
        Require(PackInspector.Inspect(storage.Root(imported)).Kind == PackKind.ClientPack, "Unprepared .mrpack misclassified.");
        var installed = await new Installer(storage, java).PrepareModrinthAsync(storage.Root(imported), "", false, progress);
        var root = storage.Root(installed);
        var info = PackInspector.Inspect(root);
        Require(info is { Kind: PackKind.Server, Loader: "Fabric", LoaderVersion: "0.20.1", Minecraft: "1.21.11", Java: 21 },
            "Prepared Fabric launcher not recognized.");
        Require(File.ReadAllText(Path.Combine(root, "config/example.properties")) == "example=server" &&
            !File.Exists(Path.Combine(root, "options.txt")) && !Directory.Exists(Path.Combine(root, "mods")),
            "Wrong Modrinth filters or override order.");
        Console.WriteLine("Modrinth import, server conversion, overrides and platform filters verified.");
        return;
    }

    if (args.FirstOrDefault() == "process")
    {
        var source = Path.Combine(directory, "test-input-" + Guid.NewGuid().ToString("N"));
        await ConsoleFixturePack.CreateAsync(source);
        var fixture = await storage.ImportAsync(source, "BAT process fixture");
        fixture.Java = 8;
        var root = storage.Root(fixture);
        ServerFiles.Set(root, "eula", "true", "eula.txt"); // Synthetic test protocol, no Minecraft binaries are present.
        ServerFiles.Set(root, "server-port", "25683");
        var script = Path.Combine(root, "run.bat");
        var before = await File.ReadAllBytesAsync(script);
        var plan = PackInspector.Inspect(root);
        Require(plan.Entry?.OriginalScript == "run.bat", "Original BAT not found.");
        await java.EnsureAsync(8, progress);
        try
        {
            await new ServerProcess(storage, fixture).StartAsync(plan, java);
            throw new Exception("Script ran without approval.");
        }
        catch (IOException ex) when (ex.Message.Contains("подтвердите")) { Console.WriteLine("Unapproved BAT blocked."); }
        fixture.ScriptApproval = await ServerProcess.ScriptDigestAsync(script);
        await Run(fixture, plan, 1);
        await Run(fixture, plan, 1);
        var after = await File.ReadAllBytesAsync(script);
        Require(before.SequenceEqual(after), "Original BAT was changed.");
        return;
    }

    if (args.FirstOrDefault() == "fixtures")
    {
        PlayerHeadChecks.Verify();
        ClassPathChecks.Run(storage);
        ArgumentLaunchChecks.Run(storage);
        ShellLaunchChecks.Run(storage);
        PowerShellLaunchChecks.Run(storage);
        LaunchMetadataChecks.Run(storage);
        await WorldChoiceChecks.RunAsync(storage);
        await ManagedEntryChecks.RunAsync(storage);
        LinkedLauncherChecks.Run(storage);
        ModJavaChecks.Run(storage);
        ModDependencyChecks.Run(storage);
        UiChecks.CheckJavaMismatchDiagnostics();
        BackupChecks.Run(storage);
        WhitelistChecks.Run(storage);
        AddonChecks.Run(storage);
        await ModArtworkChecks.RunAsync(storage);
        ConfigurationChecks.Run(storage);
        await PrismChecks.RunAsync(storage);
        await BootstrapChecks.RunAsync(storage);
        await ServerPackCreatorChecks.RunAsync(storage);
        IdlePauseChecks.Run(storage);
        MemoryChecks.Run(storage);
        ConsoleChecks.Run(storage);
        await ForgeStarterChecks.RunAsync(storage);
        var source = Path.Combine(directory, "test-input-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(Path.Combine(source, "nested", "twice", "mods"));
        var realRoot = Path.Combine(source, "nested", "twice");
        await File.WriteAllTextAsync(Path.Combine(realRoot, "server.properties"), "server-port=25577");
        var server = await storage.ImportAsync(source, "Folder integration");
        Require(server.Folder == Path.Combine("nested", "twice"), "Failed nested root.");
        Require(PackInspector.Inspect(storage.Root(server)).Kind == PackKind.Incomplete, "Wrong pack kind.");
        var modPath = Path.Combine(storage.Root(server), "mods", "test-client.jar");
        using (var jar = ZipFile.Open(modPath, ZipArchiveMode.Create))
        using (var data = new StreamWriter(jar.CreateEntry("fabric.mod.json").Open()))
            data.Write("""{"name":"Example client mod","version":"2.0","environment":"client"}""");
        var mod = ServerFiles.Mods(storage.Root(server)).Single();
        Require(mod is { Enabled: true, Side: "Клиент", Version: "2.0" }, "Incorrect mod metadata.");
        ServerFiles.ToggleMod(storage, server, mod);
        Require(!File.Exists(modPath) && File.Exists(modPath + ".disabled") && !ServerFiles.Mods(storage.Root(server)).Single().Enabled &&
            !Directory.Exists(Path.Combine(storage.Data, "backups", server.Id, "changes")), "The mod was not disabled in place.");
        ServerFiles.ToggleMod(storage, server, ServerFiles.Mods(storage.Root(server)).Single());
        Require(File.Exists(modPath), "Mod was not restored to mods.");
        var backup = ServerFiles.Backup(storage, server);
        ServerFiles.Set(storage.Root(server), "server-port", "25578");
        var preserved = ServerFiles.Restore(storage, server, backup);
        Require(ServerFiles.Port(storage.Root(server)) == 25577, "Restore did not apply.");
        Require(ServerFiles.Port(Path.Combine(preserved, server.Folder)) == 25578, "Restore lost previous state.");
        var returned = ServerFiles.RestorePrevious(storage, server, preserved);
        Require(ServerFiles.Port(storage.Root(server)) == 25578 && Directory.Exists(preserved)
            && ServerFiles.Port(Path.Combine(returned, server.Folder)) == 25577
            && ServerFiles.RestoreHistory(storage, server).Length == 2,
            "Undo did not preserve both states.");
        await RestoreChecks.RunAsync(storage, server, backup);
        var malicious = Path.Combine(source, "invalid.zip");
        using (var zip = ZipFile.Open(malicious, ZipArchiveMode.Create)) zip.CreateEntry("../outside.txt");
        try { await storage.ImportAsync(malicious); throw new Exception("Path traversal was accepted."); }
        catch (IOException ex) when (ex.Message.Contains("путь")) { Console.WriteLine("ZIP traversal blocked"); }
        var moved = new Storage(Path.Combine(directory, "reopened at another path"));
        Storage.CopyTree(Path.Combine(storage.Data, "config"), Path.Combine(moved.Data, "config"));
        Storage.CopyTree(storage.Slot(server), moved.Slot(server));
        moved = new Storage(moved.Home);
        var reopened = moved.Servers.Single(s => s.Id == server.Id);
        Require(moved.Root(reopened) != storage.Root(server) && ServerFiles.Port(moved.Root(reopened)) == ServerFiles.Port(storage.Root(server)),
            "Portable paths failed.");
        Console.WriteLine("Folder import, traversal protection, mod metadata/toggle, backup and restore verified.");
        return;
    }

    throw new ArgumentException("Expected action fixtures, java, ui, network, import, sessions, backup-recovery, process, mrpack or install.");

    async Task ProbeAsync(ProcessStartInfo psi, string label)
    {
        using var child = Process.Start(psi)!;
        child.StandardInput.Close();
        using var limit = new CancellationTokenSource(TimeSpan.FromMinutes(8));
        var stdOut = child.StandardOutput.ReadToEndAsync(limit.Token);
        var stdErr = child.StandardError.ReadToEndAsync(limit.Token);
        string logs;
        try
        {
            await child.WaitForExitAsync(limit.Token);
            logs = (await stdOut) + (await stdErr);
        }
        finally { if (!child.HasExited) child.Kill(entireProcessTree: true); }
        var log = Path.Combine(storage.Data, "logs", "probe-" + label.Replace(' ', '-') + ".log");
        await File.WriteAllTextAsync(log, logs);
        var lines = logs.Split('\n');
        Console.WriteLine(string.Join('\n', lines.TakeLast(12)));
        Require(logs.Contains("eula.txt", StringComparison.OrdinalIgnoreCase) && logs.Contains("EULA", StringComparison.OrdinalIgnoreCase) &&
            !logs.Contains("ManifestEntryVerifier", StringComparison.OrdinalIgnoreCase), $"{label} did not reach the EULA gate. See {log}.");
        Console.WriteLine($"{label}: runtime reached its own EULA gate ({child.ExitCode}).");
    }

    async Task Run(Server server, PackInfo info, int minutes)
    {
        var session = new ServerProcess(storage, server);
        await session.StartAsync(info, java, progress);
        var until = DateTime.UtcNow.AddMinutes(minutes);
        try
        {
            while (session.Running && !session.Ready && DateTime.UtcNow < until)
            {
                Console.WriteLine(session.Console.LastOrDefault());
                await Task.Delay(4000);
            }
            Require(session.Ready && await ServerFiles.CheckLocalAsync(storage.Root(server)),
                $"Server not ready: {session.LastError} {string.Join('\n', session.Console.TakeLast(15))}");
            Console.WriteLine($"READY {info.Loader} {info.Minecraft}, RAM {session.Sample().Ram / 1048576} MiB");
            await session.SendAsync("list");
            await Task.Delay(800);
            Require(session.Console.Any(line => line.Contains("players online", StringComparison.OrdinalIgnoreCase)), "Console did not receive list reply.");
            var result = await session.StopAsync();
            Require(result is { Requested: true, Saved: true }, "Server did not shut down cleanly.");
            Console.WriteLine("Graceful stop confirmed.");
        }
        finally
        {
            if (session.Running) { await session.TerminateAsync(); await session.Completion!; }
        }
    }
}
