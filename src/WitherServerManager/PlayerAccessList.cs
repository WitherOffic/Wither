using System.IO;
using System.Net;
using System.Net.Http;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace WitherServerManager;

internal sealed record MinecraftProfile(string Name, Guid Id);
internal enum PlayerAccessKind { Whitelist, Operators, Bans }

internal sealed class PlayerAccessList
{
    internal const string JsonFile = "whitelist.json";
    internal const string TextFile = "white-list.txt";
    const int MaxBytes = 4 * 1024 * 1024;
    static readonly UTF8Encoding Utf8 = new(false, true);
    static readonly JsonSerializerOptions Indented = new() { WriteIndented = true };
    readonly byte[]? initial;
    readonly string text;
    readonly Encoding encoding;
    readonly List<JsonElement> entries = [];
    readonly PlayerAccessKind kind;

    internal string FileName { get; }
    internal bool MigrationPending { get; }
    internal bool Legacy => FileName.EndsWith(".txt", StringComparison.Ordinal);

    static bool LegacyVersion(string version) => Version.TryParse(version, out var parsed) && parsed < new Version(1, 7, 6);

    internal static (string File, bool Migration) Detect(string working, string minecraft, PlayerAccessKind kind = PlayerAccessKind.Whitelist)
    {
        var (json, text) = kind switch
        {
            PlayerAccessKind.Operators => ("ops.json", "ops.txt"),
            PlayerAccessKind.Bans => ("banned-players.json", "banned-players.txt"),
            _ => (JsonFile, TextFile)
        };
        if (LegacyVersion(minecraft)) return (text, false);
        var textExists = File.Exists(Storage.Within(working, text));
        var jsonExists = File.Exists(Storage.Within(working, json));
        if (!textExists) return (json, false);
        if (Version.TryParse(minecraft, out _)) return (jsonExists ? json : text, true);
        return (jsonExists ? json : text, jsonExists);
    }

    internal PlayerAccessList(string working, string minecraft, PlayerAccessKind kind = PlayerAccessKind.Whitelist)
    {
        this.kind = kind;
        (FileName, MigrationPending) = Detect(working, minecraft, kind);
        initial = ReadBytes(Storage.Within(working, FileName));
        var bytes = initial.AsSpan();
        var hasBom = bytes.StartsWith(Encoding.UTF8.Preamble);
        if (hasBom) bytes = bytes[Encoding.UTF8.Preamble.Length..];
        try
        {
            text = Utf8.GetString(bytes);
            encoding = hasBom ? Encoding.UTF8 : Utf8;
        }
        catch (DecoderFallbackException) when (Legacy)
        {
            encoding = Encoding.Latin1;
            text = encoding.GetString(initial ?? []);
        }
        if (Legacy || string.IsNullOrWhiteSpace(text)) return;
        using var json = JsonDocument.Parse(text);
        if (json.RootElement.ValueKind != JsonValueKind.Array) throw new IOException($"Ожидался список игроков в {FileName}.");
        entries.AddRange(json.RootElement.EnumerateArray().Select(entry => entry.Clone()));
    }

    IEnumerable<string> SavedNames => Legacy ? TextLines().Select(PlayerName) : entries.Select(entry => PackInspector.Value(entry, "name"));

    internal string[] Names => SavedNames
        .Where(name => name.Length != 0).Distinct(StringComparer.OrdinalIgnoreCase).Order(StringComparer.OrdinalIgnoreCase).ToArray();

    internal bool HasUniqueName(string name) => SavedNames.Count(saved => SameName(saved, name)) == 1;

    internal bool MatchesCurrent(string working) => Matches(Storage.Within(working, FileName));

    internal static bool ValidName(string name) => Regex.IsMatch(name, @"\A[A-Za-z0-9_]{1,16}\z", RegexOptions.CultureInvariant);

    internal bool Edit(Storage storage, Server server, string working, string player, bool add, Guid? id = null)
    {
        if (!ValidName(player)) throw new FormatException("Укажите корректное имя игрока Java Edition.");
        if (add && kind != PlayerAccessKind.Whitelist) throw new InvalidOperationException("Добавление выполняется командой работающего сервера.");
        if (MigrationPending) throw new IOException("Сначала запустите сервер и дождитесь переноса старого списка игроков.");
        var relative = Path.GetRelativePath(storage.Root(server), Path.Combine(working, FileName));
        var path = Storage.Within(storage.Root(server), relative);
        RequireStopped(storage, server);
        if (!Matches(path)) throw new IOException("Список изменился. Повторите действие с обновлённым списком.");
        var content = Legacy ? EditLegacy(player, add) : EditJson(player, add, id);
        if (content is null) return false;
        if (encoding.GetByteCount(content) + encoding.Preamble.Length > MaxBytes) throw new IOException("Список превысит 4 МиБ.");
        ServerFiles.Snapshot(storage, server, relative);
        RequireStopped(storage, server);
        if (!Matches(path)) throw new IOException("Список изменился во время сохранения. Повторите действие.");
        Storage.ReplaceText(path, content, encoding);
        storage.Log($"{server.Name} · {FileName} · {(add ? "добавлен" : "удалён")} игрок {player}.");
        return true;
    }

    internal static bool SetEnabled(Storage storage, Server server, string working, bool enabled)
    {
        RequireStopped(storage, server);
        var relative = Path.GetRelativePath(storage.Root(server), Path.Combine(working, "server.properties"));
        var path = Storage.Within(storage.Root(server), relative);
        var settings = JavaProperties.Read(path);
        var value = enabled ? "true" : "false";
        if (settings.Get("white-list", "false").Trim().Equals(value, StringComparison.OrdinalIgnoreCase)) return false;
        ServerFiles.Snapshot(storage, server, relative);
        RequireStopped(storage, server);
        if (!settings.Matches(path)) throw new IOException("Настройки сервера изменились. Повторите действие.");
        settings.Write(path, new Dictionary<string, string> { ["white-list"] = value });
        storage.Log($"{server.Name}: изменён параметр white-list в {relative}.");
        return true;
    }

