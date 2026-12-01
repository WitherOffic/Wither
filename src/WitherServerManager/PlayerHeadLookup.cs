using System.IO;
using System.Net.Http;
using System.Text.Json;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using SkiaSharp;

namespace WitherServerManager;

internal sealed class PlayerHeadLookup : IDisposable
{
    const int SkinLimit = 64 * 1024;
    static readonly TimeSpan CacheAge = TimeSpan.FromHours(6);
    readonly Storage storage;
    readonly CancellationTokenSource shutdown = new();
    readonly CancellationToken stopped;
    readonly SemaphoreSlim downloads = new(3);
    readonly Dictionary<string, (DateTimeOffset Expires, Task<BitmapSource?> Face)> active = new(StringComparer.OrdinalIgnoreCase);

    internal PlayerHeadLookup(Storage storage)
    {
        this.storage = storage;
        stopped = shutdown.Token;
    }

    // Called by visible rows on the window's dispatcher. Both lists share the same pending or completed request.
    internal Task<BitmapSource?> GetAsync(string name)
    {
        if (stopped.IsCancellationRequested || !PlayerAccessList.ValidName(name)) return Task.FromResult<BitmapSource?>(null);
        var now = DateTimeOffset.UtcNow;
        if (active.TryGetValue(name, out var current) && (current.Expires > now || !current.Face.IsCompleted))
            return current.Face;
        if (active.Count >= 512)
        {
            var oldest = active.Where(item => item.Value.Face.IsCompleted).MinBy(item => item.Value.Expires);
            if (oldest.Key is null) return Task.FromResult<BitmapSource?>(null);
            active.Remove(oldest.Key);
        }
        var request = Task.Run(() => LoadAsync(name));
        active[name] = (now.AddMinutes(2), request);
        return request;
    }

    async Task<BitmapSource?> LoadAsync(string name)
    {
        BitmapSource? cached = null;
        try
        {
            var path = Storage.Within(storage.Data, Path.Combine("cache", "player-heads", "head-" + name.ToLowerInvariant() + ".png"));
            if (File.Exists(path))
            {
                using var input = File.OpenRead(path);
                if (input.Length is > 0 and <= SkinLimit)
                {
                    var bytes = new byte[(int)input.Length];
                    input.ReadExactly(bytes);
                    cached = ReadFace(bytes);
                }
                if (cached is not null && DateTime.UtcNow - File.GetLastWriteTimeUtc(path) < CacheAge) return cached;
            }

            await downloads.WaitAsync(stopped).ConfigureAwait(false);
            try
            {
                using var deadline = CancellationTokenSource.CreateLinkedTokenSource(stopped);
                deadline.CancelAfter(TimeSpan.FromSeconds(9));
                var ct = deadline.Token;
                var profile = await PlayerAccessList.LookupAsync(name, ct).ConfigureAwait(false);
                var session = await Downloads.TextAsync($"https://sessionserver.mojang.com/session/minecraft/profile/{profile.Id:N}",
                    ct, uri => uri.Host == "sessionserver.mojang.com", maxBytes: 16 * 1024).ConfigureAwait(false);
                if (SkinUrl(session, profile.Id) is not { } address) return cached;
                var image = await Downloads.BytesAsync(address.AbsoluteUri, ct, OfficialTexture, SkinLimit).ConfigureAwait(false);
                if (ReadFace(image) is not { } face) return cached;
                try
                {
                    Directory.CreateDirectory(Path.GetDirectoryName(path)!);
                    Storage.ReplaceBytes(path, image);
                }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
                return face;
            }
            finally { downloads.Release(); }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or HttpRequestException or
            OperationCanceledException or FormatException or JsonException or ArgumentException or NotSupportedException)
        {
            return cached;
        }
    }

    internal static Uri? SkinUrl(string response, Guid id)
    {
        if (string.IsNullOrWhiteSpace(response)) return null;
        using var json = JsonDocument.Parse(response);
        var profile = json.RootElement;
        if (profile.ValueKind != JsonValueKind.Object || PlayerAccessList.ParseUuid(PackInspector.Value(profile, "id")) != id ||
            !profile.TryGetProperty("properties", out var properties) || properties.ValueKind != JsonValueKind.Array) return null;
        foreach (var property in properties.EnumerateArray())
        {
            if (PackInspector.Value(property, "name") != "textures") continue;
            using var decoded = JsonDocument.Parse(Convert.FromBase64String(PackInspector.Value(property, "value")));
            var body = decoded.RootElement;
            if (body.ValueKind != JsonValueKind.Object || PlayerAccessList.ParseUuid(PackInspector.Value(body, "profileId")) != id ||
                !body.TryGetProperty("textures", out var textures) || textures.ValueKind != JsonValueKind.Object ||
                !textures.TryGetProperty("SKIN", out var skin)) return null;
            if (!Uri.TryCreate(PackInspector.Value(skin, "url"), UriKind.Absolute, out var url) || !OfficialTexture(url)) return null;
            return new UriBuilder(url) { Scheme = "https", Port = -1 }.Uri;
        }
        return null;
    }

    static bool OfficialTexture(Uri uri) => uri.Scheme is "http" or "https" && uri.Host == "textures.minecraft.net" &&
        uri.IsDefaultPort && uri.UserInfo.Length == 0 && uri.Query.Length == 0 && uri.Fragment.Length == 0 &&
        uri.AbsolutePath.StartsWith("/texture/", StringComparison.Ordinal) &&
        uri.AbsolutePath[9..] is { Length: >= 32 and <= 64 } hash && hash.All(Uri.IsHexDigit);

    internal static BitmapSource? ReadFace(byte[] bytes)
    {
        if (bytes.Length is <= 0 or > SkinLimit) return null;
        using var data = SKData.CreateCopy(bytes);
        using var codec = SKCodec.Create(data);
        if (codec is null || codec.EncodedFormat != SKEncodedImageFormat.Png ||
            codec.Info.Width != 64 || codec.Info.Height is not (32 or 64)) return null;
        using var skin = SKBitmap.Decode(codec);
        if (skin is null) return null;
        using var head = new SKBitmap(8, 8, SKColorType.Bgra8888, SKAlphaType.Premul);
        using var canvas = new SKCanvas(head);
        canvas.Clear();
        var face = new SKRect(0, 0, 8, 8);
        var sampling = new SKSamplingOptions(SKFilterMode.Nearest);
        canvas.DrawBitmap(skin, new SKRect(8, 8, 16, 16), face, sampling);
        // Old 64×32 skins can store an opaque unused hat region.
        if (skin.Height == 64 || HasTransparentOverlay(skin)) canvas.DrawBitmap(skin, new SKRect(40, 8, 48, 16), face, sampling);
        canvas.Flush();
        var bitmap = BitmapSource.Create(8, 8, 96, 96, PixelFormats.Pbgra32, null, head.Bytes, head.RowBytes);
        bitmap.Freeze();
        return bitmap;
    }

    static bool HasTransparentOverlay(SKBitmap skin)
    {
        for (int y = 8; y < 16; y++)
            for (int x = 40; x < 48; x++)
                if (skin.GetPixel(x, y).Alpha < 255) return true;
        return false;
    }

    public void Dispose()
    {
        shutdown.Cancel();
        shutdown.Dispose();
    }
}
