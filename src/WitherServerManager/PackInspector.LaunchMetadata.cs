using System.IO;

namespace WitherServerManager;

internal sealed record LaunchJarChoice(string File, string Minecraft, string Loader, int Java, int DataVersion)
{
    public override string ToString() => string.Join(" · ", new[]
    {
        File, $"{Loader} {Minecraft}".Trim(), Java > 0 ? $"от Java {Java}" : ""
    }.Where(part => part.Length > 0));
}

internal sealed record LauncherGameDownload(string Minecraft, string RelativeFile);
internal sealed record LauncherLibraryFile(string MavenPath, string RelativeFile);
internal sealed record LauncherLibraryDownload(string Loader, string Minecraft, string Version, LauncherLibraryFile[] Files);

public static partial class PackInspector
{
    static LaunchJarChoice[] ServerJarChoices(string root, (string File, JarInfo Meta)[] jars,
        string declaredLoader, string declaredGame, string libraryLoader)
    {
        var candidates = jars.Where(jar => jar.Meta is { Server: true, Main.Length: > 0 }).ToArray();
        var dependencies = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var launcherGames = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        foreach (var candidate in candidates)
        {
            var meta = candidate.Meta;
            if (LauncherGameLocation(root, root, new(EntryKind.Jar, meta.Name, [], []), meta.Main) is { } game)
            {
                dependencies.Add(game);
                launcherGames[meta.Name] = game;
            }
            if (meta.Loader == "Forge" && Version.TryParse(meta.Version, out var version) && version is { Major: 1, Minor: <= 16 })
                dependencies.Add(Path.Combine(root, $"minecraft_server.{meta.Version}.jar"));
        }
        candidates = candidates.Where(jar => !dependencies.Contains(jar.File) &&
            !(libraryLoader is "Forge" or "NeoForge" or "Fabric" or "Quilt" && jar.Meta.Loader == "Vanilla")).ToArray();
        if (declaredLoader.Length > 0 || declaredGame.Length > 0)
        {
            var matching = candidates.Where(jar => (declaredLoader.Length == 0 || jar.Meta.Loader == declaredLoader) &&
                (declaredGame.Length == 0 || jar.Meta.Version == declaredGame)).ToArray();
            if (matching.Length > 0) candidates = matching;
        }
        return candidates.Select(jar =>
        {
            var meta = jar.Meta;
            var game = launcherGames.TryGetValue(meta.Name, out var file) ? ReadJar(file) : null;
            var version = game is { Version.Length: > 0 } ? game.Version : meta.Version;
            var minimum = meta.Loader is "Paper" or "Purpur" or "Folia" ? PaperJava(version) : JavaFor(version);
            return new LaunchJarChoice(meta.Name, version, meta.Loader, Math.Max(minimum, Math.Max(meta.Java, game?.Java ?? 0)),
                game is not null ? game.DataVersion : meta.DataVersion);
        }).ToArray();
    }

    static LaunchJarChoice? MatchSavedWorld(string root, LaunchJarChoice[] candidates)
    {
        if (candidates.Length < 2 || candidates[0].Loader.Length == 0 ||
            candidates.Any(choice => choice.Loader != candidates[0].Loader || choice.DataVersion <= 0) ||
            WorldDataVersion.Read(root) is not { } dataVersion) return null;
        return candidates.Where(choice => choice.DataVersion == dataVersion).Take(2).ToArray() is [var match] ? match : null;
    }

    static (string Minecraft, string Build) MatchLoaderLibrary(string work, string loader, string version, string build)
    {
        var (relative, _) = LoaderLibraries.FirstOrDefault(family => family.Name == loader);
        if (relative is null) return ("", "");
        var folder = Storage.Within(work, relative);
        if (!Directory.Exists(folder)) return ("", "");
        (string Minecraft, string Build)? match = null;
        foreach (var directory in Directory.EnumerateDirectories(folder))
        {
            var name = Path.GetFileName(directory);
            if (!LoaderBootstrap.VersionId(name)) continue;
            string minecraft = "";
            var release = LoaderLibraryVersion(loader, name, ref minecraft);
            if (version.Length > 0 && minecraft.Length > 0 && version != minecraft || build.Length > 0 && build != release) continue;
            var candidate = (minecraft, release);
            if (match is { } previous && previous != candidate) return ("", "");
            match = candidate;
        }
        return match ?? ("", "");
    }

    static (string Loader, string Prefix)? GameLauncher(string main) => main switch
    {
        "net.fabricmc.loader.launch.server.FabricServerLauncher" or
        "net.fabricmc.loader.impl.launch.server.FabricServerLauncher" => ("Fabric", "fabric"),
        "org.quiltmc.loader.impl.launch.server.QuiltServerLauncher" => ("Quilt", "quilt"),
        _ => null
    };

