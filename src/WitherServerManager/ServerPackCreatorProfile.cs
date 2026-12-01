using System.IO;
using System.Text.Json;

namespace WitherServerManager;

internal sealed record ServerPackCreatorProfile(LoaderBootstrap? Recipe, string? Problem)
{
    const string Variables = "variables.txt";
    const string Manifest = "manifest.json";
    static readonly string[] Keys = ["MINECRAFT_VERSION", "MODLOADER", "MODLOADER_VERSION", "JAVA_ARGS"];

    internal static bool HasVariableLayout(string root) => File.Exists(Path.Combine(root, Variables)) &&
        (File.Exists(Path.Combine(root, "start.ps1")) || File.Exists(Path.Combine(root, "start.bat")) ||
            File.Exists(Path.Combine(root, "start.sh")) || File.Exists(Path.Combine(root, "start.fish")));

    internal static ServerPackCreatorProfile? Read(string root)
    {
        var manifest = ReadManifest(Storage.Within(root, Manifest));
        if (manifest is null && !HasVariableLayout(root)) return null;
        var path = Storage.Within(root, Variables);
        if (!File.Exists(path)) return manifest;
        try
        {
            if (new FileInfo(path).Length > 256 * 1024)
                return new(null, "Файл variables.txt слишком велик.");
            var settings = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            foreach (var line in File.ReadLines(path))
            {
                var pair = line.Split('=', 2);
                if (pair.Length != 2 || !Keys.Contains(pair[0].Trim(), StringComparer.OrdinalIgnoreCase)) continue;
                if (!settings.TryAdd(pair[0].Trim(), RemoveQuotes(pair[1].Trim())))
                    return new(null, "Параметры версий в variables.txt повторяются.");
            }
            if (manifest is null && Keys.Take(3).Count(settings.ContainsKey) < 2) return null;
            var variables = FromValues(settings.GetValueOrDefault(Keys[0], ""), settings.GetValueOrDefault(Keys[1], ""),
                settings.GetValueOrDefault(Keys[2], ""), Variables);
            if (variables.Recipe is not { } recipe) return variables;
            if (manifest?.Problem is not null) return manifest;
            if (manifest?.Recipe is { } declared && declared != recipe)
                return new(null, "Версии в manifest.json и variables.txt различаются. Укажите запуск вручную или проверьте файлы исходной сборки.");
            return new(recipe with { Heap = ReadHeap(settings.GetValueOrDefault(Keys[3], "")) }, null);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            return new(null, "Не удалось прочитать variables.txt. " + ex.Message);
        }
    }

    static ServerPackCreatorProfile? ReadManifest(string path)
    {
        if (!File.Exists(path)) return null;
        try
        {
            using var file = File.OpenRead(path);
            if (file.Length > 16 * 1024 * 1024) return null;
            using var document = JsonDocument.Parse(file);
            var root = document.RootElement;
            if (PackInspector.Value(root, "serverPackCreatorVersion").Length == 0 ||
                !root.TryGetProperty("files", out var files) || files.ValueKind != JsonValueKind.Array) return null;
            return FromValues(PackInspector.Value(root, "minecraftVersion"), PackInspector.Value(root, "modloader"),
                PackInspector.Value(root, "modloaderVersion"), Manifest);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException) { return null; }
    }

    static ServerPackCreatorProfile FromValues(string minecraft, string rawLoader, string version, string origin)
    {
        var loader = new[] { "Forge", "NeoForge", "Fabric", "Quilt" }
            .FirstOrDefault(name => name.Equals(rawLoader, StringComparison.OrdinalIgnoreCase));
        if (loader is null || !LoaderBootstrap.VersionId(minecraft) || !LoaderBootstrap.VersionId(version))
            return new(null, $"В {origin} нужны точные версии Minecraft и поддерживаемого загрузчика Forge, NeoForge, Fabric или Quilt.");
        return new(new(minecraft, loader, version, FromServerPackCreator: true), null);
    }

    static string RemoveQuotes(string value) => value.Length > 1 && value[0] is '"' or '\'' && value[0] == value[^1] ? value[1..^1] : value;

    static LaunchHeap? ReadHeap(string value)
    {
        try
        {
            var args = PackInspector.Tokens(value);
            var min = LaunchMemory.ReadFlag(args, "-Xms");
            var max = LaunchMemory.ReadFlag(args, "-Xmx");
            if (min is > 0 and < 128 or > 1_048_576 || max is > 0 and < 128 or > 1_048_576 ||
                max > 0 && min > max || min == 0 && max == 0) return null;
            return new(min, max);
        }
        catch (FormatException) { return null; }
    }
}
