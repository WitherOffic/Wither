using System.IO;

namespace WitherServerManager;

public sealed partial class Installer
{
    internal async Task<int> RestoreLoaderLibrariesAsync(Server server, LoaderLibraryRepair repair, IProgress<string>? progress, CancellationToken ct)
    {
        var root = storage.Root(server);
        var detected = repair.Recipe;
        var working = detected.WorkingFolder == "." ? root : Storage.Within(root, detected.WorkingFolder);
        var javaVersion = PackInspector.JavaFor(detected.Minecraft);
        if (RequireUnchanged().Length == 0) return javaVersion;

        var recipe = new Recipe(detected.Minecraft, detected.Loader, detected.Version, javaVersion,
            LoaderWindowsArguments(detected.Loader, detected.Minecraft, detected.Version));
        var stage = Stage();
        try
        {
            progress?.Report($"Восстановление файлов загрузчика · {detected.Loader} {detected.Version}…");
            var installed = await InstallVerifiedEntryAsync(stage, recipe, EntryKind.Arguments, progress, ct);
            var missing = RequireUnchanged();
            if (missing.Length == 0) return installed.Java;

            var payload = Storage.Files(stage)
                .Select(file => Path.GetRelativePath(stage, file))
                .Where(relative => relative.EndsWith(".jar", StringComparison.OrdinalIgnoreCase) &&
                    (relative.Replace('\\', '/').StartsWith("libraries/", StringComparison.OrdinalIgnoreCase) ||
                        detected.Loader == "Forge" &&
                        SameManagedPath(relative, $"forge-{detected.Minecraft}-{detected.Version}-shim.jar")))
                .ToHashSet(StringComparer.OrdinalIgnoreCase);
            string? argumentsDigest = null;
            if (repair.RestoreArguments)
            {
                argumentsDigest = PackInspector.VerifiedGeneratedArguments(stage, repair) ??
                    throw new IOException("Официальный установщик не создал пригодный файл аргументов для выбранной сборки.");
                payload.Add(repair.File.Replace('/', '\\'));
            }
            foreach (var path in missing)
            {
                if (!SameManagedPath(path, "libraries") && !payload.Contains(path.Replace('/', '\\')))
                    throw new IOException($"Файла «{Path.GetFileName(path)}» нет в официальной поставке этой версии. Проверьте раздел «Запуск и Java».");
            }

            var moves = payload.OrderBy(relative => repair.RestoreArguments && SameManagedPath(relative, repair.File))
                .Select(relative => (Source: Storage.Within(stage, relative), Destination: Storage.Within(working, relative)))
                .Where(file => !File.Exists(file.Destination)).ToArray();
            foreach (var file in moves)
            {
                ct.ThrowIfCancellationRequested();
                if (Directory.Exists(file.Destination))
                    throw new IOException($"На месте файла «{Path.GetFileName(file.Destination)}» находится папка.");
            }
            RequireUnchanged();
            foreach (var file in moves)
            {
                ct.ThrowIfCancellationRequested();
                if (File.Exists(file.Destination)) continue;
                Directory.CreateDirectory(Path.GetDirectoryName(file.Destination)!);
                try { File.Move(file.Source, file.Destination); }
                catch (IOException) when (File.Exists(file.Destination)) { }
            }
            bool complete = repair.RestoreArguments
                ? PackInspector.VerifiedGeneratedArguments(working, repair) == argumentsDigest
                : RequireUnchanged().Length == 0;
            if (!complete) throw new IOException("Файлы загрузчика изменились или восстановлены не полностью. Повторите запуск для нового анализа.");
            return installed.Java;
        }
        finally
        {
            if (Directory.Exists(stage)) Directory.Delete(stage, recursive: true);
        }

        string[] RequireUnchanged()
        {
            ct.ThrowIfCancellationRequested();
            SessionProtocol.RequireStopped(storage, server);
            if (ServerRestore.IsPending(storage, server))
                throw new IOException("Сначала завершите восстановление резервной копии сервера.");
            if (repair.RestoreArguments)
            {
                if (PackInspector.Inspect(root, inspectModJava: false).LibraryRepair != repair)
                    throw new IOException("Сценарий запуска или состав сервера изменился. Повторите запуск для нового анализа.");
                return [repair.File];
            }
            return PackInspector.MissingLibrariesForRepair(working, repair) ??
                throw new IOException("Файл аргументов или состав библиотек изменился. Повторите запуск для нового анализа.");
        }
    }
}
