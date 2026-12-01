using System.IO;
using WitherServerManager;

internal static class LinkedLauncherChecks
{
    internal static void Run(Storage storage)
    {
        var input = Directory.CreateDirectory(Path.Combine(storage.Home, "linked-launcher-" + Guid.NewGuid().ToString("N"))).FullName;
        var pack = Directory.CreateDirectory(Path.Combine(input, "Общий пакет")).FullName;
        var world = CreateWorld(pack, "Игровые файлы");
        var tools = Directory.CreateDirectory(Path.Combine(pack, "Запуск", "Windows")).FullName;
        var common = new[]
        {
            ("start.bat", "cd /d \"%~dp0..\\..\\Игровые файлы\"\njava -Xms128M -Xmx512M -jar server.jar nogui\n"),
            ("start.ps1", "Set-Location -LiteralPath \"$PSScriptRoot\\..\\..\\Игровые файлы\"\njava -Xms128M -Xmx512M -jar server.jar nogui\n"),
            ("start.sh", "cd -- \"$(dirname -- \"$0\")\"\ncd '../../Игровые файлы'\nexec java -Xms128M -Xmx512M -jar server.jar nogui\n"),
            ("run.cmd", "cd \"..\\..\\Игровые файлы\"\njava -Xms128M -Xmx512M -jar server.jar nogui\n")
        };
        foreach (var (name, contents) in common)
        {
            var path = Path.Combine(tools, name);
            File.WriteAllText(path, contents);
            Check(PackInspector.FindRoot(input) == pack && PackInspector.Inspect(pack) is
                { Java: 8, Loader: "Vanilla", Entry: { Kind: EntryKind.Jar, WorkingFolder: "Игровые файлы",
                    Jvm: ["-Xms128M", "-Xmx512M"], Arguments: ["nogui"] } plan } &&
                plan.OriginalScript == Path.GetRelativePath(pack, path) &&
                ServerProcess.ScriptToExecute(plan, new Server(), world) is null,
                $"The sibling {name} launcher, its working directory or its JVM flags were lost.");
            File.Delete(path);
        }

        var nested = Directory.CreateDirectory(Path.Combine(world, "scripts")).FullName;
        File.WriteAllText(Path.Combine(nested, "run.bat"), "cd ..\njava -Xmx512M -jar server.jar nogui\n");
        Check(PackInspector.FindRoot(input) == world && PackInspector.Inspect(world) is
            { Entry: { WorkingFolder: ".", Jvm: ["-Xmx512M"] } local } && local.OriginalScript == Path.Combine("scripts", "run.bat"),
            "A launcher inside the server's scripts folder did not use the server root.");

        var other = CreateWorld(pack, "Независимый сервер");
        File.WriteAllText(Path.Combine(tools, "first.bat"), common[0].Item2);
        File.WriteAllText(Path.Combine(tools, "second.bat"), common[0].Item2.Replace("Игровые файлы", Path.GetFileName(other)));
        Check(PackInspector.FindRoot(input) != pack && PackInspector.Inspect(pack).Entry is null,
            "Two launchers targeting different servers were treated as an unambiguous shared package.");

        var firstRun = Directory.CreateDirectory(Path.Combine(input, "fresh-package")).FullName;
        var firstRunFiles = Directory.CreateDirectory(Path.Combine(firstRun, "Server")).FullName;
        var firstRunLauncher = Directory.CreateDirectory(Path.Combine(firstRun, "Launcher")).FullName;
        LaunchMetadataChecks.WriteVersionedJar(Path.Combine(firstRunFiles, "server.jar"), "net.minecraft.server.Main", "1.12.2", 8);
        File.WriteAllText(Path.Combine(firstRunLauncher, "start.bat"), "cd /d \"%~dp0..\\Server\"\njava -jar server.jar nogui\n");
        Check(PackInspector.FindRoot(firstRun) == firstRun &&
            PackInspector.Inspect(firstRun) is { Entry.WorkingFolder: "Server", Java: 8 },
            "A first-run package without world settings lost the launcher or the server directory.");

        File.WriteAllText(Path.Combine(firstRunFiles, "server.properties"), "server-port=25565\n");
        File.WriteAllText(Path.Combine(firstRunFiles, "eula.txt"), "eula=false\n");
        LaunchMetadataChecks.WriteVersionedJar(Path.Combine(firstRun, "alternate.jar"), "net.minecraft.server.Main", "26.1", 25);
        File.WriteAllText(Path.Combine(firstRun, "alternate.bat"), "java -jar alternate.jar\n");
        Check(PackInspector.FindRoot(firstRun) == firstRunFiles,
            "Choosing the common directory would start a different top-level launcher.");
        Console.WriteLine("Sibling BAT/CMD, PowerShell and SH launchers, a nested scripts folder and ambiguous archives verified.");
    }

    static string CreateWorld(string pack, string name)
    {
        var root = Directory.CreateDirectory(Path.Combine(pack, name)).FullName;
        LaunchMetadataChecks.WriteVersionedJar(Path.Combine(root, "server.jar"), "net.minecraft.server.Main", "1.12.2", 8);
        File.WriteAllText(Path.Combine(root, "server.properties"), "server-port=25565\n");
        File.WriteAllText(Path.Combine(root, "eula.txt"), "eula=false\n");
        return root;
    }

    static void Check(bool condition, string message)
    {
        if (!condition) throw new InvalidOperationException(message);
    }
}
