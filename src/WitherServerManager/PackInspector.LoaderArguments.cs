using System.IO;
using System.Security.Cryptography;
using System.Text.Json;

namespace WitherServerManager;

internal sealed record LoaderLibraryRepair(LoaderBootstrap Recipe, string File, string Digest, bool RestoreArguments = false);

public static partial class PackInspector
{
    sealed record GeneratedLoaderArguments(string[] Arguments, string[] Missing, LoaderBootstrap? ExactRecipe, string Digest)
    {
        internal string? MissingLibrary => Missing.FirstOrDefault();
        internal LoaderBootstrap? Repair => Missing.Length > 0 ? ExactRecipe : null;
    }

    sealed record DetectedLoaderRepair(LoaderBootstrap Recipe, string MissingLibrary, LoaderLibraryRepair? InPlace);

    internal static bool IsUnixLoaderArguments(string file) => IsLoaderArgumentFile(file) &&
        Path.GetFileName(file).Equals("unix_args.txt", StringComparison.OrdinalIgnoreCase);

    // Installers generate a platform-specific file beside the same libraries.
    internal static string? SelectLoaderArguments(string work, string file, bool allowIncomplete = false)
    {
        if (Path.GetFileName(file).Equals("win_args.txt", StringComparison.OrdinalIgnoreCase) &&
            File.Exists(Storage.Within(work, file))) return file;
        var directory = Path.GetDirectoryName(file)!;
        var windows = Path.Combine(directory, "win_args.txt");
        if (File.Exists(Storage.Within(work, windows))) return windows;
        var unix = Path.Combine(directory, "unix_args.txt");
        return ReadGeneratedLoaderArguments(work, unix) is { } plan &&
            (plan.MissingLibrary is null || allowIncomplete && plan.Repair is not null) ? unix : null;
    }

    internal static string[]? ReadUnixLoaderArguments(string work, string file) =>
        IsUnixLoaderArguments(file) && ReadGeneratedLoaderArguments(work, file) is { MissingLibrary: null } plan
            ? plan.Arguments : null;

    static string? SelectScriptLoaderArguments(string work, string file, bool restoreArguments) =>
        SelectLoaderArguments(work, file, allowIncomplete: true) ??
        (restoreArguments && MissingArgumentsRecipe(work, file) is not null ? file : null);

    static LoaderBootstrap? MissingArgumentsRecipe(string work, string file)
    {
        if (LoaderArgumentBuild(file) is not { } coordinate) return null;
        var sibling = Path.GetDirectoryName(file)!;
        return Path.Exists(Storage.Within(work, Path.Combine(sibling, "win_args.txt"))) ||
            Path.Exists(Storage.Within(work, Path.Combine(sibling, "unix_args.txt"))) ? null : ExactRecipe(coordinate, null);
    }

    static (LaunchEntry Entry, LoaderLibraryRepair Repair)? FindMissingLoaderLaunch(string root, IEnumerable<string> scripts)
    {
        (LaunchEntry Entry, LoaderLibraryRepair Repair)? result = null;
        foreach (var script in scripts)
        {
            if (!File.Exists(script)) continue;
            Storage.RejectLink(script);
            if (ReadScript(root, script, ".", restoreArguments: true) is not { Kind: EntryKind.Arguments, ScriptIsSimple: true } plan) continue;
            var work = plan.WorkingFolder == "." ? root : Storage.Within(root, plan.WorkingFolder);
            if (MissingArgumentsRecipe(work, plan.File) is not { } recipe) continue;
            recipe = recipe with { WorkingFolder = plan.WorkingFolder };
            if (result is { Repair.Recipe: var previous } &&
                ((previous.Loader, previous.Minecraft, previous.Version) != (recipe.Loader, recipe.Minecraft, recipe.Version) ||
                    !Installer.SameManagedPath(previous.WorkingFolder, recipe.WorkingFolder))) return null;
            result ??= (plan, new LoaderLibraryRepair(recipe, plan.File,
                Convert.ToHexString(SHA256.HashData(JsonSerializer.SerializeToUtf8Bytes(plan))), RestoreArguments: true));
        }
        return result;
    }

    internal static string? VerifiedGeneratedArguments(string work, LoaderLibraryRepair repair) =>
        ReadGeneratedLoaderArguments(work, repair.File) is { MissingLibrary: null, ExactRecipe: { } recipe } args &&
        (recipe.Loader, recipe.Minecraft, recipe.Version) == (repair.Recipe.Loader, repair.Recipe.Minecraft, repair.Recipe.Version)
            ? args.Digest : null;

    internal static bool HasMissingGeneratedLibraries(string root, string file, Installer.Recipe recipe) =>
        ReadGeneratedLoaderArguments(root, file)?.Repair is { } repair &&
        (repair.Loader, repair.Minecraft, repair.Version) == (recipe.Loader, recipe.Minecraft, recipe.LoaderVersion);

