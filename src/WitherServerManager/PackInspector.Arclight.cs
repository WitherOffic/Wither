using System.IO.Compression;
using System.Text.Json;

namespace WitherServerManager;

public static partial class PackInspector
{
    sealed record ArclightProfile(string Minecraft, string Platform, string Version);

    static ArclightProfile? ReadArclightProfile(ZipArchive jar)
    {
        var launch = ReadEntry(jar, "arclight-server-launch.properties").Split('\n')
            .Select(line => line.Trim()).FirstOrDefault(line => line.StartsWith("launch.mainClass=", StringComparison.Ordinal));
        var (platform, key) = launch switch
        {
            "launch.mainClass=io.izzel.arclight.boot.fabric.application.Main_Fabric" => ("Fabric", "fabricLoader"),
            "launch.mainClass=io.izzel.arclight.boot.neoforge.application.Main_Neoforge" => ("NeoForge", "neoforge"),
            "launch.mainClass=io.izzel.arclight.boot.forge.application.Main_Forge" => ("Forge", "forge"),
            null when jar.GetEntry("io/izzel/arclight/boot/application/Main_Forge.class") is not null => ("Forge", "forge"),
            _ => ("", "")
        };
        var source = ReadEntry(jar, "META-INF/installer.json");
        if (source.Length == 0) return null;
        try
        {
            using var document = JsonDocument.Parse(source);
            if (document.RootElement.ValueKind != JsonValueKind.Object ||
                !document.RootElement.TryGetProperty("installer", out var installer)) return null;
            var game = Value(installer, "minecraft");
            if (!LoaderBootstrap.VersionId(game)) return null;
            var version = Value(installer, key);
            return LoaderBootstrap.VersionId(version) ? new(game, platform, version) : new(game, "", "");
        }
        catch (JsonException) { return null; }
    }

    static bool IsArclightBaseArguments(JarInfo[] jars, string file)
    {
        if (jars.Length == 0 || LoaderArgumentBuild(file) is not { } installed) return false;
        var game = "";
        var version = LoaderLibraryVersion(installed.Loader, installed.Build, ref game);
        var platform = new ArclightProfile(game, installed.Loader, version);
        return jars.Any(jar => jar.Arclight == platform);
    }
}
