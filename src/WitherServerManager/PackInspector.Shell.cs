using System.IO;
using System.Text;
using System.Text.RegularExpressions;

namespace WitherServerManager;

public static partial class PackInspector
{
    // Recognize a script-relative directory without evaluating the shell substitution.
    static readonly Regex ShellScriptDirectory = new(
        """\Acd(?:[ \t]+(?:-P|--))*[ \t]+"\$\([ \t]*dirname(?:[ \t]+--)?[ \t]+"(?:\$0|\$\{0\}|\$\{BASH_SOURCE\[0\]\})"[ \t]*\)"(?:[ \t]*\|\|[ \t]*exit(?:[ \t]+(?:[0-9]+|\$\?))?|[ \t]*&&[ \t]*(?<command>.+))?(?:[ \t]+#.*)?\z""",
        RegexOptions.CultureInvariant);

    static LaunchEntry? ReadShellScript(string root, string script, string initialFolder, IEnumerable<string> lines, bool restoreArguments)
    {
        var folder = initialFolder;
        LaunchEntry? launch = null;
        var pending = new StringBuilder();
        int continuations = 0;
        var unsupported = new LaunchEntry(EntryKind.Script, Path.GetFileName(script), [], []);
        try
        {
            foreach (var source in lines)
            {
                pending.Append(source);
                var line = pending.ToString();
                var cd = ShellScriptDirectory.Match(line.Trim());
                if (cd.Success)
                {
                    if (launch is not null) return unsupported;
                    var directory = Path.GetDirectoryName(Path.GetFullPath(script))!;
                    folder = Path.GetRelativePath(root, directory);
                    if (folder != ".") _ = Storage.Within(root, folder);
                    line = cd.Groups["command"].Value;
                }

                var args = ShellWords(line, out bool continued);
                if (continued)
                {
                    if (++continuations > 64) return unsupported;
                    pending.Length--;
                    continue;
                }
                pending.Clear();
                continuations = 0;
                if (args is null) return unsupported;
                if (args.Length == 0) continue;
                if (launch is not null) return unsupported;
                if (args is ["set", "-e" or "-u" or "-eu" or "-ue"] or
                    ["set", "-euo" or "-eo" or "-o", "pipefail"]) continue;

                var current = folder == "." ? root : Storage.Within(root, folder);
                if (args is ["cd", _] or ["cd", "--", _])
                {
                    var path = args[^1];
                    if (path.Length == 0 || path.StartsWith('-') || path.Contains('$') || Path.IsPathRooted(path)) return unsupported;
                    var next = ClassPathLocation(root, current, path);
                    if (!Directory.Exists(next)) return unsupported;
                    folder = Path.GetRelativePath(root, next);
                    continue;
                }
                if (args[0] is "exec" or "command") args = args[(args.Length > 1 && args[1] == "--" ? 2 : 1)..];
                if (args.Length < 2 || !Regex.IsMatch(args[0], @"\A(?:(?:\$JAVA_HOME|\$\{JAVA_HOME\})/bin/|[^$]*/)?javaw?(?:\.exe)?\z") ||
                    args.Skip(1).Any(arg => arg.Contains('$') && arg != "$@")) return unsupported;
                launch = ReadPortableJavaCommand(root, folder, current, script, args, windowsClassPath: false, restoreArguments);
                if (launch is null) return unsupported;
            }
        }
        catch (Exception ex) when (ex is IOException or ArgumentException or UnauthorizedAccessException) { return unsupported; }
        return pending.Length != 0 ? unsupported : launch;
    }

    static LaunchEntry? ReadPortableJavaCommand(string root, string folder, string work, string script, string[] args, bool windowsClassPath,
        bool restoreArguments)
    {
        if (ReadArgumentLaunch(root, folder, script, batch: windowsClassPath, args[1..]) is { } arguments) return arguments;
        if (TryReadClassPathTokens(root, folder, script, batch: windowsClassPath, args, out var classPath)) return classPath;

        int jar = Array.FindIndex(args, 1, arg => arg == "-jar");
        int target = jar >= 0 ? jar + 1 : Array.FindIndex(args, 1, arg => arg.StartsWith('@') && arg != "@user_jvm_args.txt");
        if (target < 1 || target >= args.Length) return null;
        var file = jar >= 0 ? args[target] : args[target][1..];
        if (Path.IsPathRooted(file)) return null;
        var full = ClassPathLocation(root, work, file);
        var relative = Path.GetRelativePath(work, full);
        var selected = Storage.Within(work, relative);
        if (jar < 0 && IsLoaderArgumentFile(relative))
        {
            if (SelectScriptLoaderArguments(work, relative, restoreArguments) is not { } available) return null;
            relative = available;
        }
        else if (!File.Exists(selected)) return null;
        var jvm = args[1..(jar >= 0 ? jar : target)].Where(a => a != "@user_jvm_args.txt").ToArray();
        var game = args[(target + 1)..].Where(a => a != "$@").ToArray();
        var meta = jar >= 0 ? ReadJar(selected) : null;
        if (windowsClassPath && meta is { Main.Length: 0 }) return null;
        return new LaunchEntry(jar >= 0 ? EntryKind.Jar : EntryKind.Arguments, relative, jvm, game, folder,
            Path.GetFileName(script), ScriptIsSimple: true)
            { ClassJava = meta is { Java: > 0 } ? ArgumentJavaVersion(meta.Java, jvm) : 0 };
    }

    static string[]? ShellWords(string line, out bool continued)
    {
        continued = false;
        char quote = '\0';
        bool started = false;
        var words = new List<string>();
        var word = new StringBuilder();
        for (int i = 0; i < line.Length; i++)
        {
            char ch = line[i];
            if (quote == '\0' && (ch is ' ' or '\t'))
            {
                if (started) { words.Add(word.ToString()); word.Clear(); started = false; }
                continue;
            }
            if (quote == '\0' && ch == '#' && !started) break;
            if (quote == '\0' && ch is ';' or '&' or '|' or '<' or '>' or '(' or ')' or '*' or '?' or '[' or '{' or '}' or '~') return null;
            if (ch == '`' && quote != '\'') return null;
            if (ch is '\'' or '"' && (quote == '\0' || quote == ch))
                quote = quote == ch ? '\0' : ch;
            else if (ch == '\\' && quote != '\'')
            {
                if (i + 1 == line.Length) { continued = true; return null; }
                char next = line[i + 1];
                if (next is '$' or '`') return null;
                word.Append(quote == '\0' || next is '\\' or '"' ? line[++i] : ch);
            }
            else if (ch == '$')
            {
                if (quote == '\'' || quote == '\0' && i + 1 < line.Length && line[i + 1] is '\'' or '"') return null;
                const string javaHome = "${JAVA_HOME}";
                if (line.AsSpan(i).StartsWith(javaHome, StringComparison.Ordinal))
                {
                    word.Append(javaHome);
                    i += javaHome.Length - 1;
                }
                else word.Append(ch);
            }
            else word.Append(ch);
            started = true;
        }
        if (quote != '\0') return null;
        if (started) words.Add(word.ToString());
        return [..words];
    }
}
