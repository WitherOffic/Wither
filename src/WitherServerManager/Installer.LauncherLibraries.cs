using System.IO;
using System.Net;
using System.Net.Http;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace WitherServerManager;

public sealed partial class Installer
{
    const string FabricRepository = "https://maven.fabricmc.net/";
    const string QuiltRepository = "https://maven.quiltmc.org/repository/release/";

    sealed record LauncherLibrary(string Address, string Host, string Digest);

    internal static async Task<int> InstallMissingLauncherLibrariesAsync(string root, LauncherLibraryDownload request,
        IProgress<string>? progress, CancellationToken ct)
    {
        CheckVersion(request.Minecraft);
        CheckVersion(request.Version);
        var (host, route, id) = request.Loader switch
        {
            "Fabric" => ("meta.fabricmc.net", "v2", "fabric-loader"),
            "Quilt" => ("meta.quiltmc.org", "v3", "quilt-loader"),
            _ => throw new IOException("Для этого загрузчика нет каталога библиотек.")
        };
        progress?.Report($"Проверка библиотек {request.Loader} {request.Version}…");
        var json = await Downloads.TextAsync($"https://{host}/{route}/versions/loader/{Uri.EscapeDataString(request.Minecraft)}/" +
            $"{Uri.EscapeDataString(request.Version)}/server/json", ct, uri => uri.Host == host, 1024 * 1024);
        using var profile = JsonDocument.Parse(json);
        var metadata = profile.RootElement;
        if (PackInspector.Value(metadata, "inheritsFrom") != request.Minecraft ||
            PackInspector.Value(metadata, "id") != $"{id}-{request.Version}-{request.Minecraft}" ||
            !metadata.TryGetProperty("libraries", out var libraries) || libraries.ValueKind != JsonValueKind.Array)
            throw new IOException($"Каталог {request.Loader} вернул сведения для другой версии или неполный список библиотек.");

        var catalogue = new Dictionary<string, LauncherLibrary>(StringComparer.Ordinal);
        foreach (var library in libraries.EnumerateArray())
            Add(PackInspector.Value(library, "name"), PackInspector.Value(library, "url"), CatalogueDigest(library));
        // Quilt's server profile can omit its mappings, which are included by the installer for this exact game version.
        if (request.Loader == "Quilt")
        {
            Add($"org.quiltmc:hashed:{request.Minecraft}", QuiltRepository, "");
            Add($"net.fabricmc:intermediary:{request.Minecraft}", FabricRepository, "");
        }
        var pending = request.Files.Select(file => (File: file, Library: catalogue.GetValueOrDefault(file.MavenPath) ??
            throw new IOException($"Библиотека «{Path.GetFileName(file.RelativeFile)}» отсутствует в каталоге {request.Loader} {request.Version}.")))
            .ToArray();

        int restored = 0;
        foreach (var (file, library) in pending)
        {
            var destination = Storage.Within(root, file.RelativeFile);
            if (File.Exists(destination)) continue;
            Func<Uri, bool> allowed = uri => uri.Host == library.Host;
            var digest = library.Digest;
            if (digest.Length == 0)
            {
                try { digest = await ReadDigestAsync("sha256", 64); }
                catch (HttpRequestException ex) when (ex.StatusCode == HttpStatusCode.NotFound)
                {
                    digest = await ReadDigestAsync("sha1", 40);
                }
            }
            await Downloads.FileAsync(library.Address, destination, digest, progress, allowed, ct);
            restored++;

            async Task<string> ReadDigestAsync(string algorithm, int length)
            {
                var content = await Downloads.TextAsync(library.Address + "." + algorithm, ct, allowed, 4096);
                return RequireHash(content.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries).FirstOrDefault() ?? "", length);
            }
        }
        return restored;

        void Add(string coordinate, string repository, string digest)
        {
            if (repository is not (FabricRepository or QuiltRepository) ||
                coordinate.Split(':') is not [var group, var artifact, var version] ||
                !group.Split('.').All(MavenPart) || !MavenPart(artifact) || !MavenPart(version)) return;
            var path = $"{group.Replace('.', '/')}/{artifact}/{version}/{artifact}-{version}.jar";
            // Maven coordinates have already been restricted to safe path characters. Quilt serves '+' literally.
            var source = new Uri(repository + path);
            catalogue.TryAdd(path, new(source.AbsoluteUri, source.Host, digest));
        }
    }

    static bool MavenPart(string value) => Regex.IsMatch(value, @"\A[A-Za-z0-9][A-Za-z0-9.+_-]{0,119}\z", RegexOptions.CultureInvariant);

    static string CatalogueDigest(JsonElement library)
    {
        foreach (var (field, length) in new[] { ("sha512", 128), ("sha256", 64), ("sha1", 40) })
            if (PackInspector.Value(library, field) is { Length: > 0 } digest) return RequireHash(digest, length);
        return "";
    }
}
