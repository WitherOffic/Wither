using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace WitherServerManager;

internal sealed record PublishedBuild(string Id, string Channel, bool Recommended)
{
    public override string ToString() => Channel switch
    {
        "STABLE" => $"#{Id} · стабильная",
        "BETA" => $"#{Id} · бета",
        "ALPHA" => $"#{Id} · альфа",
        "EXPERIMENTAL" => $"#{Id} · экспериментальная",
        "" when Recommended => $"#{Id} · последняя",
        "" => $"#{Id}",
        _ => $"#{Id} · {Channel}"
    };
}

public sealed partial class Installer(Storage storage, JavaManager java)
{
    public static readonly string[] Loaders = ["Vanilla", "Paper", "Purpur", "Folia", "Fabric", "Quilt", "Forge", "NeoForge"];
    const string MojangManifest = "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json";
    const string NeoMaven = "https://maven.neoforged.net/releases/net/neoforged/neoforge";

    public static Task<string[]> VersionsAsync(CancellationToken ct) => VersionsAsync("Vanilla", ct);

    internal static string VersionCatalogue(string loader) => loader is "Paper" or "Purpur" or "Folia" ? loader : "Vanilla";

    internal static async Task<string[]> VersionsAsync(string loader, CancellationToken ct)
    {
        var catalogue = VersionCatalogue(loader);
        if (catalogue is "Paper" or "Folia")
        {
            using var project = await PaperCatalogueAsync(catalogue, "", ct);
            return project.RootElement.GetProperty("versions").EnumerateObject()
                .OrderByDescending(group => Version.TryParse(group.Name, out var version) ? version : new Version())
                .SelectMany(group => group.Value.EnumerateArray())
                .Select(value => value.GetString() ?? "").Where(LoaderBootstrap.VersionId).Distinct(StringComparer.Ordinal).ToArray();
        }
        if (catalogue == "Purpur")
        {
            using var project = await Downloads.JsonAsync("https://api.purpurmc.org/v2/purpur", ct);
            return project.RootElement.GetProperty("versions").EnumerateArray()
                .Select(value => value.GetString() ?? "").Where(LoaderBootstrap.VersionId).Reverse().ToArray();
        }
        using var manifest = await Downloads.JsonAsync(MojangManifest, ct);
        return manifest.RootElement.GetProperty("versions").EnumerateArray()
            .Where(v => PackInspector.Value(v, "type") == "release")
            .Select(v => PackInspector.Value(v, "id")).ToArray();
    }

    internal static async Task<PublishedBuild[]> BuildsAsync(string loader, string version, CancellationToken ct)
    {
        CheckVersion(version);
        if (loader is "Paper" or "Folia")
        {
            using var result = await PaperCatalogueAsync(loader, $"/versions/{version}/builds", ct);
            return PaperServerBuilds(result.RootElement).Select(build =>
            {
                var channel = PackInspector.Value(build, "channel");
                return new PublishedBuild(build.GetProperty("id").ToString(), channel, channel == "STABLE");
            }).ToArray();
        }
        if (loader == "Purpur")
        {
            using var result = await Downloads.JsonAsync($"https://api.purpurmc.org/v2/purpur/{version}", ct);
            var builds = result.RootElement.GetProperty("builds");
            var latest = PackInspector.Value(builds, "latest");
            return builds.GetProperty("all").EnumerateArray().Select(build => build.GetString() ?? "")
                .Where(LoaderBootstrap.VersionId).Reverse().Select(id => new PublishedBuild(id, "", id == latest)).ToArray();
        }
        return [];
    }

    static IEnumerable<JsonElement> PaperServerBuilds(JsonElement catalogue) => catalogue.EnumerateArray().Where(build =>
        build.TryGetProperty("id", out var id) && id.ValueKind == JsonValueKind.Number &&
        build.TryGetProperty("downloads", out var downloads) && downloads.ValueKind == JsonValueKind.Object &&
        downloads.TryGetProperty("server:default", out var server) && server.ValueKind == JsonValueKind.Object);

