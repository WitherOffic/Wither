using System.IO;
using System.Text.RegularExpressions;

namespace WitherServerManager;

public static partial class PackInspector
{
    // Accept literal arguments and the small set of statements needed to locate and start Java.
    static readonly Regex PowerShellToken = new(
        """\G(?:[ \t]+|#.*|;[ \t]*(?:#.*)?\z|(?<more>\x60)\z|&|(?:'(?<single>(?:[^'\u2018\u2019]|'')*)'|"(?<double>(?:[^"\x60\u201c\u201d]|"")*)"|(?<bare>[^ \t'"\x60;&|<>(){},#\u2018-\u201d\0]+))(?=[ \t;]|\z))""",
        RegexOptions.CultureInvariant);
    static readonly Regex PowerShellScriptRoot = new(
        """\A(?:\$PSScriptRoot|\$\{PSScriptRoot\})(?:[\\/](?<relative>.*))?\z""",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
    static readonly Regex PowerShellJava = new(
        """\A(?:(?:\$env:JAVA_HOME|\$\{env:JAVA_HOME\})[\\/]bin[\\/]|[^$]*[\\/])?javaw?(?:\.exe)?\z""",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);

    readonly record struct PowerShellWord(string Text, char Quote)
    {
        internal bool Bare(string keyword) => Quote == '\0' && Text.Equals(keyword, StringComparison.OrdinalIgnoreCase);
    }

    static LaunchEntry? ReadPowerShellScript(string root, string script, string initialFolder, IEnumerable<string> lines, bool restoreArguments)
    {
        var unsupported = new LaunchEntry(EntryKind.Script, Path.GetFileName(script), [], []);
        var work = initialFolder == "." ? root : Storage.Within(root, initialFolder);
        var words = new List<PowerShellWord>();
        int continuations = 0;
        LaunchEntry? launch = null;
        bool ended = false;
        try
        {
            foreach (var line in lines)
            {
                if (!ReadPowerShellWords(line, words, out var continued)) return unsupported;
                if (continued)
                {
                    if (++continuations > 64) return unsupported;
                    continue;
                }
                continuations = 0;
                if (words.Count == 0) continue;
                var command = words.ToArray();
                words.Clear();
                if (ended) return unsupported;
                if (launch is not null)
                {
                    if (command.Length != 2 || !command[0].Bare("exit") || !command[1].Bare("$LASTEXITCODE")) return unsupported;
                    ended = true;
                    continue;
                }

                var first = command[0];
                if (first.Bare("$ErrorActionPreference") && command.Length == 3 && command[1].Bare("=") &&
                    command[2].Quote != '\0' && command[2].Text.Equals("Stop", StringComparison.OrdinalIgnoreCase)) continue;
                if (first.Bare("Set-Location") || first.Bare("cd") || first.Bare("chdir") || first.Bare("sl"))
                {
                    if (PowerShellWorkingFolder(root, script, work, command) is not { } moved) return unsupported;
                    work = moved;
                    continue;
                }

                bool call = first.Bare("&");
                int executableIndex = call ? 1 : 0;
                if (command.Length <= executableIndex + 1) return unsupported;
                var executable = command[executableIndex];
                if (!PowerShellJava.IsMatch(executable.Text) || !call && (executable.Quote != '\0' || executable.Text.Contains('$')) ||
                    executable.Quote == '\'' && executable.Text.Contains('$')) return unsupported;
                var options = command[(executableIndex + 1)..];
                if (options[^1].Bare("@args")) options = options[..^1];
                int jarFlag = Array.FindIndex(options, word => word.Text == "-jar");
                if (jarFlag >= 0 && jarFlag + 1 < options.Length && options[jarFlag + 1] is { Quote: not '\'' } jar &&
                    PowerShellScriptRoot.Match(jar.Text) is { Success: true } source)
                {
                    var name = source.Groups["relative"].Value;
                    if (name.Length == 0 || Path.IsPathRooted(name)) return unsupported;
                    var location = ClassPathLocation(root, Path.GetDirectoryName(Path.GetFullPath(script))!, name);
                    options[jarFlag + 1] = jar with { Text = Path.GetRelativePath(work, location) };
                }
                if (options.Length == 0 || options.Any(word => word.Text.Contains('$') || word.Text.Contains('%') ||
                    word.Quote == '\0' && (word.Text.StartsWith('@') || word.Text.StartsWith('~') || word.Text is "&" or "--%"))) return unsupported;
                var args = options.Select(word => word.Text).Prepend("java").ToArray();
                launch = ReadPortableJavaCommand(root, Path.GetRelativePath(root, work), work, script, args, windowsClassPath: true, restoreArguments);
                if (launch is null) return unsupported;
            }
        }
        catch (Exception ex) when (ex is IOException or ArgumentException or UnauthorizedAccessException) { return unsupported; }
        return continuations != 0 ? unsupported : launch;
    }

    static string? PowerShellWorkingFolder(string root, string script, string work, PowerShellWord[] command)
    {
        if (command.Length != 2 &&
            (command.Length != 3 || !(command[1].Bare("-LiteralPath") || command[1].Bare("-Path")))) return null;
        var path = command[^1];
        var value = path.Text;
        if (value.Length == 0 || value[0] is '+' or '-' or '~' or '@' || value.IndexOfAny(['*', '?', '[', ']', ',']) >= 0) return null;
        if (path.Quote != '\'' && PowerShellScriptRoot.Match(value) is { Success: true } fromScript)
        {
            work = Path.GetDirectoryName(Path.GetFullPath(script))!;
            value = fromScript.Groups["relative"].Value;
        }
        if (value.Contains('$') || Path.IsPathRooted(value)) return null;
        var next = ClassPathLocation(root, work, value);
        return Directory.Exists(next) ? next : null;
    }

    static bool ReadPowerShellWords(string line, List<PowerShellWord> words, out bool continued)
    {
        continued = false;
        int end = 0;
        foreach (Match match in PowerShellToken.Matches(line))
        {
            end = match.Index + match.Length;
            if (match.Groups["more"].Success) continued = true;
            else if (match.Groups["single"] is { Success: true } single) words.Add(new(single.Value.Replace("''", "'"), '\''));
            else if (match.Groups["double"] is { Success: true } quoted) words.Add(new(quoted.Value.Replace("\"\"", "\""), '"'));
            else if (match.Groups["bare"] is { Success: true } bare) words.Add(new(bare.Value, '\0'));
            else if (match.Value == "&") words.Add(new("&", '\0'));
        }
        return end == line.Length;
    }
}
