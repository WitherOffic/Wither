using System.Formats.Tar;
using System.IO;
using System.IO.Compression;
using System.Text;
using WitherServerManager;

internal static class TarImportChecks
{
    internal static async Task RunAsync(Storage storage)
    {
        var folder = Directory.CreateDirectory(Path.Combine(storage.Home, "tar-" + Guid.NewGuid().ToString("N"))).FullName;
        var archive = Path.Combine(folder, "Linux Server.TAR.GZ");
        var nested = "./Сервер";
        var longName = new string('д', 74) + ".txt";
        Write(archive, TarEntryFormat.Pax,
            new PaxTarEntry(TarEntryType.Directory, "./"),
            new PaxTarEntry(TarEntryType.Directory, nested + "/world/empty/"),
            new PaxTarEntry(TarEntryType.SymbolicLink, nested + "/unix_args.txt") { LinkName = "libraries/unix_args.txt" },
            new PaxTarEntry(TarEntryType.SymbolicLink, nested + "/start_args.txt") { LinkName = "./unix_args.txt" },
            new PaxTarEntry(TarEntryType.HardLink, nested + "/configuration-copy.properties") { LinkName = nested + "/server.properties" },
            FileEntry(nested + "/libraries/unix_args.txt", "server arguments"),
            FileEntry(nested + "/server.properties", "server-port=25575"),
            FileEntry(nested + "/world/" + longName, "long name"),
            new PaxTarEntry(TarEntryType.RegularFile, nested + "/world/empty.dat"));
        var original = File.ReadAllBytes(archive);
        TransferProgress? last = null;
        var imported = await storage.ImportAsync(archive, progress: new Sink(value => last = value));
        var root = storage.Root(imported);
        Check(imported.Name == "Linux Server" && imported.Folder == "Сервер" && ServerFiles.Port(root) == 25575 &&
            File.ReadAllText(Path.Combine(root, "unix_args.txt")) == "server arguments" &&
            File.ReadAllText(Path.Combine(root, "start_args.txt")) == "server arguments" &&
            File.ReadAllText(Path.Combine(root, "configuration-copy.properties")) == "server-port=25575" &&
            File.ReadAllText(Path.Combine(root, "world", longName)) == "long name" &&
            File.Exists(Path.Combine(root, "world", "empty.dat")) && Directory.Exists(Path.Combine(root, "world", "empty")),
            "TAR.GZ import lost the nested server, link materialization, long name or empty entries.");
        Check(!File.GetAttributes(Path.Combine(root, "unix_args.txt")).HasFlag(FileAttributes.ReparsePoint) &&
            last is { Percent: 100, Files: 7, TotalFiles: 7 } && last.Bytes == last.TotalBytes &&
            original.SequenceEqual(File.ReadAllBytes(archive)), "Import retained a link, changed the archive or misreported completion.");

        var gnu = Path.Combine(folder, "plain.tar");
        Write(gnu, TarEntryFormat.Gnu,
            new GnuTarEntry(TarEntryType.RegularFile, "./" + longName) { DataStream = Payload("gnu") });
        var plain = await storage.ImportAsync(gnu);
        Check(File.ReadAllText(Path.Combine(storage.Root(plain), longName)) == "gnu", "The GNU long-name record did not import.");

        var cancelledPath = Path.Combine(folder, "cancel.tgz");
        Write(cancelledPath, TarEntryFormat.Pax, new PaxTarEntry(TarEntryType.RegularFile, "data") { DataStream = new MemoryStream(new byte[1024 * 1024]) });
        using (var cancelled = new CancellationTokenSource())
        {
            var before = storage.Servers.Count;
            try
            {
                await storage.ImportAsync(cancelledPath, ct: cancelled.Token,
                    progress: new Sink(value => { if (value.TotalBytes < 0 && value.Bytes > 0) cancelled.Cancel(); }));
                throw new InvalidOperationException("TAR cancellation committed the import.");
            }
            catch (OperationCanceledException) when (cancelled.IsCancellationRequested) { }
            CheckClean(storage, before);
        }

        await Reject("escape", FileEntry("../outside.txt", "escaped"));
        await Reject("duplicate", FileEntry("filename", "first"), FileEntry("FileName", "second"));
        await Reject("outside-link", new PaxTarEntry(TarEntryType.SymbolicLink, "link") { LinkName = "../outside.txt" });
        await Reject("directory-link", new PaxTarEntry(TarEntryType.Directory, "internal"), new PaxTarEntry(TarEntryType.SymbolicLink, "link") { LinkName = "internal" });
        await Reject("loop", new PaxTarEntry(TarEntryType.SymbolicLink, "first") { LinkName = "second" },
            new PaxTarEntry(TarEntryType.SymbolicLink, "second") { LinkName = "first" });
        await Reject("special-file", new PaxTarEntry(TarEntryType.Fifo, "pipe"));
        Check(!File.Exists(Path.Combine(storage.Data, "cache", "outside.txt")), "An archive entry escaped staging.");

        var broken = Path.Combine(folder, "crc.tgz");
        var damaged = original.ToArray();
        damaged[^8] ^= 0x01;
        File.WriteAllBytes(broken, damaged);
        await CannotImport(broken);
        File.WriteAllBytes(broken, original[..^6]);
        await CannotImport(broken);

        var header = File.ReadAllBytes(gnu);
        header[55] ^= 0x01;
        var badHeader = Path.Combine(folder, "header.tar");
        File.WriteAllBytes(badHeader, header);
        await CannotImport(badHeader);
        var raw = File.ReadAllBytes(gnu);
        Check(raw[156] == (byte)'L', "Expected a GNU metadata header for the allocation test.");
        Encoding.ASCII.GetBytes("00100000000\0").CopyTo(raw, 124);
        Array.Fill(raw, (byte)' ', 148, 8);
        int checksum = raw.Take(512).Sum(value => (int)value);
        Encoding.ASCII.GetBytes(Convert.ToString(checksum, 8).PadLeft(6, '0') + "\0 ").CopyTo(raw, 148);
        File.WriteAllBytes(badHeader, raw);
        await CannotImport(badHeader);
        Console.WriteLine("TAR, TAR.GZ and TGZ import verified with GNU and PAX paths, link containment, checksums, truncation and cancellation.");

        async Task Reject(string name, params TarEntry[] contents)
        {
            var path = Path.Combine(folder, name + ".tgz");
            Write(path, TarEntryFormat.Pax, contents);
            await CannotImport(path);
        }

        async Task CannotImport(string path)
        {
            int count = storage.Servers.Count;
            try
            {
                await storage.ImportAsync(path);
                throw new InvalidOperationException($"Invalid TAR imported: {path}");
            }
            catch (Exception ex) when (ex is IOException or InvalidDataException) { }
            CheckClean(storage, count);
        }
    }

