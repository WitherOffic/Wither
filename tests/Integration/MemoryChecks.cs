using System.Diagnostics;
using System.IO;
using System.Net;
using System.Net.Sockets;
using WitherServerManager;

internal static class MemoryChecks
{
    internal static void Run(Storage storage)
    {
        var automatic = new HeapRequest(0, 0, 4096, 0);
        var capacity = LaunchMemory.Capacity(8192, 5200, [(2048, 900), (1024, 1400)]);
        Check(capacity == 1492 && automatic.Resolve(capacity) == new LaunchHeap(1024, 1492),
            "Existing Java processes' future memory and Windows headroom were not included.");
        Check(new HeapRequest(0, 256, 8192, 0).Resolve(100) == new LaunchHeap(256, 256), "An explicit Xmx was capped by the automatic planner.");
        Check(new HeapRequest(4096, 0, 2048, 0).Resolve(6200) == new LaunchHeap(4096, 4096), "A locked Xms was lost.");
        Check(new HeapRequest(0, 768, 0, -1).Resolve(0) == new LaunchHeap(0, 768), "An unmanaged command received heap arguments.");
        try
        {
            automatic.Resolve(490);
            throw new InvalidOperationException("An automatic launch could spend reserved memory.");
        }
        catch (ServerLaunchException ex) when (ex.Issue.Kind == ServerIssueKind.Memory) { }

        var root = Directory.CreateDirectory(Path.Combine(storage.Home, "heap-fixture")).FullName;
        var mods = Directory.CreateDirectory(Path.Combine(root, "mods")).FullName;
        for (int i = 0; i < 25; i++) File.WriteAllText(Path.Combine(mods, $"fixture-{i}.jar"), "");
        File.WriteAllText(Path.Combine(mods, "ignored.jar.disabled"), "");
        Check(LaunchMemory.Target(root) == 4096, "The active mod count did not affect heap recommendations.");
        var server = new Server();
        var installed = Directory.CreateDirectory(storage.Root(server)).FullName;
        File.WriteAllText(Path.Combine(installed, "user_jvm_args.txt"), "-Xms128M -Xmx2G # stray comment with a quote \"\n");
        File.WriteAllText(Path.Combine(installed, "win_args.txt"), """
            --class-path "path with spaces"
            '-Xmx640M' # keep pack-defined memory
            -jar server.jar -Xmx900M
            """);
        var plan = new PackInfo(PackKind.Server, "1.21.11", "Forge", "61.2.4", 21, "",
            new(EntryKind.Arguments, "win_args.txt", [], []), []);
        var session = new ServerProcess(storage, server);
        Check(session.PreviewHeap(plan, checkCapacity: false) == new LaunchHeap(128, 640), "The effective JVM heap from the launch file was not recognized.");
        server.MaxRam = 1024;
        try
        {
            _ = session.PreviewHeap(plan, checkCapacity: false);
            throw new InvalidOperationException("The manager accepted a memory limit shadowed by the argument file.");
        }
        catch (ServerLaunchException ex) when (ex.Issue.Kind == ServerIssueKind.Memory) { }
        Console.WriteLine("Heap defaults, protected headroom, fixed settings and mod counts verified.");
    }

