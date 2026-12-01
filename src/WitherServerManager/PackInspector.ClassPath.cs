using System.IO;
using System.IO.Compression;
using System.Text.RegularExpressions;

namespace WitherServerManager;

public static partial class PackInspector
{
    static bool IsStartScript(string path) => Path.GetExtension(path).ToLowerInvariant() is ".bat" or ".cmd" or ".sh" or ".ps1";

    static LaunchEntry? FindPortableScriptLaunch(string root, IEnumerable<string> names)
    {
        foreach (var name in names.Where(IsStartScript).OrderBy(ScriptOrder).ThenBy(name => name, StringComparer.OrdinalIgnoreCase))
            if (PortableScriptLaunch(root, Path.Combine(root, name)) is { } plan) return plan;
        return null;
    }

    static int ScriptOrder(string name) => Array.FindIndex(Markers, x => x.Equals(name, StringComparison.OrdinalIgnoreCase)) is var index &&
        index >= 0 ? index : int.MaxValue;

    static LaunchEntry? PortableScriptLaunch(string root, string file)
    {
        if (!File.Exists(file)) return null;
        try
        {
            Storage.RejectLink(file);
            var plan = ReadScript(root, file);
            if (plan is { Kind: EntryKind.ClassPath } or { ArgumentSource: not null } or { BatchSettingsResolved: true }) return plan;
            if (plan is { ScriptIsSimple: true, WorkingFolder: not ".", Kind: EntryKind.Jar } &&
                !plan.File.EndsWith("-installer.jar", StringComparison.OrdinalIgnoreCase)) return plan;
            if (Path.GetExtension(file).ToLowerInvariant() is ".sh" or ".ps1" &&
                (plan is { Kind: EntryKind.Jar, ClassJava: > 0 } && !plan.File.EndsWith("-installer.jar", StringComparison.OrdinalIgnoreCase) ||
                    plan is { Kind: EntryKind.Arguments } && IsLoaderArgumentFile(plan.File))) return plan;
            return null;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return null; }
    }

    static bool IsClassPathOption(string arg) => arg is "-cp" or "-classpath" or "--class-path" ||
        arg.StartsWith("--class-path=", StringComparison.Ordinal);

    static bool HasScriptExpansion(string arg) => arg.Contains('%') && arg != "%*" || arg.Contains('$') && arg != "$@";

    static bool TryReadClassPathTokens(string root, string folder, string script, bool batch, string[] args, out LaunchEntry? entry,
        bool fromArgumentFile = false)
    {
        entry = null;
        if (!args.Skip(1).Any(IsClassPathOption)) return false;
        var jvm = new List<string>();
        string? classPath = null;
        for (int i = 1; i < args.Length; i++)
        {
            var arg = args[i];
            if (arg == "-jar") return false;
            if (LaunchMemory.IsJavaTargetOption(arg) || arg.StartsWith('@') || arg == "--source" ||
                arg.StartsWith("--source=", StringComparison.Ordinal)) return classPath is not null;
            if (IsClassPathOption(arg))
            {
                if (classPath is not null) return true;
                int equals = arg.IndexOf('=');
                if (equals < 0 && (i + 1 == args.Length || args[i + 1].StartsWith('-'))) return true;
                classPath = equals >= 0 ? arg[(equals + 1)..] : args[++i];
                continue;
            }
            if (arg.StartsWith('-'))
            {
                jvm.Add(arg);
                if (LaunchMemory.JvmOptionHasValue(arg))
                {
                    if (++i == args.Length) return classPath is not null;
                    jvm.Add(args[i]);
                }
                continue;
            }
            if (classPath is null) return false;
            if (!Regex.IsMatch(arg, @"\A[\p{L}_][\p{L}\p{Nd}_]*(?:\.[\p{L}_][\p{L}\p{Nd}_]*)*\z") ||
                !fromArgumentFile && (jvm.Any(HasScriptExpansion) || args.Skip(i + 1).Any(HasScriptExpansion))) return true;
            var arguments = args[(i + 1)..];
            if (!fromArgumentFile) arguments = arguments.Where(v => v != "%*" && v != "$@").ToArray();
            var work = folder == "." ? root : Storage.Within(root, folder);
            var scriptFolder = Path.GetDirectoryName(Path.GetFullPath(script))!;
            try
            {
                var (path, version) = ReadClassPath(root, work, scriptFolder, classPath, batch, arg, !fromArgumentFile);
                if (version > 0)
                    entry = new(EntryKind.ClassPath, arg, [..jvm], arguments, folder, Path.GetFileName(script), ScriptIsSimple: true)
                        { ClassPath = path, ClassJava = Math.Max(8, version) };
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException) { }
            return true;
        }
        return classPath is not null;
    }

