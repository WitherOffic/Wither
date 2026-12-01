using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;
using WitherServerManager;

internal static class NetworkChecks
{
    public static async Task RunAsync(string work)
    {
        CheckAutomaticPortScope(work);
        const string players = """{"description":{"text":"Local fixture"},"players":{"online":7,"max":24}}""";
        var good = await RespondAsync(Encoding.UTF8.GetBytes(players));
        Check(good is { Kind: LocalStatusKind.Minecraft, Online: 7, Capacity: 24, ResponseMilliseconds: > 0 }, "Status or player counts incorrect.");

        var privateResponse = await RespondAsync(Encoding.UTF8.GetBytes("""{"description":"Private fixture"}"""));
        Check(privateResponse is { Kind: LocalStatusKind.Minecraft, Online: null, Capacity: null }, "Hidden counts turned into reported counts.");
        var invalid = await RespondAsync(Encoding.UTF8.GetBytes("not JSON"));
        Check(invalid.Kind == LocalStatusKind.TcpOnly, "Non-Minecraft listener was reported as a Minecraft server.");
        await OwnershipAsync(IPAddress.Loopback);
        if (Socket.OSSupportsIPv6)
        {
            await OwnershipAsync(IPAddress.IPv6Loopback);
            await OwnershipAsync(IPAddress.Loopback.MapToIPv6());
        }

        using (var listener = new TcpListener(IPAddress.Loopback, 0))
        {
            listener.Start();
            var endpoint = (IPEndPoint)listener.LocalEndpoint;
            var query = MinecraftStatus.QueryAsync(endpoint, enabled: false, default);
            using var client = await listener.AcceptTcpClientAsync().WaitAsync(TimeSpan.FromSeconds(4));
            var buffer = new byte[1];
            int received = await client.GetStream().ReadAsync(buffer).AsTask().WaitAsync(TimeSpan.FromSeconds(4));
            Check(received == 0 && (await query).Kind == LocalStatusKind.StatusDisabled,
                "A server with status disabled still received a query.");
            listener.Stop();
            Check((await MinecraftStatus.QueryAsync(endpoint, enabled: true, default)).Kind == LocalStatusKind.PortUnavailable,
                "A closed port was reported as open.");
        }

        if (Socket.OSSupportsIPv6)
        {
            var root = Path.Combine(work, "ipv6-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(root);
            using var listener = new TcpListener(IPAddress.IPv6Loopback, 0);
            listener.Start();
            File.WriteAllText(Path.Combine(root, "server.properties"), "server-ip=\\:\\:1\n");
            ServerFiles.Set(root, "server-port", ((IPEndPoint)listener.LocalEndpoint).Port.ToString());
            ServerFiles.Set(root, "enable-status", "false");
            var query = ServerFiles.CheckMinecraftAsync(root, default);
            using var client = await listener.AcceptTcpClientAsync().WaitAsync(TimeSpan.FromSeconds(4));
            Check((await query) is { Kind: LocalStatusKind.StatusDisabled, Endpoint.AddressFamily: AddressFamily.InterNetworkV6 },
                "The escaped IPv6 bind address was not resolved locally.");
            ServerFiles.Set(root, "server-ip", "::1");
            Check(ServerFiles.BindHost(root) == "::1", "Saving an IPv6 address did not preserve the value.");
            ServerFiles.Set(root, "server-ip", "198.51.100.50");
            try
            {
                await ServerFiles.CheckMinecraftAsync(root, default);
                throw new InvalidOperationException("Remote address accepted for a local query.");
            }
            catch (IOException ex) when (ex.Message.Contains("этого компьютера", StringComparison.Ordinal)) { }
        }
        Console.WriteLine("Local Minecraft protocol, IPv4/IPv6 socket ownership, counts, disabled status and closed ports verified.");
    }

    static void CheckAutomaticPortScope(string work)
    {
        var storage = new Storage(Path.Combine(work, "automatic-port-" + Guid.NewGuid().ToString("N")));
        var model = new Server { Name = "Automatic port scope" };
        storage.Servers.Add(model);
        var root = storage.Root(model);
        var target = Directory.CreateDirectory(Path.Combine(root, "Рабочая папка")).FullName;
        using var occupied = new TcpListener(IPAddress.Loopback, 0) { ExclusiveAddressUse = true };
        occupied.Start();
        int port = ((IPEndPoint)occupied.LocalEndpoint).Port;
        var original = $"# Preserved\nserver-ip=127.0.0.1\nserver-port={port}\nlevel-name=Test\n";
        File.WriteAllText(Path.Combine(root, "server.properties"), original);
        var file = Path.Combine(target, "server.properties");
        File.WriteAllText(file, original);
        var selection = new AutomaticLocalPort("Рабочая папка", "127.0.0.1", port);
        model.AutomaticPort = selection;
        storage.Save();

        Check(ServerFiles.PrepareAutomaticLocalPort(storage, model, root, new HashSet<int>()) is null &&
            File.ReadAllText(Path.Combine(root, "server.properties")) == original, "Another working directory inherited automatic port permission.");
        ServerFiles.Set(target, "server-ip", "0.0.0.0");
        Check(ServerFiles.PrepareAutomaticLocalPort(storage, model, target, new HashSet<int>()) is null && ServerFiles.Port(target) == port,
            "Changing the address to a network bind did not scope out automatic change.");
        ServerFiles.Set(target, "server-ip", "127.0.0.1");
        model.AutomaticPort = selection with { Port = port == 65535 ? port - 1 : port + 1 };
        Check(ServerFiles.PrepareAutomaticLocalPort(storage, model, target, new HashSet<int>()) is null && ServerFiles.Port(target) == port,
            "An externally edited port was overwritten by an old preference.");
        model.AutomaticPort = selection;
        var reserved = new HashSet<int> { port, port == 65535 ? 1 : port + 1 };
        var replacement = ServerFiles.PrepareAutomaticLocalPort(storage, model, target, reserved)?.Port;
        Check(replacement is > 0 && !reserved.Contains(replacement.Value) && ServerFiles.Port(target) == replacement &&
            File.ReadAllText(file).Contains("# Preserved", StringComparison.Ordinal) && ServerFiles.Get(target, "level-name", "") == "Test",
            "The port picker crossed a reservation or changed unrelated settings.");
        Console.WriteLine("Automatic local port changes respect the working folder, manual edits, bind address, and reserved catalogue ports.");
    }

    static async Task OwnershipAsync(IPAddress address)
    {
        using var server = new TcpListener(address, 0);
        if (address.IsIPv4MappedToIPv6) server.Server.DualMode = true;
        server.Start();
        var endpoint = (IPEndPoint)server.LocalEndpoint;
        if (address.IsIPv4MappedToIPv6) endpoint = new IPEndPoint(IPAddress.Loopback, endpoint.Port);
        var verified = MinecraftStatus.QueryAsync(endpoint, enabled: false, default, pid => pid == Environment.ProcessId);
        using (var accepted = await server.AcceptTcpClientAsync().WaitAsync(TimeSpan.FromSeconds(4)))
            Check((await verified).Kind == LocalStatusKind.StatusDisabled, $"Windows did not identify the owner of the {address.AddressFamily} socket.");

        var rejected = MinecraftStatus.QueryAsync(endpoint, enabled: true, default, _ => false);
        using var foreign = await server.AcceptTcpClientAsync().WaitAsync(TimeSpan.FromSeconds(4));
        var bytes = new byte[1];
        Check((await rejected).Kind == LocalStatusKind.DifferentProcess &&
            await foreign.GetStream().ReadAsync(bytes).AsTask().WaitAsync(TimeSpan.FromSeconds(4)) == 0,
            "A connection with a foreign owner received a Minecraft status request.");
    }

    static async Task<LocalServerStatus> RespondAsync(byte[] json)
    {
        using var listener = new TcpListener(IPAddress.Loopback, 0);
        listener.Start();
        var endpoint = (IPEndPoint)listener.LocalEndpoint;
        using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(4));
        var query = MinecraftStatus.QueryAsync(endpoint, enabled: true, timeout.Token);
        using var client = await listener.AcceptTcpClientAsync(timeout.Token);
        var stream = client.GetStream();
        var actual = new byte[20];
        await stream.ReadExactlyAsync(actual, timeout.Token);
        byte[] expected = [19, 0, 255, 255, 255, 255, 15, 9, 49, 50, 55, 46, 48, 46, 48, 46, 49,
            (byte)(endpoint.Port >> 8), (byte)endpoint.Port, 1];
        Check(actual.SequenceEqual(expected), "Unexpected Minecraft status handshake.");
        var request = new byte[2];
        await stream.ReadExactlyAsync(request, timeout.Token);
        Check(request.SequenceEqual(new byte[] { 1, 0 }), "Missing Minecraft status request.");
        Check(json.Length < 125, "Test requires a single-byte frame size.");
        await stream.WriteAsync(new byte[] { (byte)(json.Length + 2), 0, (byte)json.Length }, timeout.Token);
        await stream.WriteAsync(json, timeout.Token);
        return await query;
    }

    static void Check(bool valid, string failure)
    {
        if (!valid) throw new InvalidOperationException(failure);
    }
}
