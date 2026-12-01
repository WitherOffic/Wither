using System.Diagnostics;
using System.IO;
using WitherServerManager;

internal static class SessionChecks
{
    internal static async Task RunSingleFileAsync(Storage storage, string executable, string javaHome, string? java17)
    {
        var app = Path.Combine(storage.Home, "Портативный менеджер.exe");
        File.Copy(executable, app);
        var fixture = Path.Combine(storage.Home, "Тестовый сервер");
        await ConsoleFixturePack.CreateAsync(fixture);
        var library = Directory.CreateDirectory(Path.Combine(fixture, "Библиотеки")).FullName;
        File.Move(Path.Combine(fixture, "server.jar"), Path.Combine(library, "entry.jar"));
        var shell = Path.Combine(fixture, "start.sh");
        File.Move(Path.Combine(fixture, "run.bat"), shell);
        File.WriteAllText(shell, "#!/bin/sh\ncd -- \"$(dirname -- \"$0\")\" || exit 1\nexec java \\\n  @\"server settings.args\"\n");
        File.WriteAllText(Path.Combine(fixture, "server settings.args"), "-Xmx256M --class-path='Библиотеки/*' ConsoleFixture nogui\n");
        var java = new JavaManager(storage);
        Storage.CopyTree(javaHome, java.Runtime(8));
        var server = await storage.ImportAsync(fixture);
        var root = storage.Root(server);
        if (PackInspector.Inspect(root) is not { Java: 8, Entry: { Kind: EntryKind.ClassPath, ArgumentSource: "server settings.args" } entry })
            throw new InvalidOperationException("Could not resolve Java 8 through the shell launcher's classpath.");
        var classPath = PackInspector.ClassPathArgument(entry, root, root);
        await RunPackagedSessionAsync(storage, app, server, root, java.Runtime(8), 8,
            [..entry.Jvm, "-cp", classPath, entry.File, ..entry.Arguments]);
        Console.WriteLine("The isolated EXE hosted the classpath from a shell argument file, accepted commands, and saved on stop.");

        if (java17 is null) return;
        Storage.CopyTree(java17, java.Runtime(17));
        const string unixFile = "libraries/net/minecraftforge/forge/1.20.1-47.4.13/unix_args.txt";
        var unix = Path.Combine(root, unixFile);
        Directory.CreateDirectory(Path.GetDirectoryName(unix)!);
        File.WriteAllText(Path.Combine(root, "libraries", "a.jar"), "");
        File.WriteAllText(Path.Combine(root, "libraries", "b.jar"), "");
        File.Copy(Path.Combine(root, "Библиотеки", "entry.jar"), Path.Combine(root, "forge-1.20.1-47.4.13-shim.jar"));
        const string original = "-DlegacyClassPath=libraries/a.jar:libraries/b.jar -jar forge-1.20.1-47.4.13-shim.jar\n";
        File.WriteAllText(unix, original);
        File.WriteAllText(Path.Combine(root, "start.sh"), $"#!/bin/sh\nexec java @{unixFile} \"$@\"\n");
        Check(PackInspector.Inspect(root) is { Loader: "Forge", Java: 17, Entry: { Kind: EntryKind.Arguments } launch } &&
            PackInspector.IsUnixLoaderArguments(launch.File), "The imported Linux launcher was not recognized.");
        await RunPackagedSessionAsync(storage, app, server, root, java.Runtime(17), 17,
            ["-Dfixture.java=17", "@" + unix, "--expect-windows-libraries"], unix);
        Check(File.ReadAllText(unix) == original && !File.Exists(Path.Combine(Path.GetDirectoryName(unix)!, "win_args.txt")),
            "The packaged controller wrote to the launcher files.");
        Console.WriteLine("The isolated EXE launched from converted Linux arguments on Java 17 and left the originals unchanged.");
    }