    static void RequireStopped(Storage storage, Server server)
    {
        SessionProtocol.RequireStopped(storage, server);
        if (ServerRestore.IsPending(storage, server)) throw new IOException("Сначала завершите восстановление сервера.");
    }

    static byte[]? ReadBytes(string path)
    {
        try
        {
            using var file = File.OpenRead(path);
            if (file.Length > MaxBytes) throw new IOException($"Список «{Path.GetFileName(path)}» больше 4 МиБ.");
            var bytes = new byte[(int)file.Length];
            file.ReadExactly(bytes);
            return bytes;
        }
        catch (Exception ex) when (ex is FileNotFoundException or DirectoryNotFoundException) { return null; }
    }

    bool Matches(string path)
    {
        var current = ReadBytes(path);
        return initial is null || current is null ? initial == current : initial.AsSpan().SequenceEqual(current);
    }

    IEnumerable<string> TextLines() => Regex.Matches(text, @"[^\r\n]*(?:\r\n|\r|\n|\z)").Select(match => match.Value)
        .Where(line => line.Length > 0);

    string PlayerName(string line)
    {
        var name = line.Trim();
        if (name.StartsWith('#')) return "";
        return kind == PlayerAccessKind.Bans ? name.Split('|', 2)[0].Trim() : name;
    }

    string? EditLegacy(string player, bool add)
    {
        var lines = TextLines().ToArray();
        bool match = lines.Any(line => SameName(PlayerName(line), player));
        if (match == add) return null;
        if (!add) return string.Concat(lines.Where(line => !SameName(PlayerName(line), player)));
        var ending = Regex.Match(text, @"\r\n|\r|\n");
        var newline = ending.Success ? ending.Value : Environment.NewLine;
        return text + (text.Length > 0 && text[^1] is not ('\r' or '\n') ? newline : "") + player + newline;
    }

    string? EditJson(string player, bool add, Guid? id)
    {
        var matches = entries.Select((entry, index) => (Entry: entry, Index: index))
            .Where(row => SameName(PackInspector.Value(row.Entry, "name"), player)).ToArray();
        if (!add)
        {
            if (matches.Length == 0) return null;
            if (matches.Length > 1) throw new IOException($"В списке несколько записей с этим именем. Проверьте их UUID в {FileName}.");
            var removedAt = matches[0].Index;
            return FormatJson(entries.Where((_, index) => index != removedAt));
        }
        if (id is null || id == Guid.Empty) throw new FormatException("Укажите UUID профиля игрока.");
        if (matches.Length == 1 && ParseUuid(PackInspector.Value(matches[0].Entry, "uuid")) == id) return null;
        if (matches.Length != 0 || entries.Any(entry => ParseUuid(PackInspector.Value(entry, "uuid")) == id))
            throw new IOException("Это имя или UUID уже есть в белом списке. Проверьте существующую запись.");
        var added = JsonSerializer.SerializeToElement(new { uuid = id.Value.ToString("D"), name = player });
        return FormatJson(entries.Append(added));
    }

    static string FormatJson(IEnumerable<JsonElement> items) => JsonSerializer.Serialize(items, Indented) + Environment.NewLine;
    static bool SameName(string first, string second) => first.Equals(second, StringComparison.OrdinalIgnoreCase);

    internal static Guid? ParseUuid(string text) =>
        (Guid.TryParseExact(text, "D", out var uuid) || Guid.TryParseExact(text, "N", out uuid)) && uuid != Guid.Empty ? uuid : null;

    internal static Guid OfflineUuid(string name)
    {
        var bytes = MD5.HashData(Encoding.UTF8.GetBytes("OfflinePlayer:" + name));
        bytes[6] = (byte)((bytes[6] & 0x0f) | 0x30);
        bytes[8] = (byte)((bytes[8] & 0x3f) | 0x80);
        return new Guid(bytes, bigEndian: true);
    }

    internal static async Task<MinecraftProfile> LookupAsync(string name, CancellationToken token)
    {
        if (!ValidName(name)) throw new FormatException("Укажите корректное имя игрока Java Edition.");
        using var limit = CancellationTokenSource.CreateLinkedTokenSource(token);
        limit.CancelAfter(TimeSpan.FromSeconds(10));
        string response;
        try
        {
            response = await Downloads.TextAsync("https://api.mojang.com/users/profiles/minecraft/" + Uri.EscapeDataString(name),
                limit.Token, uri => uri.Host == "api.mojang.com", maxBytes: 8192);
        }
        catch (HttpRequestException ex) when (ex.StatusCode == HttpStatusCode.NotFound)
        { throw new IOException("Профиль Minecraft с таким именем не найден.", ex); }
        catch (OperationCanceledException ex) when (!token.IsCancellationRequested)
        { throw new IOException("Сервис профилей Minecraft не ответил вовремя. Попробуйте позже.", ex); }
        if (string.IsNullOrWhiteSpace(response)) throw new IOException("Профиль Minecraft с таким именем не найден.");
        using var json = JsonDocument.Parse(response);
        var canonical = PackInspector.Value(json.RootElement, "name");
        if (!ValidName(canonical) || !SameName(name, canonical) || ParseUuid(PackInspector.Value(json.RootElement, "id")) is not { } uuid)
            throw new IOException("Сервис Minecraft вернул некорректный профиль. Проверьте ник и попробуйте снова.");
        return new(canonical, uuid);
    }
}
