using System.IO;
using System.IO.Compression;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace WitherServerManager;

public enum PackKind { Server, ClientPack, Client, Incomplete, Unknown }
public enum EntryKind { Jar, Arguments, Script, Java, ClassPath }

public sealed record LaunchEntry(EntryKind Kind, string File, string[] Jvm, string[] Arguments,
    string WorkingFolder = ".", string? OriginalScript = null, bool ScriptIsSimple = false, bool ScriptPauses = false)
{
    internal string ClassPath { get; init; } = "";
    internal int ClassJava { get; init; }
    internal string? ArgumentSource { get; init; }
    internal bool BatchSettingsResolved { get; init; }
    internal bool UseUserJvmFile { get; init; }
}
public sealed record PackInfo(PackKind Kind, string Minecraft, string Loader, string LoaderVersion, int Java,
    string JavaEvidence, LaunchEntry? Entry, string[] Findings)
{
    internal PrismProfile? Prism { get; init; }
    internal LoaderBootstrap? Bootstrap { get; init; }
    internal Installer.Recipe? ManagedEntryRecovery { get; init; }
    internal LoaderLibraryRepair? LibraryRepair { get; init; }
    internal string? PreparationProblem { get; init; }
    internal bool UsesForgeStarter { get; init; }
    internal LaunchJarChoice[] JarChoices { get; init; } = [];
    public string Description => Kind switch
    {
        PackKind.Server => "Серверная сборка",
        PackKind.ClientPack => "Клиентская сборка",
        PackKind.Client => "Клиент Minecraft",
        PackKind.Incomplete => "Неполная сборка",
        _ => "Структура не распознана"
    };
}

public static partial class PackInspector
{
    const string ForgeStarterMain = "de.hellbz.forge.ServerStarter";
    const string ForgeStarterProfile = "forge-auto-install.txt";
    static readonly string[] Markers = ["mods", "config", "defaultconfigs", "kubejs", "libraries", "scripts",
        "server.properties", "eula.txt", "run.bat", "run.cmd", "start.bat", "start.cmd", "run.sh", "start.sh",
        "start_server.bat", "start_server.cmd", "start_server.sh", "run.ps1", "start.ps1", "start_server.ps1", ForgeStarterProfile];
    static readonly string[] Ignored = ["mods", "config", "defaultconfigs", "kubejs", "libraries", "scripts",
        "world", "logs", "plugins", "assets", "versions", "saves", "overrides", "server-overrides",
        "client-overrides", "disabled-mods", "resourcepacks", "crash-reports", "backups"];

    public static string FindRoot(string input, CancellationToken ct = default)
    {
        var pending = new Queue<(string Path, int Depth)>();
        pending.Enqueue((input, 0));
        var best = input;
        var bestScore = -1;
        var launcherWorkFolders = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        while (pending.Count != 0)
        {
            ct.ThrowIfCancellationRequested();
            var (folder, depth) = pending.Dequeue();
            var names = Directory.EnumerateFileSystemEntries(folder).Select(Path.GetFileName).OfType<string>()
                .Where(name => !JavaLaunchPaths.IsFileAlias(name)).ToArray();
            var prism = PrismProfile.LooksLike(folder);
            var score = 2 * names.Count(n => Markers.Contains(n, StringComparer.OrdinalIgnoreCase));
            if (prism) score += 48;
            if (names.Contains(Installer.RecipeFile, StringComparer.OrdinalIgnoreCase) &&
                Installer.PlanManagedEntryRecovery(folder, Installer.ReadRecipe(folder)) is not null) score += 40;
            if (ServerPackCreatorProfile.HasVariableLayout(folder) ||
                names.Contains("manifest.json", StringComparer.OrdinalIgnoreCase) && ServerPackCreatorProfile.Read(folder) is not null)
                score += 38;
            score += 12 * names.Count(n => n is "manifest.json" or "modrinth.index.json" or "options.txt");
            score += 18 * names.Count(n => n.Equals("server.properties", StringComparison.OrdinalIgnoreCase) || n.Equals("eula.txt", StringComparison.OrdinalIgnoreCase));
            score += 12 * names.Count(n => Regex.IsMatch(n, @"^(?:run|start)\.(bat|cmd|sh|ps1)$", RegexOptions.IgnoreCase));
            score += 8 * names.Count(n => n.EndsWith(".jar", StringComparison.OrdinalIgnoreCase) && Regex.IsMatch(n, "server|paper|purpur|folia|forge|fabric|quilt", RegexOptions.IgnoreCase));
            var portable = FindPortableScriptLaunch(folder, names);
            if (portable is null && !prism && !names.Any(name => name is "manifest.json" or "modrinth.index.json" or "options.txt" or Installer.RecipeFile))
                portable = FindMissingLoaderLaunch(folder, names.Where(IsStartScript).Select(name => Path.Combine(folder, name)))?.Entry;
            if (portable is { WorkingFolder: not "." } && !prism)
                launcherWorkFolders.Add(Storage.Within(folder, portable.WorkingFolder));
            if (portable is not null || names.Any(IsStandaloneArgumentFile) && FindStandaloneArgumentLaunch(folder, names) is not null) score += 28;
            if (score == 0 && names.Any(n => n.EndsWith(".jar", StringComparison.OrdinalIgnoreCase)
                && File.Exists(Path.Combine(folder, n)) && ReadJar(Path.Combine(folder, n)).Server))
                score = 16;
            if (score > bestScore && !launcherWorkFolders.Contains(folder))
            {
                best = folder;
                bestScore = score;
            }
            if (depth == 10) continue;
            foreach (var child in Directory.EnumerateDirectories(folder).Order(StringComparer.OrdinalIgnoreCase))
                if (!Ignored.Contains(Path.GetFileName(child), StringComparer.OrdinalIgnoreCase) &&
                    !(prism && PrismProfile.IsGameDirectory(Path.GetFileName(child))))
                {
                    Storage.RejectLink(child);
                    pending.Enqueue((child, depth + 1));
                }
        }
        return FindLinkedRoot(input, best, ct);
    }

    public static PackInfo Inspect(string root) => Inspect(root, inspectModJava: true);

