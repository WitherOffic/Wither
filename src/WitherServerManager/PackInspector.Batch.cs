using System.IO;
using System.Text.RegularExpressions;

namespace WitherServerManager;

public static partial class PackInspector
{
    static readonly HashSet<string> BatchLaunchVariables = new(StringComparer.OrdinalIgnoreCase)
    {
        "JAVA", "JAVACMD", "JAVA_CMD", "JAVA_ARGS", "JAVA_OPTS", "JAVA_OPTIONS", "JAVA_PARAMS", "JAVA_PARAMETERS",
        "JVM_ARGS", "JVM_OPTS", "SERVER_ARGS", "SERVER_JAR", "JAR", "JARFILE", "JAR_FILE", "FORGE_JAR", "MC_SERVER_JAR",
        "MIN_RAM", "MAX_RAM", "MINRAM", "MAXRAM", "MIN_MEMORY", "MAX_MEMORY"
    };
    static readonly Regex BatchAssignment = new(
        """\Aset[ \t]+(?:"(?<name>[a-z_][a-z_0-9]*)=(?<value>.*)"|(?<name>[a-z_][a-z_0-9]*)=(?<value>.*))\z""",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
    static readonly Regex BatchVariable = new("%(?<name>[a-z_][a-z_0-9]*)%", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
    static readonly Regex BatchJava = new(
        """\A(?:%JAVA_HOME%[\\/]bin[\\/]|[^%]*[\\/])?javaw?(?:\.exe)?\z""",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);

    static bool ReadBatchAssignment(string line, Dictionary<string, string> variables)
    {
        var match = BatchAssignment.Match(line);
        if (!match.Success || !BatchLaunchVariables.Contains(match.Groups["name"].Value) ||
            ExpandBatchVariables(match.Groups["value"].Value, variables) is not { } value) return false;
        var name = match.Groups["name"].Value;
        // JAVA_HOME is symbolic until the executable is replaced with the manager's portable Java.
        if (value.Replace("%JAVA_HOME%", "", StringComparison.OrdinalIgnoreCase).Contains('%')) return false;
        variables[name] = value;
        return true;
    }

    static string? ExpandBatchVariables(string line, Dictionary<string, string> variables)
    {
        const int maxLength = 8191;
        if (line.Length > maxLength || line.Contains('\0')) return null;
        bool unknown = false;
        int length = line.Length;
        var expanded = BatchVariable.Replace(line, match =>
        {
            var name = match.Groups["name"].Value;
            if (name.Equals("JAVA_HOME", StringComparison.OrdinalIgnoreCase)) return match.Value;
            if (!variables.TryGetValue(name, out var value) || length + value.Length - match.Length > maxLength)
            {
                unknown = true;
                return match.Value;
            }
            length += value.Length - match.Length;
            return value;
        });
        return unknown ? null : expanded;
    }

    static bool ReadBatchSettings(string root, string work, string script, string relative, Dictionary<string, string> variables,
        HashSet<string> settingsFiles)
    {
        if (settingsFiles.Count >= 8 || BatchRelativePath(root, work, script, relative) is not { } path ||
            Path.GetExtension(path).ToLowerInvariant() is not (".bat" or ".cmd") ||
            !File.Exists(path) || !settingsFiles.Add(path) || new FileInfo(path).Length > 64 * 1024) return false;
        foreach (var source in File.ReadLines(path))
        {
            var line = source.Trim().TrimStart('@');
            if (line.Length == 0 || line.StartsWith("::") ||
                Regex.IsMatch(line, @"^(?:rem(?:\s|$)|echo\s+off$)", RegexOptions.IgnoreCase)) continue;
            if (line.IndexOfAny(['&', '|', '<', '>', '^', '!']) >= 0 || !ReadBatchAssignment(line, variables)) return false;
        }
        return variables.Count != 0;
    }

    static string? BatchRelativePath(string root, string work, string script, string relative)
    {
        if (relative.StartsWith("%~dp0", StringComparison.OrdinalIgnoreCase))
        {
            work = Path.GetDirectoryName(Path.GetFullPath(script))!;
            relative = relative[5..].TrimStart('\\', '/');
        }
        if (relative.IndexOfAny(['%', '!', '*', '?']) >= 0 || Path.IsPathRooted(relative)) return null;
        return ClassPathLocation(root, work, relative);
    }
}
