using System.IO;
using System.IO.Compression;
using System.Net;
using WitherServerManager;

internal static class ImportedLibraryRepairChecks
{
    internal static async Task RunLiveAsync(Storage storage, JavaManager java, string loader, string minecraft, string version,
        string originalArguments, string runtime, IProgress<string> progress, bool omitArguments = false)
    {
        var source = Path.Combine(storage.Home, "Исходная сборка");
        const string folder = "Рабочая папка";
        var working = Path.Combine(source, folder);
        var coordinate = loader == "Forge" ? $"net/minecraftforge/forge/{minecraft}-{version}" : $"net/neoforged/neoforge/{version}";
        var relative = $"libraries/{coordinate}/{Path.GetFileName(originalArguments)}";
        var arguments = Path.Combine(working, relative);
        Directory.CreateDirectory(working);
        var original = File.ReadAllBytes(originalArguments);
        if (!omitArguments)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(arguments)!);
            File.WriteAllBytes(arguments, original);
        }
        const string userJvm = "-Xms384M -Xmx1536M\n-Dwither.fixture.setting=preserved\n";
        File.WriteAllText(Path.Combine(working, "user_jvm_args.txt"), userJvm);
        bool unix = PackInspector.IsUnixLoaderArguments(relative);
        var launcher = unix ? "run.sh" : "run.bat";
        var command = unix ? $"cd '{folder}'\nexec java @user_jvm_args.txt @{relative} \"$@\"\n" :
            $"@echo off\r\ncd \"{folder}\"\r\njava @user_jvm_args.txt @{relative} %*\r\npause\r\n";
        File.WriteAllText(Path.Combine(source, launcher), command);
        var world = Directory.CreateDirectory(Path.Combine(working, "world")).FullName;
        File.WriteAllText(Path.Combine(world, "preserve.txt"), "Existing world");
        var port = ServerFiles.FindFreeGamePort(loader == "Forge" ? 25810 : 25820, new HashSet<int>(), IPAddress.Loopback) ??
            throw new IOException("No free local test port.");
        File.WriteAllText(Path.Combine(working, "server.properties"),
            $"server-ip=127.0.0.1\nserver-port={port}\nmotd=Imported repair fixture\nonline-mode=false\n");
        var archive = Path.Combine(storage.Home, "Сервер из архива.zip");
        ZipFile.CreateFromDirectory(source, archive);
        var server = await storage.ImportAsync(archive);
        var root = storage.Root(server);
        var imported = Path.Combine(root, folder);
        var info = PackInspector.Inspect(root);
        Check(info.LibraryRepair is { } repair && repair.RestoreArguments == omitArguments &&
            repair.Recipe is { WorkingFolder: folder } && repair.Recipe.Loader == loader &&
            repair.Recipe.Minecraft == minecraft && repair.Recipe.Version == version && info.Entry?.Kind == EntryKind.Arguments &&
            info.Bootstrap is null && info.ManagedEntryRecovery is null, "The imported server did not plan an exact in-place repair.");
        Storage.CopyTree(runtime, java.Runtime(info.Java));
        ServerFiles.AcceptEula(imported); // Local integration fixture.

        var process = new ServerProcess(storage, server);
        using var deadline = new CancellationTokenSource(TimeSpan.FromMinutes(6));
        ServerExit? exit = null;
        try
        {
            await process.StartAsync(info, java, progress, deadline.Token);
            while (process.Running && !process.Ready) await Task.Delay(250, deadline.Token);
            Check(process.Ready, "The repaired server failed to start. " + string.Join(Environment.NewLine, process.Console.TakeLast(12)));
            Check(process.CurrentHeap is { Min: 384, Max: 1536 } && await ServerFiles.CheckLocalAsync(imported) &&
                process.Console.Any(line => line.Contains(omitArguments ? "Восстановлены аргументы запуска" : "Восстановлены библиотеки", StringComparison.Ordinal)),
                "The restored server did not reuse the original JVM or network settings.");
        }
        finally { if (process.Running) exit = await process.StopAsync(TimeSpan.FromSeconds(35)); }
        var inspected = PackInspector.Inspect(root);
        Check(exit is { Saved: true } && inspected.LibraryRepair is null && inspected.Entry?.WorkingFolder == folder &&
            Installer.SameManagedPath(inspected.Entry.File, relative) &&
            original.SequenceEqual(File.ReadAllBytes(Path.Combine(imported, relative))) &&
            (omitArguments ? !File.Exists(arguments) : original.SequenceEqual(File.ReadAllBytes(arguments))) &&
            !File.Exists(Path.Combine(imported, Installer.RecipeFile)) &&
            File.ReadAllText(Path.Combine(root, launcher)) == command &&
            File.ReadAllText(Path.Combine(imported, "user_jvm_args.txt")) == userJvm &&
            File.ReadAllText(Path.Combine(imported, "world", "preserve.txt")) == "Existing world" &&
            ServerFiles.Get(imported, "motd", "") == "Imported repair fixture" && storage.Servers.Count == 1,
            "Restoring the imported server rewrote its startup files or lost local data.");
        var restoredFiles = omitArguments ? "arguments and libraries" : "libraries";
        Console.WriteLine($"{loader} {version} · {minecraft}: imported nested server restored {restoredFiles}, reached readiness, and saved on stop.");
    }

    static void Check(bool value, string message)
    {
        if (!value) throw new InvalidOperationException(message);
    }
}
