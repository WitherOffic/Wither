using System.IO;

namespace WitherServerManager;

public sealed partial class Installer
{
    internal static LaunchEntry? PlanManagedEntryRecovery(string root, Recipe? recipe)
    {
        if (recipe is null || recipe.Minecraft is null || recipe.LoaderVersion is null ||
            !LoaderBootstrap.VersionId(recipe.Minecraft) || recipe.Java is < 8 or > 999) return null;
        if (recipe.Loader == "Vanilla" ? recipe.LoaderVersion.Length != 0 : !LoaderBootstrap.VersionId(recipe.LoaderVersion)) return null;
        var expectedEntry = recipe.Loader switch
        {
            "Vanilla" or "Paper" or "Purpur" or "Folia" => "server.jar",
            "Fabric" => "fabric-server-launch.jar",
            "Quilt" => "quilt-server-launch.jar",
            "Forge" when LegacyForge(recipe) => $"forge-{recipe.Minecraft}-{recipe.LoaderVersion}.jar",
            "Forge" or "NeoForge" => LoaderWindowsArguments(recipe.Loader, recipe.Minecraft, recipe.LoaderVersion),
            _ => null
        };
        if (expectedEntry is null || !SameManagedPath(expectedEntry, recipe.Entry)) return null;
        var target = Storage.Within(root, expectedEntry);
        if (Directory.Exists(target)) return null;
        var kind = expectedEntry.EndsWith(".txt", StringComparison.Ordinal) ? EntryKind.Arguments : EntryKind.Jar;
        bool missing = !File.Exists(target);
        if (kind == EntryKind.Arguments)
        {
            var available = PackInspector.SelectLoaderArguments(root, expectedEntry);
            if (available is not null && !SameManagedPath(available, expectedEntry)) return null;
            if (!missing && !PackInspector.HasMissingGeneratedLibraries(root, expectedEntry, recipe)) return null;
        }
        else if (!missing && (!LegacyForge(recipe) || File.Exists(Storage.Within(root, $"minecraft_server.{recipe.Minecraft}.jar")) ||
            !PackInspector.IsLegacyForgeLauncher(target, recipe.Minecraft))) return null;
        return new(kind, recipe.Entry, [], ["nogui"]);
    }

    static bool LegacyForge(Recipe recipe) => recipe.Loader == "Forge" &&
        Version.TryParse(recipe.Minecraft, out var version) && version is { Major: 1, Minor: <= 16 };

    internal static bool SameManagedPath(string left, string? right) =>
        left.Replace('\\', '/').Equals(right?.Replace('\\', '/'), StringComparison.OrdinalIgnoreCase);

    internal static Recipe? ExistingRecipe(string root, Recipe? recipe)
    {
        if (recipe is not { Loader: not null, Entry.Length: > 0 } || !Loaders.Contains(recipe.Loader)) return null;
        try
        {
            if (File.Exists(Storage.Within(root, recipe.Entry))) return recipe;
            return PackInspector.IsLoaderArgumentFile(recipe.Entry) && PackInspector.SelectLoaderArguments(root, recipe.Entry) is not null
                ? recipe : null;
        }
        catch (IOException) { return null; }
    }

    internal async Task<int> RestoreManagedEntryAsync(Server server, Recipe recipe, IProgress<string>? progress, CancellationToken ct)
    {
        var root = storage.Root(server);
        var planned = RequireUnchanged();
        var stage = Stage();
        try
        {
            progress?.Report($"Восстановление файлов запуска · {recipe.Loader} {recipe.Minecraft}…");
            var installed = await InstallVerifiedEntryAsync(stage, recipe, planned.Kind, progress, ct);

            var payload = recipe.Loader is "Forge" or "NeoForge"
                ? Storage.Files(stage).Select(file => Path.GetRelativePath(stage, file)).Where(IsLoaderFile)
                    .OrderBy(file => SameManagedPath(file, recipe.Entry)).ToArray()
                : [installed.File];
            foreach (var file in payload)
            {
                ct.ThrowIfCancellationRequested();
                if (Directory.Exists(Storage.Within(root, file))) throw new IOException($"На месте файла «{file}» находится папка.");
            }
            RequireUnchanged();
            foreach (var file in payload)
            {
                ct.ThrowIfCancellationRequested();
                var destination = Storage.Within(root, file);
                if (File.Exists(destination)) continue;
                Directory.CreateDirectory(Path.GetDirectoryName(destination)!);
                File.Move(Storage.Within(stage, file), destination);
            }
            if (PlanManagedEntryRecovery(root, recipe) is not null)
                throw new IOException("В текущей папке остались отсутствующие файлы запуска. Проверьте параметры в разделе «Запуск и Java».");
            return installed.Java;
        }
        finally
        {
            if (Directory.Exists(stage)) Directory.Delete(stage, recursive: true);
        }

        bool IsLoaderFile(string file) => file.Replace('\\', '/').StartsWith("libraries/", StringComparison.OrdinalIgnoreCase) ||
            SameManagedPath(file, recipe.Entry) || recipe.Loader == "Forge" &&
            (SameManagedPath(file, $"forge-{recipe.Minecraft}-{recipe.LoaderVersion}-shim.jar") ||
                SameManagedPath(file, $"minecraft_server.{recipe.Minecraft}.jar"));

        LaunchEntry RequireUnchanged()
        {
            ct.ThrowIfCancellationRequested();
            SessionProtocol.RequireStopped(storage, server);
            if (ServerRestore.IsPending(storage, server)) throw new IOException("Сначала завершите восстановление резервной копии сервера.");
            if (ReadRecipe(root) != recipe || PlanManagedEntryRecovery(root, recipe) is not { } current)
                throw new IOException("Состав сервера изменился. Повторите запуск для нового анализа.");
            return current;
        }
    }

    async Task<Installed> InstallVerifiedEntryAsync(string stage, Recipe recipe, EntryKind kind, IProgress<string>? progress, CancellationToken ct)
    {
        var installed = await InstallAsync(stage, recipe.Minecraft, recipe.Loader, recipe.LoaderVersion, progress, ct, launcherOnly: true);
        var verified = await Task.Run(() => PackInspector.Inspect(stage, inspectModJava: false), ct);
        if (!SameManagedPath(installed.File, recipe.Entry) || installed.LoaderVersion != recipe.LoaderVersion ||
            verified is not { Kind: PackKind.Server, Entry: { } entry, LibraryRepair: null } || entry.Kind != kind ||
            !SameManagedPath(entry.File, installed.File) || verified.Loader != recipe.Loader ||
            verified.Minecraft.Length > 0 && verified.Minecraft != recipe.Minecraft)
            throw new IOException("Официальный установщик создал файлы, которые не совпадают с ожидаемой версией сервера.");
        return installed with { Java = Math.Max(installed.Java, verified.Java) };
    }
}
