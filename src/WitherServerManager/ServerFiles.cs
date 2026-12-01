using System.IO;
using System.Globalization;
using System.IO.Compression;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace WitherServerManager;

public sealed record ModFile(string Name, string Version, string Side, string File, bool Enabled, string Url,
    bool Plugin = false, string Format = "")
{
    internal IReadOnlyList<string> ModIds { get; init; } = [];
    internal bool InLegacyDisabledFolder { get; init; }
    public ModArtwork Artwork { get; } = new();
    public string Type => Plugin ? "Плагин" : "Мод";
    public bool HasPage => Uri.TryCreate(Url, UriKind.Absolute, out var url) && url.Scheme is "http" or "https";
}

public static partial class ServerFiles
{
    internal const int DefaultGamePort = 25565;
    public static bool AcceptedEula(string root) => string.Equals(Get(root, "eula", "", "eula.txt"), "true", StringComparison.OrdinalIgnoreCase);
    public static void AcceptEula(string root) => Set(root, "eula", "true", "eula.txt");
    public static string Get(string root, string key, string fallback, string file = "server.properties")
    {
        var path = Storage.Within(root, file);
        try { return JavaProperties.Read(path).Get(key)?.Trim() ?? fallback; }
        catch (InvalidDataException) { return fallback; }
    }

    public static void Set(string root, string key, string value, string file = "server.properties")
    {
        var path = Storage.Within(root, file);
        JavaProperties.Read(path).Write(path, new Dictionary<string, string> { [key] = value });
    }

    public static void SetWithSnapshot(Storage storage, Server server, string key, string value, string file = "server.properties")
    {
        Snapshot(storage, server, file);
        Set(storage.Root(server), key, value, file);
        storage.Log($"{server.Name}: изменён параметр {key} в {file}.");
    }

    public static BackupItem? Snapshot(Storage storage, Server server, string relative)
    {
        var source = Storage.Within(storage.Root(server), relative);
        if (!File.Exists(source)) return null;
        var dir = Storage.Within(Path.Combine(storage.Data, "backups"), $"{server.Id}/changes/{Stamp()}");
        var dest = Storage.Within(dir, relative);
        Directory.CreateDirectory(Path.GetDirectoryName(dest)!);
        File.Copy(source, dest);
        return new BackupItem(dest);
    }

    static string Stamp() => $"{DateTime.UtcNow:yyyyMMdd-HHmmss-fff}-{Guid.NewGuid():N}";
    public static int Port(string root) => int.TryParse(Get(root, "server-port", "25565"), out var port) && port is > 0 and <= 65535
        ? port : DefaultGamePort;

    internal static int? FindFreeGamePort(int preferred, IReadOnlySet<int> reserved, IPAddress? host = null)
    {
        for (var port = preferred; port <= Math.Min(preferred + 63, 65535); port++)
            if (!reserved.Contains(port) && ProbeTcpPort(port, host) is not null) return port;
        for (var attempt = 0; attempt < 8 && ProbeTcpPort(0, host) is { } automatic; attempt++)
            if (!reserved.Contains(automatic)) return automatic;
        return null;
    }

    static int? ProbeTcpPort(int port, IPAddress? host)
    {
        try
        {
            using var socket = host is null ? new Socket(SocketType.Stream, ProtocolType.Tcp) : new Socket(host.AddressFamily, SocketType.Stream, ProtocolType.Tcp);
            socket.ExclusiveAddressUse = true;
            var address = host ?? (socket.AddressFamily == AddressFamily.InterNetworkV6 ? IPAddress.IPv6Any : IPAddress.Any);
            socket.Bind(new IPEndPoint(address, port));
            return (socket.LocalEndPoint as IPEndPoint)?.Port;
        }
        catch (SocketException) { return null; }
    }

    internal static IPAddress? LocalBindAddress(string host) => IPAddress.TryParse(host.Trim(), out var address) && IPAddress.IsLoopback(address)
        ? address : null;

    internal static void SaveAutomaticPort(Storage storage, Server server, AutomaticLocalPort? selection, string? approvedNetwork = null)
    {
        var previous = server.AutomaticPort;
        var oldApproval = server.NetworkApproval;
        var approval = approvedNetwork ?? oldApproval;
        if (previous == selection && oldApproval == approval) return;
        server.AutomaticPort = selection;
        server.NetworkApproval = approval;
        try { storage.Save(); }
        catch
        {
            server.AutomaticPort = previous;
            server.NetworkApproval = oldApproval;
            throw;
        }
    }

