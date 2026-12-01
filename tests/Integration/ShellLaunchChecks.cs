using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using WitherServerManager;

internal static class ShellLaunchChecks
{
    internal static void Run(Storage storage)
    {
        var root = Directory.CreateDirectory(Path.Combine(storage.Home, "shell-launch-" + Guid.NewGuid().ToString("N"))).FullName;
        var scripts = Directory.CreateDirectory(Path.Combine(root, "launch files")).FullName;
        var world = Directory.CreateDirectory(Path.Combine(scripts, "game files")).FullName;
        using (var jar = ZipFile.Open(Path.Combine(world, "entry.jar"), ZipArchiveMode.Create))
        {
            using (var writer = new StreamWriter(jar.CreateEntry("META-INF/MANIFEST.MF").Open()))
                writer.Write("Manifest-Version: 1.0\r\nMain-Class: example.Main\r\n\r\n");
            using var entry = jar.CreateEntry("example/Main.class").Open();
            entry.Write([0xca, 0xfe, 0xba, 0xbe, 0, 0, 0, 61]);
        }
        var script = Path.Combine(scripts, "start.sh");
        File.WriteAllText(script, """
            #!/usr/bin/env bash
            # A backslash in a comment leaves the next command on its own line \
            set -eu
            cd -P -- "$(dirname -- "${BASH_SOURCE[0]}")" || exit $?
            cd './game files'
            exec -- "${JAVA_HOME}/bin/java" -Xms128M -Xmx512M \
              -jar './entry.jar' "a & b" label\ value word#literal "$@" # comment
            """);
        Check(PackInspector.ReadScript(root, script) is { Kind: EntryKind.Jar, File: "entry.jar", ClassJava: 17,
            OriginalScript: "start.sh", Jvm: ["-Xms128M", "-Xmx512M"], Arguments: ["a & b", "label value", "word#literal"] } plan &&
            plan.WorkingFolder == Path.Combine("launch files", "game files") && ServerProcess.ScriptToExecute(plan, new Server(), world) is null,
            "Shell working directory, quoted arguments, or direct Java launch were lost.");

        File.WriteAllText(script, """
            cd "$(dirname "$0")" && exec /usr/bin/java -jar "game files/entry.jar" nogui
            """);
        Check(PackInspector.ReadScript(root, script) is { Kind: EntryKind.Jar, WorkingFolder: "launch files" },
            "The inline guarded Java launcher was not recognized.");
        foreach (var line in new[] { "java -jar entry.jar && echo done", "java -jar entry.jar $EXTRA_ARGS",
            "echo prepare\njava -jar entry.jar", "java -jar entry.jar \"$(pwd)\"", "cd ../..\nexec java -jar entry.jar" })
        {
            File.WriteAllText(script, line);
            Check(PackInspector.ReadScript(root, script) is { Kind: EntryKind.Script, ScriptIsSimple: false },
                "An unsupported shell operation was treated as a direct launch.");
        }

        const string loader = "libraries/net/neoforged/neoforge/21.1.200";
        var loaderWork = Directory.CreateDirectory(Path.Combine(root, "loader server")).FullName;
        Directory.CreateDirectory(Path.Combine(loaderWork, loader));
        File.WriteAllText(Path.Combine(loaderWork, loader, "unix_args.txt"), "linux arguments");
        File.WriteAllText(Path.Combine(loaderWork, loader, "win_args.txt"), "Windows arguments");
        File.WriteAllText(Path.Combine(loaderWork, "user_jvm_args.txt"), "-Xmx1G\n");
        var forge = Path.Combine(root, "run.sh");
        File.WriteAllText(forge, $"cd 'loader server'\nexec java @user_jvm_args.txt @{loader}/unix_args.txt \"$@\"\n");
        Check(PackInspector.Inspect(root) is { Java: 21, Minecraft: "1.21.1", Loader: "NeoForge", LoaderVersion: "21.1.200",
            Entry: { Kind: EntryKind.Arguments, OriginalScript: "run.sh", WorkingFolder: "loader server" } windows } &&
            windows.File.Replace('\\', '/') == loader + "/win_args.txt" && windows.Jvm.Length == 0,
            "The Windows variant of the loader arguments or the Java version for the selected working directory was wrong.");
        CheckLinuxLoader(root, loaderWork, loader);
        Console.WriteLine("Shell working folders, exec, multiline quoting, native and converted loader arguments and unsupported syntax verified.");
    }