    internal static PackInfo Inspect(string root, bool inspectModJava, LaunchEntry? configuredEntry = null)
    {
        if (configuredEntry is null && PrismProfile.LooksLike(root) &&
            !File.Exists(Path.Combine(root, "modrinth.index.json"))) return InspectPrism(root);
        var findings = new List<string>();
        var version = "";
        var loaderVersion = "";
        var loader = "";
        int requiredJava = 0;
        var javaEvidence = "";
        bool modrinth = File.Exists(Path.Combine(root, "modrinth.index.json"));
        var serverPackCreator = modrinth ? null : ServerPackCreatorProfile.Read(root);
        bool curseforge = File.Exists(Path.Combine(root, "manifest.json"));
        try
        {
            if (modrinth)
            {
                using var index = JsonDocument.Parse(File.ReadAllText(Path.Combine(root, "modrinth.index.json")));
                var deps = index.RootElement.GetProperty("dependencies");
                version = Value(deps, "minecraft");
                foreach (var (key, title) in new[] { ("forge", "Forge"), ("neoforge", "NeoForge"), ("fabric-loader", "Fabric"), ("quilt-loader", "Quilt") })
                    if (Value(deps, key) is { Length: > 0 } found) (loader, loaderVersion) = (title, found);
                var clientOnly = index.RootElement.GetProperty("files").EnumerateArray().Count(f =>
                    f.TryGetProperty("env", out var env) && Value(env, "server") == "unsupported");
                findings.Add($"Modrinth. Файлов с пометкой «только клиент»: {clientOnly}.");
            }
            if (curseforge && !modrinth)
            {
                using var manifest = JsonDocument.Parse(File.ReadAllText(Path.Combine(root, "manifest.json")));
                if (manifest.RootElement.TryGetProperty("minecraft", out var minecraft))
                {
                    version = Value(minecraft, "version");
                    var id = minecraft.GetProperty("modLoaders").EnumerateArray().Select(item => Value(item, "id")).FirstOrDefault() ?? "";
                    var split = id.Split('-', 2);
                    if (split.Length == 2) (loader, loaderVersion) = (LoaderName(split[0]), split[1]);
                    findings.Add("Манифест CurseForge. Предпочтительный источник файлов сервера — Server Pack на странице сборки.");
                }
                else curseforge = false;
            }
        }
        catch (Exception ex) when (ex is JsonException or KeyNotFoundException or InvalidOperationException)
        {
            findings.Add($"Не удалось прочитать манифест: {ex.Message}");
        }
        var declared = (Minecraft: version, Loader: loader, Build: loaderVersion);

        foreach (var (relative, title) in LoaderLibraries)
        {
            var folder = Path.Combine(root, relative);
            if (!Directory.Exists(folder)) continue;
            var versions = Directory.GetDirectories(folder).Select(path => Path.GetFileName(path)!).OrderDescending(StringComparer.OrdinalIgnoreCase).ToArray();
            if (versions.Length == 0) continue;
            loader = title;
            loaderVersion = LoaderLibraryVersion(loader, versions[0], ref version);
            break;
        }

        var jars = Directory.EnumerateFiles(root, "*.jar").Where(file => !JavaLaunchPaths.IsFileAlias(file)).Order(StringComparer.OrdinalIgnoreCase)
            .Select(file => (File: file, Meta: ReadJar(file))).ToArray();

        var scripts = Directory.EnumerateFiles(root).Where(IsStartScript)
            .OrderBy(p => ScriptOrder(Path.GetFileName(p)))
            .ThenBy(Path.GetFileName, StringComparer.OrdinalIgnoreCase).ToArray();
        var storedRecipe = Installer.ReadRecipe(root);
        var client = Directory.Exists(Path.Combine(root, "assets")) && Directory.Exists(Path.Combine(root, "versions")) ||
            (File.Exists(Path.Combine(root, "options.txt")) && Directory.Exists(Path.Combine(root, "saves")));
        bool serverFolder = !modrinth && !curseforge && !client && !File.Exists(Path.Combine(root, "options.txt"));
        var managedPlan = serverFolder ? Installer.PlanManagedEntryRecovery(root, storedRecipe) : null;
        var managedRecipe = managedPlan is not null ? storedRecipe : Installer.ExistingRecipe(root, storedRecipe);
        Installer.Recipe? managedEntryRecovery = null;
        LoaderLibraryRepair? libraryRepair = null;
        LaunchEntry? entry = configuredEntry;
        var skippedScripts = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        // An Arclight server can contain the launcher and generated files of its underlying platform.
        var arclightJars = configuredEntry is null && managedRecipe is null && !modrinth && !curseforge && serverPackCreator is null
            ? jars.Select(jar => jar.Meta).Where(meta => meta.Arclight is not null).ToArray() : [];
        bool useArclightJvmFile = false;
        foreach (var script in scripts)
        {
            if (entry is not null) break;
            var candidate = ReadScript(root, script);
            if (candidate is not { ScriptIsSimple: true }) continue;
            if (candidate.Kind == EntryKind.Jar && candidate.File.EndsWith("-installer.jar", StringComparison.OrdinalIgnoreCase) &&
                LoaderBootstrap.Detect([Storage.Within(root, candidate.WorkingFolder == "." ? candidate.File :
                    Path.Combine(candidate.WorkingFolder, candidate.File))]) is not null)
            {
                skippedScripts.Add(script);
                continue;
            }
            if (arclightJars.Length > 0 && Path.GetFileName(script).ToLowerInvariant() is "run.bat" or "run.sh" &&
                candidate is { Kind: EntryKind.Arguments, WorkingFolder: ".", Jvm.Length: 0 } &&
                candidate.Arguments.All(argument => argument is "nogui" or "--nogui") && IsArclightBaseArguments(arclightJars, candidate.File))
            {
                skippedScripts.Add(script);
                useArclightJvmFile = true;
                continue;
            }
            entry = candidate;
            break;
        }

        if (entry is null && managedRecipe is null && !modrinth && !curseforge && serverPackCreator is null)
        {
            var target = File.Exists(Path.Combine(root, "server.properties")) ? "." : null;
            entry = FindLinkedLauncher(root, target)?.Plan;
        }
        if (entry is null && storedRecipe is null && serverFolder && serverPackCreator is null && arclightJars.Length == 0 &&
            FindMissingLoaderLaunch(root, scripts) is { } missingArguments &&
            !jars.Any(jar => jar.Meta.Server && jar.Meta.Loader is not "Vanilla" && !IsMatchingForgeShim(jar.Meta, missingArguments.Repair.Recipe)))
        {
            entry = missingArguments.Entry;
            libraryRepair = missingArguments.Repair;
            findings.Add("Файл аргументов загрузчика будет восстановлен при запуске.");
        }
        if (entry is null)
        {
            foreach (var script in scripts.Where(p => Path.GetExtension(p).ToLowerInvariant() is ".bat" or ".cmd"))
            {
                if (skippedScripts.Contains(script)) continue;
                var candidate = ReadScript(root, script);
                if (candidate is { } && (Markers.Contains(Path.GetFileName(script), StringComparer.OrdinalIgnoreCase) ||
                    File.Exists(Path.Combine(root, "server.properties"))))
                {
                    entry = new LaunchEntry(EntryKind.Script, Path.GetFileName(script), [], []);
                    break;
                }
            }
        }
        if (configuredEntry is null && managedRecipe is { } known && (entry is null || entry.Kind == EntryKind.Script))
        {
            var available = IsLoaderArgumentFile(known.Entry) ? SelectLoaderArguments(root, known.Entry) ?? known.Entry : known.Entry;
            entry = managedPlan ?? new(available.EndsWith(".txt", StringComparison.OrdinalIgnoreCase) ? EntryKind.Arguments : EntryKind.Jar,
                available, [], ["nogui"]);
        }
        if (managedPlan is not null && entry is { WorkingFolder: "." } && entry.Kind == managedPlan.Kind &&
            (Installer.SameManagedPath(entry.File, managedPlan.File) || entry.Kind == EntryKind.Arguments && IsUnixLoaderArguments(entry.File) &&
                Installer.SameManagedPath(entry.File, Path.Combine(Path.GetDirectoryName(managedPlan.File)!, "unix_args.txt"))))
        {
            entry = entry with { File = managedPlan.File };
            managedEntryRecovery = storedRecipe;
            findings.Add("Недостающие файлы запуска будут восстановлены из официального источника.");
        }
        if (entry is null && Directory.Exists(Path.Combine(root, "libraries")))
        {
            foreach (var (relative, _) in LoaderLibraries.Take(2))
            {
                if (FindInstalledLoaderArguments(root, relative) is not { } args) continue;
                if (IsArclightBaseArguments(arclightJars, args))
                {
                    useArclightJvmFile = true;
                    continue;
                }
                entry = new LaunchEntry(EntryKind.Arguments, args, [], ["nogui"]);
                break;
            }
        }
        entry ??= FindStandaloneArgumentLaunch(root, Directory.EnumerateFiles(root).Select(Path.GetFileName).OfType<string>()
            .Where(file => !JavaLaunchPaths.IsFileAlias(file)));
        var possible = entry is null ? ServerJarChoices(root, jars, declared.Loader, declared.Minecraft, loader) : [];
        if (MatchSavedWorld(root, possible) is { } worldMatch)
        {
            findings.Add($"Файл «{worldMatch.File}» выбран по версии сохранённого мира.");
            possible = [worldMatch];
        }
        if (possible is [var jar]) entry = new LaunchEntry(EntryKind.Jar, jar.File, [], ["nogui"])
            { UseUserJvmFile = useArclightJvmFile && jar.Loader == "Arclight" };

        bool forgeStarter = false;
        string arclightPlatform = "";
        if (entry?.Kind == EntryKind.Jar)
        {
            var work = entry.WorkingFolder == "." ? root : Storage.Within(root, entry.WorkingFolder);
            var chosen = ReadJar(Storage.Within(work, entry.File));
            forgeStarter = chosen.Main == ForgeStarterMain;
            if (forgeStarter) (version, loader, loaderVersion) = declared;
            requiredJava = Math.Max(chosen.Java, entry.ClassJava);
            if (requiredJava > 0) requiredJava = ArgumentJavaVersion(requiredJava, entry.Jvm);
            javaEvidence = requiredJava == 0 ? "" : entry.ArgumentSource is { } source && requiredJava > chosen.Java
                ? $"байткод и параметры {source}" : $"байткод {entry.File}";
            if (!forgeStarter)
            {
                var game = ReadLauncherGame(root, work, entry, chosen.Main);
                if (game is { Java: > 0 } && game.Java > requiredJava)
                {
                    requiredJava = game.Java;
                    javaEvidence = $"сервер Minecraft {game.Name}, указанный загрузчиком";
                }
                loader = chosen.Loader.Length > 0 ? chosen.Loader : declared.Loader;
                if (chosen.Arclight is { Platform.Length: > 0 } arclight)
                {
                    arclightPlatform = arclight.Platform;
                    findings.Add($"Arclight · {arclight.Platform} {arclight.Version}.");
                }
                version = game is { Version.Length: > 0 } ? game.Version : chosen.InstalledLoader?.Minecraft ?? chosen.Version;
                bool manifestMatches = (declared.Loader.Length == 0 || loader == declared.Loader) &&
                    (version.Length == 0 || declared.Minecraft.Length == 0 || version == declared.Minecraft);
                if (version.Length == 0 && manifestMatches) version = declared.Minecraft;
                loaderVersion = chosen.InstalledLoader?.Build ?? (chosen.LoaderVersion.Length > 0 ? chosen.LoaderVersion :
                    manifestMatches && loader == declared.Loader ? declared.Build : "");
                var localLibrary = MatchLoaderLibrary(work, loader, version, loaderVersion);
                if (version.Length == 0) version = localLibrary.Minecraft;
                if (loaderVersion.Length == 0) loaderVersion = localLibrary.Build;
                if (MissingLauncherLibraries(root, work, entry, chosen) is { } libraries)
                    findings.Add($"{libraries.Loader}: отсутствующих библиотек — {libraries.Files.Length}. Менеджер сверит их с официальным каталогом при запуске.");
                else if (MissingLauncherGame(root, work, entry, chosen) is { } unavailable)
                    findings.Add($"Minecraft {unavailable.Minecraft}: серверный JAR будет загружен при запуске.");
            }
        }
        else if (entry is { Kind: EntryKind.ClassPath })
        {
            (version, loader, loaderVersion) = declared;
            requiredJava = ArgumentJavaVersion(entry.ClassJava, entry.Jvm);
            javaEvidence = $"класс запуска {entry.File}" + (entry.ArgumentSource is { } source ? $" и параметры {source}" : "");
            if (GameLauncher(entry.File) is { } launcher)
            {
                if (loader != launcher.Loader) loaderVersion = "";
                loader = launcher.Loader;
                var work = entry.WorkingFolder == "." ? root : Storage.Within(root, entry.WorkingFolder);
                var game = ReadLauncherGame(root, work, entry, entry.File);
                if (game is { Version.Length: > 0 }) version = game.Version;
                if (game is { Java: > 0 } && game.Java > requiredJava)
                {
                    requiredJava = game.Java;
                    javaEvidence = $"сервер Minecraft {game.Name}, указанный загрузчиком";
                }
            }
        }
        else if (entry is { Kind: EntryKind.Arguments } && LoaderArgumentBuild(entry.File) is { } selectedLoader)
        {
            loader = selectedLoader.Loader;
            var selectedVersion = "";
            loaderVersion = LoaderLibraryVersion(loader, selectedLoader.Build, ref selectedVersion);
            version = selectedVersion.Length > 0 ? selectedVersion : declared.Loader == loader ? declared.Minecraft : "";
        }
        else
        {
            forgeStarter = entry?.Kind == EntryKind.Script && jars.Any(j => j.Meta.Main == ForgeStarterMain) &&
                File.Exists(Path.Combine(root, ForgeStarterProfile));
            // The target of an opaque script is unknown. Keep the best available metadata as a fallback.
            var guess = entry is null ? null : jars.Select(jar => jar.Meta).Where(meta => meta.Server && meta.Main != ForgeStarterMain &&
                (loader.Length == 0 || meta.Loader.Length == 0 || loader == meta.Loader) &&
                (version.Length == 0 || meta.Version.Length == 0 || version == meta.Version)).FirstOrDefault();
            if (guess is not null)
            {
                if (version.Length == 0) version = guess.Version;
                if (loader.Length == 0) (loader, loaderVersion) = (guess.Loader, guess.LoaderVersion);
                requiredJava = guess.Java;
                if (requiredJava > 0) javaEvidence = $"байткод / метаданные {guess.Name}";
            }
        }

        bool managed = managedRecipe is not null;
        if (managedRecipe is { } knownRecipe && entry is { WorkingFolder: ".", Kind: EntryKind.Jar or EntryKind.Arguments } &&
            entry.File.Replace('\\', '/').Equals(knownRecipe.Entry.Replace('\\', '/'), StringComparison.OrdinalIgnoreCase) &&
            (version.Length == 0 || version == knownRecipe.Minecraft) && (loader.Length == 0 || loader == knownRecipe.Loader))
        {
            (version, loader, loaderVersion) = (knownRecipe.Minecraft ?? "", knownRecipe.Loader, knownRecipe.LoaderVersion ?? "");
            if (knownRecipe.Java >= requiredJava)
            {
                requiredJava = knownRecipe.Java;
                javaEvidence = "официальный каталог и метаданные загрузчика";
            }
        }
        bool canPrepare = configuredEntry is null && serverFolder;
        var repair = canPrepare && managedEntryRecovery is null && libraryRepair is null ? FindLoaderRepair(root, entry) : null;
        LoaderBootstrap? bootstrap = null;
        string? preparationProblem = null;
        if (configuredEntry is null && !managed && !curseforge && !client &&
            !File.Exists(Path.Combine(root, "options.txt")) && serverPackCreator is { } profile)
        {
            findings.Add("Серверный пакет ServerPackCreator.");
            if (profile.Recipe is { } source)
            {
                var missing = repair is { } candidate && (candidate.Recipe.Minecraft, candidate.Recipe.Loader, candidate.Recipe.Version) ==
                    (source.Minecraft, source.Loader, source.Version) ? candidate.Recipe : null;
                if (missing is not null || !MatchesServerPackLaunch(root, entry, source))
                {
                    bootstrap = missing is null ? source : missing with { FromServerPackCreator = true, Heap = source.Heap ?? missing.Heap };
                    entry = null;
                    requiredJava = 0;
                }
                (version, loader, loaderVersion) = (source.Minecraft, source.Loader, source.Version);
                if (bootstrap is not null) findings.Add("Можно скачать загрузчик и подготовить отдельную серверную копию.");
            }
            else
            {
                entry = null;
                preparationProblem = profile.Problem;
                if (preparationProblem is not null) findings.Add(preparationProblem);
            }
        }
        else if (repair is { InPlace: { } recoverable })
        {
            libraryRepair = recoverable;
            (version, loader, loaderVersion) = (recoverable.Recipe.Minecraft, recoverable.Recipe.Loader, recoverable.Recipe.Version);
            entry ??= new(EntryKind.Arguments, recoverable.File, [], ["nogui"], recoverable.Recipe.WorkingFolder);
            findings.Add($"Не найден файл «{Path.GetFileName(repair.MissingLibrary)}». Менеджер восстановит библиотеки загрузчика при запуске.");
        }
        else if (repair is { } incomplete)
        {
            bootstrap = incomplete.Recipe;
            (version, loader, loaderVersion, entry) = (bootstrap.Minecraft, bootstrap.Loader, bootstrap.Version, null);
            requiredJava = 0;
            findings.Add($"Не найден файл «{Path.GetFileName(incomplete.MissingLibrary)}». Менеджер может подготовить серверную копию с файлами точной версии загрузчика.");
        }
        else if (canPrepare && !managed &&
            (entry is null || entry.Kind == EntryKind.Script || entry is { Kind: EntryKind.Jar, ScriptIsSimple: false } &&
                jars.Any(jar => jar.Meta.Loader == "Vanilla" && Path.GetFileName(jar.File) == entry.File)) &&
            !jars.Any(jar => jar.Meta.Server && jar.Meta.Loader != "Vanilla") &&
            !LoaderLibraries.Take(2).Any(family => FindInstalledLoaderArguments(root, family.Path) is not null) &&
            LoaderBootstrap.Detect(jars.Select(jar => jar.File)) is { } installer &&
            (loader.Length == 0 || loader == "Vanilla" || (loader == installer.Loader && loaderVersion == installer.Version)) &&
            (version.Length == 0 || version == installer.Minecraft))
        {
            bootstrap = installer;
            (version, loader, loaderVersion, entry) = (installer.Minecraft, installer.Loader, installer.Version, null);
            findings.Add("Найден установщик загрузчика. Менеджер может подготовить отдельную серверную копию.");
        }
        var forgeLegacy = loader == "Forge" && Version.TryParse(version, out var parsed) && parsed.Major == 1 && parsed.Minor <= 16;
        forgeStarter = forgeStarter && entry is not null && !managed && bootstrap is null && !modrinth && !curseforge;
        if (forgeStarter)
        {
            var work = entry!.WorkingFolder == "." ? root : Storage.Within(root, entry.WorkingFolder);
            ReadForgeStarter(work, ref version, ref loader, ref loaderVersion, findings);
            requiredJava = JavaFor(version);
            javaEvidence = requiredJava > 0 ? $"Minecraft {version} в профиле Forge Server Starter" : "целевая версия Forge Server Starter не определена";
            forgeLegacy = false;
        }
        int baseline = loader is "Paper" or "Purpur" or "Folia" ? PaperJava(version) : JavaFor(version);
        if (forgeLegacy && requiredJava <= 8)
        {
            requiredJava = 8;
            javaEvidence = $"совместимость Forge {loaderVersion} для Minecraft {version}";
        }
        else if (!forgeStarter && (baseline > requiredJava || requiredJava == 0))
        {
            requiredJava = Math.Max(requiredJava, baseline);
            javaEvidence = version.Length == 0 ? "версия не определена" : $"требования Minecraft {version}";
        }
        var modLoader = arclightPlatform.Length > 0 ? arclightPlatform : loader;
        if (inspectModJava && entry is { Kind: not EntryKind.Script } && modLoader is ("Fabric" or "Quilt") && !client)
        {
            var work = entry.WorkingFolder == "." ? root : Storage.Within(root, entry.WorkingFolder);
            var suggested = ModJavaVersion(work, modLoader, entry, requiredJava, findings);
            if (suggested is { } choice)
            {
                requiredJava = choice.Version;
                javaEvidence = $"требования модов {modLoader} · {choice.Source}";
            }
        }
        var kind = entry is not null ? PackKind.Server
            : modrinth || curseforge || (File.Exists(Path.Combine(root, "options.txt")) && Directory.Exists(Path.Combine(root, "mods"))) ? PackKind.ClientPack
            : client ? PackKind.Client
            : bootstrap is not null || serverPackCreator is not null || Directory.Exists(Path.Combine(root, "mods")) || File.Exists(Path.Combine(root, "server.properties")) ||
                scripts.Length != 0 || jars.Length != 0 ? PackKind.Incomplete : PackKind.Unknown;
        if (entry?.Kind == EntryKind.Script) findings.Add("Перед запуском BAT/CMD потребуется просмотр и подтверждение.");
        if (entry?.ScriptPauses == true) findings.Add("Java будет запущена с параметрами сценария без ожидания нажатия клавиши.");
        if (entry is null && bootstrap is null && scripts.Any(script => script.EndsWith(".ps1", StringComparison.OrdinalIgnoreCase)))
            findings.Add("Не удалось выделить команду Java из сценария PowerShell. Можно выбрать другой файл запуска в настройках.");
        var jarChoices = entry is null && bootstrap is null && preparationProblem is null && !client && !modrinth && possible.Length > 1
            ? possible : [];
        if (jarChoices.Length > 0)
            findings.Add("Найдено несколько файлов запуска. Выберите нужный JAR при запуске.");
        else if (kind != PackKind.Server && bootstrap is null)
            findings.Add(serverPackCreator is null ? "Проверьте наличие Server Pack для этой версии. Ручной запуск доступен в настройках."
                : "Ручной запуск доступен в настройках.");
        var foundMarkers = Markers.Where(x => Path.Exists(Path.Combine(root, x))).ToArray();
        if (foundMarkers.Length != 0) findings.Add("Найдено: " + string.Join(", ", foundMarkers));
        return new(kind, version, loader, loaderVersion, requiredJava, javaEvidence, entry, [.. findings])
            { Bootstrap = bootstrap, ManagedEntryRecovery = managedEntryRecovery, LibraryRepair = libraryRepair, PreparationProblem = preparationProblem,
                UsesForgeStarter = forgeStarter, JarChoices = jarChoices };
    }