    internal static AutomaticLocalPort? PrepareAutomaticLocalPort(Storage storage, Server server, string working, IReadOnlySet<int> reserved)
    {
        if (server.AutomaticPort is not { Port: >= 1 and <= 65535 } selection) return null;
        var root = storage.Root(server);
        if (!Path.GetRelativePath(root, working).Equals(selection.WorkingFolder, StringComparison.OrdinalIgnoreCase)) return null;
        var relative = Path.GetRelativePath(root, Path.Combine(working, "server.properties"));
        var file = Storage.Within(root, relative);
        JavaProperties settings;
        try { settings = JavaProperties.Read(file); }
        catch (InvalidDataException ex) { throw new ServerLaunchException(new(ServerIssueKind.Network, "Не удалось прочитать настройки подключения."), ex); }
        var host = settings.Get("server-ip", "").Trim();
        if (!string.Equals(host, selection.Host, StringComparison.Ordinal) || LocalBindAddress(host) is not { } address ||
            !int.TryParse(settings.Get("server-port", "25565").Trim(), NumberStyles.None, CultureInfo.InvariantCulture, out int port) || port != selection.Port) return null;
        if (ProbeTcpPort(port, address) is not null) return selection;

        int next = FindFreeGamePort(port, reserved, address) ?? throw new ServerLaunchException(new(ServerIssueKind.Network,
            $"Локальный порт {port} занят. Свободный порт подобрать не удалось."));
        if (next == port) return selection;
        SessionProtocol.RequireStopped(storage, server);
        Snapshot(storage, server, relative);
        if (!settings.Matches(file)) throw new ServerLaunchException(new(ServerIssueKind.Network,
            "Настройки подключения изменились во время подбора порта. Запустите сервер снова."));
        settings.Write(file, new Dictionary<string, string> { ["server-port"] = next.ToString(CultureInfo.InvariantCulture) });
        var replacement = selection with { Port = next };
        SaveAutomaticPort(storage, server, replacement);
        storage.Log($"«{server.Name}» · занят локальный порт {port}. Выбран {next}.");
        return replacement;
    }

    public static string[] LocalAddresses() => NetworkInterface.GetAllNetworkInterfaces()
        .Where(n => n.OperationalStatus == OperationalStatus.Up && n.NetworkInterfaceType != NetworkInterfaceType.Loopback)
        .SelectMany(n => n.GetIPProperties().UnicastAddresses).Select(p => p.Address)
        .Where(a => a.AddressFamily == AddressFamily.InterNetwork).Select(a => a.ToString()).Distinct().ToArray();