    public async Task<Server> CreateAsync(string name, string version, string loader, string loaderVersion,
        IProgress<string>? progress, CancellationToken ct = default, Func<Server, string, CancellationToken, Task>? configure = null)
    {
        var stage = Stage();
        bool transferred = false;
        try
        {
            var entry = await InstallAsync(stage, version, loader, loaderVersion, progress, ct);
            WriteRecipe(stage, version, loader, entry.LoaderVersion, entry.Java, entry.File);
            ServerFiles.Set(stage, "server-ip", "127.0.0.1");
            transferred = true;
            return await storage.AdoptInstallationAsync(stage, name.Trim().Length == 0 ? $"{loader} {version}" : name.Trim(), ct, configure: configure);
        }
        finally { if (!transferred && Directory.Exists(stage)) Directory.Delete(stage, recursive: true); }
    }

    public async Task<Server> PrepareModrinthAsync(string source, string name, bool optional,
        IProgress<string>? progress, CancellationToken ct = default, Func<Server, string, CancellationToken, Task>? configure = null)
    {
        var stage = Stage();
        bool transferred = false;
        try
        {
            var index = Storage.Within(source, "modrinth.index.json");
            using var json = JsonDocument.Parse(await File.ReadAllTextAsync(index, ct));
            var root = json.RootElement;
            if (PackInspector.Value(root, "game") != "minecraft" || root.GetProperty("formatVersion").GetInt32() != 1)
                throw new IOException("Формат .mrpack не поддерживается.");
            var deps = root.GetProperty("dependencies");
            var version = PackInspector.Value(deps, "minecraft");
            var loader = "Vanilla";
            var loaderVersion = "";
            foreach (var (key, family) in new[] { ("forge", "Forge"), ("neoforge", "NeoForge"), ("fabric-loader", "Fabric"), ("quilt-loader", "Quilt") })
            {
                if (PackInspector.Value(deps, key) is not { Length: > 0 } found) continue;
                if (loader != "Vanilla") throw new IOException("Сборка указала несколько загрузчиков.");
                (loader, loaderVersion) = (family, found);
            }

            var files = root.GetProperty("files").EnumerateArray().Where(item =>
            {
                var side = item.TryGetProperty("env", out var env) ? PackInspector.Value(env, "server") : "";
                return side != "unsupported" && (optional || side != "optional");
            }).ToArray();
            if (files.Length > 5000) throw new IOException("Сборка указала слишком много загрузок.");

            var targets = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (var item in files)
                if (!targets.Add(Storage.Within(stage, PackInspector.Value(item, "path"))))
                    throw new IOException("В манифесте Modrinth повторяются целевые пути.");
            int done = 0;
            await Parallel.ForEachAsync(files, new ParallelOptions { MaxDegreeOfParallelism = 4, CancellationToken = ct },
                async (item, token) =>
                {
                    var path = Storage.Within(stage, PackInspector.Value(item, "path"));
                    var sha = PackInspector.Value(item.GetProperty("hashes"), "sha512");
                    if (!Regex.IsMatch(sha, "^[a-fA-F0-9]{128}$"))
                        throw new IOException($"{Path.GetFileName(path)}: отсутствует SHA-512.");
                    Exception? failure = null;
                    foreach (var url in item.GetProperty("downloads").EnumerateArray())
                    {
                        try
                        {
                            await Downloads.FileAsync(url.GetString()!, path, sha, allowed: ModrinthHost, ct: token);
                            progress?.Report($"Modrinth · {Interlocked.Increment(ref done)} / {files.Length}");
                            return;
                        }
                        catch (Exception ex) when (ex is IOException or System.Net.Http.HttpRequestException) { failure = ex; }
                    }
                    throw new IOException($"Не удалось скачать {Path.GetFileName(path)}.", failure);
                });

            foreach (var item in new[] { "overrides", "server-overrides" })
            {
                var from = Storage.Within(source, item);
                if (!Directory.Exists(from)) continue;
                foreach (var file in Storage.Files(from))
                {
                    ct.ThrowIfCancellationRequested();
                    var path = Storage.Within(stage, Path.GetRelativePath(from, file));
                    Directory.CreateDirectory(Path.GetDirectoryName(path)!);
                    File.Copy(file, path, overwrite: true);
                }
            }
            var entry = await InstallAsync(stage, version, loader, loaderVersion, progress, ct);
            WriteRecipe(stage, version, loader, entry.LoaderVersion, entry.Java, entry.File);
            ServerFiles.Set(stage, "server-ip", "127.0.0.1");
            if (ServerFiles.AcceptedEula(stage)) ServerFiles.Set(stage, "eula", "false", "eula.txt");
            transferred = true;
            return await storage.AdoptInstallationAsync(stage, name.Trim().Length > 0 ? name.Trim() : PackInspector.Value(root, "name"), ct,
                configure: configure);
        }
        finally { if (!transferred && Directory.Exists(stage)) Directory.Delete(stage, recursive: true); }
    }

