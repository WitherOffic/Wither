using System.Buffers.Binary;
using System.IO;
using System.IO.Compression;

namespace WitherServerManager;

internal static class WorldDataVersion
{
    const int MaxBytes = 16 * 1024 * 1024;

    internal static int? Read(string root)
    {
        try
        {
            var world = JavaProperties.Read(Storage.Within(root, "server.properties")).Get("level-name", "world");
            if (string.IsNullOrWhiteSpace(world)) return null;
            var file = new FileInfo(Storage.Within(root, Path.Combine(world, "level.dat")));
            if (!file.Exists || file.Length > MaxBytes) return null;

            using var source = new GZipStream(file.OpenRead(), CompressionMode.Decompress);
            using var data = new MemoryStream();
            var chunk = new byte[8192];
            for (int count; (count = source.Read(chunk)) > 0;)
            {
                if (data.Length + count > MaxBytes) return null;
                data.Write(chunk, 0, count);
            }
            return new NbtReader(data.GetBuffer().AsSpan(0, (int)data.Length)).ReadVersion();
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException)
        {
            return null;
        }
    }

    // NBT tag names of interest are ASCII. Other tags are skipped without decoding their contents.
    ref struct NbtReader(ReadOnlySpan<byte> data)
    {
        ReadOnlySpan<byte> remaining = data;

        internal int? ReadVersion()
        {
            if (Byte() != 10) return null;
            _ = StringBytes();
            int? version = null;
            bool seenData = false;
            for (byte tag; (tag = Byte()) != 0;)
            {
                if (!StringBytes().SequenceEqual("Data"u8)) { Skip(tag, 1); continue; }
                if (tag != 10 || seenData) return null;
                seenData = true;
                for (byte child; (child = Byte()) != 0;)
                {
                    if (!StringBytes().SequenceEqual("DataVersion"u8)) { Skip(child, 2); continue; }
                    if (child != 3 || version is not null) return null;
                    version = Integer();
                }
            }
            return version > 0 && remaining.IsEmpty ? version : null;
        }

        void Skip(byte tag, int depth)
        {
            if (depth > 64) throw new InvalidDataException();
            switch (tag)
            {
                case 1: _ = Take(1); break;
                case 2: _ = Take(2); break;
                case 3 or 5: _ = Take(4); break;
                case 4 or 6: _ = Take(8); break;
                case 7: SkipArray(1); break;
                case 8: _ = StringBytes(); break;
                case 9:
                    var element = Byte();
                    var count = Integer();
                    if (count < 0 || count > remaining.Length || (element is 0 or > 12 && count != 0))
                        throw new InvalidDataException();
                    for (int i = 0; i < count; i++) Skip(element, depth + 1);
                    break;
                case 10:
                    for (byte child; (child = Byte()) != 0;)
                    {
                        _ = StringBytes();
                        Skip(child, depth + 1);
                    }
                    break;
                case 11: SkipArray(4); break;
                case 12: SkipArray(8); break;
                default: throw new InvalidDataException();
            }
        }

        void SkipArray(int elementSize)
        {
            int count = Integer();
            if (count < 0 || count > remaining.Length / elementSize) throw new InvalidDataException();
            _ = Take(count * elementSize);
        }

        byte Byte() => Take(1)[0];
        int Integer() => BinaryPrimitives.ReadInt32BigEndian(Take(4));
        ReadOnlySpan<byte> StringBytes() => Take(BinaryPrimitives.ReadUInt16BigEndian(Take(2)));

        ReadOnlySpan<byte> Take(int count)
        {
            if (count > remaining.Length) throw new InvalidDataException();
            var bytes = remaining[..count];
            remaining = remaining[count..];
            return bytes;
        }
    }
}