    static (string Path, int Java) ReadClassPath(string root, string work, string scriptFolder, string path, bool batch, string main,
        bool allowScriptFolder)
    {
        var locations = new List<string>();
        int java = 0;
        var classFile = main.Replace('.', '/') + ".class";
        foreach (var part in path.Split(batch ? ';' : ':'))
        {
            var fromScript = allowScriptFolder && batch && part.StartsWith("%~dp0", StringComparison.OrdinalIgnoreCase);
            var location = fromScript ? part[5..] : part;
            if (location.Contains('%') || location.Contains('$') || Path.IsPathRooted(location))
                throw new IOException("Путь к библиотекам должен находиться внутри сборки.");
            bool wildcard = Path.GetFileName(location) == "*";
            if (wildcard) location = Path.GetDirectoryName(location) ?? "";
            var pathRoot = fromScript ? scriptFolder : work;
            var absolute = ClassPathLocation(root, pathRoot, location);
            var relative = Path.GetRelativePath(work, absolute);
            locations.Add(wildcard ? Path.Combine(relative, "*") : relative);
            if (java == 0) java = ReadClassPathVersion(absolute, wildcard, classFile);
        }
        return (string.Join(Path.PathSeparator, locations), java);
    }

    static string ClassPathLocation(string root, string pathRoot, string location)
    {
        var absolute = Path.GetFullPath(location.Length == 0 ? "." : location, Path.GetFullPath(pathRoot));
        var fromRoot = Path.GetRelativePath(root, absolute);
        return fromRoot == "." ? absolute : Storage.Within(root, fromRoot);
    }

    internal static string ClassPathArgument(LaunchEntry entry, string root, string work)
    {
        var locations = new List<string>();
        foreach (var part in entry.ClassPath.Split(Path.PathSeparator))
        {
            bool wildcard = Path.GetFileName(part) == "*";
            var location = ClassPathLocation(root, work, wildcard ? Path.GetDirectoryName(part)! : part);
            if (wildcard && Directory.Exists(location))
                foreach (var file in Directory.EnumerateFiles(location, "*.jar")) Storage.RejectLink(file);
            locations.Add(wildcard ? Path.Combine(location, "*") : location);
        }
        return string.Join(Path.PathSeparator, locations);
    }

    static int ReadClassPathVersion(string path, bool wildcard, string main)
    {
        if (wildcard)
        {
            if (!Directory.Exists(path)) return 0;
            return Directory.EnumerateFiles(path, "*.jar").Select(file => ReadArchiveClassJava(file, main)).FirstOrDefault(java => java > 0);
        }
        if (!Directory.Exists(path)) return ReadArchiveClassJava(path, main);
        var file = Storage.Within(path, main);
        if (!File.Exists(file)) return 0;
        using var stream = File.OpenRead(file);
        return ReadClassJava(stream);
    }

    static int ReadArchiveClassJava(string file, string main)
    {
        if (!File.Exists(file)) return 0;
        Storage.RejectLink(file);
        try
        {
            using var archive = ZipFile.OpenRead(file);
            if (archive.GetEntry(main) is not { } entry) return 0;
            using var stream = entry.Open();
            return ReadClassJava(stream);
        }
        catch (InvalidDataException) { return 0; }
    }

    static int ReadClassJava(Stream stream)
    {
        Span<byte> header = stackalloc byte[8];
        ReadOnlySpan<byte> signature = [0xca, 0xfe, 0xba, 0xbe];
        if (stream.ReadAtLeast(header, header.Length, false) != header.Length ||
            !header[..4].SequenceEqual(signature)) return 0;
        return Math.Max(0, ((header[6] << 8) | header[7]) - 44);
    }
}
