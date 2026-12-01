using System.IO;
using System.Text;
using System.Text.Json;
using WitherServerManager;

internal static class WhitelistChecks
{
    public static void Run(Storage storage)
    {
        var server = new Server { Name = "Whitelist fixture" };
        var root = storage.Root(server);
        var working = Directory.CreateDirectory(Path.Combine(root, "вложенная папка")).FullName;
        var whitelist = Path.Combine(working, PlayerAccessList.JsonFile);
        const string previous = "[{\"name\":\"Existing\",\"uuid\":\"00000000-0000-4000-8000-000000000001\",\"plugin\":{\"keep\":true}}]";
        File.WriteAllText(whitelist, previous, Encoding.UTF8);
        File.WriteAllText(Path.Combine(root, "server.properties"), "white-list=false\n");
        File.WriteAllText(Path.Combine(working, "server.properties"), "# Комментарий\r\nonline-mode=false\r\nwhite-list=false\r\n");

        Guid uuid = PlayerAccessList.OfflineUuid("Steve");
        Check(uuid == Guid.Parse("5627dd98-e6be-3c21-b8a8-e92344183641") && PlayerAccessList.OfflineUuid("steve") != uuid,
            "Wrong UUID algorithm or casing for a local offline profile.");
        var old = new PlayerAccessList(working, "1.20.1");
        Check(old.Edit(storage, server, working, "Steve", true, uuid), "Adding a player did not change the whitelist.");
        var current = new PlayerAccessList(working, "1.20.1");
        Check(current.Names.SequenceEqual(new[] { "Existing", "Steve" }) && !current.Edit(storage, server, working, "steve", true, uuid),
            "New UUID did not round-trip or a duplicate changed the file.");
        try
        {
            current.Edit(storage, server, working, "DifferentName", true, uuid);
            throw new InvalidOperationException("Duplicate UUID accepted.");
        }
        catch (IOException) { }
        using (var json = JsonDocument.Parse(File.ReadAllText(whitelist)))
            Check(json.RootElement[0].GetProperty("plugin").GetProperty("keep").GetBoolean() &&
                json.RootElement[1].GetProperty("uuid").GetString() == uuid.ToString("D"), "Custom entry data or canonical UUID was lost.");
        Check(File.ReadAllBytes(whitelist).AsSpan().StartsWith(Encoding.UTF8.Preamble) &&
            Directory.EnumerateFiles(Path.Combine(storage.Data, "backups", server.Id, "changes"), PlayerAccessList.JsonFile, SearchOption.AllDirectories)
                .Any(file => File.ReadAllText(file) == previous), "Whitelist edit did not preserve its source snapshot or BOM.");
        Check(PlayerAccessList.SetEnabled(storage, server, working, true) &&
            ServerFiles.Get(working, "white-list", "false") == "true" && ServerFiles.Get(root, "white-list", "false") == "false" &&
            ServerFiles.Get(working, "online-mode", "true") == "false", "Whitelist activation changed another working directory or authentication mode.");

        var stale = new PlayerAccessList(working, "1.20.1");
        File.AppendAllText(whitelist, "\n ");
        var outside = File.ReadAllBytes(whitelist);
        try
        {
            stale.Edit(storage, server, working, "Steve", false);
            throw new InvalidOperationException("Stale whitelist could overwrite outside changes.");
        }
        catch (IOException) { }
        Check(outside.SequenceEqual(File.ReadAllBytes(whitelist)), "A stale edit changed the file.");
        Check(new PlayerAccessList(working, "1.20.1").Edit(storage, server, working, "Steve", false), "Offline removal failed.");

        var legacy = Directory.CreateDirectory(Path.Combine(root, "legacy")).FullName;
        var text = Path.Combine(legacy, PlayerAccessList.TextFile);
        File.WriteAllBytes(text, Encoding.Latin1.GetBytes("# caf\u00e9\r\nOlderName\r\n"));
        Check(new PlayerAccessList(legacy, "1.7.5").Edit(storage, server, legacy, "Steve", true) &&
            Encoding.Latin1.GetString(File.ReadAllBytes(text)) == "# caf\u00e9\r\nOlderName\r\nSteve\r\n", "Text whitelist changed its encoding or line endings.");
        Check(new PlayerAccessList(legacy, "1.7.6").MigrationPending && !File.Exists(Path.Combine(legacy, PlayerAccessList.JsonFile)),
            "A modern server's pending legacy conversion was ignored.");
        Check(new PlayerAccessList(legacy, "1.7.5").Edit(storage, server, legacy, "oldername", false) &&
            new PlayerAccessList(legacy, "1.7.5").Names.SequenceEqual(new[] { "Steve" }), "Legacy player removal failed.");
        Console.WriteLine("Offline JSON and legacy whitelist, profile UUID, config scope, snapshots and stale edit protection verified.");
        var banned = Path.Combine(legacy, "banned-players.txt");
        File.WriteAllBytes(banned, Encoding.Latin1.GetBytes("# caf\u00e9\r\nDenied|creation|source|Forever|a reason\r\nOther|keep\r\n"));
        var bans = new PlayerAccessList(legacy, "1.7.5", PlayerAccessKind.Bans);
        Check(bans.Names.SequenceEqual(["Denied", "Other"]) && bans.Edit(storage, server, legacy, "denied", false) &&
            Encoding.Latin1.GetString(File.ReadAllBytes(banned)) == "# caf\u00e9\r\nOther|keep\r\n",
            "Legacy ban removal did not preserve unrelated rows, encoding or line endings.");
        Check(new PlayerAccessList(legacy, "1.7.6", PlayerAccessKind.Bans).MigrationPending,
            "A legacy ban list was editable while awaiting Minecraft migration.");
        var ops = Path.Combine(working, "ops.json");
        const string conflicting = """[{"name":"Steve","level":4},{"name":"steve","level":3}]""";
        File.WriteAllText(ops, conflicting);
        var operatorList = new PlayerAccessList(working, "1.20.1", PlayerAccessKind.Operators);
        Check(!operatorList.HasUniqueName("Steve"), "Conflicting operator records were treated as one edit target.");
        try
        {
            operatorList.Edit(storage, server, working, "Steve", false);
            throw new InvalidOperationException("Ambiguous operator removal was accepted.");
        }
        catch (IOException) { }
        Check(File.ReadAllText(ops) == conflicting, "Duplicate operator records were modified.");
        Console.WriteLine("Legacy bans, pending migration and ambiguous operator names verified.");
    }

    static void Check(bool valid, string error)
    {
        if (!valid) throw new InvalidOperationException(error);
    }
}
