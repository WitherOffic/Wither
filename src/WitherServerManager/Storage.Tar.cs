using System.Formats.Tar;
using System.IO;
using System.IO.Compression;

namespace WitherServerManager;

public sealed partial class Storage
{
    internal static string? TarSuffix(string path)
    {
        foreach (var suffix in new[] { ".tar.gz", ".tgz", ".tar" })
            if (path.EndsWith(suffix, StringComparison.OrdinalIgnoreCase)) return suffix;
        return null;
    }

    static void ExtractTar(string source, string target, string suffix, CancellationToken ct, IProgress<TransferProgress>? progress)
    {
        using var archive = File.OpenRead(source);
        using var gzip = suffix == ".tar" ? null : new GZipStream(archive, CompressionMode.Decompress, leaveOpen: true);
        using var stream = new TarHeaderStream(gzip is null ? archive : gzip, ct);
        using var tar = new TarReader(stream, leaveOpen: true);
        var entries = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var files = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var links = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        var transfer = new TransferMeter(progress, -1, -1);
        var buffer = new byte[131072];
        long bytes = 0;
        Directory.CreateDirectory(target);
        while (tar.GetNextEntry(copyData: false) is { } entry)
        {
            ct.ThrowIfCancellationRequested();
            if (entry.EntryType == TarEntryType.GlobalExtendedAttributes) continue;
            var name = StripTarRoot(entry.Name);
            if (entry.EntryType == TarEntryType.Directory && name == ".") continue;
            if (entry is PaxTarEntry pax && pax.ExtendedAttributes.Keys.Any(key => key.StartsWith("GNU.sparse.", StringComparison.Ordinal)))
                throw new InvalidDataException($"Неподдерживаемая разреженная запись TAR: {name}.");
            var path = Within(target, name);
            if (entries.Count >= MaxArchiveEntries) throw new IOException("В архиве слишком много файлов.");
            if (!entries.Add(path)) throw new IOException($"Повторяющийся путь в архиве: {name}");
            switch (entry.EntryType)
            {
                case TarEntryType.Directory:
                    Directory.CreateDirectory(path);
                    break;
                case TarEntryType.RegularFile:
                case TarEntryType.V7RegularFile:
                case TarEntryType.ContiguousFile:
                    var length = entry.Length;
                    stream.SetFileSize(length);
                    WriteFile(path, entry.DataStream ?? Stream.Null, length);
                    File.SetLastWriteTimeUtc(path, entry.ModificationTime.UtcDateTime);
                    files.Add(path);
                    break;
                case TarEntryType.SymbolicLink:
                case TarEntryType.HardLink:
                    var reference = entry.LinkName;
                    if (reference.Length == 0 || Path.IsPathRooted(reference))
                        throw new IOException($"Ссылка в TAR ведёт за пределы сборки: {name}");
                    var origin = entry.EntryType == TarEntryType.SymbolicLink ? Path.GetDirectoryName(path)! : Path.GetFullPath(target);
                    var relative = Path.GetRelativePath(target, Path.GetFullPath(reference, origin));
                    links.Add(path, Within(target, relative));
                    break;
                default:
                    throw new IOException($"Неподдерживаемый тип записи TAR: {name}.");
            }
        }
        stream.ReadEnd(buffer);
        foreach (var (path, link) in links)
        {
            var reference = link;
            int depth = 0;
            while (links.TryGetValue(reference, out var next))
            {
                if (++depth > 64) throw new IOException($"Цепочка ссылок TAR слишком длинная или зациклена: {Path.GetRelativePath(target, path)}.");
                reference = next;
            }
            if (!files.Contains(reference)) throw new IOException($"Ссылка «{Path.GetRelativePath(target, path)}» должна вести к файлу внутри архива.");
            using var input = File.OpenRead(reference);
            WriteFile(path, input, input.Length);
            File.SetLastWriteTimeUtc(path, File.GetLastWriteTimeUtc(reference));
        }
        transfer.Report(force: true, complete: true);

        void WriteFile(string path, Stream input, long length)
        {
            ct.ThrowIfCancellationRequested();
            if (length < 0 || length > MaxArchiveBytes - bytes) throw new IOException("Распакованный архив превышает 512 ГиБ.");
            bytes += length;
            RequireSpace(target, length + 64L * 1048576);
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            using var output = new FileStream(path, FileMode.CreateNew);
            TransferFile(input, output, buffer, length, null, Path.GetRelativePath(target, path), transfer, ct);
            transfer.FileComplete();
        }
    }

    static string StripTarRoot(string name)
    {
        var entry = name.AsSpan();
        while (entry.StartsWith("./", StringComparison.Ordinal)) entry = entry[2..];
        return entry.IsEmpty ? "." : entry.Length == name.Length ? name : entry.ToString();
    }

