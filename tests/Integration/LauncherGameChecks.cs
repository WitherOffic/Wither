using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Security.Cryptography;
using WitherServerManager;

internal static class LauncherGameChecks
{
    internal static async Task<(ProcessStartInfo Launch, string Label)> PrepareLiveAsync(Storage storage, JavaManager java, string family,
        string source, string launcher, IProgress<string> progress, string[] missingPaths)
    {
        var stage = Path.Combine(storage.Home, "Архив без Minecraft");
        const string folder = "Папка сборки";
        var work = Path.Combine(stage, folder);
        var relative = launcher.Replace('\\', '/');
        Storage.CopyTree(source, work, include: name =>
        {
            var path = name.Replace('\\', '/');
            return (path == "libraries" || path.StartsWith("libraries/", StringComparison.OrdinalIgnoreCase)) && !missingPaths.Contains(path);
        });
        var candidate = Path.Combine(work, relative);
        Directory.CreateDirectory(Path.GetDirectoryName(candidate)!);
        File.Copy(Path.Combine(source, relative), candidate);
        File.WriteAllText(Path.Combine(stage, "start.sh"), $"cd '{folder}'\nexec java -jar '{relative}' nogui\n");
        var settingsName = family.ToLowerInvariant() + "-server-launcher.properties";
        const string settings = "serverJar=game/base.jar\n";
        File.WriteAllText(Path.Combine(work, settingsName), settings);
        File.WriteAllText(Path.Combine(work, "server.properties"), "motd=Original server\n");
        var archive = Path.Combine(storage.Home, "server.zip");
        ZipFile.CreateFromDirectory(stage, archive);
        var model = await storage.ImportAsync(archive);
        var root = storage.Root(model);
        var imported = Path.Combine(root, folder);
        var pack = PackInspector.Inspect(root);
        Check(pack.Kind == PackKind.Server && pack.Loader == family && pack.Entry is { WorkingFolder: folder }, "Wrong imported launcher.");
        var entry = pack.Entry!;
        if (missingPaths.Length > 0)
        {
            var request = PackInspector.MissingLauncherLibraries(root, imported, entry) ??
                throw new InvalidOperationException("The launcher did not report missing libraries.");
            Check(request.Loader == family && request.Minecraft == pack.Minecraft && request.Version == pack.LoaderVersion &&
                missingPaths.ToHashSet(StringComparer.Ordinal).SetEquals(request.Files.Select(f => "libraries/" + f.MavenPath)),
                "The launcher did not identify the omitted official libraries.");
            var unknown = new LauncherLibraryFile("unsupported/library/1/library-1.jar", Path.Combine(folder, "libraries", "unknown.jar"));
            try
            {
                await Installer.InstallMissingLauncherLibrariesAsync(root, request with { Files = [.. request.Files, unknown] }, progress, default);
                throw new InvalidOperationException("An unlisted library was accepted for download.");
            }
            catch (IOException ex) when (ex.Message.Contains("unknown.jar", StringComparison.Ordinal)) { }
            Check(missingPaths.All(path => !File.Exists(Path.Combine(imported, path))),
                "Repair wrote files before validating the whole set against the catalogue.");
            Check(await Installer.InstallMissingLauncherLibrariesAsync(root, request, progress, default) == missingPaths.Length,
                "Not all omitted libraries were installed.");
            foreach (var path in missingPaths)
                Check(SHA256.HashData(File.ReadAllBytes(Path.Combine(source, path))).SequenceEqual(
                    SHA256.HashData(File.ReadAllBytes(Path.Combine(imported, path)))), $"The restored {path} differs from the original.");
            Check(PackInspector.MissingLauncherLibraries(root, imported, entry) is null &&
                await Installer.InstallMissingLauncherLibrariesAsync(root, request!, progress, default) == 0,
                "A retry attempted to overwrite a restored library.");
        }
        var game = PackInspector.MissingLauncherGame(root, imported, entry, "");
        Check(game is not null && game.Minecraft == pack.Minecraft &&
            game.RelativeFile == Path.Combine(folder, "game", "base.jar"), "The real launcher did not identify its exact Minecraft version.");
        var destination = Storage.Within(root, game!.RelativeFile);
        var javaVersion = await Installer.InstallMissingGameAsync(game.Minecraft, destination, progress, default);
        Check(javaVersion == pack.Java && PackInspector.MissingLauncherGame(root, imported, entry, "") is null &&
            File.Exists(destination) && File.ReadAllText(Path.Combine(imported, settingsName)) == settings &&
            File.ReadAllText(Path.Combine(imported, "server.properties")) == "motd=Original server\n",
            "The missing server JAR was not created in its expected path or the imported settings were changed.");
        Check(!ServerFiles.AcceptedEula(imported), "Deploying the JAR accepted the Minecraft EULA.");
        var runtime = await java.EnsureAsync(javaVersion, progress);
        var start = JavaManager.ProcessInfo(runtime, imported);
        foreach (var arg in new[] { "-Xms256M", "-Xmx1024M", "-jar", Storage.Within(imported, entry.File), "nogui" })
            start.ArgumentList.Add(arg);
        return (start, $"{family} {pack.LoaderVersion} on Minecraft {pack.Minecraft}, missing JAR restored");
    }

