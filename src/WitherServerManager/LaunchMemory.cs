using System.Diagnostics;
using System.IO;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace WitherServerManager;

internal sealed record LaunchHeap(int Min, int Max);

internal sealed record HeapRequest(int Min, int Max, int Target, int InsertAt)
{
    internal bool Managed => InsertAt >= 0;

    internal LaunchHeap Resolve(int capacity)
    {
        if (!Managed) return new(Min, Max);
        if (Min < 0 || Max < 0 || Min is > 0 and < 128 || Max is > 0 and < 128 ||
            Min > 1_048_576 || Max > 1_048_576 || Max > 0 && Min > Max)
            throw new ServerLaunchException(new(ServerIssueKind.Memory, "Память JVM: минимум 128 МиБ, Xms ≤ Xmx."));
        if (Max == 0)
        {
            var required = Math.Max(512, Min);
            if (capacity < required)
                throw new ServerLaunchException(new(ServerIssueKind.Memory,
                    $"На этот сервер доступно {capacity:N0} МиБ после учёта работающих серверов и запаса для Windows. " +
                    $"Для автоподбора нужно {required:N0} МиБ. Освободите память или укажите лимит вручную."));
        }
        var max = Max != 0 ? Max : Math.Min(capacity, Math.Max(Min, Target));
        return new(Min != 0 ? Min : Math.Min(1024, max), max);
    }
}

internal static class LaunchMemory
{
    const long MiB = 1048576;
    const int JavaOverhead = 256;

    internal static int ReadFlag(IEnumerable<string> jvm, string prefix)
    {
        var arg = jvm.LastOrDefault(x => x.StartsWith(prefix, StringComparison.OrdinalIgnoreCase));
        if (arg is null || !Regex.IsMatch(arg, @"^-[Xx]m[sx]\d+[kKmMgG]?$")) return 0;
        var value = arg[4..];
        var unit = char.ToUpperInvariant(value[^1]);
        if (!long.TryParse(char.IsDigit(unit) ? value : value[..^1], out var size)) return 0;
        var mb = unit switch { 'G' => size * 1024m, 'M' => size, 'K' => size / 1024m, _ => size / 1048576m };
        return mb is > 0 and <= int.MaxValue ? (int)mb : 0;
    }

    internal static IEnumerable<string> JvmOptions(IEnumerable<string> args)
    {
        bool skipValue = false;
        foreach (var arg in args)
        {
            if (skipValue) { skipValue = false; continue; }
            if (!arg.StartsWith('-') || IsJavaTargetOption(arg))
                yield break;
            yield return arg;
            skipValue = JvmOptionHasValue(arg);
        }
    }

    internal static bool IsJavaTargetOption(string arg) => arg is "-jar" or "-m" or "--module" or "--" ||
        arg.StartsWith("--module=", StringComparison.Ordinal);

    internal static bool JvmOptionHasValue(string arg) => arg is "-cp" or "-classpath" or "--class-path" or "-p" or "--module-path"
        or "--upgrade-module-path" or "--add-modules" or "--limit-modules" or "--add-reads" or "--add-opens" or "--add-exports"
        or "--patch-module" or "--enable-native-access" or "--source";

    internal static IEnumerable<string> ReadArgumentFile(string file) => ReadArgumentLines(File.ReadLines(file));

    internal static IEnumerable<string> ReadArgumentLines(IEnumerable<string> lines)
    {
        var token = new StringBuilder();
        char quote = '\0';
        bool started = false;
        foreach (var text in lines)
        {
            var line = quote == '\0' ? text : text.TrimStart();
            bool continued = false;
            for (int i = 0; i < line.Length; i++)
            {
                var chr = line[i];
                if (quote != '\0')
                {
                    if (chr == quote) quote = '\0';
                    else if (chr == '\\')
                    {
                        if (++i == line.Length) { continued = true; break; }
                        token.Append(line[i] switch { 'n' => '\n', 'r' => '\r', 't' => '\t', 'f' => '\f', var other => other });
                    }
                    else token.Append(chr);
                }
                else if (chr is '"' or '\'') { quote = chr; started = true; }
                else if (chr == '#') break;
                else if (char.IsWhiteSpace(chr))
                {
                    if (!started) continue;
                    yield return token.ToString();
                    token.Clear();
                    started = false;
                }
                else { token.Append(chr); started = true; }
            }
            if (continued) continue;
            quote = '\0';
            if (!started) continue;
            yield return token.ToString();
            token.Clear();
            started = false;
        }
        if (started) yield return token.ToString();
    }

    internal static int Target(string work)
    {
        var addons = new[] { "mods", "plugins" }.Sum(name =>
        {
            var folder = Storage.Within(work, name);
            return Directory.Exists(folder) ? Directory.EnumerateFiles(folder, "*.jar").Take(200).Count() : 0;
        });
        return addons switch { >= 200 => 8192, >= 80 => 6144, >= 25 => 4096, > 0 => 3072, _ => 2048 };
    }

    internal static int Capacity(long totalMiB, long availableMiB, IEnumerable<(int Max, long ResidentMiB)> active)
    {
        var reserve = Math.Min(2048, totalMiB / 4);
        var growth = active.Sum(item => Math.Max(0, (long)item.Max + JavaOverhead - item.ResidentMiB));
        return (int)Math.Clamp(availableMiB - reserve - growth - JavaOverhead, 0, int.MaxValue);
    }

    internal static int Available(Storage storage, Server server)
    {
        var installation = SessionProtocol.Installation(storage);
        var active = new List<(int Max, long ResidentMiB)>();
        foreach (var other in storage.Servers.Where(item => item.Id != server.Id))
        {
            try
            {
                var record = SessionProtocol.ReadRecord(storage, other);
                if (record is not { Exit: null, Heap.Max: > 0 } || record.Installation != installation ||
                    !SessionProtocol.IsActive(storage, other, record)) continue;
                active.Add((record.Heap.Max, ServerProcess.ResidentBytes(record.Child) / MiB));
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException) { }
        }
        var (total, available) = ServerProcess.MemoryStatus();
        return Capacity((long)(total / MiB), (long)(available / MiB), active);
    }

    internal static async Task<FileStream> LockAsync(Storage storage, CancellationToken ct)
    {
        var path = Storage.Within(storage.Data, "config/memory-start.lock");
        var waiting = Stopwatch.GetTimestamp();
        while (true)
        {
            ct.ThrowIfCancellationRequested();
            try { return new FileStream(path, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None); }
            catch (IOException ex) when ((ex.HResult & 0xffff) is 32 or 33 && Stopwatch.GetElapsedTime(waiting) < TimeSpan.FromSeconds(5))
            { await Task.Delay(75, ct); }
        }
    }

    internal static LaunchHeap? Apply(HeapRequest? request, Storage storage, Server server, ProcessStartInfo info, List<string> log)
    {
        if (request is null) return null;
        var available = Available(storage, server);
        var heap = request.Resolve(available);
        if (request.Managed)
        {
            info.ArgumentList.Insert(request.InsertAt, $"-Xms{heap.Min}M");
            info.ArgumentList.Insert(request.InsertAt + 1, $"-Xmx{heap.Max}M");
        }
        var initial = heap.Min > 0 ? $"Xms {heap.Min:N0} МиБ · " : "";
        var source = request.Managed && request.Max == 0 ? " · автоподбор" : "";
        log.Add($"[Менеджер] {initial}Xmx {heap.Max:N0} МиБ{source}.");
        if (heap.Max > available) log.Add($"[Менеджер] После учёта работающих серверов и запаса для Windows доступно {available:N0} МиБ. Памяти может не хватить.");
        return heap;
    }
}
