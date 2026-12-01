using System.IO;
using System.IO.Compression;
using WitherServerManager;

internal static class ArgumentLaunchChecks
{
    internal static void Run(Storage storage)
    {
        var root = Directory.CreateDirectory(Path.Combine(storage.Home, "argument-launch-" + Guid.NewGuid().ToString("N"))).FullName;
        var binaries = Directory.CreateDirectory(Path.Combine(root, "game files")).FullName;
        using (var jar = ZipFile.Open(Path.Combine(binaries, "entry.jar"), ZipArchiveMode.Create))
        {
            using (var writer = new StreamWriter(jar.CreateEntry("META-INF/MANIFEST.MF").Open()))
                writer.Write("Manifest-Version: 1.0\r\nMain-Class: example.Entry\r\n\r\n");
            using var entry = jar.CreateEntry("example/Entry.class").Open();
            entry.Write([0xca, 0xfe, 0xba, 0xbe, 0, 0, 0, 61]);
        }
        File.WriteAllText(Path.Combine(root, "only-heap.args"), "-Xms512M\n");
        File.WriteAllText(Path.Combine(root, "server_args.txt"), "# Launch from working directory\n-jar \"game files/entry.jar\" \"a # b\" @literal\n");
        Check(PackInspector.Inspect(root) is { Java: 17, Kind: PackKind.Server, Entry:
            { Kind: EntryKind.Jar, ArgumentSource: "server_args.txt", Arguments: ["a # b", "@literal"] } },
            "Standalone argument file lost the target, class version, or literal game arguments.");

        var script = Path.Combine(root, "run.cmd");
        File.WriteAllText(script, "java @only-heap.args -Xmx1024M @server_args.txt @game-only %*\n");
        Check(PackInspector.ReadScript(root, script) is { Kind: EntryKind.Jar, OriginalScript: "run.cmd",
            Jvm: ["-Xms512M", "-Xmx1024M"], Arguments: ["a # b", "@literal", "@game-only"] } plan &&
            ServerProcess.ScriptToExecute(plan, new Server(), root) is null, "Multiple @files were not interpreted in the launcher order.");

        var shell = Path.Combine(root, "start.sh");
        File.WriteAllText(shell, "#!/bin/sh\njava @'only-heap.args' @'server_args.txt' \"$@\"\n");
        Check(PackInspector.ReadScript(root, shell) is { Kind: EntryKind.Jar, OriginalScript: "start.sh", Jvm: ["-Xms512M"] },
            "Quoted shell argument files were not picked up.");

        var legacyClasses = Directory.CreateDirectory(Path.Combine(root, "classes", "example")).FullName;
        File.WriteAllBytes(Path.Combine(legacyClasses, "Entry.class"), [0xca, 0xfe, 0xba, 0xbe, 0, 0, 0, 52]);
        File.WriteAllText(Path.Combine(root, "module.args"), "--add-opens java.base/java.lang=ALL-UNNAMED -cp classes example.Entry\n");
        Check(PackInspector.ReadArgumentLaunch(root, ".", null, true, ["@module.args"]) is { ClassJava: 11, Kind: EntryKind.ClassPath },
            "A module option requiring Java 9 or later was paired with Java 8.");

        CheckBatchSettings(root);

        const string generated = "libraries/net/minecraftforge/forge/1.20.1-47.4.13/win_args.txt";
        Directory.CreateDirectory(Path.GetDirectoryName(Path.Combine(root, generated))!);
        File.WriteAllText(Path.Combine(root, generated), "-jar \"game files/entry.jar\"\n");
        File.WriteAllText(script, $"java @{generated} nogui\n");
        Check(PackInspector.ReadScript(root, script) is { Kind: EntryKind.Arguments, File: generated },
            "The Forge-generated argument plan was no longer recognized as a loader entry.");
        File.WriteAllText(Path.Combine(root, "server_args.txt"), "@nested.args\n-jar \"game files/entry.jar\"\n");
        Check(PackInspector.ReadArgumentLaunch(root, ".", null, true, ["@server_args.txt"]) is null &&
            PackInspector.ReadArgumentLaunch(root, ".", null, true, ["@../server_args.txt"]) is null,
            "Unsupported recursive or out-of-pack references were expanded.");
        Console.WriteLine("Standalone Java arguments, quoted SH and CMD files, ordering, literal arguments and the generated Forge launch verified.");
    }

    static void CheckBatchSettings(string root)
    {
        var wrapper = Directory.CreateDirectory(Path.Combine(root, "batch wrapper")).FullName;
        var script = Path.Combine(wrapper, "start.bat");
        var settings = Path.Combine(wrapper, "settings.cmd");
        const string launch = """
            @echo off
            setlocal EnableExtensions
            call "%~dp0settings.cmd"
            cd /d "%~dp0..\game files"
            "%JAVACMD%" %JAVA_ARGS% -jar "%SERVER_JAR%" nogui %*
            endlocal
            """;
        File.WriteAllText(script, launch);
        File.WriteAllText(settings, """
            @rem These commands define launcher settings.
            set "JAVACMD=%JAVA_HOME%\bin\java.exe"
            set "SERVER_JAR=.\entry.jar"
            set "MAX_RAM=512M"
            set "JAVA_ARGS=-Xms128M -Xmx%MAX_RAM%"
            """);
        Check(PackInspector.ReadScript(root, script) is
            { Kind: EntryKind.Jar, WorkingFolder: "game files", File: "entry.jar", BatchSettingsResolved: true, ClassJava: 17,
                Jvm: ["-Xms128M", "-Xmx512M"], Arguments: ["nogui"] } plan &&
            ServerProcess.ScriptToExecute(plan, new Server(), Path.Combine(root, "game files")) is null &&
            File.ReadAllText(script) == launch, "The batch settings were lost or the settings script would be executed.");

        foreach (var source in new[] { "echo unexpected", "set \"PATH=C:\\opt\"", "set \"JAVA_ARGS=%USERPROFILE%\"", "call start.bat" })
        {
            File.WriteAllText(settings, source);
            Check(PackInspector.ReadScript(root, script) is { Kind: EntryKind.Script, BatchSettingsResolved: false },
                "A settings file with commands or external environment references was reduced to a direct launch.");
        }
        File.WriteAllText(Path.Combine(root, "outside-settings.bat"), "set \"JAVACMD=java\"");
        File.WriteAllText(script, launch.Replace("%~dp0settings.cmd", @"%~dp0..\..\outside-settings.bat"));
        Check(PackInspector.ReadScript(root, script) is { Kind: EntryKind.Script, BatchSettingsResolved: false },
            "An escaping settings path was accepted.");
        Console.WriteLine("Batch settings files, script-relative paths, expansions and executable-script fallback verified.");
    }

    static void Check(bool condition, string message)
    {
        if (!condition) throw new InvalidOperationException(message);
    }
}
