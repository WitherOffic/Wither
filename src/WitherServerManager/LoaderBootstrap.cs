using System.IO;
using System.IO.Compression;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace WitherServerManager;

internal sealed record LoaderBootstrap(string Minecraft, string Loader, string Version, bool FromServerPackCreator = false,
    LaunchHeap? Heap = null, bool RepairsLibraries = false, string WorkingFolder = ".")
{
    internal static LoaderBootstrap? Detect(IEnumerable<string> files)
    {
        LoaderBootstrap? result = null;
        foreach (var file in files.Where(path => path.EndsWith("-installer.jar", StringComparison.OrdinalIgnoreCase)))
        {
            var spec = Read(file);
            if (spec is null) continue;
            if (result is not null && result != spec) return null;
            result = spec;
        }
        return result;
    }

    static LoaderBootstrap? Read(string file)
    {
        try
        {
            Storage.RejectLink(file);
            using var jar = ZipFile.OpenRead(file);
            var manifest = PackInspector.ReadEntry(jar, "META-INF/MANIFEST.MF");
            if (!manifest.Split('\n').Any(line => line.TrimEnd('\r') == "Main-Class: net.minecraftforge.installer.SimpleInstaller")) return null;
            using var profile = JsonDocument.Parse(PackInspector.ReadEntry(jar, "install_profile.json"));
            var root = profile.RootElement;
            var minecraft = PackInspector.Value(root, "minecraft");
            var version = PackInspector.Value(root, "version");
            if (!VersionId(minecraft)) return null;
            var leaf = Path.GetFileName(file);
            var forge = minecraft + "-forge-";
            if (version.StartsWith(forge, StringComparison.Ordinal) && VersionId(version[forge.Length..]))
            {
                var build = version[forge.Length..];
                var coordinate = minecraft + "-" + build;
                if (PackInspector.Value(root, "path") == "net.minecraftforge:forge:" + coordinate &&
                    leaf.Equals($"forge-{coordinate}-installer.jar", StringComparison.OrdinalIgnoreCase))
                    return new(minecraft, "Forge", build);
            }
            const string neo = "neoforge-";
            if (version.StartsWith(neo, StringComparison.Ordinal) && VersionId(version[neo.Length..]) &&
                leaf.Equals($"{version}-installer.jar", StringComparison.OrdinalIgnoreCase))
            {
                using var launch = JsonDocument.Parse(PackInspector.ReadEntry(jar, "version.json"));
                if (PackInspector.Value(launch.RootElement, "inheritsFrom") == minecraft && PackInspector.Value(launch.RootElement, "id") == version)
                    return new(minecraft, "NeoForge", version[neo.Length..]);
            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException or JsonException) { }
        return null;
    }

    internal static bool VersionId(string value) => Regex.IsMatch(value, @"\A[0-9][A-Za-z0-9.+_-]{0,59}\z", RegexOptions.CultureInvariant);

    internal static bool IncludePayload(string relative, bool fromServerPackCreator = false)
    {
        var parts = Storage.RelativeParts(relative);
        var top = parts[0];
        if (top.Equals("libraries", StringComparison.OrdinalIgnoreCase)) return false;
        if (fromServerPackCreator && (top.Equals("manifest.json", StringComparison.OrdinalIgnoreCase) ||
            top.Equals("variables.txt", StringComparison.OrdinalIgnoreCase) || top.EndsWith(".jar", StringComparison.OrdinalIgnoreCase)))
            return false;
        return !(top.Equals(Installer.RecipeFile, StringComparison.OrdinalIgnoreCase) ||
            top.Equals("user_jvm_args.txt", StringComparison.OrdinalIgnoreCase) || top.EndsWith("-installer.jar", StringComparison.OrdinalIgnoreCase) ||
            new[] { ".bat", ".cmd", ".sh", ".ps1", ".fish" }.Contains(Path.GetExtension(top), StringComparer.OrdinalIgnoreCase));
    }
}