    static void ReadForgeStarter(string work, ref string minecraft, ref string loader, ref string build, List<string> findings)
    {
        var file = Storage.Within(work, ForgeStarterProfile);
        if (File.Exists(file))
        {
            try
            {
                var values = JavaProperties.Read(file);
                var target = values.Get("minecraftVersion")?.Trim() ?? "";
                var family = LoaderName(values.Get("loaderType")?.Trim() ?? "");
                var targetBuild = values.Get("loaderVersion")?.Trim() ?? "";
                if (family is not ("Forge" or "NeoForge")) family = "";
                bool pinnedGame = JavaFor(target) > 0;
                if (pinnedGame && target != minecraft || family.Length != 0 && family != loader)
                    build = "";
                if (pinnedGame) minecraft = target;
                if (family.Length != 0) loader = family;
                if (LoaderBootstrap.VersionId(targetBuild)) build = targetBuild;
            }
            catch (InvalidDataException) { findings.Add("Не удалось прочитать forge-auto-install.txt."); }
        }
        if (loader.Length == 0) loader = "Forge";
        findings.Add("Forge Server Starter. Версия Java выбирается по целевой версии Minecraft.");
    }

    static bool MatchesServerPackLaunch(string root, LaunchEntry? launch, LoaderBootstrap recipe)
    {
        if (launch is null) return false;
        var work = launch.WorkingFolder == "." ? root : Storage.Within(root, launch.WorkingFolder);
        if (launch.Kind == EntryKind.Arguments)
        {
            var expected = recipe.Loader switch
            {
                "Forge" => $"{recipe.Minecraft}-{recipe.Version}",
                "NeoForge" => recipe.Version,
                _ => ""
            };
            return LoaderArgumentBuild(launch.File) is { } selected && selected.Loader == recipe.Loader &&
                selected.Build.Equals(expected, StringComparison.OrdinalIgnoreCase) &&
                File.Exists(Storage.Within(work, $"libraries/net/minecraft/server/{recipe.Minecraft}/server-{recipe.Minecraft}.jar"));
        }
        if (launch.Kind != EntryKind.Jar) return false;
        var jar = ReadJar(Storage.Within(work, launch.File));
        if (!jar.Server || jar.Loader != recipe.Loader || jar.Main.Contains("serverstarterjar", StringComparison.OrdinalIgnoreCase))
            return false;
        if (recipe.Loader == "Forge")
            return Version.TryParse(recipe.Minecraft, out var version) && version is { Major: 1, Minor: <= 16 } &&
                File.Exists(Storage.Within(work, $"minecraft_server.{recipe.Minecraft}.jar"));
        return jar.Version == recipe.Minecraft && jar.LoaderVersion == recipe.Version;
    }

