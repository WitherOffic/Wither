using System.IO;

namespace WitherServerManager;

public static partial class PackInspector
{
    static bool IsStandaloneArgumentFile(string name) => name.ToLowerInvariant() is "server_args.txt" or "launch_args.txt" or "java_args.txt" ||
        Path.GetExtension(name).Equals(".args", StringComparison.OrdinalIgnoreCase);

    static LaunchEntry? FindStandaloneArgumentLaunch(string root, IEnumerable<string> names)
    {
        foreach (var name in names.Where(IsStandaloneArgumentFile).Order(StringComparer.OrdinalIgnoreCase))
            if (ReadArgumentLaunch(root, ".", null, batch: true, ["@" + name]) is { } entry) return entry;
        return null;
    }

    internal static LaunchEntry? ReadArgumentLaunch(string root, string folder, string? script, bool batch, string[] source)
    {
        if (!source.Any(arg => arg.StartsWith('@')) || script is not null && source.Any(HasScriptExpansion)) return null;
        try
        {
            var work = folder == "." ? root : Storage.Within(root, folder);
            if (ExpandArgumentFiles(root, work, source, script is not null) is not { } expanded) return null;
            var (args, argumentFile) = expanded;
            var original = script is null ? null : Path.GetFileName(script);
            if (TryReadClassPathTokens(root, folder, script ?? Path.Combine(work, argumentFile), batch, ["java", ..args], out var classPath,
                fromArgumentFile: true))
                return classPath is null ? null : classPath with
                {
                    OriginalScript = original, ArgumentSource = argumentFile,
                    ClassJava = ArgumentJavaVersion(classPath.ClassJava, classPath.Jvm)
                };

            for (int i = 0; i < args.Length; i++)
            {
                var arg = args[i];
                if (arg == "-jar" && i + 1 < args.Length)
                {
                    var location = args[i + 1];
                    if (Path.IsPathRooted(location)) return null;
                    var jar = ClassPathLocation(root, work, location);
                    var relative = Path.GetRelativePath(work, jar);
                    if (!File.Exists(Storage.Within(work, relative)) || ReadJar(jar) is not { Main.Length: > 0, Java: > 0 } meta) return null;
                    return new LaunchEntry(EntryKind.Jar, relative, args[..i], args[(i + 2)..], folder, original, ScriptIsSimple: true)
                        { ClassJava = ArgumentJavaVersion(meta.Java, args[..i]), ArgumentSource = argumentFile };
                }
                if (LaunchMemory.IsJavaTargetOption(arg) || !arg.StartsWith('-')) return null;
                if (LaunchMemory.JvmOptionHasValue(arg)) i++;
            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException) { }
        return null;
    }

    static (string[] Args, string ArgumentFile)? ExpandArgumentFiles(string root, string work, string[] source, bool script)
    {
        const int maxFileBytes = 128 * 1024;
        const int maxCommandUnits = 24000;
        var result = new List<string>();
        string? lastFile = null;
        int commandUnits = 0;
        bool application = false, optionValue = false;
        foreach (var token in source)
        {
            if (script && token is "%*" or "$@") continue;
            IEnumerable<string> tokens = [token];
            if (!application && token.StartsWith('@'))
            {
                var file = token[1..];
                if (file.Length == 0 || file.StartsWith('@') || Path.IsPathRooted(file)) return null;
                var location = ClassPathLocation(root, work, file);
                var relative = Path.GetRelativePath(work, location);
                if (IsLoaderArgumentFile(relative) || !File.Exists(location) || new FileInfo(location).Length > maxFileBytes) return null;
                tokens = LaunchMemory.ReadArgumentFile(location);
                lastFile = relative;
            }
            foreach (var arg in tokens)
            {
                commandUnits += 2 * (arg.Length + 3);
                if (commandUnits > maxCommandUnits || arg.Contains('\0')) return null;
                result.Add(arg);
                if (application) continue;
                if (arg.StartsWith('@') || arg == "--disable-@files") return null;
                if (optionValue) { optionValue = false; continue; }
                application = LaunchMemory.IsJavaTargetOption(arg) || !arg.StartsWith('-');
                optionValue = LaunchMemory.JvmOptionHasValue(arg);
            }
        }
        return lastFile is not null && application ? ([..result], lastFile) : null;
    }

    static int ArgumentJavaVersion(int classJava, string[] options)
    {
        int version = Math.Max(8, classJava);
        foreach (var flag in LaunchMemory.JvmOptions(options))
        {
            var name = flag.Split('=', 2)[0];
            if (name == "--enable-native-access") version = Math.Max(17, version);
            else if (name is "-p" or "--module-path" or "--upgrade-module-path" or "--add-modules" or "--limit-modules"
                or "--add-reads" or "--add-opens" or "--add-exports" or "--patch-module") version = Math.Max(11, version);
        }
        return version;
    }

    // The loader's generated argument file is also used to identify an installed Forge or NeoForge server.
    internal static bool IsLoaderArgumentFile(string file) => LoaderArgumentBuild(file) is not null;

    static (string Loader, string Build)? LoaderArgumentBuild(string file)
    {
        var path = file.Replace('\\', '/');
        foreach (var (directory, loader) in LoaderLibraries.Take(2))
        {
            var prefix = directory + "/";
            if (!path.StartsWith(prefix, StringComparison.OrdinalIgnoreCase)) continue;
            var parts = path[prefix.Length..].Split('/');
            if (parts is [var build, var name] && LoaderBootstrap.VersionId(build) &&
                (name.Equals("win_args.txt", StringComparison.OrdinalIgnoreCase) || name.Equals("unix_args.txt", StringComparison.OrdinalIgnoreCase)))
                return (loader, build);
        }
        return null;
    }
}