    internal static async Task RunLiveAsync(Storage storage, JavaManager java, string runtime8, string? runtime21)
    {
        var fixture = Path.Combine(storage.Home, "heap-test-pack");
        await ConsoleFixturePack.CreateAsync(fixture);
        Storage.CopyTree(runtime8, java.Runtime(8));
        if (runtime21 is not null) Storage.CopyTree(runtime21, java.Runtime(21));
        var first = await MakeServerAsync("First JVM", 768, FreePort());
        var secondPort = FreePort();
        while (secondPort == ServerFiles.Port(storage.Root(first))) secondPort = FreePort();
        var second = await MakeServerAsync("Second JVM", 0, secondPort);
        if (runtime21 is not null)
        {
            second.Java = 21;
            second.Entry = "win_args.txt";
            second.Jvm += " -Dfixture.java=21";
            File.WriteAllText(Path.Combine(storage.Root(second), "win_args.txt"), "-jar server.jar\n");
        }
        var pending = new Server { Name = "Synthetic pending reservation" };
        storage.Servers.Add(pending);
        storage.Save();
        var firstPath = storage.Root(first);
        var secondPath = storage.Root(second);
        var one = new ServerProcess(storage, first, supervised: true);
        var two = new ServerProcess(storage, second, supervised: true);
        var observed = one;
        try
        {
            using var current = Process.GetCurrentProcess();
            var artificial = new SessionRecord(Guid.NewGuid().ToString("N"), SessionProtocol.Installation(storage),
                ProcessIdentity.From(current), null, ".", Heap: new LaunchHeap(128, int.MaxValue));
            Directory.CreateDirectory(Path.GetDirectoryName(SessionProtocol.RecordPath(storage, pending))!);
            SessionProtocol.WriteRecord(storage, pending, artificial);
            try
            {
                await two.StartAsync(PackInspector.Inspect(secondPath), java);
                throw new InvalidOperationException("A controller launched an automatic heap with the full budget held by another launch.");
            }
            catch (ServerLaunchException ex) when (ex.Issue.Kind == ServerIssueKind.Memory && !two.Running) { }
            SessionProtocol.WriteRecord(storage, pending, artificial with { Exit = new(0, true, false, false) });

            await Task.WhenAll(one.StartAsync(PackInspector.Inspect(firstPath), java), two.StartAsync(PackInspector.Inspect(secondPath), java));
            await UntilAsync(() => one.Ready && two.Ready);
            var fixedHeap = one.CurrentHeap;
            var auto = two.CurrentHeap;
            Check(fixedHeap == new LaunchHeap(128, 768) && auto is { Min: 128, Max: >= 512 and <= 2048 },
                "The fixed or automatic heap was not retained in the controller record.");
            await Task.WhenAll(AssertFlagsAsync(one, fixedHeap!), AssertFlagsAsync(two, auto!));
            one.DetachSession();
            observed = new ServerProcess(new Storage(storage.Home), first, supervised: true);
            Check(observed.AttachSession() && observed.CurrentHeap == fixedHeap, "The heap reservation did not survive reattachment.");
            await Task.WhenAll(StopAsync(observed), StopAsync(two));
            Check(SessionProtocol.ReadRecord(storage, first) is { Exit.Requested: true } &&
                SessionProtocol.ReadRecord(storage, second) is { Exit.Requested: true }, "Stopped JVMs stayed in the allocation pool.");
            Console.WriteLine($"Real Java 8 and Java {second.Java} received Xmx {fixedHeap!.Max} MiB and Xmx {auto!.Max} MiB. Reattachment and graceful shutdown verified.");
            Console.WriteLine("An outstanding reservation blocked an automatic launch through the real controller. The same launch succeeded after release.");
        }
        finally
        {
            foreach (var session in new[] { observed, two })
            {
                if (!session.Running) continue;
                try { await session.StopAsync(TimeSpan.FromSeconds(8)); }
                catch (IOException) { await session.TerminateAsync(); }
                session.DetachSession();
            }
        }

        async Task<Server> MakeServerAsync(string name, int max, int port)
        {
            var server = await storage.ImportAsync(fixture, name);
            server.Java = 8;
            server.MinRam = 128;
            server.MaxRam = max;
            server.Entry = "server.jar";
            server.Jvm = $"-Dfixture.port={port}";
            var work = storage.Root(server);
            ServerFiles.Set(work, "server-ip", "127.0.0.1");
            ServerFiles.Set(work, "server-port", port.ToString());
            // The fixture contains a test class and does not start Minecraft.
            ServerFiles.Set(work, "eula", "true", "eula.txt");
            storage.Save();
            return server;
        }
    }

    static async Task AssertFlagsAsync(ServerProcess session, LaunchHeap heap)
    {
        await session.SendAsync("report-heap");
        await UntilAsync(() => session.Console.Any(line => line.StartsWith("JVM flags: ", StringComparison.Ordinal) &&
            line.Contains($"-Xms{heap.Min}M", StringComparison.Ordinal) && line.Contains($"-Xmx{heap.Max}M", StringComparison.Ordinal)));
    }

    static async Task StopAsync(ServerProcess session) =>
        Check(await session.StopAsync(TimeSpan.FromSeconds(10)) is { Code: 0, Requested: true, Saved: true }, "A test server could not stop cleanly.");

    static int FreePort()
    {
        using var listener = new TcpListener(IPAddress.Loopback, 0);
        listener.Start();
        return ((IPEndPoint)listener.LocalEndpoint).Port;
    }

    static async Task UntilAsync(Func<bool> predicate)
    {
        using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(15));
        while (!predicate()) await Task.Delay(75, timeout.Token);
    }

    static void Check(bool value, string message)
    {
        if (!value) throw new InvalidOperationException(message);
    }
}