    internal async Task<Server> PreparePrismAsync(string source, PrismProfile profile, string name, bool unknownMods, bool configuration,
        IProgress<string>? progress, CancellationToken ct, Func<Server, string, CancellationToken, Task>? configure = null)
    {
        if (!profile.HasServerRecipe || !Loaders.Contains(profile.Loader)) throw new IOException("Для профиля Prism нужна ручная настройка загрузчика.");
        var stage = Stage();
        bool transferred = false;
        try
        {
            progress?.Report("Перенос выбранных файлов из профиля Prism…");
            var installed = await Task.Run(() => profile.Transfer(source, stage, unknownMods, configuration, ct), ct);
            var entry = await InstallAsync(stage, profile.Minecraft, profile.Loader, profile.LoaderVersion, progress, ct);
            WriteRecipe(stage, profile.Minecraft, profile.Loader, entry.LoaderVersion, entry.Java, entry.File);
            ServerFiles.Set(stage, "server-ip", "127.0.0.1");
            storage.Log($"Prism Launcher: подготовлен {profile.Loader} {profile.Minecraft}. Перенесено модов: {installed}.");
            transferred = true;
            return await storage.AdoptInstallationAsync(stage, name.Trim().Length == 0 ? $"{profile.Loader} {profile.Minecraft}" : name.Trim(), ct,
                configure: configure);
        }
        finally { if (!transferred && Directory.Exists(stage)) Directory.Delete(stage, recursive: true); }
    }

    internal async Task<Server> PrepareBootstrapAsync(string source, LoaderBootstrap bootstrap, string name,
        IProgress<string>? progress, CancellationToken ct, Func<Server, string, CancellationToken, Task>? configure = null)
    {
        if (await Task.Run(() => PackInspector.Inspect(source).Bootstrap, ct) != bootstrap)
            throw new IOException("Состав сборки изменился. Обновите анализ и повторите подготовку.");
        var stage = Stage();
        bool transferred = false;
        try
        {
            var entry = await InstallAsync(stage, bootstrap.Minecraft, bootstrap.Loader, bootstrap.Version, progress, ct);
            var verified = PackInspector.Inspect(stage);
            if (verified.Minecraft.Length > 0 && verified.Minecraft != bootstrap.Minecraft)
                throw new IOException($"Установщик создал сервер Minecraft {verified.Minecraft}. В сборке указана версия {bootstrap.Minecraft}.");
            progress?.Report("Перенос мира, настроек и модов в серверную копию…");
            var payload = bootstrap.WorkingFolder == "." ? source : Storage.Within(source, bootstrap.WorkingFolder);
            await Task.Run(() => Storage.CopyTree(payload, stage, ct, include: relative =>
                LoaderBootstrap.IncludePayload(relative, bootstrap.FromServerPackCreator) && !File.Exists(Storage.Within(stage, relative))), ct);
            WriteRecipe(stage, bootstrap.Minecraft, bootstrap.Loader, entry.LoaderVersion, entry.Java, entry.File);
            ServerFiles.Set(stage, "server-ip", "127.0.0.1");
            if (ServerFiles.AcceptedEula(stage)) ServerFiles.Set(stage, "eula", "false", "eula.txt");
            storage.Log($"Из неполной сборки подготовлен {bootstrap.Loader} {entry.LoaderVersion} для Minecraft {bootstrap.Minecraft}.");
            transferred = true;
            return await storage.AdoptInstallationAsync(stage, string.IsNullOrWhiteSpace(name) ? $"{bootstrap.Loader} {bootstrap.Minecraft}" : name.Trim(),
                ct, bootstrap.Heap, configure);
        }
        finally { if (!transferred && Directory.Exists(stage)) Directory.Delete(stage, recursive: true); }
    }

