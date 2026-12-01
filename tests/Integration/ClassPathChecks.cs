using System.IO;
using System.IO.Compression;
using WitherServerManager;

internal static class ClassPathChecks
{
    internal static void Run(Storage storage)
    {
        var root = Directory.CreateDirectory(Path.Combine(storage.Home, "classpath-" + Guid.NewGuid().ToString("N"))).FullName;
        var libraries = Directory.CreateDirectory(Path.Combine(root, "library set")).FullName;
        using (var jar = ZipFile.Open(Path.Combine(libraries, "primary.jar"), ZipArchiveMode.Create))
        {
            WriteClass(jar.CreateEntry("fixture/Server.class").Open(), 61);
            WriteClass(jar.CreateEntry("fixture/Unrelated.class").Open(), 69);
        }
        var classes = Directory.CreateDirectory(Path.Combine(root, "classes", "fixture")).FullName;
        WriteClass(File.Create(Path.Combine(classes, "Server.class")), 65);

        var shell = Path.Combine(root, "start.sh");
        File.WriteAllText(shell, "#!/bin/sh\njava --add-opens java.base/java.lang=ALL-UNNAMED --class-path='library set/*:classes' fixture.Server nogui \"$@\"\n");
        var info = PackInspector.Inspect(root);
        Check(info is { Kind: PackKind.Server, Java: 17, Entry: { Kind: EntryKind.ClassPath, File: "fixture.Server", ScriptIsSimple: true } } &&
            info.Entry.ClassPath == Path.Combine("library set", "*") + Path.PathSeparator + "classes" &&
            info.Entry.Jvm.SequenceEqual(new[] { "--add-opens", "java.base/java.lang=ALL-UNNAMED" }) &&
            info.Entry.Arguments.SequenceEqual(new[] { "nogui" }), "The first classpath class, shell quoting, or JVM option value was lost.");

        var batch = Path.Combine(root, "run.cmd");
        File.WriteAllText(batch, "java -cp \"classes;library set\\primary.jar\" -Xms128M fixture.Server -jar server-argument %*\n");
        Check(PackInspector.Inspect(root) is { Java: 21, Entry: { Kind: EntryKind.ClassPath } entry } &&
            entry.Arguments.SequenceEqual(new[] { "-jar", "server-argument" }) &&
            PackInspector.ClassPathArgument(entry, root, root) == Path.Combine(root, "classes") + Path.PathSeparator +
                Path.Combine(libraries, "primary.jar"), "Windows classpath order or application arguments were changed.");

        File.WriteAllText(batch, "java -cp \"classes;..\\outside.jar\" fixture.Server\n");
        Check(PackInspector.ReadScript(root, batch) is { Kind: EntryKind.Script, ScriptIsSimple: false },
            "A classpath that leaves the imported folder was accepted for direct launch.");
        File.WriteAllText(shell, "java -cp classes fixture.Server; echo finished\n");
        Check(PackInspector.ReadScript(root, shell)?.ScriptIsSimple != true, "A compound shell command was treated as a single Java launch.");
        File.WriteAllText(batch, "java -cp \"library set\\primary.jar\" fixture.Missing\n");
        Check(PackInspector.ReadScript(root, batch) is { Kind: EntryKind.Script }, "An unrelated Java class supplied a runtime version.");
        Console.WriteLine("Class path ordering, Java 17 and 21 headers, shell quoting and script fallback verified.");
    }

    static void WriteClass(Stream stream, byte major)
    {
        using (stream) stream.Write([0xca, 0xfe, 0xba, 0xbe, 0, 0, 0, major]);
    }

    static void Check(bool condition, string message)
    {
        if (!condition) throw new InvalidOperationException(message);
    }
}