    static PackInfo InspectPrism(string root)
    {
        try
        {
            var profile = PrismProfile.Read(root);
            var findings = new List<string> { "Профиль Prism Launcher. Можно создать отдельную серверную установку из указанных версий." };
            if (!profile.HasServerRecipe) findings[0] = "Профиль Prism Launcher. Проверьте версии и число указанных загрузчиков.";
            if (profile.ExtraComponents.Length > 0)
                findings.Add("Дополнительные компоненты профиля требуют проверки: " + string.Join(", ", profile.ExtraComponents.Take(8)) + ".");
            return new(PackKind.ClientPack, profile.Minecraft, profile.Loader, profile.LoaderVersion, JavaFor(profile.Minecraft),
                $"версия Minecraft из профиля Prism {profile.Minecraft}", null, [.. findings]) { Prism = profile };
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException)
        {
            return new(PackKind.ClientPack, "", "", "", 0, "", null, [$"Профиль Prism Launcher. {ex.Message}"]);
        }
    }

    static readonly (string Path, string Name)[] LoaderLibraries =
    [
        ("libraries/net/neoforged/neoforge", "NeoForge"), ("libraries/net/minecraftforge/forge", "Forge"),
        ("libraries/net/fabricmc/fabric-loader", "Fabric"), ("libraries/org/quiltmc/quilt-loader", "Quilt")
    ];

