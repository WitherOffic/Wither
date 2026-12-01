using System.Buffers.Binary;
using System.Collections.Concurrent;
using System.IO;
using System.Net.Http;
using System.Net.Http.Json;
using System.Security.Cryptography;
using System.Text.Json;
using System.Windows.Media.Imaging;
using SkiaSharp;

namespace WitherServerManager;

public sealed class ModArtwork : Observable
{
    BitmapSource? image;
    public BitmapSource? Image { get => image; internal set => Set(ref image, value); }
}

internal sealed class ModArtworkLookup
{
    const int ArtworkLimit = 1024 * 1024;
    const int JsonLimit = 8 * 1024 * 1024;
    const string ModrinthApi = "https://api.modrinth.com/v2";
    const string CurseForgeApi = "https://api.curseforge.com/v1";
    static readonly HttpClient PublicHttp = new(new HttpClientHandler { AllowAutoRedirect = false, UseCookies = false });
    readonly ConcurrentDictionary<string, BitmapSource> covers = new(StringComparer.Ordinal);
    readonly ConcurrentDictionary<string, byte> unavailable = new(StringComparer.Ordinal);
    readonly Storage storage;
    readonly HttpClient http;
    readonly string? curseForgeKey;

    public ModArtworkLookup(Storage storage, HttpClient? http = null, string? curseForgeKey = null)
    {
        this.storage = storage;
        this.http = http ?? PublicHttp;
        this.curseForgeKey = curseForgeKey ?? Environment.GetEnvironmentVariable("WITHER_CURSEFORGE_API_KEY")?.Trim();
    }

    internal async Task LoadAsync(Server server, string working, IEnumerable<ModFile> entries,
        IProgress<(ModFile Mod, BitmapSource Image)> loaded, CancellationToken ct)
    {
        bool modrinthAvailable = true;
        foreach (var group in entries.Where(mod => mod.Artwork.Image is null).Chunk(24))
        {
            ct.ThrowIfCancellationRequested();
            var pending = new List<(ModFile Mod, string Hash)>();
            foreach (var mod in group)
            {
                var hash = await FileHashAsync(server, working, mod, ct).ConfigureAwait(false);
                if (hash is null) continue;
                if (ReadCached(hash) is { } image) loaded.Report((mod, image));
                else if (!unavailable.ContainsKey(hash)) pending.Add((mod, hash));
            }
            if (pending.Count == 0) continue;

            Dictionary<string, Uri>? modrinth = null;
            if (modrinthAvailable)
            {
                modrinth = await FindModrinthAsync(pending.Select(item => item.Hash).Distinct().ToArray(), ct).ConfigureAwait(false);
                modrinthAvailable = modrinth is not null;
            }
            if (!modrinthAvailable && string.IsNullOrEmpty(curseForgeKey)) continue;

            await Parallel.ForEachAsync(pending.GroupBy(item => item.Hash), new ParallelOptions
            {
                CancellationToken = ct,
                MaxDegreeOfParallelism = 4
            }, async (files, token) =>
            {
                var hash = files.Key;
                var image = ReadCached(hash);
                var knownIcon = modrinth?.GetValueOrDefault(hash);
                if (image is null && knownIcon is not null)
                    image = await DownloadCoverAsync(hash, knownIcon, token).ConfigureAwait(false);
                var project = files.Select(item => CurseForgeSlug(item.Mod.Url)).FirstOrDefault(slug => slug is not null);
                if (image is null && !string.IsNullOrEmpty(curseForgeKey) && project is not null &&
                    await FindCurseForgeAsync(project, token).ConfigureAwait(false) is { } curseIcon)
                    image = await DownloadCoverAsync(hash, curseIcon, token).ConfigureAwait(false);
                if (image is not null)
                {
                    foreach (var item in files) loaded.Report((item.Mod, image));
                }
                else if (modrinth is not null && knownIcon is null && (string.IsNullOrEmpty(curseForgeKey) || project is null) &&
                    unavailable.Count < 4096) unavailable.TryAdd(hash, 0);
            }).ConfigureAwait(false);
        }
    }