    static bool ModrinthHost(Uri uri) => uri.Host is "cdn.modrinth.com" or "github.com" or "raw.githubusercontent.com"
        or "release-assets.githubusercontent.com" or "objects.githubusercontent.com" or "gitlab.com";

    string Stage() => Storage.Within(Path.Combine(storage.Data, "cache"), "install-" + Guid.NewGuid().ToString("N"));

    sealed record Installed(string File, string LoaderVersion, int Java);

    internal static async Task<int> InstallMissingGameAsync(string version, string destination,
        IProgress<string>? progress, CancellationToken ct)
    {
        using var metadata = await MinecraftMetadataAsync(version, progress, ct);
        await DownloadMinecraftJarAsync(metadata.RootElement, version, destination, progress, ct);
        return MinecraftJava(metadata.RootElement, version);
    }

    static async Task<JsonDocument> MinecraftMetadataAsync(string version, IProgress<string>? progress, CancellationToken ct)
    {
        CheckVersion(version);
        progress?.Report($"Получение метаданных Minecraft {version}…");
        using var versions = await Downloads.JsonAsync(MojangManifest, ct);
        var entry = versions.RootElement.GetProperty("versions").EnumerateArray()
            .FirstOrDefault(v => PackInspector.Value(v, "id") == version);
        if (entry.ValueKind == JsonValueKind.Undefined) throw new IOException($"Minecraft {version} отсутствует в каталоге Mojang.");
        var metaUrl = PackInspector.Value(entry, "url");
        var metaText = await Downloads.TextAsync(metaUrl, ct,
            allowed: uri => uri.Host is "piston-meta.mojang.com" or "launchermeta.mojang.com", maxBytes: 4 * 1024 * 1024);
        if (PackInspector.Value(entry, "sha1") is { Length: 40 } hash &&
            !Convert.ToHexString(SHA1.HashData(System.Text.Encoding.UTF8.GetBytes(metaText))).Equals(hash, StringComparison.OrdinalIgnoreCase))
            throw new IOException("SHA-1 метаданных Minecraft не совпадает.");
        return JsonDocument.Parse(metaText);
    }

    static int MinecraftJava(JsonElement version, string id) => version.TryGetProperty("javaVersion", out var jv)
        ? jv.GetProperty("majorVersion").GetInt32() : PackInspector.JavaFor(id);

    static Task DownloadMinecraftJarAsync(JsonElement metadata, string version, string destination, IProgress<string>? progress, CancellationToken ct)
    {
        if (!metadata.TryGetProperty("downloads", out var downloads) || !downloads.TryGetProperty("server", out var server))
            throw new IOException($"Для Minecraft {version} Mojang не предоставляет серверный JAR.");
        return Downloads.FileAsync(PackInspector.Value(server, "url"), destination,
            RequireHash(PackInspector.Value(server, "sha1"), 40), progress,
            allowed: uri => uri.Host is "piston-data.mojang.com" or "launcher.mojang.com", ct: ct);
    }