    static void CheckLinuxLoader(string root, string work, string loader)
    {
        File.Move(Path.Combine(work, loader, "win_args.txt"), Path.Combine(work, loader, "old-windows-args.txt"));
        const string first = "libraries/module-a.jar", second = "libraries/sample module.jar";
        File.WriteAllText(Path.Combine(work, first), "");
        File.WriteAllText(Path.Combine(work, second), "");
        string linux = Path.Combine(loader, "unix_args.txt");
        string original = Path.GetFullPath(Path.Combine(work, linux));
        var text = $"""
            --module-path "{first}:{second}"
            -DlegacyClassPath="{first}:{second}"
            --add-exports java.base/sun.security.util=cpw.mods.securejarhandler
            -DlibraryDirectory=libraries
            cpw.mods.bootstraplauncher.BootstrapLauncher
            --launchTarget forgeserver
            """;
        File.WriteAllText(original, text);
        Check(PackInspector.Inspect(root) is { Kind: PackKind.Server, Java: 21, Minecraft: "1.21.1", Loader: "NeoForge",
            Entry: { Kind: EntryKind.Arguments, OriginalScript: "run.sh", WorkingFolder: "loader server" } fallback } &&
            fallback.File.Replace('\\', '/') == linux.Replace('\\', '/'), "An archive containing only Linux loader arguments was not recognized.");
        Check(PackInspector.Inspect(work).Entry?.File.Replace('\\', '/') == linux.Replace('\\', '/') &&
            ServerProcess.ResolveEntryFile(work, loader + "/win_args.txt").File.Replace('\\', '/') == linux.Replace('\\', '/'),
            "An installed Linux loader was not detected without its script or after a saved Windows argument file went missing.");

        var info = new ProcessStartInfo("java.exe") { WorkingDirectory = work };
        info.Environment["JAVA_HOME"] = root;
        info.ArgumentList.Add("@" + original);
        string generated;
        using (JavaLaunchPaths.Prepare(info, root, original))
        {
            generated = info.ArgumentList.Single()[1..];
            var args = LaunchMemory.ReadArgumentFile(generated).ToArray();
            Check(generated != original && args[1] == $"{first};{second}" && args[2] == $"-DlegacyClassPath={first};{second}" &&
                args[4] == "java.base/sun.security.util=cpw.mods.securejarhandler", "Module paths, library paths or other arguments were incorrectly rewritten.");
        }
        Check(File.ReadAllText(original) == text && !File.Exists(generated) && !File.Exists(Path.Combine(work, loader, "win_args.txt")),
            "The Linux arguments were modified, or a generated file was left behind.");

        foreach (var invalid in new[] { $"{first}:/outside.jar", $"{first}:../outside.jar", "libraries/missing.jar", $"{first}::" })
        {
            File.WriteAllText(original, text.Replace($"{first}:{second}", invalid));
            Check(PackInspector.ReadUnixLoaderArguments(work, linux) is null, "A missing, absolute or escaping library path was accepted.");
        }
        const string modern = "libraries/net/minecraftforge/forge/26.3-66.0.1/unix_args.txt";
        Directory.CreateDirectory(Path.GetDirectoryName(Path.Combine(work, modern))!);
        File.WriteAllText(Path.Combine(work, "forge-26.3-66.0.1-shim.jar"), "");
        File.WriteAllText(Path.Combine(work, modern), "-Djava.net.preferIPv6Addresses=system -jar forge-26.3-66.0.1-shim.jar");
        Check(PackInspector.ReadUnixLoaderArguments(work, modern) is ["-Djava.net.preferIPv6Addresses=system", "-jar", "forge-26.3-66.0.1-shim.jar"],
            "The current Forge shim launch format was not recognized.");
    }

    static void Check(bool condition, string message)
    {
        if (!condition) throw new InvalidOperationException(message);
    }
}
