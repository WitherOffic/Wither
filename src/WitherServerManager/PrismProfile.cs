using System.IO;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace WitherServerManager;

internal sealed record PrismProfile(string Minecraft, string Loader, string LoaderVersion, string DataDirectory,
    string[] ExtraComponents, bool HasServerRecipe)
{
    const string Manifest = "mmc-pack.json";
    static readonly Dictionary<string, string> Loaders = new(StringComparer.Ordinal)
    {
        ["net.minecraftforge"] = "Forge", ["net.neoforged"] = "NeoForge",
        ["net.fabricmc.fabric-loader"] = "Fabric", ["org.quiltmc.quilt-loader"] = "Quilt"
    };
    static readonly HashSet<string> ClientComponents = new(StringComparer.Ordinal)
    { "net.minecraft", "org.lwjgl", "org.lwjgl3", "net.fabricmc.intermediary", "net.minecraft.java", "net.adoptium.java", "com.azul.java", "com.ibm.java" };
    static readonly string[] GameDirectories = ["minecraft", ".minecraft"];

    internal static bool LooksLike(string root) => File.Exists(Path.Combine(root, Manifest)) &&
        (File.Exists(Path.Combine(root, "instance.cfg")) || GameDirectories.Any(name => Directory.Exists(Path.Combine(root, name))));

    internal static bool IsGameDirectory(string name) => GameDirectories.Contains(name, StringComparer.OrdinalIgnoreCase);

    internal static PrismProfile Read(string root)
    {
        var manifest = Storage.Within(root, Manifest);
        using var file = File.OpenRead(manifest);
        if (file.Length > 1024 * 1024) throw new IOException("Файл mmc-pack.json больше 1 МиБ.");
        using var document = JsonDocument.Parse(file);
        var json = document.RootElement;
        if (json.ValueKind != JsonValueKind.Object || !json.TryGetProperty("formatVersion", out var version) ||
            version.ValueKind != JsonValueKind.Number || !version.TryGetInt32(out var schema) || schema != 1 ||
            !json.TryGetProperty("components", out var components) || components.ValueKind != JsonValueKind.Array || components.GetArrayLength() > 256)
            throw new IOException("Ожидался профиль Prism с форматом mmc-pack.json версии 1.");

        var items = new Dictionary<string, string>(StringComparer.Ordinal);
        foreach (var component in components.EnumerateArray())
        {
            var id = PackInspector.Value(component, "uid");
            if (id.Length is < 1 or > 128 || !items.TryAdd(id, PackInspector.Value(component, "version")))
                throw new IOException("Профиль содержит пустой или повторяющийся идентификатор компонента.");
        }
        if (!items.TryGetValue("net.minecraft", out var minecraft) || !ValidVersion(minecraft))
            throw new IOException("Профиль не указал поддерживаемую версию Minecraft.");
        var loaders = items.Where(entry => Loaders.ContainsKey(entry.Key)).ToArray();
        var recipe = loaders.Length <= 1 && (loaders.Length == 0 || ValidVersion(loaders[0].Value));
        var loader = loaders.Length == 1 ? Loaders[loaders[0].Key] : loaders.Length == 0 ? "Vanilla" : "";
        var game = GameDirectories.FirstOrDefault(name => Directory.Exists(Storage.Within(root, name))) ?? ".";
        var extras = items.Keys.Where(id => !Loaders.ContainsKey(id) && !ClientComponents.Contains(id)).Order(StringComparer.Ordinal).ToArray();
        return new(minecraft, loader, loaders.Length == 1 ? loaders[0].Value : "", game, extras, recipe);
    }

    static bool ValidVersion(string version) => Regex.IsMatch(version, @"\A[0-9][A-Za-z0-9.+_-]{0,59}\z", RegexOptions.CultureInvariant);

    internal string GameRoot(string root) => DataDirectory == "." ? root : Storage.Within(root, DataDirectory);

    internal IReadOnlyList<ModFile> Modules(string root, CancellationToken ct)
    {
        var mods = Storage.Within(GameRoot(root), "mods");
        if (!Directory.Exists(mods)) return [];
        var files = new List<ModFile>();
        foreach (var path in Directory.EnumerateFiles(mods, "*.jar"))
        {
            ct.ThrowIfCancellationRequested();
            Storage.RejectLink(path);
            var addon = ServerFiles.ReadMod(path, Path.GetFileName(path), enabled: true, validate: true);
            files.Add(addon);
        }
        return files;
    }

    internal int Transfer(string root, string destination, bool unknownMods, bool configuration, CancellationToken ct)
    {
        var game = GameRoot(root);
        var transfer = new List<(string Relative, long Size, bool Addon)>();
        int copied = 0;
        if (Loader != "Vanilla")
        {
            foreach (var addon in Modules(root, ct))
            {
                if (!ForServer(addon, unknownMods)) continue;
                Add("mods/" + addon.File, addon: true);
                copied++;
            }
        }
        if (configuration)
            foreach (var folder in new[] { "config", "defaultconfigs", "kubejs", "scripts" })
            {
                var source = Storage.Within(game, folder);
                if (!Directory.Exists(source)) continue;
                foreach (var path in Storage.Files(source))
                {
                    var relative = Path.GetRelativePath(game, path);
                    var parts = Storage.RelativeParts(relative);
                    if (folder == "kubejs" && parts.Length > 1 && parts[1].Equals("client_scripts", StringComparison.OrdinalIgnoreCase)) continue;
                    Add(relative);
                }
            }
        var total = transfer.Sum(file => file.Size);
        Storage.RequireSpace(destination, checked(total + 64L * 1024 * 1024));
        var meter = new Storage.TransferMeter(null, total, transfer.Count);
        var buffer = new byte[131072];
        foreach (var (relative, size, addon) in transfer)
        {
            ct.ThrowIfCancellationRequested();
            var source = Storage.Within(game, relative);
            var target = Storage.Within(destination, relative);
            Directory.CreateDirectory(Path.GetDirectoryName(target)!);
            using (var input = new FileStream(source, FileMode.Open, FileAccess.Read, FileShare.Read, buffer.Length, FileOptions.SequentialScan))
            using (var output = new FileStream(target, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                Storage.TransferFile(input, output, buffer, size, null, relative, meter, ct);
                output.Flush(flushToDisk: true);
            }
            if (addon && !ForServer(ServerFiles.ReadMod(target, Path.GetFileName(target), enabled: true, validate: true), unknownMods))
                throw new IOException($"Файл «{relative}» изменился. Повторите подготовку с обновлённым профилем.");
            meter.FileComplete();
        }
        return copied;

        void Add(string relative, bool addon = false)
        {
            ct.ThrowIfCancellationRequested();
            var source = Storage.Within(game, relative);
            transfer.Add((relative, new FileInfo(source).Length, addon));
        }
    }

    static bool ForServer(ModFile addon, bool includeUnknown) => !addon.Plugin && addon.Side != "Клиент" &&
        (includeUnknown || addon.Side is "Сервер" or "Обе стороны");
}