    static string LoaderLibraryVersion(string loader, string build, ref string minecraft)
    {
        if (loader == "Forge" && build.Split('-', 2) is [var game, var version])
        {
            minecraft = game;
            return version;
        }
        if (loader != "NeoForge" || minecraft.Length != 0) return build;
        if (Regex.Match(build, @"^([0-9]+)\.([0-9]+)") is { Success: true } neo &&
            int.TryParse(neo.Groups[1].Value, out int minor) && minor is >= 20 and <= 25)
            minecraft = neo.Groups[2].Value == "0" ? $"1.{minor}" : $"1.{minor}.{neo.Groups[2].Value}";
        else if (Regex.Match(build, @"^(2[6-9]|[0-9]{3})\.([0-9]+)\.([0-9]+)\.") is { Success: true } calendar)
            minecraft = calendar.Groups[3].Value == "0" ? $"{calendar.Groups[1].Value}.{calendar.Groups[2].Value}"
                : $"{calendar.Groups[1].Value}.{calendar.Groups[2].Value}.{calendar.Groups[3].Value}";
        return build;
    }

    static string LoaderName(string value) => value.ToLowerInvariant() switch
    {
        "neoforge" => "NeoForge", "forge" => "Forge", "fabric" => "Fabric", "quilt" => "Quilt", _ => value
    };
    public static string Value(JsonElement parent, string name) => parent.ValueKind == JsonValueKind.Object
        && parent.TryGetProperty(name, out var value) && value.ValueKind == JsonValueKind.String ? value.GetString()! : "";