    internal static void MakeArchive(string source, string path)
    {
        using var output = File.Create(path);
        using var zip = new GZipStream(output, CompressionLevel.Fastest);
        TarFile.CreateFromDirectory(source, zip, includeBaseDirectory: false);
    }

    static void Write(string path, TarEntryFormat format, params TarEntry[] entries)
    {
        using var file = File.Create(path);
        using var compressed = path.EndsWith(".tar", StringComparison.OrdinalIgnoreCase) ? null
            : new GZipStream(file, CompressionLevel.Fastest, leaveOpen: true);
        using var writer = new TarWriter(compressed is null ? file : compressed, format, leaveOpen: true);
        foreach (var entry in entries)
            using (entry.DataStream) writer.WriteEntry(entry);
    }

    static PaxTarEntry FileEntry(string name, string contents) => new(TarEntryType.RegularFile, name) { DataStream = Payload(contents) };
    static MemoryStream Payload(string contents) => new(Encoding.UTF8.GetBytes(contents));

    static void CheckClean(Storage storage, int before) => Check(storage.Servers.Count == before &&
        !Directory.EnumerateDirectories(Path.Combine(storage.Data, "cache"), "import-*").Any() &&
        !Directory.EnumerateFiles(Path.Combine(storage.Data, "config", "imports")).Any(),
        "Rejected TAR left temporary data or registered a server.");

    static void Check(bool valid, string failure)
    {
        if (!valid) throw new InvalidOperationException(failure);
    }

    sealed class Sink(Action<TransferProgress> observe) : IProgress<TransferProgress>
    {
        public void Report(TransferProgress value) => observe(value);
    }
}