    async Task<Installed> InstallAsync(string folder, string version, string loader, string loaderVersion,
        IProgress<string>? progress, CancellationToken ct, bool launcherOnly = false)
    {
        if (loaderVersion.Length != 0) CheckVersion(loaderVersion);
        Directory.CreateDirectory(folder);
        using var meta = await MinecraftMetadataAsync(version, progress, ct);
        var javaMajor = MinecraftJava(meta.RootElement, version);
        var serverJar = Path.Combine(folder, "server.jar");
        switch (loader)
        {
            case "Vanilla":
                await DownloadMinecraftJarAsync(meta.RootElement, version, serverJar, progress, ct);
                return new("server.jar", "", javaMajor);
            case "Paper":
            case "Folia":
                using (var builds = await PaperCatalogueAsync(loader, $"/versions/{version}/builds", ct))
                {
                    var build = PaperServerBuilds(builds.RootElement).FirstOrDefault(b => loaderVersion.Length != 0
                        ? b.GetProperty("id").ToString() == loaderVersion : PackInspector.Value(b, "channel") == "STABLE");
                    if (build.ValueKind == JsonValueKind.Undefined)
                        throw new IOException(loaderVersion.Length == 0
                            ? $"Для {loader} {version} нет стабильной сборки. Выберите другую версию или укажите номер сборки."
                            : $"Номер сборки {loader} {loaderVersion} отсутствует в каталоге Minecraft {version}.");
                    var distribution = build.GetProperty("downloads").GetProperty("server:default");
                    await Downloads.FileAsync(PackInspector.Value(distribution, "url"), serverJar,
                        RequireHash(PackInspector.Value(distribution.GetProperty("checksums"), "sha256"), 64), progress,
                        allowed: uri => uri.Host is "fill-data.papermc.io" or "fill.papermc.io", ct: ct);
                    return new("server.jar", build.GetProperty("id").ToString(), Math.Max(PackInspector.PaperJava(version), javaMajor));
                }
            case "Purpur":
                using (var build = await Downloads.JsonAsync($"https://api.purpurmc.org/v2/purpur/{version}/{(loaderVersion.Length == 0 ? "latest" : loaderVersion)}", ct))
                {
                    var id = PackInspector.Value(build.RootElement, "build");
                    CheckVersion(id);
                    await Downloads.FileAsync($"https://api.purpurmc.org/v2/purpur/{version}/{id}/download", serverJar,
                        RequireHash(PackInspector.Value(build.RootElement, "md5"), 32), progress, ct: ct);
                    return new("server.jar", id, Math.Max(PackInspector.PaperJava(version), javaMajor));
                }
            case "Fabric":
                using (var installers = await Downloads.JsonAsync("https://meta.fabricmc.net/v2/versions/installer", ct))
                {
                    if (loaderVersion.Length == 0)
                    {
                        using var available = await Downloads.JsonAsync($"https://meta.fabricmc.net/v2/versions/loader/{version}", ct);
                        var stable = available.RootElement.EnumerateArray().FirstOrDefault(item =>
                            item.GetProperty("loader").TryGetProperty("stable", out var flag) && flag.GetBoolean());
                        if (stable.ValueKind == JsonValueKind.Undefined) throw new IOException("Fabric не предлагает стабильный загрузчик для этой версии.");
                        loaderVersion = PackInspector.Value(stable.GetProperty("loader"), "version");
                    }
                    var stableInstaller = installers.RootElement.EnumerateArray().First(item => item.GetProperty("stable").GetBoolean());
                    var installerVersion = PackInspector.Value(stableInstaller, "version");
                    CheckVersion(loaderVersion);
                    CheckVersion(installerVersion);
                    const string file = "fabric-server-launch.jar";
                    await Downloads.FileAsync($"https://meta.fabricmc.net/v2/versions/loader/{version}/{loaderVersion}/{installerVersion}/server/jar",
                        Path.Combine(folder, file), "", progress, uri => uri.Host == "meta.fabricmc.net", ct);
                    using var jar = ZipFile.OpenRead(Path.Combine(folder, file));
                    var expectedEntry = "net/fabricmc/installer/ServerLauncher.class";
                    if (jar.GetEntry(expectedEntry) is null || PackInspector.FabricLauncherMetadata(jar) != (version, loaderVersion))
                        throw new IOException("Fabric Meta вернул JAR с неожиданной точкой входа или версией.");
                    return new(file, loaderVersion, javaMajor);
                }
            case "Forge":
            case "NeoForge":
                if (loaderVersion.Length == 0)
                    loaderVersion = await ResolveForgeAsync(version, loader, ct);
                var maven = loader == "Forge"
                    ? $"https://maven.minecraftforge.net/net/minecraftforge/forge/{version}-{loaderVersion}/forge-{version}-{loaderVersion}-installer.jar"
                    : $"{NeoMaven}/{loaderVersion}/neoforge-{loaderVersion}-installer.jar";
                var digest = (await Downloads.TextAsync(maven + ".sha1", ct)).Trim().Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries)[0];
                await ExecuteInstallerAsync(maven, RequireHash(digest, 40), folder, javaMajor, ["--installServer"], progress, ct);
                var generatedArgs = LoaderWindowsArguments(loader, version, loaderVersion);
                if (File.Exists(Storage.Within(folder, generatedArgs)))
                    return new(generatedArgs, loaderVersion, javaMajor);
                var installed = PackInspector.Inspect(folder);
                if (installed.Entry is not { Kind: EntryKind.Jar or EntryKind.Arguments } plan)
                    throw new IOException("Установщик не создал JAR или Windows-файл аргументов.");
                return new(plan.File, loaderVersion, javaMajor);
            case "Quilt":
                using (var installers = await Downloads.JsonAsync("https://meta.quiltmc.org/v3/versions/installer", ct))
                {
                    var info = installers.RootElement.EnumerateArray().First();
                    if (loaderVersion.Length == 0)
                    {
                        using var available = await Downloads.JsonAsync($"https://meta.quiltmc.org/v3/versions/loader/{version}", ct);
                        var candidate = available.RootElement.EnumerateArray().FirstOrDefault();
                        if (candidate.ValueKind == JsonValueKind.Undefined) throw new IOException("Для этой версии нет Quilt Loader.");
                        loaderVersion = PackInspector.Value(candidate.GetProperty("loader"), "version");
                    }
                    CheckVersion(loaderVersion);
                    var url = PackInspector.Value(info, "url");
                    var sha = (await Downloads.TextAsync(url + ".sha1", ct)).Trim().Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries)[0];
                    string[] options = launcherOnly ? ["--install-dir=."] : ["--download-server", "--install-dir=."];
                    await ExecuteInstallerAsync(url, RequireHash(sha, 40), folder, javaMajor,
                        ["install", "server", version, loaderVersion, .. options], progress, ct);
                    const string file = "quilt-server-launch.jar";
                    if (!File.Exists(Path.Combine(folder, file))) throw new IOException("Quilt Installer не создал серверный JAR.");
                    return new(file, loaderVersion, javaMajor);
                }
            default: throw new IOException("Загрузчик отсутствует в каталоге.");
        }
    }

    static async Task<JsonDocument> PaperCatalogueAsync(string loader, string route, CancellationToken ct)
    {
        var json = await Downloads.TextAsync($"https://fill.papermc.io/v3/projects/{loader.ToLowerInvariant()}{route}", ct,
            uri => uri.Host == "fill.papermc.io", 8 * 1024 * 1024);
        return JsonDocument.Parse(json);
    }

    static async Task<string> ResolveForgeAsync(string version, string loader, CancellationToken ct)
    {
        if (loader == "Forge")
        {
            using var promotions = await Downloads.JsonAsync("https://files.minecraftforge.net/net/minecraftforge/forge/promotions_slim.json", ct);
            var promos = promotions.RootElement.GetProperty("promos");
            var selected = PackInspector.Value(promos, version + "-recommended");
            if (selected.Length == 0) selected = PackInspector.Value(promos, version + "-latest");
            if (selected.Length != 0) { CheckVersion(selected); return selected; }
        }
        else if (Version.TryParse(version, out var mc))
        {
            var prefix = mc.Major == 1 ? $"{mc.Minor}.{Math.Max(0, mc.Build)}." : $"{mc.Major}.{mc.Minor}.{Math.Max(0, mc.Build)}.";
            var xml = System.Xml.Linq.XDocument.Parse(await Downloads.TextAsync(NeoMaven + "/maven-metadata.xml", ct));
            var builds = xml.Descendants("version").Select(node => node.Value)
                .Where(value => value.StartsWith(prefix, StringComparison.Ordinal)).Reverse().ToArray();
            var selected = builds.FirstOrDefault(b => !b.Contains('-')) ?? builds.FirstOrDefault();
            if (selected is not null) { CheckVersion(selected); return selected; }
        }
        throw new IOException($"В каталоге {loader} не найдена сборка для Minecraft {version}. Можно указать номер загрузчика вручную.");
    }

    async Task ExecuteInstallerAsync(string address, string checksum, string folder, int major, string[] args,
        IProgress<string>? progress, CancellationToken ct)
    {
        var location = Path.Combine(storage.Data, "cache", "loader-" + Guid.NewGuid().ToString("N") + ".jar");
        using var timeout = CancellationTokenSource.CreateLinkedTokenSource(ct);
        timeout.CancelAfter(TimeSpan.FromMinutes(20));
        try
        {
            await Downloads.FileAsync(address, location, checksum, progress, ct: timeout.Token);
            var executable = await java.EnsureAsync(major, progress, timeout.Token);
            var psi = JavaManager.ProcessInfo(executable, folder);
            foreach (var arg in new[] { "-jar", location }.Concat(args)) psi.ArgumentList.Add(arg);
            using var paths = JavaLaunchPaths.Prepare(psi, storage.Home);
            using var process = Process.Start(psi) ?? throw new IOException("Не удалось запустить установщик загрузчика.");
            var clock = Stopwatch.StartNew();
            long lastProgress = -250;
            var output = Drain(process.StandardOutput);
            var error = Drain(process.StandardError);
            try { await process.WaitForExitAsync(timeout.Token); }
            finally { if (!process.HasExited) process.Kill(entireProcessTree: true); }
            var details = string.Join(Environment.NewLine, (await output).Concat(await error).TakeLast(8));
            storage.Log($"Установщик загрузчика завершился с кодом {process.ExitCode}.{Environment.NewLine}{details}");
            if (process.ExitCode != 0) throw new IOException($"Установщик загрузчика завершился с кодом {process.ExitCode}.{Environment.NewLine}{details}");

            async Task<string[]> Drain(StreamReader reader)
            {
                var lines = new Queue<string>();
                while (await reader.ReadLineAsync(timeout.Token) is { } line)
                {
                    if (lines.Count == 16) lines.Dequeue();
                    lines.Enqueue(line);
                    if (progress is null || line.Length == 0) continue;
                    var now = clock.ElapsedMilliseconds;
                    var previous = Interlocked.Read(ref lastProgress);
                    if (now - previous >= 250 && Interlocked.CompareExchange(ref lastProgress, now, previous) == previous)
                        progress.Report(line.Length > 180 ? line[..180] + " …" : line);
                }
                return [.. lines];
            }
        }
        finally { File.Delete(location); File.Delete(location + ".log"); }
    }

    internal const string RecipeFile = ".wither-managed.json";
    static string LoaderWindowsArguments(string loader, string version, string loaderVersion) => loader == "Forge"
        ? $"libraries/net/minecraftforge/forge/{version}-{loaderVersion}/win_args.txt"
        : $"libraries/net/neoforged/neoforge/{loaderVersion}/win_args.txt";
    internal sealed record Recipe(string Minecraft, string Loader, string LoaderVersion, int Java, string Entry);
    static void WriteRecipe(string folder, string version, string loader, string loaderVersion, int java, string entry)
    {
        Storage.ReplaceText(Path.Combine(folder, RecipeFile), JsonSerializer.Serialize(new Recipe(version, loader, loaderVersion, java, entry)));
    }

    internal static Recipe? ReadRecipe(string root)
    {
        var file = Storage.Within(root, RecipeFile);
        if (!File.Exists(file) || new FileInfo(file).Length > 4096) return null;
        try { return JsonSerializer.Deserialize<Recipe>(File.ReadAllText(file)); }
        catch (JsonException) { return null; }
    }

    static void CheckVersion(string version)
    {
        if (!Regex.IsMatch(version, @"^[0-9][A-Za-z0-9.+_-]{0,59}$"))
            throw new IOException($"Некорректный идентификатор версии: {version}");
    }

    static string RequireHash(string hash, int length)
    {
        if (hash.Length != length) throw new IOException("Источник не предоставил ожидаемую контрольную сумму.");
        return hash;
    }
}