    public static int JavaFor(string version)
    {
        if (!Version.TryParse(version, out var mc))
            return int.TryParse(version, out var major) && major >= 26 ? 25 : 0;
        if (mc.Major >= 26) return 25;
        if (mc.Major != 1) return 0;
        if (mc.Minor > 20 || mc.Minor == 20 && mc.Build >= 5) return 21;
        if (mc.Minor >= 18) return 17;
        if (mc.Minor == 17) return 16;
        return 8;
    }

    internal static int PaperJava(string version)
    {
        if (!Version.TryParse(version, out var mc)) return JavaFor(version);
        if (mc.Major >= 26) return 25;
        if (mc.Major != 1) return JavaFor(version);
        if (mc.Minor >= 20) return 21;
        if (mc.Minor >= 17) return 17;
        if (mc.Minor == 16 && mc.Build >= 5) return 16;
        return mc.Minor >= 12 ? 11 : 8;
    }

    public static string[] Tokens(string text)
    {
        var tokens = new List<string>();
        var word = new System.Text.StringBuilder();
        var quoted = false;
        var started = false;
        for (var i = 0; i < text.Length; i++)
        {
            var ch = text[i];
            if (ch == '\\' && i + 1 < text.Length && (text[i + 1] == '"' || text[i + 1] == '\\' && quoted))
            {
                word.Append(text[++i]);
                started = true;
            }
            else if (ch == '"')
            {
                quoted = !quoted;
                started = true;
            }
            else if (!quoted && char.IsWhiteSpace(ch))
            {
                if (!started) continue;
                tokens.Add(word.ToString());
                word.Clear();
                started = false;
            }
            else
            {
                word.Append(ch);
                started = true;
            }
        }
        if (quoted) throw new FormatException("Не закрыты кавычки в аргументах.");
        if (started) tokens.Add(word.ToString());
        return [.. tokens];
    }

    public static LaunchEntry? ReadScript(string root, string script) => ReadScript(root, script, ".");

