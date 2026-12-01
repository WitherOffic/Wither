using System.Collections.Concurrent;
using System.IO;
using System.Net;
using System.Net.Http;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Windows.Media.Imaging;
using SkiaSharp;
using WitherServerManager;

internal static class ModArtworkChecks
{
    internal static async Task RunAsync(Storage storage)
    {
        var server = new Server { Name = "Artwork sources" };
        var working = Directory.CreateDirectory(Path.Combine(storage.Root(server), "nested")).FullName;
        var mods = Directory.CreateDirectory(Path.Combine(working, "mods")).FullName;
        var local = Path.Combine(mods, "renamed-mod.jar.disabled");
        AddonChecks.WriteJar(local, "fabric.mod.json", """{"id":"local","name":"Same title","version":"1"}""");
        AddonChecks.WriteJar(Path.Combine(mods, "curse.jar"), "META-INF/mods.toml",
            "modLoader=\"javafml\"\n[[mods]]\nmodId=\"curse\"\ndisplayName=\"Same title\"\ndisplayURL=\"https://www.curseforge.com/minecraft/mc-mods/example-mod\"\n");
        AddonChecks.WriteJar(Path.Combine(mods, "unknown.jar"), "fabric.mod.json", """{"id":"unknown","name":"Same title","version":"1"}""");
        var hash = Convert.ToHexStringLower(SHA512.HashData(File.ReadAllBytes(local)));
        var other = Convert.ToHexStringLower(SHA512.HashData(File.ReadAllBytes(Path.Combine(mods, "unknown.jar"))));
        using var bitmap = new SKBitmap(140, 70);
        bitmap.Erase(SKColors.CornflowerBlue);
        using var webp = bitmap.Encode(SKEncodedImageFormat.Webp, 90);
        var image = webp.ToArray();

        using var api = new HttpClient(new ArtHttp(hash, other, image));
        var entries = ServerFiles.Mods(working);
        var matches = new ArtifactImages();
        await new ModArtworkLookup(storage, api, "fixture-api-key").LoadAsync(server, working, entries, matches, default);
        Check(matches.Images.Count == 2 && matches.Images.ContainsKey("renamed-mod.jar") &&
            matches.Images.ContainsKey("curse.jar") && matches.Images.Values.All(art => art.IsFrozen && art.PixelWidth == 96 && art.PixelHeight == 48),
            "Exact lookup did not decode both bounded project covers or displayed an untrusted icon.");
        using var offline = new HttpClient(new OfflineHttp());
        var restored = new ArtifactImages();
        await new ModArtworkLookup(storage, offline, "").LoadAsync(server, working, entries, restored, default);
        Check(restored.Images.Keys.ToHashSet().SetEquals(matches.Images.Keys), "Downloaded covers did not survive an offline restart.");
        Console.WriteLine("Exact Modrinth hash and CurseForge project link, bounded WebP, untrusted host rejection, and persistent cache verified.");
    }

    internal static async Task VerifyLiveAsync(Storage storage, string jar)
    {
        var server = new Server { Name = "Published Modrinth artwork" };
        var working = storage.Root(server);
        var mods = Directory.CreateDirectory(Path.Combine(working, "mods")).FullName;
        File.Copy(jar, Path.Combine(mods, "renamed.jar.disabled"));
        var result = new ArtifactImages();
        using var deadline = new CancellationTokenSource(TimeSpan.FromSeconds(30));
        await new ModArtworkLookup(storage).LoadAsync(server, working, ServerFiles.Mods(working), result, deadline.Token);
        Check(result.Images.TryGetValue("renamed.jar", out var icon) && icon is { IsFrozen: true, PixelWidth: > 0 },
            "No real Modrinth cover was returned for the published JAR.");
        Console.WriteLine("Downloaded and decoded the published cover from Modrinth for a renamed, disabled JAR.");
    }

    sealed class ArtifactImages : IProgress<(ModFile Mod, BitmapSource Image)>
    {
        internal ConcurrentDictionary<string, BitmapSource> Images { get; } = new();
        public void Report((ModFile Mod, BitmapSource Image) item) => Images.TryAdd(item.Mod.File, item.Image);
    }

    sealed class ArtHttp(string known, string unknown, byte[] image) : HttpMessageHandler
    {
        protected override async Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken ct)
        {
            var uri = request.RequestUri!;
            var key = request.Headers.TryGetValues("x-api-key", out var values) ? values.Single() : null;
            Check(key == (uri.Host == "api.curseforge.com" ? "fixture-api-key" : null), "The CurseForge key escaped its API.");
            if (uri.Host == "api.modrinth.com" && uri.AbsolutePath == "/v2/version_files")
            {
                var content = await request.Content!.ReadAsStringAsync(ct);
                using var posted = JsonDocument.Parse(content);
                var hashes = posted.RootElement.GetProperty("hashes");
                Check(request.Method == HttpMethod.Post && hashes.GetArrayLength() == 3 &&
                    hashes.EnumerateArray().Any(hash => hash.GetString() == known) && !content.Contains("renamed", StringComparison.Ordinal),
                    "The lookup did not submit the exact hash without local file names.");
                return Json(JsonSerializer.Serialize(new Dictionary<string, object>
                {
                    [known] = new { project_id = "TestMod1" },
                    [unknown] = new { project_id = "TestMod2" }
                }));
            }
            if (uri.Host == "api.modrinth.com" && uri.AbsolutePath == "/v2/projects")
                return Json("""
                    [{"id":"TestMod1","icon_url":"https://cdn.modrinth.com/data/TestMod1/icon.webp"},
                     {"id":"TestMod2","icon_url":"https://example.com/data/TestMod2/untrusted.webp"}]
                    """);
            if (uri.Host == "api.curseforge.com" && uri.Query == "?gameId=432&slug=example-mod")
                return Json("""{"data":[{"slug":"example-mod","logo":{"thumbnailUrl":"https://media.forgecdn.net/icon.webp"}}]}""");
            if (uri.Host is "cdn.modrinth.com" or "media.forgecdn.net")
                return new(HttpStatusCode.OK) { Content = new ByteArrayContent(image) };
            throw new InvalidOperationException("The cover resolver sent an unexpected request.");
        }

        static HttpResponseMessage Json(string content) => new(HttpStatusCode.OK)
        { Content = new StringContent(content, Encoding.UTF8, "application/json") };
    }

    sealed class OfflineHttp : HttpMessageHandler
    {
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken ct)
        {
            Check(request.RequestUri!.Host == "api.modrinth.com", "A cached cover went back to the image CDN.");
            throw new HttpRequestException("Offline test.");
        }
    }

    static void Check(bool value, string message)
    {
        if (!value) throw new InvalidOperationException(message);
    }
}
