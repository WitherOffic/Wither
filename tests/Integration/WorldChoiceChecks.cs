using System.Buffers.Binary;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Text;
using WitherServerManager;

internal static class WorldChoiceChecks
{
    const string WorldFolder = "Выбранный мир";
    const string OlderJar = "Сервер-старый.jar";
    const string NewerJar = "Сервер-новый.jar";
    const int OlderData = 3465;
    const int NewerData = 4786;

    internal static async Task RunAsync(Storage storage)
    {
        var root = Directory.CreateDirectory(Path.Combine(storage.Home, "world-choice")).FullName;
        var world = WriteWorld(root, WorldFolder, OlderData);
        WriteWorld(root, "world", NewerData);
        ServerFiles.Set(root, "level-name", WorldFolder);
        LaunchMetadataChecks.WriteVersionedJar(Path.Combine(root, OlderJar), "net.minecraft.bundler.Main", "1.20.1", 17, dataVersion: OlderData);
        LaunchMetadataChecks.WriteVersionedJar(Path.Combine(root, NewerJar), "net.minecraft.bundler.Main", "26.1", 25, dataVersion: NewerData);
        var archive = Path.Combine(storage.Home, "server-choice.zip");
        ZipFile.CreateFromDirectory(root, archive, CompressionLevel.Fastest, includeBaseDirectory: true);
        var importedServer = await storage.ImportAsync(archive);
        var imported = storage.Root(importedServer);
        var selected = PackInspector.Inspect(imported);
        Check(selected is { Loader: "Vanilla", Minecraft: "1.20.1", Java: 17, Entry.File: OlderJar, JarChoices.Length: 0 } &&
            selected.Findings.Any(line => line.Contains("по версии сохранённого мира", StringComparison.Ordinal)),
            "The import ignored the world specified in server.properties.");
        Check(File.ReadAllBytes(world).SequenceEqual(File.ReadAllBytes(Path.Combine(imported, WorldFolder, "level.dat"))),
            "World version detection changed the world file.");

        var alias = $".wither-java-{Guid.NewGuid():N}.jar";
        File.Copy(Path.Combine(imported, OlderJar), Path.Combine(imported, alias));
        Check(PackInspector.Inspect(imported) is { Entry.File: OlderJar, JarChoices.Length: 0 },
            "A leftover launch alias affected JAR selection.");
        using (var backup = ZipFile.OpenRead(ServerFiles.Backup(storage, importedServer)))
            Check(backup.Entries.All(entry => entry.Name != alias) && backup.Entries.Any(entry => entry.Name == OlderJar),
                "A temporary launch alias was captured as a server file.");

        ServerFiles.Set(root, "level-name", "world");
        Check(PackInspector.Inspect(root) is { Entry.File: NewerJar, Java: 25, JarChoices.Length: 0 },
            "The same JAR was selected for a newer saved world.");
        ServerFiles.Set(root, "level-name", WorldFolder);

        var alternate = Path.Combine(root, "alternate.jar");
        LaunchMetadataChecks.WriteVersionedJar(alternate, "net.minecraft.bundler.Main", "1.20.1", 17, dataVersion: OlderData);
        Check(PackInspector.Inspect(root) is { Entry: null, JarChoices.Length: 3 }, "More than one matching JAR was accepted automatically.");
        File.Delete(alternate);
        LaunchMetadataChecks.WriteVersionedJar(alternate, "io.papermc.paperclip.Main", "26.1", 25, dataVersion: NewerData);
        Check(PackInspector.Inspect(root) is { Entry: null, JarChoices.Length: 3 }, "The world version was used to guess the loader.");
        File.Delete(alternate);
        var manual = ServerProcess.ResolveEntryFile(root, NewerJar);
        Check(PackInspector.Inspect(root, inspectModJava: true, configuredEntry: manual) is { Entry.File: NewerJar, Java: 25 },
            "The saved world overrode an explicit launch choice.");
        File.WriteAllText(world, "Corrupt world file");
        Check(PackInspector.Inspect(root) is { Entry: null, JarChoices.Length: 2 }, "Damaged world metadata caused a guessed launch.");
        ServerFiles.Set(root, "level-name", "../world-outside");
        WriteWorld(storage.Home, "world-outside", OlderData);
        Check(PackInspector.Inspect(root) is { Entry: null, JarChoices.Length: 2 }, "World data was read outside the pack.");
        Console.WriteLine("World-based JAR selection used the configured saved world and respected ambiguous jars, explicit choices and invalid world data.");
    }

    internal static async Task<ProcessStartInfo> PrepareLiveAsync(Storage storage, string older, string newer, string executable, string? savedWorld)
    {
        var root = Directory.CreateDirectory(Path.Combine(storage.Home, "Выбор ядра")).FullName;
        File.Copy(older, Path.Combine(root, OlderJar));
        File.Copy(newer, Path.Combine(root, NewerJar));
        var world = WriteWorld(root, WorldFolder, OlderData);
        if (savedWorld is not null) File.Copy(savedWorld, world, overwrite: true);
        ServerFiles.Set(root, "level-name", WorldFolder);
        var archive = Path.Combine(storage.Home, "world-choice-live.zip");
        ZipFile.CreateFromDirectory(root, archive, CompressionLevel.NoCompression, includeBaseDirectory: true);
        var imported = storage.Root(await storage.ImportAsync(archive));
        var pack = PackInspector.Inspect(imported);
        Check(pack is { Minecraft: "1.20.1", Java: 17, Entry.File: OlderJar, JarChoices.Length: 0 },
            "The real Vanilla server JARs did not match the saved world.");
        Check(await JavaManager.TestAsync(executable, pack.Java, default, storage.Home), "The probe runtime does not match the selected JAR.");
        var start = JavaManager.ProcessInfo(executable, imported);
        foreach (var option in new[] { "-Xms128M", "-Xmx512M", "-jar", Storage.Within(imported, pack.Entry!.File), "nogui" })
            start.ArgumentList.Add(option);
        return start;
    }

    internal static string WriteWorld(string root, string world, int dataVersion)
    {
        var folder = Directory.CreateDirectory(Path.Combine(root, world)).FullName;
        var file = Path.Combine(folder, "level.dat");
        using var nbt = new GZipStream(File.Create(file), CompressionLevel.Fastest);
        Tag(10, "");
        Tag(10, "Data");
        Tag(9, "SomeHistory");
        nbt.WriteByte(10);
        Integer(1);
        Tag(3, "DataVersion");
        Integer(NewerData);
        nbt.WriteByte(0);
        Tag(3, "DataVersion");
        Integer(dataVersion);
        nbt.WriteByte(0);
        nbt.WriteByte(0);
        return file;

        void Tag(byte tag, string name)
        {
            nbt.WriteByte(tag);
            var bytes = Encoding.ASCII.GetBytes(name);
            Span<byte> length = stackalloc byte[2];
            BinaryPrimitives.WriteUInt16BigEndian(length, (ushort)bytes.Length);
            nbt.Write(length);
            nbt.Write(bytes);
        }

        void Integer(int value)
        {
            Span<byte> bytes = stackalloc byte[4];
            BinaryPrimitives.WriteInt32BigEndian(bytes, value);
            nbt.Write(bytes);
        }
    }

    static void Check(bool valid, string message)
    {
        if (!valid) throw new InvalidOperationException(message);
    }
}
