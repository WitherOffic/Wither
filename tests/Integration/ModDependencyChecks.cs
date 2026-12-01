using System.IO;
using System.IO.Compression;
using WitherServerManager;

internal static class ModDependencyChecks
{
    internal static void Run(Storage storage)
    {
        var reader = new ModDependencyDiagnostics();
        const string forgeRow = "Mod ID: 'library', Requested by: 'workshop', Expected range: '[2.0,3.0)', Actual version: '[MISSING]'";
        const string fabricRow = "- Mod 'Builder’s Workshop' (workshop) 1.0.0 requires version 2.0 or later of library, which is missing!";
        Check(reader.Read(forgeRow) is null && reader.Read(fabricRow) is null, "A dependency row without its loader heading was accepted.");
        reader.Read("[12:04:52] [main/INFO]: <Player> Incompatible mods found!");
        Check(reader.Read(fabricRow) is null, "Player chat activated dependency diagnostics.");
        reader.Read("[12:04:52] [main/ERROR]: Incompatible mods found!");
        Check(reader.Read("[12:04:53] [Server thread/INFO]: <Player> " + fabricRow) is null, "A chat message supplied a mod diagnosis.");
        Check(reader.Read(fabricRow) is { AffectedMod: "workshop", DependencyMod: "library" } fabric &&
            fabric.Message.Contains("2.0 или новее") && fabric.Message.Contains("отсутствует"), "Fabric lost the missing dependency or version.");
        Check(reader.Read("- Mod 'Builder’s Workshop' (workshop) 1.0.0 requires version 2.0 of mod 'Fabric API' (fabric-api), " +
            "but only the wrong versions are present: 1.3 and 1.4!") is { DependencyMod: "fabric-api" } mismatch &&
            mismatch.Message.Contains("1.3 and 1.4"), "Fabric lost the installed versions or the mod ID.");
        reader.Read("[12:04:53] [main/ERROR] [ne.mi.fm.lo.ModSorter/LOADING]: Missing or unsupported mandatory dependencies:");
        Check(reader.Read("\t" + forgeRow) is { AffectedMod: "workshop", DependencyMod: "library" } forge &&
            forge.Message.Contains("[2.0,3.0)") && forge.Message.Contains("отсутствует"), "Forge lost the Maven range or the absent dependency.");
        Check(reader.Read(forgeRow.Replace("[MISSING]", "1.2.3")) is { } wrongForge && wrongForge.Message.Contains("1.2.3"),
            "Forge lost the installed dependency version.");
        reader.Read("[main/ERROR] [ne.mi.fm.lo.ModSorter/LOADING]: Unsupported installed optional dependencies:");
        Check(reader.Read(forgeRow) is null, "An optional Forge dependency was treated as mandatory.");
        reader.Read("net.neoforged.fml.ModLoadingException: Loading errors encountered:");
        Check(reader.Read("\t- Mod §eworkshop§r requires §6library§r §o2.1 or above§r") is null, "NeoForge diagnosed an incomplete pair.");
        Check(reader.Read("\t§7Currently, §6library§r§7 is §o§nnot installed§r") is { AffectedMod: "workshop", DependencyMod: "library" } neo &&
            neo.Message.Contains("2.1 или новее") && neo.Message.Contains("отсутствует"), "NeoForge lost the version or missing dependency.");
        reader.Read("- Mod workshop requires library 2.1");
        Check(reader.Read("Currently, another is 1.0") is null && reader.Read("Currently, library is 1.0") is null,
            "Unrelated rows were paired across NeoForge issues.");
        reader.Read("- Mod workshop requires library 2.1");
        Check(reader.Read("Currently, library is 1.3.2") is { } wrongNeo && wrongNeo.Message.Contains("1.3.2"),
            "NeoForge lost the installed version.");
        reader.Read("- Mod workshop requires library 2.1");
        reader.Read("Loading warnings encountered:");
        Check(reader.Read("Currently, library is 1.0") is null, "A NeoForge warning extended a fatal report.");
        reader.Read("Incompatible mods found!");
        for (int line = 0; line < 64; line++) reader.Read("unrelated log line");
        Check(reader.Read(fabricRow) is null, "A stale Fabric report was used for a later line.");
        const string quiltRow = "Builder's Workshop requires version [2.0.0, ?) of library, which is missing!";
        Check(reader.Read(quiltRow) is null, "A Quilt line without the crash report heading was accepted.");
        reader.Read("---- Quilt Loader: Failed to load ----");
        reader.Read("-- Error 1 --");
        Check(reader.Read(quiltRow) is { AffectedMod: "Builder's Workshop", DependencyMod: "library" } quilt &&
            quilt.Message.Contains("[2.0.0, ?)") && quilt.Message.Contains("Подходящая версия"),
            "Quilt did not preserve the mod display name and required range.");
        reader.Read("-- Plugin State --");
        Check(reader.Read(quiltRow) is null, "The Quilt report parser continued after the errors section.");

        var directory = Directory.CreateDirectory(Path.Combine(storage.Home, "mod-id-" + Guid.NewGuid().ToString("N"))).FullName;
        WriteMod(Path.Combine(directory, "two.jar"), "META-INF/neoforge.mods.toml", """
            [[mods]]
            modId = "workshop"
            [[dependencies.workshop]]
            modId = "library"
            [[mods]]
            modId = 'workshop_extra'
            """);
        WriteMod(Path.Combine(directory, "legacy.jar"), "mcmod.info", """{"modList":[{"modid":"legacy"},{"modid":"legacy_second"}]}""");
        WriteMod(Path.Combine(directory, "quilt.jar"), "quilt.mod.json", """{"quilt_loader":{"id":"quilt_addon","metadata":{"name":"Test"}}}""");
        Check(ServerFiles.ReadMod(Path.Combine(directory, "two.jar"), "two.jar", true).ModIds.SequenceEqual(["workshop", "workshop_extra"]) &&
            ServerFiles.ReadMod(Path.Combine(directory, "legacy.jar"), "legacy.jar", true).ModIds.SequenceEqual(["legacy", "legacy_second"]) &&
            ServerFiles.ReadMod(Path.Combine(directory, "quilt.jar"), "quilt.jar", true).ModIds.SequenceEqual(["quilt_addon"]),
            "A mod ID was missing or mistaken for a TOML dependency ID.");
        Console.WriteLine("Fabric, Forge, NeoForge and Quilt reports preserved mod identities and required ranges.");
    }

    internal static void WriteMod(string path, string metadata, string content)
    {
        using var archive = ZipFile.Open(path, ZipArchiveMode.Create);
        using var writer = new StreamWriter(archive.CreateEntry(metadata).Open());
        writer.Write(content);
    }

    static void Check(bool condition, string message)
    {
        if (!condition) throw new InvalidOperationException(message);
    }
}