    internal static async Task CheckStartupAsync(Storage storage, JavaManager java, string runtime, IProgress<string> progress)
    {
        var fixture = Path.Combine(storage.Home, "synthetic-launcher");
        await ConsoleFixturePack.CreateAsync(fixture);
        const string main = "net.fabricmc.loader.impl.launch.server.FabricServerLauncher";
        const string loader = "libraries/net/fabricmc/fabric-loader/0.20.1/fabric-loader-0.20.1.jar";
        const string mapping = "libraries/net/fabricmc/intermediary/1.20.1/intermediary-1.20.1.jar";
        var existingMapping = Path.Combine(fixture, mapping);
        Directory.CreateDirectory(Path.GetDirectoryName(existingMapping)!);
        using (ZipFile.Open(existingMapping, ZipArchiveMode.Create)) { }
        var code = Path.Combine(fixture, "FabricServerLauncher.java");
        File.WriteAllText(code, """
            package net.fabricmc.loader.impl.launch.server;
            public class FabricServerLauncher {
                public static void main(String[] args) throws Exception {
                    java.nio.file.Path loader = java.nio.file.Paths.get("libraries/net/fabricmc/fabric-loader/0.20.1/fabric-loader-0.20.1.jar");
                    try (java.util.zip.ZipFile jar = new java.util.zip.ZipFile(loader.toFile())) {
                        if (jar.getEntry("fabric-installer.json") == null) throw new IllegalStateException("Not a Fabric Loader library");
                    }
                    java.nio.file.Path game = java.nio.file.Paths.get("game", "base.jar");
                    if (!java.nio.file.Files.isRegularFile(game)) throw new IllegalStateException("Minecraft artifact is missing");
                    try (java.util.zip.ZipFile jar = new java.util.zip.ZipFile(game.toFile())) {
                        if (jar.getEntry("META-INF/versions.list") == null) throw new IllegalStateException("Not a Mojang server JAR");
                    }
                    Class.forName("ConsoleFixture").getMethod("main", String[].class).invoke(null, (Object)args);
                }
            }
            """);
        var compiler = new ProcessStartInfo("javac") { UseShellExecute = false, WorkingDirectory = fixture };
        foreach (var arg in new[] { "--release", "17", "-d", ".", code }) compiler.ArgumentList.Add(arg);
        using (var child = Process.Start(compiler) ?? throw new IOException("Could not start javac."))
        {
            await child.WaitForExitAsync();
            Check(child.ExitCode == 0, "Synthetic launcher did not compile.");
        }
        var entry = main.Replace('.', '/') + ".class";
        using (var zip = ZipFile.Open(Path.Combine(fixture, "fabric-launcher.jar"), ZipArchiveMode.Create))
        {
            using (var metadata = new StreamWriter(zip.CreateEntry("META-INF/MANIFEST.MF").Open()))
                metadata.Write($"Manifest-Version: 1.0\r\nMain-Class: {main}\r\nClass-Path: {loader} \r\n {mapping}\r\n\r\n");
            zip.CreateEntryFromFile(Path.Combine(fixture, entry), entry);
            zip.CreateEntryFromFile(Path.Combine(fixture, "ConsoleFixture.class"), "ConsoleFixture.class");
        }
        File.WriteAllText(Path.Combine(fixture, "run.bat"), "java -Xms128M -Xmx256M -Dfixture.java=17 -jar fabric-launcher.jar nogui\r\n");
        File.WriteAllText(Path.Combine(fixture, "fabric-server-launcher.properties"), "serverJar=game/base.jar\n");
        Storage.CopyTree(runtime, java.Runtime(17));
        var model = await storage.ImportAsync(fixture);
        var root = storage.Root(model);
        ServerFiles.Set(root, "eula", "true", "eula.txt"); // Only the synthetic launcher is executed.
        ServerFiles.Set(root, "server-ip", "127.0.0.1");
        ServerFiles.Set(root, "server-port", "25683");
        var session = new ServerProcess(storage, model, supervised: true);
        using var deadline = new CancellationTokenSource(TimeSpan.FromMinutes(2));
        try
        {
            var pack = PackInspector.Inspect(root);
            try
            {
                await session.StartAsync(pack, java, progress, deadline.Token);
                throw new InvalidOperationException("The original BAT ran before review.");
            }
            catch (IOException ex) when (ex.Message.Contains("подтвердите содержимое", StringComparison.Ordinal)) { }
            Check(!File.Exists(Path.Combine(root, "game", "base.jar")) && !File.Exists(Path.Combine(root, loader)),
                "Minecraft files were downloaded before the BAT was approved.");
            model.ScriptApproval = await ServerProcess.ScriptDigestAsync(Path.Combine(root, "run.bat"));
            storage.Save();
            await session.StartAsync(pack, java, progress, deadline.Token);
            while (!session.Ready)
            {
                Check(session.Running, session.LastError);
                await Task.Delay(75, deadline.Token);
            }
            Check(session.ActiveJava == 17 && session.Console.Any(line => line.Contains("Загружен сервер Minecraft 1.20.1")) &&
                session.Console.Any(line => line.Contains("Восстановлены библиотеки Fabric 0.20.1")) &&
                File.ReadAllBytes(existingMapping).SequenceEqual(File.ReadAllBytes(Path.Combine(root, mapping))),
                "The manager did not restore the missing files without altering the existing mapping before launching on portable Java.");
            Check(await session.StopAsync() is { Code: 0, Saved: true }, "Launch fixture did not stop normally.");
            Console.WriteLine("Supervised startup downloaded the missing library and Minecraft JAR after BAT approval, then ran and saved on Java 17.");
        }
        finally
        {
            if (session.Running) await session.StopAsync();
            session.DetachSession();
        }
    }

    static void Check(bool value, string message)
    {
        if (!value) throw new InvalidOperationException(message);
    }
}
