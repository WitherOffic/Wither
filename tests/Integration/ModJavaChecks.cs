using System.IO;
using System.IO.Compression;
using WitherServerManager;

internal static class ModJavaChecks
{
    internal static void Run(Storage storage)
    {
        var (root, work, mods) = Fixture(storage, "Fabric");
        Jar(Path.Combine(mods, "requires21.jar"), "fabric.mod.json", """
            {"schemaVersion":1,"id":"requires21","version":"1.0.0","environment":"server","depends":{"java":">=21 <23"}}
            """);
        Jar(Path.Combine(mods, "with-alternatives.jar"), "fabric.mod.json", """
            {"schemaVersion":1,"id":"alternatives","version":"1.0.0","depends":{"java":["17.x","22"]},"breaks":{"java":"23"}}
            """);
        Jar(Path.Combine(mods, "only-client.jar"), "fabric.mod.json", """
            {"schemaVersion":1,"id":"client_mod","version":"1.0.0","environment":"client","depends":{"java":">=25"}}
            """);
        Jar(Path.Combine(mods, "disabled.jar.disabled"), "fabric.mod.json", """
            {"schemaVersion":1,"id":"disabled_mod","version":"1.0.0","depends":{"java":">=26"}}
            """);
        Check(PackInspector.Inspect(root) is { Loader: "Fabric", Java: 22 } result &&
            result.JavaEvidence.Contains("with-alternatives.jar", StringComparison.Ordinal),
            "Fabric Java ranges were not intersected in the server's working folder.");
        Check(PackInspector.Inspect(root, inspectModJava: false).Java == 17, "Custom launch settings did not opt out of inference.");

        var conflict = Path.Combine(mods, "conflict.jar");
        Jar(conflict, "fabric.mod.json", """
            {"schemaVersion":1,"id":"conflict","version":"1.0.0","depends":{"java":"<21"}}
            """);
        Check(PackInspector.Inspect(root) is { Java: 17 } failed &&
            failed.Findings.Any(line => line.Contains("Не удалось подобрать Java", StringComparison.Ordinal)),
            "An impossible intersection silently picked a runtime outside the declared ranges.");
        File.Move(conflict, conflict + ".disabled");
        var config = Directory.CreateDirectory(Path.Combine(work, "config")).FullName;
        var overrides = Path.Combine(config, "fabric_loader_dependencies.json");
        File.WriteAllText(overrides, """{"version":1,"overrides":{"requires21":{"-depends":{"java":""}}}}""");
        Check(PackInspector.Inspect(root).Java == 17, "Fabric dependency overrides were bypassed.");
        File.WriteAllText(overrides, """{"version":1,"overrides":{}}""");
        Check(PackInspector.Inspect(root).Java == 22, "An empty override file blocked the active mod requirements.");

        var (quiltRoot, _, quiltMods) = Fixture(storage, "Quilt");
        Jar(Path.Combine(quiltMods, "quilt-server.jar"), "quilt.mod.json", """
            {"schema_version":1,"minecraft":{"environment":"dedicated_server"},"quilt_loader":{"id":"quilt_server","group":"test","version":"1.0.0",
            "depends":[{"id":"builtin:java","versions":{"all":[">=21",{"any":["21","23"]}]}}],"breaks":[{"id":"java","versions":"23"}]}}
            """);
        var quiltClient = Path.Combine(quiltMods, "quilt-client.jar");
        Jar(quiltClient, "quilt.mod.json", """
            {"schema_version":1,"minecraft":{"environment":"client"},"quilt_loader":{"id":"quilt_client","group":"test","version":"1.0.0",
            "depends":[{"id":"java","versions":">=26"}]}}
            """);
        Jar(Path.Combine(quiltMods, "fabric-on-quilt.jar"), "fabric.mod.json", """
            {"schemaVersion":1,"id":"fabric_on_quilt","version":"1.0.0","depends":{"java":"<=21"}}
            """);
        Check(PackInspector.Inspect(quiltRoot) is { Loader: "Quilt", Java: 21 } quilt &&
            quilt.JavaEvidence.Contains("quilt-server.jar", StringComparison.Ordinal) &&
            ServerFiles.ReadMod(quiltClient, "quilt-client.jar", true).Side == "Клиент",
            "Quilt compound requirements, Fabric compatibility or the Minecraft environment field were ignored.");

        Jar(Path.Combine(quiltMods, "conditional.jar"), "quilt.mod.json", """
            {"schema_version":1,"quilt_loader":{"id":"conditional","group":"test","version":"1.0.0",
            "depends":[{"id":"java","versions":">=25","unless":"shim"}]}}
            """);
        Check(PackInspector.Inspect(quiltRoot).Java == 17, "A conditional Java rule was applied without the loader's resolver.");
        Console.WriteLine("Fabric and Quilt Java requirements, disabled and client mods, nested working folders, conflicts and overrides verified.");
    }

    static (string Root, string Working, string Mods) Fixture(Storage storage, string loader)
    {
        var root = Path.Combine(storage.Home, "mod-java-" + Guid.NewGuid().ToString("N"));
        var work = Path.Combine(root, "Игровая папка");
        var mods = Directory.CreateDirectory(Path.Combine(work, "mods")).FullName;
        var entry = loader == "Fabric" ? "net.fabricmc.loader.impl.launch.server.FabricServerLauncher" : "org.quiltmc.loader.impl.launch.server.QuiltServerLauncher";
        using (var jar = ZipFile.Open(Path.Combine(work, "entry.jar"), ZipArchiveMode.Create))
        {
            Write(jar, "META-INF/MANIFEST.MF", $"Manifest-Version: 1.0\r\nMain-Class: {entry}\r\n\r\n");
            Write(jar, "version.json", """{"id":"1.20.1","javaVersion":17}""");
        }
        File.WriteAllText(Path.Combine(root, "run.bat"), "cd \"Игровая папка\"\r\njava -jar entry.jar nogui\r\n");
        return (root, work, mods);
    }

    static void Jar(string path, string file, string body)
    {
        using var jar = ZipFile.Open(path, ZipArchiveMode.Create);
        Write(jar, file, body);
    }

    static void Write(ZipArchive jar, string file, string body)
    {
        using var writer = new StreamWriter(jar.CreateEntry(file).Open());
        writer.Write(body);
    }

    static void Check(bool condition, string message)
    {
        if (!condition) throw new InvalidOperationException(message);
    }
}