    static async Task RunPackagedSessionAsync(Storage storage, string app, Server server, string root, string runtime, int version,
        string[] args, string? unix = null)
    {
        ServerFiles.Set(root, "eula", "true", "eula.txt"); // Only the Java test class is started.
        ServerFiles.Set(root, "server-ip", "127.0.0.1");
        ServerFiles.Set(root, "server-port", "25683");
        var key = Guid.NewGuid().ToString("N");
        using var deadline = new CancellationTokenSource(TimeSpan.FromSeconds(30));
        using var listener = SessionProtocol.Listen(SessionProtocol.SetupPipe(key));
        var start = new ProcessStartInfo(app) { UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = storage.Home };
        foreach (var argument in new[] { SessionProtocol.HostArgument, storage.Home, server.Id, key }) start.ArgumentList.Add(argument);
        start.Environment["DOTNET_ROOT"] = Path.Combine(storage.Home, "missing-dotnet");
        start.Environment["DOTNET_BUNDLE_EXTRACT_BASE_DIR"] = Path.Combine(storage.Home, "bundle-cache");
        start.Environment["PATH"] = Environment.SystemDirectory;
        using var process = Process.Start(start) ?? throw new IOException("Could not run the single-file controller.");
        var session = new ServerProcess(storage, server, supervised: true);
        try
        {
            await listener.WaitForConnectionAsync(deadline.Token);
            await SessionProtocol.WriteAsync(listener, new SessionLaunch(Path.Combine(runtime, "bin", "java.exe"),
                root, root, null, args, [], JavaVersion: version, UnixLoaderArguments: unix), deadline.Token);
            var response = await SessionProtocol.ReadAsync<SessionReply>(listener, deadline.Token);
            Check(response.Error is null && session.AttachSession(), response.Error ?? "Cannot attach to the packaged controller.");
            await UntilAsync(() => session.Ready && session.ActiveJava == version);
            await session.SendAsync("list");
            await UntilAsync(() => session.Console.Any(line => line.Contains("players online", StringComparison.Ordinal)));
            Check(await session.StopAsync(TimeSpan.FromSeconds(10)) is { Code: 0, Saved: true } result && result.JavaVersion == version,
                "The packaged controller did not preserve the runtime version or save at shutdown.");
            await process.WaitForExitAsync(deadline.Token);
            Check(process.ExitCode == 0, "Packaged controller did not exit cleanly.");
        }
        finally
        {
            session.DetachSession();
            if (!process.HasExited) process.Kill(entireProcessTree: true);
        }
    }