    public static async Task<bool> CheckLocalAsync(string root)
    {
        var endpoint = LocalEndpoint(ReadSettings(root));
        using var client = new TcpClient(endpoint.AddressFamily);
        using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(3));
        try { await client.ConnectAsync(endpoint.Address, endpoint.Port, timeout.Token); return true; }
        catch (Exception ex) when (ex is SocketException or OperationCanceledException) { return false; }
    }

    internal static string BindHost(string root) => Get(root, "server-ip", "");
    internal static string NetworkSignature(string host, int port) => $"tcp={host}:{port}";

    internal static Task<LocalServerStatus> CheckMinecraftAsync(string root, CancellationToken ct, Func<int, bool>? owns = null)
    {
        var settings = ReadSettings(root);
        return MinecraftStatus.QueryAsync(LocalEndpoint(settings),
            !settings.Get("enable-status", "true").Trim().Equals("false", StringComparison.OrdinalIgnoreCase), ct, owns);
    }

    static JavaProperties ReadSettings(string root) => JavaProperties.Read(Storage.Within(root, "server.properties"));

    static IPEndPoint LocalEndpoint(JavaProperties settings)
    {
        var host = settings.Get("server-ip", "").Trim();
        if (host.Length == 0 || host == "0.0.0.0" || host.Equals("localhost", StringComparison.OrdinalIgnoreCase)) host = "127.0.0.1";
        if (host == "::") host = "::1";
        var local = IPAddress.TryParse(host, out var address) && (IPAddress.IsLoopback(address) ||
            NetworkInterface.GetAllNetworkInterfaces().SelectMany(n => n.GetIPProperties().UnicastAddresses)
                .Any(a => a.Address.Equals(address)));
        if (!local) throw new IOException("В server-ip должен быть адрес этого компьютера.");
        if (!int.TryParse(settings.Get("server-port", "25565"), out var port) || port is < 1 or > 65535)
            throw new IOException("Укажите корректный TCP-порт в server.properties.");
        return new(address!, port);
    }

    public static async Task<bool> CheckPublicAsync(string host, int port, CancellationToken ct)
    {
        bool numeric = IPAddress.TryParse(host, out var ip);
        bool valid = numeric ? !IPAddress.IsLoopback(ip!) && !ip!.IsIPv6LinkLocal &&
            !ip.IsIPv6UniqueLocal && !ip.IsIPv6Multicast && !IsPrivateIpv4(ip)
            : Uri.CheckHostName(host) == UriHostNameType.Dns && host.Contains('.') &&
              !Regex.IsMatch(host, @"\.(?:local|localhost|lan|internal)$", RegexOptions.IgnoreCase);
        if (!valid || port is < 1 or > 65535) throw new IOException("Укажите публичный домен или IP-адрес и порт.");
        if (numeric && ip!.AddressFamily == AddressFamily.InterNetworkV6) host = "[" + ip + "]";
        using var data = await Downloads.JsonAsync($"https://api.mcsrvstat.us/3/{Uri.EscapeDataString(host + ":" + port)}", ct);
        return data.RootElement.GetProperty("online").GetBoolean();
    }

    static bool IsPrivateIpv4(IPAddress ip)
    {
        if (ip.IsIPv4MappedToIPv6) ip = ip.MapToIPv4();
        if (ip.AddressFamily != AddressFamily.InterNetwork) return ip.Equals(IPAddress.IPv6Any);
        var parts = ip.GetAddressBytes();
        return parts[0] is 0 or 10 or 127 or >= 224 ||
            parts[0] == 169 && parts[1] == 254 ||
            parts[0] == 172 && parts[1] is >= 16 and <= 31 ||
            parts[0] == 192 && parts[1] == 168 ||
            parts[0] == 100 && parts[1] is >= 64 and <= 127;
    }

    public static IReadOnlyList<ModFile> Mods(string root)
    {
        var result = new List<ModFile>();
        foreach (var plugin in new[] { false, true })
        {
            ReadFolder(AddonFolder(plugin), plugin, legacy: false);
            ReadFolder("disabled-" + AddonFolder(plugin), plugin, legacy: true);
        }
        return result.OrderBy(m => m.Name, StringComparer.CurrentCultureIgnoreCase).ToArray();

        void ReadFolder(string name, bool plugin, bool legacy)
        {
            var folder = Storage.Within(root, name);
            if (!Directory.Exists(folder)) return;
            foreach (var path in Directory.EnumerateFiles(folder))
            {
                var file = Path.GetFileName(path);
                bool suffix = !legacy && file.EndsWith(".jar" + DisabledAddonSuffix, StringComparison.OrdinalIgnoreCase);
                if (!suffix && !file.EndsWith(".jar", StringComparison.OrdinalIgnoreCase)) continue;
                if (JavaLaunchPaths.IsFileAlias(path)) continue;
                Storage.RejectLink(path);
                if (suffix) file = file[..^DisabledAddonSuffix.Length];
                result.Add(ReadMod(path, file, enabled: !legacy && !suffix) with { Plugin = plugin, InLegacyDisabledFolder = legacy });
            }
        }
    }

    const string DisabledAddonSuffix = ".disabled";
    static string AddonFolder(bool plugin) => plugin ? "plugins" : "mods";

    internal static ModFile ReadMod(string path, string file, bool enabled, bool validate = false)
    {
        static string[] JsonModIds(JsonElement element, string property) =>
            PackInspector.Value(element, property) is { Length: > 0 } id ? [id] : [];

        bool verified = false, plugin = false;
        string format = "";
        try
        {
            using var jar = ZipFile.OpenRead(path);
            if (validate && (jar.Entries.Count == 0 || jar.Entries.Count > Storage.MaxArchiveEntries))
                throw new InvalidDataException("Некорректное количество записей в JAR.");
            verified = true;
            var paper = jar.GetEntry("paper-plugin.yml") is not null;
            plugin = paper || jar.GetEntry("plugin.yml") is not null;
            if (plugin)
            {
                format = paper ? "Paper" : "Bukkit";
                var yaml = PackInspector.ReadEntry(jar, paper ? "paper-plugin.yml" : "plugin.yml");
                string Field(string key, string fallback)
                {
                    var value = Regex.Match(yaml, "^" + key + """[ \t]*:[ \t]*("[^"\r\n]*"|'[^'\r\n]*'|[^\r\n]*?)(?:[ \t]+#.*)?[ \t]*\r?$""", RegexOptions.Multiline)
                        .Groups[1].Value.Trim().Trim('"', '\'');
                    return value.Length == 0 ? fallback : value;
                }
                return new(Field("name", Path.GetFileNameWithoutExtension(file)), Field("version", "—"), "Сервер", file, enabled,
                    Field("website", ""), true, format);
            }
            var fabric = PackInspector.ReadEntry(jar, "fabric.mod.json");
            var quilt = PackInspector.ReadEntry(jar, "quilt.mod.json");
            if (fabric.Length != 0 || quilt.Length != 0)
            {
                format = fabric.Length != 0 ? "Fabric" : "Quilt";
                using var json = JsonDocument.Parse(fabric.Length != 0 ? fabric : quilt, new JsonDocumentOptions
                { AllowTrailingCommas = true, CommentHandling = JsonCommentHandling.Skip });
                var root = json.RootElement;
                if (format == "Quilt" && root.TryGetProperty("quilt_loader", out var loader))
                {
                    var metadata = loader.TryGetProperty("metadata", out var item) ? item : loader;
                    return new(Text(metadata, "name", file), Text(loader, "version", "—"), ModSide(root, quilt: true),
                        file, enabled, Url(metadata), Format: "Quilt") { ModIds = JsonModIds(loader, "id") };
                }
                return new(Text(root, "name", file), Text(root, "version", "—"), ModSide(root, quilt: false), file, enabled, Url(root), Format: format)
                { ModIds = JsonModIds(root, "id") };
            }

            var toml = PackInspector.ReadEntry(jar, "META-INF/neoforge.mods.toml");
            format = toml.Length == 0 ? "Forge" : "NeoForge";
            if (toml.Length == 0) toml = PackInspector.ReadEntry(jar, "META-INF/mods.toml");
            if (toml.Length != 0)
            {
                string Field(string key) => Regex.Match(toml, "^\\s*" + key + "\\s*=\\s*[\"']([^\"'\\r\\n]+)", RegexOptions.Multiline).Groups[1].Value;
                var version = Field("version");
                if (version == "$" + "{file.jarVersion}")
                    version = Regex.Match(PackInspector.ReadEntry(jar, "META-INF/MANIFEST.MF"),
                        @"^Implementation-Version:\s*(.+)$", RegexOptions.Multiline).Groups[1].Value.Trim();
                var client = Regex.IsMatch(toml.Split("[[", 2, StringSplitOptions.None)[0], @"(?m)^\s*clientSideOnly\s*=\s*true\s*(?:#.*)?$");
                return new(Field("displayName") is { Length: > 0 } title ? title : file, version.Length == 0 ? "—" : version,
                    client ? "Клиент" : "—", file, enabled, Field("displayURL"), Format: format)
                {
                    ModIds = Regex.Matches(toml, @"(?ms)^[ \t]*\[\[mods\]\][^\r\n]*\r?\n(.*?)(?=^[ \t]*\[|\z)")
                        .Select(section => Regex.Match(section.Groups[1].Value, """(?m)^[ \t]*modId[ \t]*=[ \t]*["']([A-Za-z0-9_.-]+)["']""").Groups[1].Value)
                        .Where(id => id.Length > 0).ToArray()
                };
            }
            var old = PackInspector.ReadEntry(jar, "mcmod.info");
            format = old.Length == 0 ? "" : "Forge";
            if (old.Length != 0)
            {
                using var json = JsonDocument.Parse(old);
                var mods = json.RootElement.ValueKind == JsonValueKind.Array ? json.RootElement : json.RootElement.GetProperty("modList");
                var node = mods[0];
                return new(Text(node, "name", file), Text(node, "version", "—"), "—", file, enabled, PackInspector.Value(node, "url"), Format: "Forge")
                { ModIds = mods.EnumerateArray().SelectMany(mod => JsonModIds(mod, "modid")).ToArray() };
            }
        }
        catch (Exception ex) when (ex is InvalidDataException or JsonException or IOException or InvalidOperationException
            or KeyNotFoundException or IndexOutOfRangeException)
        {
            if (validate && !verified) throw new IOException($"Не удалось прочитать JAR «{file}». Проверьте архив.", ex);
        }
        return new(Path.GetFileNameWithoutExtension(file), "—", plugin ? "Сервер" : "—", file, enabled, "", plugin, format);
    }

    static string Text(JsonElement element, string key, string fallback) =>
        PackInspector.Value(element, key) is { Length: > 0 } value ? value : fallback;
    static string ModSide(JsonElement root, bool quilt) => PackInspector.ModEnvironment(root, quilt) switch
    {
        "client" => "Клиент", "server" => "Сервер", "*" => "Обе стороны", _ => "—"
    };
    static string Url(JsonElement node) => node.TryGetProperty("contact", out var contact)
        ? Text(contact, "homepage", Text(contact, "sources", "")) : "";

    public static void ToggleMod(Storage storage, Server server, ModFile mod) => ToggleMod(storage, server, storage.Root(server), mod);

    internal static void ToggleMod(Storage storage, Server server, string working, ModFile mod)
    {
        RequireAddonEdit(storage, server);
        var from = AddonPath(storage, server, working, mod, mod.Enabled, mod.InLegacyDisabledFolder);
        var to = AddonPath(storage, server, working, mod, !mod.Enabled);
        if (!File.Exists(from)) throw new IOException("Файл изменился. Обновите список.");
        if (Path.Exists(to)) throw new IOException("Файл с таким именем уже существует в папке назначения.");
        RequireAddonEdit(storage, server);
        Directory.CreateDirectory(Path.GetDirectoryName(to)!);
        File.Move(from, to);
        storage.Log($"{server.Name}: {mod.File} {(mod.Enabled ? "выключен" : "включён")}.");
    }

    internal static string AddonPath(Storage storage, Server server, string working, ModFile addon, bool enabled, bool legacy = false)
    {
        if (!addon.File.EndsWith(".jar", StringComparison.OrdinalIgnoreCase) || addon.File != Path.GetFileName(addon.File))
            throw new IOException("Некорректное имя JAR.");
        var folder = (legacy ? "disabled-" : "") + AddonFolder(addon.Plugin);
        var name = enabled || legacy ? addon.File : addon.File + DisabledAddonSuffix;
        var relative = Path.GetRelativePath(storage.Root(server), Path.Combine(working, folder, name));
        return Storage.Within(storage.Root(server), relative);
    }

    internal static void RequireAddonEdit(Storage storage, Server server)
    {
        SessionProtocol.RequireStopped(storage, server);
        if (ServerRestore.IsPending(storage, server)) throw new IOException("Сначала завершите восстановление сервера.");
    }

    public sealed record BackupItem(string Path);

    public static string BackupDirectory(Storage storage, Server server) =>
        Storage.Within(Path.Combine(storage.Data, "backups"), server.Id + "/archives");

    public static string[] Backups(Storage storage, Server server)
    {
        var folder = BackupDirectory(storage, server);
        return Directory.Exists(folder) ? Directory.GetFiles(folder, "backup-*.zip").OrderDescending(StringComparer.Ordinal).ToArray() : [];
    }

    public static string Restore(Storage storage, Server server, string archive, CancellationToken ct = default)
    {
        var folder = BackupDirectory(storage, server);
        var source = Storage.Within(folder, Path.GetFileName(archive));
        return ServerRestore.Replace(storage, server, stage => Storage.Extract(source, stage, ct), ct);
    }

    public static string[] RestoreHistory(Storage storage, Server server)
    {
        var folder = Storage.Within(Path.Combine(storage.Data, "backups"), server.Id);
        if (!Directory.Exists(folder)) return [];
        return Directory.EnumerateDirectories(folder, "before-restore-*")
            .Where(path => !File.GetAttributes(path).HasFlag(FileAttributes.ReparsePoint))
            .OrderByDescending(RestoreHistoryTime).ToArray();
    }

    public static DateTime RestoreHistoryTime(string path)
    {
        const string prefix = "before-restore-";
        var name = Path.GetFileName(path);
        return name.StartsWith(prefix, StringComparison.OrdinalIgnoreCase) &&
            ServerRestore.TryReadKey(name[prefix.Length..], out var time) ? time : Directory.GetLastWriteTimeUtc(path);
    }

    public static string RestorePrevious(Storage storage, Server server, string folder, CancellationToken ct = default)
    {
        var source = Storage.Within(Path.Combine(storage.Data, "backups"), $"{server.Id}/{Path.GetFileName(folder)}");
        if (!Path.GetFileName(source).StartsWith("before-restore-", StringComparison.OrdinalIgnoreCase) || !Directory.Exists(source))
            throw new IOException("Папка предыдущего состояния недоступна.");
        return ServerRestore.Replace(storage, server, stage => Storage.CopyTree(source, stage, ct), ct);
    }
}