    static (string Minecraft, string Build)? InstalledLoaderCoordinates(string main, string classPath)
    {
        if (GameLauncher(main) is not { } launcher) return null;
        var games = new HashSet<string>(StringComparer.Ordinal);
        var builds = new HashSet<string>(StringComparer.Ordinal);
        foreach (var entry in classPath.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries))
        {
            if (Uri.TryCreate(entry, UriKind.Absolute, out _)) continue;
            var parts = entry.Split('/');
            if (parts.Length < 6 || parts[^6] != "libraries") continue;
            var (group, family, artifact, version, file) = (parts[^5], parts[^4], parts[^3], parts[^2], parts[^1]);
            if (!LoaderBootstrap.VersionId(version) || file != $"{artifact}-{version}.jar") continue;
            if ((group, family, artifact) == ("net", "fabricmc", "intermediary") ||
                launcher.Loader == "Quilt" && (group, family, artifact) == ("org", "quiltmc", "hashed"))
                games.Add(version);
            if (launcher.Loader == "Fabric" && (group, family, artifact) == ("net", "fabricmc", "fabric-loader") ||
                launcher.Loader == "Quilt" && (group, family, artifact) == ("org", "quiltmc", "quilt-loader"))
                builds.Add(version);
        }
        return games.Count == 1 && builds.Count == 1 ? (games.Single(), builds.Single()) : null;
    }

    internal static LauncherGameDownload? MissingLauncherGame(string root, string work, LaunchEntry entry, string jvm)
    {
        if (entry.Kind != EntryKind.Jar) return null;
        var effective = string.IsNullOrWhiteSpace(jvm) ? entry : entry with { Jvm = [.. entry.Jvm, .. Tokens(jvm)] };
        return MissingLauncherGame(root, work, effective, ReadJar(Storage.Within(work, entry.File)));
    }

    internal static LauncherLibraryDownload? MissingLauncherLibraries(string root, string work, LaunchEntry entry) =>
        entry.Kind == EntryKind.Jar ? MissingLauncherLibraries(root, work, entry, ReadJar(Storage.Within(work, entry.File))) : null;

    static LauncherLibraryDownload? MissingLauncherLibraries(string root, string work, LaunchEntry entry, JarInfo jar)
    {
        if (jar.InstalledLoader is not { } profile) return null;
        try
        {
            var directory = Path.GetDirectoryName(Storage.Within(work, entry.File))!;
            var missing = new Dictionary<string, LauncherLibraryFile>(StringComparer.OrdinalIgnoreCase);
            foreach (var library in jar.ManifestClassPath.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries))
            {
                if (Uri.TryCreate(library, UriKind.Absolute, out _) || library.IndexOfAny(['%', '?', '#', '\\']) >= 0) return null;
                var target = ClassPathLocation(root, directory, library);
                if (File.Exists(target)) continue;
                var relative = Path.GetRelativePath(root, target);
                var parts = Storage.RelativeParts(relative);
                var index = Array.LastIndexOf(parts, "libraries");
                if (Directory.Exists(target) || index < 0 || index + 4 >= parts.Length ||
                    !parts[^1].EndsWith(".jar", StringComparison.Ordinal)) return null;
                missing.TryAdd(relative, new(string.Join('/', parts[(index + 1)..]), relative));
                if (missing.Count > 64) return null;
            }
            return missing.Count == 0 ? null : new(jar.Loader, profile.Minecraft, profile.Build, [.. missing.Values]);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException) { return null; }
    }

    static LauncherGameDownload? MissingLauncherGame(string root, string work, LaunchEntry entry, JarInfo jar)
    {
        if (jar.InstalledLoader is not { } profile) return null;
        var property = GamePathProperty(jar.Loader);
        // The standalone entry point first opens the unsuffixed path. A runtime override can select a different game JAR later.
        if (entry.Jvm.Any(arg => arg.StartsWith('@') || arg == property || arg.Split('=', 2)[0] == property + ".server") ||
            LauncherGameLocation(root, work, entry, jar.Main, allowMissing: true) is not { } target || Path.Exists(target))
            return null;
        // There must be a local loader and exact mapping library at launch, not just a file claiming this layout.
        var directory = Path.GetDirectoryName(Storage.Within(work, entry.File))!;
        try
        {
            foreach (var library in jar.ManifestClassPath.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries))
            {
                if (Uri.TryCreate(library, UriKind.Absolute, out _) || !File.Exists(ClassPathLocation(root, directory, library)))
                    return null;
            }
            return new(profile.Minecraft, Path.GetRelativePath(root, target));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException) { return null; }
    }

    static JarInfo? ReadLauncherGame(string root, string work, LaunchEntry entry, string main) =>
        LauncherGameLocation(root, work, entry, main) is { } file ? ReadJar(file) : null;

    static string GamePathProperty(string loader) => loader == "Fabric" ? "-Dfabric.gameJarPath" : "-Dloader.gameJarPath";

    static string? LauncherGameLocation(string root, string work, LaunchEntry entry, string main, bool allowMissing = false)
    {
        if (GameLauncher(main) is not { } launcher) return null;
        var property = GamePathProperty(launcher.Loader);
        var options = LaunchMemory.JvmOptions(entry.Jvm).ToArray();
        try
        {
            var relative = PathOption(property + ".server") ?? PathOption(property) ??
                JavaProperties.Read(Storage.Within(work, launcher.Prefix + "-server-launcher.properties")).Get("serverJar", "server.jar").Trim();
            if (relative.Length == 0 || Path.IsPathRooted(relative) || !relative.EndsWith(".jar", StringComparison.OrdinalIgnoreCase)) return null;
            var game = ClassPathLocation(root, work, relative);
            if (entry.Kind == EntryKind.Jar && game.Equals(Storage.Within(work, entry.File), StringComparison.OrdinalIgnoreCase)) return null;
            return allowMissing || File.Exists(game) ? game : null;
        }
        catch (Exception ex) when (ex is IOException or FormatException or UnauthorizedAccessException or ArgumentException) { return null; }

        string? PathOption(string key)
        {
            var option = options.LastOrDefault(arg => arg == key || arg.StartsWith(key + "=", StringComparison.Ordinal));
            return option is null || option.Length == key.Length ? null : option[(key.Length + 1)..];
        }
    }
}