    static GeneratedLoaderArguments? ReadGeneratedLoaderArguments(string work, string file)
    {
        const string legacyClassPath = "-DlegacyClassPath=";
        const string libraryDirectory = "-DlibraryDirectory=";
        if (LoaderArgumentBuild(file) is not { } build) return null;
        bool unix = IsUnixLoaderArguments(file);
        var missing = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        bool hasModulePath = false;
        try
        {
            using var source = File.OpenRead(Storage.Within(work, file));
            if (source.Length > 128 * 1024) return null;
            var content = new byte[(int)source.Length];
            source.ReadExactly(content);
            using var input = new MemoryStream(content, writable: false);
            using var reader = new StreamReader(input);
            var lines = new List<string>();
            while (reader.ReadLine() is { } line) lines.Add(line);
            var args = LaunchMemory.ReadArgumentLines(lines).ToArray();
            if (args.Any(arg => arg.Any(c => !char.IsAscii(c) || char.IsControl(c)) || arg.StartsWith('@'))) return null;
            var digest = Convert.ToHexString(SHA256.HashData(content));
            for (int index = 0; index < args.Length; index++)
            {
                var arg = args[index];
                if (arg == "-jar")
                {
                    if (build.Loader != "Forge" || index + 1 == args.Length ||
                        !args[index + 1].Equals($"forge-{build.Build}-shim.jar", StringComparison.OrdinalIgnoreCase)) return null;
                    if (!File.Exists(Storage.Within(work, args[index + 1]))) missing.Add(args[index + 1]);
                    return new(args, [.. missing], ExactRecipe(build, null), digest);
                }
                if (arg is "cpw.mods.bootstraplauncher.BootstrapLauncher" or "net.minecraftforge.bootstrap.ForgeBootstrap")
                {
                    var serverArgs = args[(index + 1)..];
                    if (ArgumentValue(serverArgs, "--launchTarget") is not ("forgeserver" or "forge_server" or "neoforgeserver")) return null;
                    bool repairable = hasModulePath && missing.All(path =>
                        path.Equals("libraries", StringComparison.OrdinalIgnoreCase) ||
                        path.Replace('\\', '/').StartsWith("libraries/", StringComparison.OrdinalIgnoreCase) &&
                        path.EndsWith(".jar", StringComparison.OrdinalIgnoreCase));
                    return new(args, [.. missing], repairable ? ExactRecipe(build, serverArgs) : null, digest);
                }
                if (LaunchMemory.IsJavaTargetOption(arg) || !arg.StartsWith('-')) return null;

                var property = arg.Split('=', 2);
                if (property[0] is "--patch-module" or "--source" or "--disable-@files") return null;
                if (property[0] is "-cp" or "-classpath" or "--class-path" or "-p" or "--module-path" or "--upgrade-module-path")
                {
                    hasModulePath |= property[0] is "-p" or "--module-path";
                    if (property.Length == 2)
                    {
                        if (WindowsPathList(work, property[1], unix, missing) is not { } paths) return null;
                        args[index] = property[0] + "=" + paths;
                    }
                    else
                    {
                        if (++index == args.Length || WindowsPathList(work, args[index], unix, missing) is not { } paths) return null;
                        args[index] = paths;
                    }
                }
                else if (arg.StartsWith(legacyClassPath, StringComparison.Ordinal))
                {
                    if (WindowsPathList(work, arg[legacyClassPath.Length..], unix, missing) is not { } paths) return null;
                    args[index] = legacyClassPath + paths;
                }
                else if (arg.StartsWith(libraryDirectory, StringComparison.Ordinal))
                {
                    var directory = arg[libraryDirectory.Length..];
                    if (!Directory.Exists(Storage.Within(work, directory))) missing.Add(directory);
                }
                else if (LaunchMemory.JvmOptionHasValue(arg) && ++index == args.Length) return null;
            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException) { }
        return null;
    }

    static LoaderBootstrap? ExactRecipe((string Loader, string Build) build, string[]? serverArgs)
    {
        var game = "";
        var version = LoaderLibraryVersion(build.Loader, build.Build, ref game);
        if (!LoaderBootstrap.VersionId(game) || !LoaderBootstrap.VersionId(version)) return null;
        if (serverArgs is not null)
        {
            var versionFlag = build.Loader == "Forge" ? "--fml.forgeVersion" : "--fml.neoForgeVersion";
            if (ArgumentValue(serverArgs, versionFlag) != version || ArgumentValue(serverArgs, "--fml.mcVersion") != game)
                return null;
        }
        return new(game, build.Loader, version, RepairsLibraries: true);
    }

    static string? ArgumentValue(string[] args, string name)
    {
        var index = Array.IndexOf(args, name);
        return index >= 0 && index + 1 < args.Length && index == Array.LastIndexOf(args, name) ? args[index + 1] : null;
    }

    static string? WindowsPathList(string work, string value, bool unix, HashSet<string> missing)
    {
        var paths = value.Split(unix ? ':' : ';');
        foreach (var path in paths)
        {
            if (path.Length == 0 || path.Contains(';') || Path.IsPathRooted(path)) return null;
            var resolved = Storage.Within(work, path);
            if (!(path.EndsWith(".jar", StringComparison.OrdinalIgnoreCase) ? File.Exists(resolved) : Path.Exists(resolved)))
                missing.Add(path);
        }
        return string.Join(';', paths);
    }

    static string? FindInstalledLoaderArguments(string work, string family)
    {
        var path = Storage.Within(work, family);
        if (!Directory.Exists(path)) return null;
        return Directory.EnumerateDirectories(path).OrderDescending(StringComparer.OrdinalIgnoreCase)
            .Select(directory => SelectLoaderArguments(work, Path.GetRelativePath(work, Path.Combine(directory, "win_args.txt"))))
            .FirstOrDefault(file => file is not null);
    }

    static DetectedLoaderRepair? FindLoaderRepair(string root, LaunchEntry? entry)
    {
        // A recognized script fixes the intended build, including a nested working directory.
        var folder = entry?.WorkingFolder ?? ".";
        var work = folder == "." ? root : Storage.Within(root, folder);
        if (entry is not null && entry.Kind != EntryKind.Arguments) return null;
        var candidates = entry is { OriginalScript: not null } ? [entry.File] : GeneratedFiles(work).Take(2).ToArray();
        if (candidates is not [var candidate] ||
            ReadGeneratedLoaderArguments(work, candidate) is not { MissingLibrary: { } missing, Repair: { } repair } arguments) return null;
        if (entry is not null && LoaderArgumentBuild(entry.File) != LoaderArgumentBuild(candidate)) return null;

        var settingsFile = Storage.Within(work, "user_jvm_args.txt");
        var options = File.Exists(settingsFile) && new FileInfo(settingsFile).Length <= 128 * 1024
            ? LaunchMemory.JvmOptions(LaunchMemory.ReadArgumentFile(settingsFile)).Concat(entry?.Jvm ?? []).ToArray()
            : entry?.Jvm ?? [];
        var min = LaunchMemory.ReadFlag(options, "-Xms");
        var max = LaunchMemory.ReadFlag(options, "-Xmx");
        var heap = (min > 0 || max > 0) && (min == 0 || min is >= 128 and <= 1_048_576) &&
            (max == 0 || max is >= 128 and <= 1_048_576 && max >= min) ? new LaunchHeap(min, max) : null;
        repair = repair with { WorkingFolder = folder, Heap = heap };
        var inPlace = (entry is null || Installer.SameManagedPath(candidate, entry.File)) &&
            arguments.Missing.All(path => IsOfficialLibraryPath(path, repair))
            ? new LoaderLibraryRepair(repair, candidate, arguments.Digest) : null;
        return new(repair, missing, inPlace);
    }

    internal static string[]? MissingLibrariesForRepair(string work, LoaderLibraryRepair repair)
    {
        var current = ReadGeneratedLoaderArguments(work, repair.File);
        return current is { ExactRecipe: { } recipe } && current.Digest == repair.Digest &&
            (recipe.Loader, recipe.Minecraft, recipe.Version) == (repair.Recipe.Loader, repair.Recipe.Minecraft, repair.Recipe.Version) &&
            current.Missing.All(path => IsOfficialLibraryPath(path, repair.Recipe)) ? current.Missing : null;
    }

    static bool IsOfficialLibraryPath(string path, LoaderBootstrap recipe)
    {
        if (path.Equals("libraries", StringComparison.OrdinalIgnoreCase)) return true;
        if (recipe.Loader == "Forge" &&
            path.Equals($"forge-{recipe.Minecraft}-{recipe.Version}-shim.jar", StringComparison.OrdinalIgnoreCase)) return true;
        var parts = path.Replace('\\', '/').Split('/');
        if (parts.Length < 5 || !parts[0].Equals("libraries", StringComparison.OrdinalIgnoreCase)) return false;
        var artifact = parts[^3];
        var version = parts[^2];
        var leaf = parts[^1];
        return artifact.Length > 0 && artifact.All(c => char.IsAsciiLetterOrDigit(c) || c is '.' or '_' or '-') &&
            LoaderBootstrap.VersionId(version) &&
            leaf.EndsWith(".jar", StringComparison.OrdinalIgnoreCase) &&
            (leaf.Equals($"{artifact}-{version}.jar", StringComparison.OrdinalIgnoreCase) ||
                leaf.StartsWith($"{artifact}-{version}-", StringComparison.OrdinalIgnoreCase));
    }

    static IEnumerable<string> GeneratedFiles(string root)
    {
        foreach (var (family, _) in LoaderLibraries.Take(2))
        {
            var path = Storage.Within(root, family);
            if (!Directory.Exists(path)) continue;
            foreach (var directory in Directory.EnumerateDirectories(path))
            {
                var relative = Path.GetRelativePath(root, directory);
                foreach (var leaf in new[] { "win_args.txt", "unix_args.txt" })
                {
                    var file = Path.Combine(relative, leaf);
                    if (!IsLoaderArgumentFile(file) || !File.Exists(Storage.Within(root, file))) continue;
                    yield return file;
                    break;
                }
            }
        }
    }
}