    static LaunchEntry? ReadScript(string root, string script, string initialFolder, bool restoreArguments = false)
    {
        if (new FileInfo(script).Length > 256 * 1024) return null;
        var lines = File.ReadAllLines(script);
        if (script.EndsWith(".sh", StringComparison.OrdinalIgnoreCase)) return ReadShellScript(root, script, initialFolder, lines, restoreArguments);
        if (script.EndsWith(".ps1", StringComparison.OrdinalIgnoreCase)) return ReadPowerShellScript(root, script, initialFolder, lines, restoreArguments);
        var folder = initialFolder;
        LaunchEntry? java = null;
        if (folder == "." && ReadForgeShimScript(root, script, lines, restoreArguments) is { } forge) return forge;
        var variables = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        var settingsFiles = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var fallback = new LaunchEntry(EntryKind.Script, Path.GetFileName(script), [], []);
        bool pauses = false;
        foreach (var source in lines)
        {
            var line = source.Trim().TrimStart('@');
            if (Regex.IsMatch(line, @"^pause(?:\s*>\s*nul)?$", RegexOptions.IgnoreCase))
            {
                pauses = true;
                continue;
            }
            if (line.Length == 0 || line.StartsWith("::") || line.StartsWith('#')
                || Regex.IsMatch(line, @"^(?:rem(?:\s|$)|echo\s+off$|setlocal(?:\s+(?:enableextensions|enabledelayedexpansion|disabledelayedexpansion))*$)", RegexOptions.IgnoreCase)) continue;
            if (line.Equals("endlocal", StringComparison.OrdinalIgnoreCase))
            {
                if (java is null && variables.Count != 0) return fallback;
                continue;
            }
            if (Regex.IsMatch(line, @"[&|<>^!]") || java is not null) return fallback;
            if (BatchAssignment.IsMatch(line))
            {
                if (!ReadBatchAssignment(line, variables)) return fallback;
                continue;
            }
            string[] args;
            try
            {
                if (ExpandBatchVariables(line, variables) is not { } expanded) return fallback;
                args = Tokens(expanded);
                if (args.Length <= 1) return fallback;
                var work = folder == "." ? root : Storage.Within(root, folder);
                if (args[0].Equals("call", StringComparison.OrdinalIgnoreCase))
                {
                    if (args.Length != 2 || !ReadBatchSettings(root, work, script, args[1], variables, settingsFiles)) return fallback;
                    continue;
                }
                if ((args[0].Equals("cd", StringComparison.OrdinalIgnoreCase) || args[0].Equals("pushd", StringComparison.OrdinalIgnoreCase)) &&
                    (args.Length == 2 || args.Length == 3 && args[0].Equals("cd", StringComparison.OrdinalIgnoreCase) &&
                        args[1].Equals("/d", StringComparison.OrdinalIgnoreCase)))
                {
                    var next = BatchRelativePath(root, work, script, args[^1]);
                    if (next is null || !Directory.Exists(next)) return fallback;
                    folder = Path.GetRelativePath(root, next);
                    continue;
                }
                if (variables.Count != 0)
                {
                    if (!BatchJava.IsMatch(args[0]) || args.Skip(1).Any(HasScriptExpansion)) return fallback;
                    var command = args.Where(arg => arg != "%*").ToArray();
                    if (ReadPortableJavaCommand(root, folder, work, script, command, windowsClassPath: true, restoreArguments) is not { } plan) return fallback;
                    java = plan with { BatchSettingsResolved = true };
                    continue;
                }
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException or FormatException) { return fallback; }
            var portable = Regex.IsMatch(args[0], @"^(?:%JAVA_HOME%[\\/]bin[\\/])?java(?:\.exe)?$", RegexOptions.IgnoreCase);
            if (!portable && !Regex.IsMatch(args[0], @"(?:^|[\\/])javaw?(?:\.exe)?$", RegexOptions.IgnoreCase))
                return new(EntryKind.Script, Path.GetFileName(script), [], []);
            if (ReadArgumentLaunch(root, folder, script, batch: true, args[1..]) is { } argumentLaunch)
            {
                java = argumentLaunch;
                continue;
            }
            if (TryReadClassPathTokens(root, folder, script, batch: true, args, out var classPath))
            {
                if (classPath is null) return new(EntryKind.Script, Path.GetFileName(script), [], []);
                java = classPath;
                continue;
            }
            var jarAt = Array.FindIndex(args, 1, arg => arg == "-jar");
            var fileAt = jarAt >= 0 ? jarAt + 1 : Array.FindIndex(args, 1, arg => arg.StartsWith('@') && !arg.Equals("@user_jvm_args.txt", StringComparison.OrdinalIgnoreCase));
            if (fileAt < 1 || fileAt >= args.Length) return null;
            var launchFile = args[fileAt].TrimStart('@');
            try
            {
                var working = folder == "." ? root : Storage.Within(root, folder);
                if (jarAt < 0 && IsLoaderArgumentFile(launchFile))
                {
                    if (SelectScriptLoaderArguments(working, launchFile, restoreArguments) is not { } available) return null;
                    launchFile = available;
                }
                else if (!File.Exists(Storage.Within(working, launchFile))) return null;
            }
            catch (IOException) { return null; }
            var jvm = args[1..(jarAt >= 0 ? jarAt : fileAt)].Where(a => a != "@user_jvm_args.txt").ToArray();
            var serverArgs = args[(fileAt + 1)..].Where(v => v != "%*" && v != """$@""").ToArray();
            if (args.Skip(1).Any(HasScriptExpansion))
                return new(EntryKind.Script, Path.GetFileName(script), [], []);
            java = new(jarAt >= 0 ? EntryKind.Jar : EntryKind.Arguments, launchFile, jvm, serverArgs, folder,
                portable ? Path.GetFileName(script) : null, true);
        }
        return java is not null && pauses ? java with { ScriptPauses = true } : java;
    }

    static LaunchEntry? ReadForgeShimScript(string root, string script, string[] lines, bool restoreArguments)
    {
        if (!Path.GetFileName(script).Equals("run.bat", StringComparison.OrdinalIgnoreCase)) return null;
        var commands = lines.Select(line => line.Trim()).Where(line => line.Length > 0 &&
            !line.StartsWith("REM ", StringComparison.OrdinalIgnoreCase)).ToArray();
        if (commands.Length != 10) return null;
        var javaCheck = Regex.Match(commands[1], @"\Ajava -jar forge-([0-9][A-Za-z0-9.+_-]{0,120})-shim\.jar --onlyCheckJava\z",
            RegexOptions.CultureInvariant);
        if (!javaCheck.Success) return null;
        var build = javaCheck.Groups[1].Value;
        var argsFile = $"libraries/net/minecraftforge/forge/{build}/win_args.txt";
        string[] expected =
        [
            "@echo off", $"java -jar forge-{build}-shim.jar --onlyCheckJava", "if %ERRORLEVEL% NEQ 0 (", "echo.",
            "echo If you're struggling to fix the error above, ask for help on the forums or Discord mentioned in the readme.",
            "goto :exit", ")", $"java @user_jvm_args.txt @{argsFile} %*", ":exit", "pause"
        ];
        if (!commands.SequenceEqual(expected, StringComparer.OrdinalIgnoreCase) ||
            SelectScriptLoaderArguments(root, argsFile, restoreArguments) is not { } available ||
            !File.Exists(Storage.Within(root, $"forge-{build}-shim.jar")) &&
            !(restoreArguments && MissingArgumentsRecipe(root, available) is not null) &&
            ReadGeneratedLoaderArguments(root, available)?.Repair is null) return null;
        return new(EntryKind.Arguments, available, [], ["nogui"], OriginalScript: Path.GetFileName(script),
            ScriptIsSimple: true, ScriptPauses: true);
    }

    sealed record JarInfo(string Name = "", string Main = "", string Version = "", int Java = 0,
        bool Server = false, string Loader = "", string LoaderVersion = "",
        string ManifestClassPath = "", (string Minecraft, string Build)? InstalledLoader = null, ArclightProfile? Arclight = null,
        int DataVersion = 0);

    static bool IsMatchingForgeShim(JarInfo jar, LoaderBootstrap recipe) => recipe.Loader == "Forge" &&
        jar.Main == "net.minecraftforge.bootstrap.shim.Main" &&
        jar.Name.Equals($"forge-{recipe.Minecraft}-{recipe.Version}-shim.jar", StringComparison.OrdinalIgnoreCase);

    internal static bool IsLegacyForgeLauncher(string file, string minecraft) =>
        ReadJar(file) is { Server: true, Loader: "Forge" } jar && jar.Version == minecraft;

