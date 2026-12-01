using System.IO;
using System.IO.Compression;
using WitherServerManager;

internal static class PowerShellLaunchChecks
{
    internal static void Run(Storage storage)
    {
        var archive = Directory.CreateDirectory(Path.Combine(storage.Home, "powershell-launch-" + Guid.NewGuid().ToString("N"))).FullName;
        var root = Directory.CreateDirectory(Path.Combine(archive, "Сборка сервера")).FullName;
        var work = Directory.CreateDirectory(Path.Combine(root, "Папка мира")).FullName;
        var libraries = Directory.CreateDirectory(Path.Combine(work, "Библиотеки")).FullName;
        var jar = Path.Combine(work, "server.jar");
        using (var zip = ZipFile.Open(jar, ZipArchiveMode.Create))
        {
            using (var writer = new StreamWriter(zip.CreateEntry("META-INF/MANIFEST.MF").Open()))
                writer.Write("Manifest-Version: 1.0\r\nMain-Class: example.Main\r\n\r\n");
            using var entry = zip.CreateEntry("example/Main.class").Open();
            entry.Write([0xca, 0xfe, 0xba, 0xbe, 0, 0, 0, 52]);
        }
        File.Copy(jar, Path.Combine(libraries, "entry.jar"));
        File.WriteAllText(Path.Combine(work, "server.properties"), "server-port=25565\n");
        File.WriteAllText(Path.Combine(work, "eula.txt"), "eula=false\n");
        Directory.CreateDirectory(Path.Combine(work, "mods"));
        var script = Path.Combine(root, "Start.PS1");
        File.WriteAllText(script, """
            # A quoted hash and ampersand in the game argument are literal.
            Set-Location -LiteralPath $PSScriptRoot
            cd './Папка мира';
            & "${env:JAVA_HOME}\bin\java.exe" -Xmx512M -jar './server.jar' 'a # b & c' 'it''s ready' @args
            exit $LASTEXITCODE
            """, System.Text.Encoding.Unicode);
        var info = PackInspector.Inspect(root);
        Check(PackInspector.FindRoot(archive) == root &&
            info is { Java: 8, Kind: PackKind.Server, Entry: { Kind: EntryKind.Jar, File: "server.jar", OriginalScript: "Start.PS1",
                WorkingFolder: "Папка мира", Jvm: ["-Xmx512M"], Arguments: ["a # b & c", "it's ready"] } plan } &&
            ServerProcess.ScriptToExecute(plan, new Server(), work) is null,
            "The working folder hid the launcher, or the PowerShell arguments were lost.");

        File.WriteAllText(script, """
            java -jar "$PSScriptRoot\Папка мира\server.jar" nogui
            """);
        Check(PackInspector.ReadScript(root, script) is { Kind: EntryKind.Jar, WorkingFolder: "." } rooted &&
            rooted.File == Path.Combine("Папка мира", "server.jar"), "The explicit script-relative JAR path was not resolved.");

        File.WriteAllText(script, """
            Set-Location "$PSScriptRoot\Папка мира"
            & java -cp "Библиотеки/*;server.jar" example.Main nogui;
            """);
        Check(PackInspector.ReadScript(root, script) is { Kind: EntryKind.ClassPath, ClassJava: 8, File: "example.Main" } classPath &&
            classPath.ClassPath.Split(Path.PathSeparator).SequenceEqual(new[] { Path.Combine("Библиотеки", "*"), "server.jar" }),
            "The native Windows class path was not split into its two entries.");

        foreach (var unsupported in new[]
        {
            "Set-Content created.txt test\njava -jar 'Папка мира/server.jar'",
            "if ($run) { java -jar 'Папка мира/server.jar' }",
            "java -jar 'Папка мира/server.jar' | Out-File log.txt",
            "java -jar 'Папка мира/server.jar' $extra",
            "java @launch.args",
            "java -jar '$PSScriptRoot/Папка мира/server.jar'",
            "cd ..\njava -jar 'Сборка сервера/Папка мира/server.jar'",
            "java -jar 'Папка мира/server.jar'\nWrite-Output done"
        })
        {
            File.WriteAllText(script, unsupported);
            Check(PackInspector.ReadScript(root, script) is { Kind: EntryKind.Script, ScriptIsSimple: false } &&
                PackInspector.Inspect(root) is { Entry: null, Kind: PackKind.Incomplete } &&
                !File.Exists(Path.Combine(root, "created.txt")),
                "A dynamic, quoted-variable or out-of-pack command was treated as an executable PowerShell launcher.");
        }
        Console.WriteLine("PowerShell wrapper root, UTF-16 script, literal arguments, script-relative paths and conservative fallback verified.");
    }

    static void Check(bool condition, string message)
    {
        if (!condition) throw new InvalidOperationException(message);
    }
}