    public static async Task RunAsync(string work, string javaHome)
    {
        var folder = Path.Combine(work, "supervised-" + Guid.NewGuid().ToString("N"));
        var storage = new Storage(folder);
        var fixture = Path.Combine(folder, "fixture");
        await ConsoleFixturePack.CreateAsync(Path.Combine(fixture, "Папка сервера"), quietReady: true);
        Storage.CopyTree(Path.GetFullPath(javaHome), new JavaManager(storage).Runtime(8));
        var server = await storage.ImportAsync(fixture, "Supervised process fixture");
        server.Java = 8;
        server.EulaApproved = true;
        server.Entry = "run.bat";
        var root = storage.Root(server);
        Check(Path.GetFileName(root) == "Папка сервера", "The imported session did not use its nested working folder.");
        ServerFiles.Set(root, "eula", "true", "eula.txt"); // This fixture contains no Minecraft binaries.
        ServerFiles.Set(root, "server-ip", "127.0.0.1");
        ServerFiles.Set(root, "server-port", "25683");
        File.AppendAllText(Path.Combine(root, "run.bat"), "if errorlevel 1 exit /b 1\r\n");
        server.ScriptApproval = await ServerProcess.ScriptDigestAsync(Path.Combine(root, "run.bat"));
        storage.Save();

        var args = new ProcessStartInfo(Environment.ProcessPath!) { UseShellExecute = false, CreateNoWindow = true };
        args.ArgumentList.Add("session-client");
        args.ArgumentList.Add(server.Id);
        args.Environment["WITHER_TEST_STORAGE"] = storage.Home;
        using var oldClient = Process.Start(args) ?? throw new InvalidOperationException("Cannot start the test manager.");
        var recovered = new ServerProcess(new Storage(folder), server, supervised: true);
        try
        {
            await UntilAsync(() => File.Exists(Path.Combine(storage.Home, "fixture-ready")));
            var before = SessionProtocol.ReadRecord(storage, server);
            Check(before is { Exit: null, Child: not null } && before.Owner.IsAlive() && before.Child.IsAlive(),
                "Missing independently running controller or Java shell.");
            Check(before!.Manager?.Id == oldClient.Id, "The session did not track the manager that launched it.");
            using var batch = before.Child!.Open()!;
            using var javaChild = JavaChild(root);
            Check(batch.ProcessName == "cmd" && javaChild.ProcessName == "java" && batch.Id != javaChild.Id,
                "The regression test did not launch a distinct CMD and Java process.");
            Check(recovered.AttachSession(), "The active controller could not report its status.");
            await UntilAsync(() => recovered.Ready && recovered.Network?.Kind == LocalStatusKind.Minecraft &&
                recovered.Console.Any(line => line.Contains("локальную проверку Minecraft", StringComparison.Ordinal)));
            Check(recovered.Sample().Ram > 0 && recovered.ActiveNetworkDirectory == root, "Reattachment did not restore metrics or working directory.");
            Check(recovered.TickPause == IdleTickState.Paused, "Reattachment lost the pause reported by the running server.");
            await recovered.SendAsync("report-player-join");
            await UntilAsync(() => recovered.TickPause == IdleTickState.Resumed);
            await recovered.SendAsync("report-idle-chat");
            await UntilAsync(() => recovered.Console.Any(line => line.Contains("<PlayerOne>", StringComparison.Ordinal)));
            Check(recovered.TickPause == IdleTickState.Resumed, "Player chat was interpreted as a new server pause.");

            var other = new Storage(Path.Combine(folder, "other-installation"));
            var otherPath = SessionProtocol.RecordPath(other, server);
            Directory.CreateDirectory(Path.GetDirectoryName(otherPath)!);
            File.Copy(SessionProtocol.RecordPath(storage, server), otherPath);
            try
            {
                new ServerProcess(other, server, supervised: true).AttachSession();
                throw new InvalidOperationException("A copied portable directory connected to the original process.");
            }
            catch (IOException ex) when (ex.Message.Contains("другой папке", StringComparison.Ordinal)) { }

            try
            {
                ServerFiles.Backup(storage, server);
                throw new InvalidOperationException("Backup read the live state without stopping the server.");
            }
            catch (IOException ex) when (ex.Message.Contains("Остановите", StringComparison.Ordinal)) { }

            await recovered.SendAsync("list");
            await UntilAsync(() => recovered.Console.Any(line => line.Contains("players online", StringComparison.Ordinal)));
            await UntilAsync(() => recovered.Sample().Tps is > 17 and < 19);
            var tracked = SessionProtocol.ReadRecord(storage, server);
            Check(tracked?.Owner == before.Owner && tracked.Child == before.Child, "Reattachment started a replacement process.");
            oldClient.Kill(entireProcessTree: false);
            await oldClient.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(5));
            await UntilAsync(() => !recovered.Running && !before.Owner.IsAlive() && batch.HasExited && javaChild.HasExited);
            Check(SessionProtocol.ReadRecord(storage, server)?.Exit is { Code: 0, Saved: true, Requested: true, ManagerClosed: true } &&
                File.Exists(Path.Combine(root, "world", "saved-at-stop.txt")), "Forced manager exit did not save or persist the stop.");

            await recovered.StartAsync(PackInspector.Inspect(root), new JavaManager(storage));
            await UntilAsync(() => recovered.Ready);
            Check(recovered.TickPause == IdleTickState.Unobserved, "A fresh process inherited the prior pause state.");
            Check(SessionProtocol.ReadRecord(storage, server)?.Key != before.Key, "A new start reused the stopped session.");
            Check(await recovered.StopAsync(TimeSpan.FromSeconds(10)) is { Saved: true }, "Restarted server did not stop normally.");
            await recovered.StartAsync(PackInspector.Inspect(root), new JavaManager(storage));
            await UntilAsync(() => recovered.Ready);
            var contained = SessionProtocol.ReadRecord(storage, server)!;
            using (var controller = contained.Owner.Open()!)
            using (var wrapper = contained.Child!.Open()!)
            using (var java = JavaChild(root))
            {
                controller.Kill(entireProcessTree: false);
                await UntilAsync(() => !recovered.Running && controller.HasExited && wrapper.HasExited && java.HasExited);
            }
            Console.WriteLine("Closing the manager saved the world and ended Java and CMD. Killing its controller also removed both processes.");
            server.Entry = "";
            foreach (var (argument, savingFailed) in new[] { ("--no-save-at-stop", false), ("--fail-save-at-stop", true) })
            {
                server.CustomJavaArguments = "-Xmx256M -jar server.jar " + argument;
                storage.Save();
                await recovered.StartAsync(PackInspector.Inspect(root), new JavaManager(storage));
                await UntilAsync(() => recovered.Ready);
                await recovered.SendAsync("save-all");
                await UntilAsync(() => recovered.Console.Contains("Saved the game"));
                var failed = await recovered.StopAsync(TimeSpan.FromSeconds(10));
                Check(failed is { Code: 0, Requested: true, Saved: false } && failed.SavingFailed == savingFailed &&
                    failed == SessionProtocol.ReadRecord(storage, server)?.Exit, "Stale save output or a failed save was accepted at shutdown.");
            }
            await CheckStopDeadlineAsync(storage, server, args);
            Console.WriteLine("Session metrics, measured TPS, player list, isolation, restart and save results verified.");
        }
        finally
        {
            if (!oldClient.HasExited)
            {
                oldClient.Kill(entireProcessTree: false);
                await oldClient.WaitForExitAsync();
            }
            if (recovered.AttachSession())
            {
                try { await recovered.StopAsync(TimeSpan.FromSeconds(8)); }
                catch (IOException) { await recovered.TerminateAsync(); }
            }
            recovered.DetachSession();
        }
    }

    static Process JavaChild(string root) =>
        Process.GetProcessById(int.Parse(File.ReadAllText(Path.Combine(root, "fixture-pid.txt"))));

    static async Task CheckStopDeadlineAsync(Storage storage, Server server, ProcessStartInfo arguments)
    {
        server.CustomJavaArguments = "-Xmx256M -jar server.jar --ignore-stop";
        storage.Save();
        var marker = Path.Combine(storage.Home, "fixture-ready");
        File.Delete(marker);
        using var client = Process.Start(arguments) ?? throw new IOException("Could not start the unresponsive test instance.");
        await UntilAsync(() => File.Exists(marker) || client.HasExited);
        Check(!client.HasExited, "The unresponsive fixture did not start.");
        var session = SessionProtocol.ReadRecord(storage, server)!;
        using var controller = session.Owner.Open()!;
        using var java = JavaChild(storage.Root(server));
        try
        {
            client.Kill(entireProcessTree: false);
            await Task.WhenAll(controller.WaitForExitAsync(), java.WaitForExitAsync()).WaitAsync(TimeSpan.FromSeconds(42));
            Check(SessionProtocol.ReadRecord(storage, server)?.Exit is { Requested: true, ManagerClosed: true, Saved: false } &&
                File.ReadAllText(storage.ServerLog(server)).Contains("Штатная остановка не завершилась."),
                "The watchdog did not record the forced stop of the unresponsive server.");
            Console.WriteLine("The manager closed an unresponsive Java server after the shutdown deadline.");
        }
        finally
        {
            if (!client.HasExited) client.Kill(entireProcessTree: false);
            if (!controller.HasExited) controller.Kill(entireProcessTree: false);
        }
    }

    public static async Task RunClientAsync(Storage storage, string id)
    {
        var server = storage.Servers.Single(item => item.Id == id);
        var session = new ServerProcess(storage, server, supervised: true);
        await session.StartAsync(PackInspector.Inspect(storage.Root(server)), new JavaManager(storage));
        await UntilAsync(() => session.Ready);
        await session.SendAsync("report-idle-pause");
        await UntilAsync(() => session.TickPause == IdleTickState.Paused);
        File.WriteAllText(Path.Combine(storage.Home, "fixture-ready"), "ready");
        await Task.Delay(Timeout.Infinite);
    }

    static async Task UntilAsync(Func<bool> predicate)
    {
        var deadline = DateTime.UtcNow.AddSeconds(15);
        while (!predicate() && DateTime.UtcNow < deadline) await Task.Delay(75);
        Check(predicate(), "Timed out waiting for the test server session.");
    }

    static void Check(bool valid, string message)
    {
        if (!valid) throw new InvalidOperationException(message);
    }
}
