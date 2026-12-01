using System.Globalization;
using System.IO;
using System.Text;

namespace WitherServerManager;

internal sealed class JavaProperties
{
    const int MaxSize = 1024 * 1024;
    static readonly UTF8Encoding Utf8 = new(false, true);
    readonly byte[]? original;
    readonly Encoding encoding;
    readonly string newline;
    readonly List<Line> lines = [];
    readonly Dictionary<string, int> entries = new(StringComparer.Ordinal);

    sealed record Line(string Text, string End, string? Key, string? Value, bool Continued);

    JavaProperties(byte[]? original)
    {
        this.original = original;
        var bytes = original.AsSpan();
        var bom = bytes.StartsWith(Encoding.UTF8.Preamble);
        if (bom) bytes = bytes[Encoding.UTF8.Preamble.Length..];
        string text;
        try
        {
            text = Utf8.GetString(bytes);
            encoding = bom ? Encoding.UTF8 : Utf8;
        }
        catch (DecoderFallbackException)
        {
            text = Encoding.Latin1.GetString(original ?? []);
            encoding = Encoding.Latin1;
        }

        newline = Environment.NewLine;
        var physical = new StringBuilder();
        var logical = new StringBuilder();
        var continued = false;
        for (var start = 0; start < text.Length;)
        {
            var end = start;
            while (end < text.Length && text[end] is not ('\r' or '\n')) end++;
            var next = end;
            if (next < text.Length && text[next++] == '\r' && next < text.Length && text[next] == '\n') next++;
            var lineEnd = text[end..next];
            if (start == 0 && lineEnd.Length != 0) newline = lineEnd;
            var part = text[start..end].TrimStart(' ', '\t', '\f');
            physical.Append(text, start, end - start);
            logical.Append(part);
            var comment = !continued && (part.Length == 0 || part[0] is '#' or '!');
            var slash = part.Length;
            while (slash > 0 && part[slash - 1] == '\\') slash--;
            continued = !comment && (part.Length - slash) % 2 != 0;
            if (continued) logical.Length--;
            if (continued && next < text.Length)
                physical.Append(lineEnd);
            else
            {
                var (key, value) = comment ? (null, null) : Parse(logical.ToString());
                if (key is not null) entries[key] = lines.Count;
                lines.Add(new(physical.ToString(), lineEnd, key, value, continued));
                physical.Clear();
                logical.Clear();
                continued = false;
            }
            start = next;
        }
    }

    internal static JavaProperties Read(string path) => new(ReadBytes(path));
    internal static JavaProperties ParseText(string text) => new(Utf8.GetBytes(text));
    internal string? Get(string key) => entries.TryGetValue(key, out var index) ? lines[index].Value : null;
    internal string Get(string key, string fallback) => Get(key) ?? fallback;

    static byte[]? ReadBytes(string path)
    {
        try
        {
            using var stream = File.OpenRead(path);
            if (stream.Length > MaxSize) throw new InvalidDataException("Файл свойств больше 1 МиБ.");
            var bytes = new byte[(int)stream.Length];
            stream.ReadExactly(bytes);
            return bytes;
        }
        catch (Exception ex) when (ex is FileNotFoundException or DirectoryNotFoundException) { return null; }
    }

    internal bool Matches(string path)
    {
        var current = ReadBytes(path);
        if (original is null || current is null) return original == current;
        return original.AsSpan().SequenceEqual(current);
    }

    internal void Write(string path, IReadOnlyDictionary<string, string> changes)
    {
        var text = new StringBuilder();
        for (var index = 0; index < lines.Count; index++)
        {
            var line = lines[index];
            if (line.Key is { } key && entries[key] == index && changes.TryGetValue(key, out var value))
                text.Append(Escape(key)).Append('=').Append(Escape(value));
            else
                text.Append(line.Text);
            text.Append(line.End);
        }
        var finalContinuation = lines.LastOrDefault() is { Continued: true, Key: var finalKey } &&
            (finalKey is null || !changes.ContainsKey(finalKey));
        foreach (var (key, value) in changes)
        {
            if (entries.ContainsKey(key)) continue;
            if (text.Length > 0 && text[^1] is not ('\r' or '\n')) text.Append(newline);
            // A final continued line must end before appending a new property.
            if (finalContinuation) text.Append(newline);
            finalContinuation = false;
            text.Append(Escape(key)).Append('=').Append(Escape(value)).Append(newline);
        }
        var content = text.ToString();
        if (encoding.GetByteCount(content) + encoding.Preamble.Length > MaxSize)
            throw new InvalidDataException("После изменений файл свойств превысит 1 МиБ.");
        Storage.ReplaceText(path, content, encoding);
    }

    static (string Key, string Value) Parse(string line)
    {
        var end = 0;
        while (end < line.Length && line[end] is not (' ' or '\t' or '\f' or ':' or '='))
            end += line[end] == '\\' && end + 1 < line.Length ? 2 : 1;
        var start = end;
        while (start < line.Length && IsWhite(line[start])) start++;
        if (start < line.Length && line[start] is ':' or '=') start++;
        while (start < line.Length && IsWhite(line[start])) start++;
        return (Unescape(line.AsSpan(0, end)), Unescape(line.AsSpan(start)));
    }

    static bool IsWhite(char character) => character is ' ' or '\t' or '\f';

    static string Unescape(ReadOnlySpan<char> value)
    {
        var output = new StringBuilder(value.Length);
        for (var i = 0; i < value.Length; i++)
        {
            var character = value[i];
            if (character != '\\' || i == value.Length - 1) { output.Append(character); continue; }
            character = value[++i];
            if (character == 'u')
            {
                if (i + 4 < value.Length && ushort.TryParse(value.Slice(i + 1, 4), NumberStyles.AllowHexSpecifier,
                    CultureInfo.InvariantCulture, out var code))
                {
                    output.Append((char)code);
                    i += 4;
                }
                else output.Append(@"\u");
                continue;
            }
            output.Append(character switch { 't' => '\t', 'n' => '\n', 'r' => '\r', 'f' => '\f', _ => character });
        }
        return output.ToString();
    }

    static string Escape(string value)
    {
        var output = new StringBuilder(value.Length);
        foreach (var character in value)
        {
            if (character is ' ' or '\\' or '=' or ':' or '#' or '!') output.Append('\\').Append(character);
            else if (character is < ' ' or > '~') output.Append("\\u").Append(((int)character).ToString("X4", CultureInfo.InvariantCulture));
            else output.Append(character);
        }
        return output.ToString();
    }
}