    async Task<string?> FileHashAsync(Server server, string working, ModFile mod, CancellationToken ct)
    {
        try
        {
            var path = ServerFiles.AddonPath(storage, server, working, mod, mod.Enabled, mod.InLegacyDisabledFolder);
            await using var file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read | FileShare.Delete, 131072, useAsync: true);
            return Convert.ToHexStringLower(await SHA512.HashDataAsync(file, ct).ConfigureAwait(false));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return null; }
    }

    async Task<Dictionary<string, Uri>?> FindModrinthAsync(string[] hashes, CancellationToken ct)
    {
        using var versions = await JsonAsync(ModrinthApi + "/version_files", new { hashes, algorithm = "sha512" }, ct).ConfigureAwait(false);
        if (versions?.RootElement is not { ValueKind: JsonValueKind.Object } result) return null;
        var matches = new Dictionary<string, string>(StringComparer.Ordinal);
        foreach (var hash in hashes)
        {
            if (!result.TryGetProperty(hash, out var version)) continue;
            var id = PackInspector.Value(version, "project_id");
            if (id.Length == 8 && id.All(char.IsAsciiLetterOrDigit)) matches.Add(hash, id);
        }
        if (matches.Count == 0) return [];

        var ids = matches.Values.Distinct(StringComparer.Ordinal).ToHashSet(StringComparer.Ordinal);
        using var projects = await JsonAsync(ModrinthApi + "/projects?ids=" + Uri.EscapeDataString(JsonSerializer.Serialize(ids)),
            null, ct).ConfigureAwait(false);
        if (projects?.RootElement is not { ValueKind: JsonValueKind.Array } array) return null;
        var images = new Dictionary<string, Uri>(StringComparer.Ordinal);
        foreach (var project in array.EnumerateArray())
        {
            var id = PackInspector.Value(project, "id");
            if (ids.Contains(id) && HttpsUri(PackInspector.Value(project, "icon_url")) is { Host: "cdn.modrinth.com" } icon &&
                icon.AbsolutePath.StartsWith($"/data/{id}/", StringComparison.Ordinal))
                images.TryAdd(id, icon);
        }
        return matches.Where(item => images.ContainsKey(item.Value)).ToDictionary(item => item.Key, item => images[item.Value], StringComparer.Ordinal);
    }

    static string? CurseForgeSlug(string url)
    {
        if (!Uri.TryCreate(url, UriKind.Absolute, out var uri) || uri.Scheme is not ("http" or "https") ||
            uri.Host is not ("www.curseforge.com" or "curseforge.com") || !uri.IsDefaultPort || uri.UserInfo.Length != 0) return null;
        var segments = uri.AbsolutePath.Trim('/').Split('/');
        if (segments is not ["minecraft", "mc-mods" or "bukkit-plugins", var slug] || slug.Length is < 1 or > 100 ||
            !slug.All(c => char.IsAsciiLetterOrDigit(c) || c == '-')) return null;
        return slug;
    }

    async Task<Uri?> FindCurseForgeAsync(string slug, CancellationToken ct)
    {
        using var search = await JsonAsync(CurseForgeApi + "/mods/search?gameId=432&slug=" + Uri.EscapeDataString(slug),
            null, ct).ConfigureAwait(false);
        if (search?.RootElement is not { ValueKind: JsonValueKind.Object } root ||
            !root.TryGetProperty("data", out var projects) || projects.ValueKind != JsonValueKind.Array) return null;
        Uri? result = null;
        foreach (var project in projects.EnumerateArray())
        {
            if (!PackInspector.Value(project, "slug").Equals(slug, StringComparison.OrdinalIgnoreCase) ||
                !project.TryGetProperty("logo", out var logo)) continue;
            var image = HttpsUri(PackInspector.Value(logo, "thumbnailUrl"));
            if (image?.Host is not ("media.forgecdn.net" or "mediafiles.forgecdn.net" or "mediafilez.forgecdn.net")) continue;
            if (result is not null && result != image) return null;
            result = image;
        }
        return result;
    }

    static Uri? HttpsUri(string url) => Uri.TryCreate(url, UriKind.Absolute, out var uri) && uri.Scheme == "https" &&
        uri.IsDefaultPort && uri.UserInfo.Length == 0 ? uri : null;

    async Task<JsonDocument?> JsonAsync(string address, object? body, CancellationToken ct)
    {
        var bytes = await FetchAsync(new Uri(address), body, JsonLimit, ct).ConfigureAwait(false);
        if (bytes is null) return null;
        try { return JsonDocument.Parse(bytes); }
        catch (JsonException) { return null; }
    }

    async Task<byte[]?> FetchAsync(Uri address, object? body, int sizeLimit, CancellationToken ct)
    {
        using var deadline = CancellationTokenSource.CreateLinkedTokenSource(ct);
        deadline.CancelAfter(TimeSpan.FromSeconds(7));
        try
        {
            using var request = new HttpRequestMessage(body is null ? HttpMethod.Get : HttpMethod.Post, address);
            request.Headers.UserAgent.ParseAdd("WitherServerManager/1.26 (Minecraft server manager for Windows)");
            if (address.Host == "api.curseforge.com" && !string.IsNullOrEmpty(curseForgeKey))
                request.Headers.Add("x-api-key", curseForgeKey);
            if (body is not null) request.Content = JsonContent.Create(body);
            using var response = await http.SendAsync(request, HttpCompletionOption.ResponseHeadersRead, deadline.Token).ConfigureAwait(false);
            if (!response.IsSuccessStatusCode || response.Content.Headers.ContentLength > sizeLimit) return null;
            await response.Content.LoadIntoBufferAsync(sizeLimit, deadline.Token).ConfigureAwait(false);
            return await response.Content.ReadAsByteArrayAsync(deadline.Token).ConfigureAwait(false);
        }
        catch (Exception ex) when (ex is HttpRequestException or IOException or FormatException ||
            ex is OperationCanceledException && !ct.IsCancellationRequested) { return null; }
    }

    string CachePath(string hash) => Storage.Within(storage.Data, Path.Combine("cache", "mod-artwork", hash + ".png"));

    BitmapSource? ReadCached(string hash)
    {
        if (covers.TryGetValue(hash, out var cached)) return cached;
        try
        {
            var file = new FileInfo(CachePath(hash));
            if (!file.Exists || file.Length is <= 0 or > ArtworkLimit) return null;
            using var input = file.OpenRead();
            if (input.Length is <= 0 or > ArtworkLimit) return null;
            var bytes = new byte[(int)input.Length];
            input.ReadExactly(bytes);
            var image = ReadPng(bytes);
            if (image is not null) Remember(hash, image);
            return image;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or NotSupportedException or FormatException or ArgumentException)
        { return null; }
    }

    async Task<BitmapSource?> DownloadCoverAsync(string hash, Uri icon, CancellationToken ct)
    {
        var bytes = await FetchAsync(icon, null, ArtworkLimit, ct).ConfigureAwait(false);
        if (bytes is null) return null;
        using var data = SKData.CreateCopy(bytes);
        using var codec = SKCodec.Create(data);
        if (codec is null || codec.EncodedFormat is not (SKEncodedImageFormat.Png or SKEncodedImageFormat.Jpeg or SKEncodedImageFormat.Webp) ||
            codec.Info.Width is < 1 or > 2048 || codec.Info.Height is < 1 or > 2048) return null;
        using var bitmap = SKBitmap.Decode(codec);
        if (bitmap is null) return null;
        double scale = Math.Min(1, 96d / Math.Max(bitmap.Width, bitmap.Height));
        var size = new SKSizeI(Math.Max(1, (int)(bitmap.Width * scale)), Math.Max(1, (int)(bitmap.Height * scale)));
        using var resized = bitmap.Resize(size, new SKSamplingOptions(SKFilterMode.Linear));
        using var png = resized?.Encode(SKEncodedImageFormat.Png, 100);
        if (png is null) return null;
        var buffer = png.ToArray();
        var image = ReadPng(buffer);
        if (image is null) return null;
        Remember(hash, image);
        WriteCache(hash, buffer);
        return image;
    }

    static BitmapSource? ReadPng(byte[] bytes)
    {
        ReadOnlySpan<byte> signature = [137, 80, 78, 71, 13, 10, 26, 10];
        if (bytes.Length < 24 || !bytes.AsSpan().StartsWith(signature) ||
            BinaryPrimitives.ReadUInt32BigEndian(bytes.AsSpan(16)) is < 1 or > 96 ||
            BinaryPrimitives.ReadUInt32BigEndian(bytes.AsSpan(20)) is < 1 or > 96) return null;
        using var input = new MemoryStream(bytes, writable: false);
        var image = new PngBitmapDecoder(input, BitmapCreateOptions.PreservePixelFormat, BitmapCacheOption.OnLoad).Frames[0];
        if (image.PixelWidth is < 1 or > 96 || image.PixelHeight is < 1 or > 96)
            return null;
        image.Freeze();
        return image;
    }

    void Remember(string hash, BitmapSource image)
    {
        if (covers.Count < 512) covers.TryAdd(hash, image);
    }

    void WriteCache(string hash, byte[] image)
    {
        try
        {
            var path = CachePath(hash);
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            Storage.ReplaceBytes(path, image);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
    }
}