    static JarInfo ReadJar(string file)
    {
        try
        {
            using var jar = ZipFile.OpenRead(file);
            var manifest = ReadEntry(jar, "META-INF/MANIFEST.MF").Replace("\r\n ", "").Replace("\n ", "");
            string Field(string name) => Regex.Match(manifest, "^" + name + @":[ \t]+([^\r\n]+)", RegexOptions.Multiline | RegexOptions.IgnoreCase).Groups[1].Value.Trim();
            var main = Field("Main-Class");
            var name = Path.GetFileName(file);
            var loader = new (string Pattern, string Loader)[]
            {
                ("net.neoforged|neoforge", "NeoForge"), ("forge|ServerMain.*", "Forge"),
                ("fabric", "Fabric"), ("quilt", "Quilt"), ("purpur", "Purpur"), ("folia", "Folia"), ("paper|io.papermc", "Paper"),
                ("spigot|craftbukkit", "Spigot"), ("net.minecraft.(?:bundler|server)", "Vanilla")
            }.FirstOrDefault(x => Regex.IsMatch(main + " " + name + " " + Field("Implementation-Title"), x.Pattern, RegexOptions.IgnoreCase)).Loader ?? "";
            if (main.Contains("fabric", StringComparison.OrdinalIgnoreCase)) loader = "Fabric";
            if (main.Contains("quilt", StringComparison.OrdinalIgnoreCase)) loader = "Quilt";
            if (loader == "Paper" && (name.Contains("purpur", StringComparison.OrdinalIgnoreCase)
                || manifest.Contains("Purpur", StringComparison.OrdinalIgnoreCase))) loader = "Purpur";
            if (loader == "Paper" && Field("Implementation-Title").Equals("Folia", StringComparison.OrdinalIgnoreCase)) loader = "Folia";
            bool isArclight = main == "io.izzel.arclight.server.Launcher" && jar.GetEntry("io/izzel/arclight/server/Launcher.class") is not null;
            var arclight = isArclight ? ReadArclightProfile(jar) : null;
            if (isArclight) loader = "Arclight";
            var version = "";
            int java = 0;
            int dataVersion = 0;
            var versionText = ReadEntry(jar, "version.json");
            if (versionText.Length != 0)
            {
                using var json = JsonDocument.Parse(versionText);
                version = Value(json.RootElement, "id");
                if (json.RootElement.TryGetProperty("world_version", out var world)) world.TryGetInt32IfNumber(out dataVersion);
                if (json.RootElement.TryGetProperty("javaVersion", out var jv))
                {
                    if (jv.TryGetInt32IfNumber(out var number)) java = number;
                    else if (jv.ValueKind == JsonValueKind.Object && jv.TryGetProperty("majorVersion", out var major)) java = major.GetInt32();
                }
            }
            var bundled = ReadEntry(jar, "META-INF/versions.list").Split('\n', 2)[0].Split('\t');
            if (version.Length == 0) version = bundled.ElementAtOrDefault(1)?.Trim() ?? "";
            if (main == "io.papermc.paperclip.Main" && bundled.ElementAtOrDefault(2) is { } bundlePath)
            {
                var bundleName = Path.GetFileName(bundlePath.Trim());
                if (bundleName.StartsWith("folia-", StringComparison.OrdinalIgnoreCase)) loader = "Folia";
                else if (bundleName.StartsWith("purpur-", StringComparison.OrdinalIgnoreCase)) loader = "Purpur";
            }
            if (version.Length == 0 && Regex.Match(name, @"(?<!\d)(1\.\d+(?:\.\d+)?|2[6-9]\.\d+(?:\.\d+)?)(?=[-._]|$)") is { Success: true } match)
                version = match.Value;
            if (arclight is not null) version = arclight.Minecraft;
            if (main.Length != 0 && jar.GetEntry(main.Replace('.', '/') + ".class") is { } mainClass)
            {
                using var cls = mainClass.Open();
                java = Math.Max(java, ReadClassJava(cls));
            }
            int.TryParse(Field("Build-Jdk-Spec").Split('.').FirstOrDefault(), out int builtWith);
            if (java == 0 && builtWith >= 8) java = builtWith;
            bool installer = Regex.IsMatch(main, @"(?:\.installer|\.installergui|\.simpleinstaller|^net\.minecraft\.client\.)",
                RegexOptions.IgnoreCase) && !main.EndsWith(".ServerLauncher", StringComparison.Ordinal);
            bool server = main.Length != 0 && (loader.Length != 0 || Regex.IsMatch(name, @"^server(?:[-._]|$)", RegexOptions.IgnoreCase)) && !installer;
            var loaderVersion = loader == "Vanilla" ? "" : Field("Implementation-Version");
            var arclightPrefix = $"arclight-{version}-";
            if (isArclight && loaderVersion.StartsWith(arclightPrefix, StringComparison.OrdinalIgnoreCase))
                loaderVersion = loaderVersion[arclightPrefix.Length..];
            if (loader == "Fabric" && main.EndsWith(".ServerLauncher", StringComparison.Ordinal))
            {
                var fabricMetadata = FabricLauncherMetadata(jar);
                if (fabricMetadata.Game.Length > 0) version = fabricMetadata.Game;
                if (fabricMetadata.Loader.Length > 0) loaderVersion = fabricMetadata.Loader;
            }
            if (Regex.Match(name, @"loader[.-]([0-9][0-9.]*[0-9])[-.]launcher") is { Success: true } fabric)
                loaderVersion = fabric.Groups[1].Value;
            var classPath = GameLauncher(main) is not null ? Field("Class-Path") : "";
            return new(name, main, version, java, server, loader, loaderVersion, classPath, InstalledLoaderCoordinates(main, classPath), arclight, dataVersion);
        }
        catch (Exception ex) when (ex is InvalidDataException or IOException or JsonException or InvalidOperationException or FormatException)
        {
            return new();
        }
    }

    static bool TryGetInt32IfNumber(this JsonElement item, out int number)
    {
        number = 0;
        return item.ValueKind == JsonValueKind.Number && item.TryGetInt32(out number);
    }

    public static string ReadEntry(ZipArchive jar, string path)
    {
        if (jar.GetEntry(path) is not { Length: <= 1024 * 1024 } entry) return "";
        using var reader = new StreamReader(entry.Open());
        var chars = new char[(int)entry.Length];
        return new string(chars, 0, reader.ReadBlock(chars, 0, chars.Length));
    }

    internal static (string Game, string Loader) FabricLauncherMetadata(ZipArchive jar)
    {
        var properties = ReadEntry(jar, "install.properties");
        string Read(string key) => Regex.Match(properties, "^" + key + @"=([^\r\n]+)", RegexOptions.Multiline).Groups[1].Value.Trim();
        return (Read("game-version"), Read("fabric-loader-version"));
    }
}