    // Validate raw headers before TarReader can allocate memory for PAX or GNU metadata.
    sealed class TarHeaderStream(Stream source, CancellationToken ct) : Stream
    {
        const int Block = 512;
        readonly byte[] header = new byte[Block];
        int offset = Block, headers;
        long remaining, metadata;
        bool end;

        public override int Read(Span<byte> buffer)
        {
            ct.ThrowIfCancellationRequested();
            if (buffer.IsEmpty) return 0;
            if (offset == Block)
            {
                if (remaining > 0)
                {
                    int read = source.Read(buffer[..(int)Math.Min(buffer.Length, remaining)]);
                    if (read == 0) throw new EndOfStreamException("Данные записи TAR обрезаны.");
                    remaining -= read;
                    return read;
                }
                if (end) return 0;
                ReadHeader();
                offset = 0;
            }
            int count = Math.Min(buffer.Length, Block - offset);
            header.AsSpan(offset, count).CopyTo(buffer);
            offset += count;
            return count;
        }

        void ReadHeader()
        {
            source.ReadExactly(header);
            if (header.AsSpan().IndexOfAnyExcept((byte)0) < 0) { end = true; return; }
            if (++headers > MaxArchiveEntries * 3) throw new IOException("В TAR слишком много заголовков.");
            const int checksumOffset = 148, checksumLength = 8;
            int sum = 0;
            for (int index = 0; index < Block; index++)
                sum += index >= checksumOffset && index < checksumOffset + checksumLength ? ' ' : header[index];
            if (Number(header.AsSpan(checksumOffset, checksumLength)) != sum)
                throw new InvalidDataException("Контрольная сумма заголовка TAR не совпадает.");
            long size = Number(header.AsSpan(124, 12));
            if (header[156] is (byte)'g' or (byte)'x' or (byte)'L' or (byte)'K')
            {
                metadata += size;
                if (size > 64 * 1024 || metadata > 256 * 1024 * 1024)
                    throw new InvalidDataException("Слишком большой объём метаданных TAR.");
            }
            SetFileSize(size);
        }

        public void SetFileSize(long size)
        {
            if (size < 0 || size > MaxArchiveBytes) throw new InvalidDataException("Размер записи TAR превышает 512 ГиБ.");
            remaining = (size + Block - 1) / Block * Block;
        }

        public void ReadEnd(byte[] buffer)
        {
            if (!end) throw new InvalidDataException("Отсутствует конец архива TAR.");
            source.ReadExactly(header);
            if (header.AsSpan().IndexOfAnyExcept((byte)0) >= 0) throw new InvalidDataException("Не найден второй завершающий блок TAR.");
            int padding = 0;
            while (true)
            {
                ct.ThrowIfCancellationRequested();
                int count = source.Read(buffer);
                if (count == 0) return;
                padding += count;
                if (padding > 16 * 1024 * 1024 || buffer.AsSpan(0, count).IndexOfAnyExcept((byte)0) >= 0)
                    throw new InvalidDataException("После конца TAR обнаружены дополнительные данные.");
            }
        }

        static long Number(ReadOnlySpan<byte> field)
        {
            bool binary = (field[0] & 0x80) != 0;
            long value = binary ? field[0] & 0x7f : 0;
            if (binary && value >= 0x40) throw new InvalidDataException("Отрицательный размер записи TAR.");
            int radix = binary ? 256 : 8;
            bool hasDigit = false, ended = false;
            foreach (var unit in binary ? field[1..] : field)
            {
                if (!binary && unit is (byte)' ' or 0) { ended |= hasDigit; continue; }
                int digit = binary ? unit : unit - '0';
                if (ended || digit < 0 || digit >= radix || value > (MaxArchiveBytes - digit) / radix)
                    throw new InvalidDataException("Недопустимое числовое поле TAR.");
                value = value * radix + digit;
                hasDigit = true;
            }
            return value;
        }

        public override int Read(byte[] buffer, int offset, int count) => Read(buffer.AsSpan(offset, count));
        public override bool CanRead => true;
        public override bool CanSeek => false;
        public override bool CanWrite => false;
        public override long Length => throw new NotSupportedException();
        public override long Position { get => throw new NotSupportedException(); set => throw new NotSupportedException(); }
        public override void Flush() => throw new NotSupportedException();
        public override long Seek(long offset, SeekOrigin origin) => throw new NotSupportedException();
        public override void SetLength(long value) => throw new NotSupportedException();
        public override void Write(byte[] buffer, int offset, int count) => throw new NotSupportedException();
    }
}
