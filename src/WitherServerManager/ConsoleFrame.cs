using System.Text.RegularExpressions;

namespace WitherServerManager;

internal readonly partial record struct ConsoleFrame(string? Source, long Revision, string[] Lines)
{
    internal static readonly ConsoleFrame Empty = new(null, 0, []);
    internal static string DisplayLine(string line)
    {
        if (line.Contains('\u001b')) line = TerminalEscape().Replace(line, "");
        return line.Length > 8192 ? line[..8192] + " …" : line;
    }

    [GeneratedRegex(@"\x1B(?:\[[0-?]*[ -/]*[@-~]|\][^\x07\x1B]*(?:\x07|\x1B\\))")]
    private static partial Regex TerminalEscape();

    internal static string? ImportantLine(string line)
    {
        if (line == "[Менеджер] Сервер ответил на локальную проверку Minecraft.")
            return "[Менеджер] Сервер запущен.";
        if (line == "[Менеджер] Процесс завершён. Код 0.")
            return "[Менеджер] Сервер остановлен.";
        if (line.StartsWith("[Менеджер]", StringComparison.Ordinal) || line.StartsWith("[Команда]", StringComparison.Ordinal) ||
            Severity().IsMatch(line)) return line;

        var message = LogMessage(line);
        if (message.StartsWith("Done (", StringComparison.Ordinal) &&
            (message.Contains("For help", StringComparison.OrdinalIgnoreCase) || message.Contains("type \"help\"", StringComparison.OrdinalIgnoreCase)))
            return "[Менеджер] Сервер запущен.";
        return PlayerEvent().IsMatch(message) ? line : null;
    }

    internal static string LogMessage(string line) => LogPrefix().Replace(line, "").TrimStart();

    [GeneratedRegex(@"^\s*(?:\[[^\]\r\n]+\][: ]*|\d{2}:\d{2}:\d{2}\s+)+")]
    private static partial Regex LogPrefix();

    [GeneratedRegex(@"^\s*(?:\[[^\]\r\n]+\][: ]*|\d{2}:\d{2}:\d{2}\s+)*\[(?:[^\]]+/)?(?:WARN|ERROR|FATAL|SEVERE)\]", RegexOptions.IgnoreCase)]
    private static partial Regex Severity();

    [GeneratedRegex(@"^(?:<[\w]{1,16}>\s|\* [\w]{1,16}\s|[A-Za-z0-9_]{1,16} (?:joined the game|left the game|lost connection:|issued (?:a )?(?:server )?command:|has (?:made the advancement|reached the goal|completed the challenge)|was |fell |hit the ground|drowned|blew up|burned |went up in flames|walked into |tried to |swam in lava|experienced kinetic energy|starved|suffocated|withered|froze|discovered the floor was lava|died|didn't want to live|left the confines|got finished off|escaped .* by dying))", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex PlayerEvent();

    internal int? NewLinesSince(ConsoleFrame previous)
    {
        var added = Revision - previous.Revision;
        return Source == previous.Source && Source is not null && added is >= 0 and <= int.MaxValue ? (int)added : null;
    }

    internal bool SameOutput(ConsoleFrame previous) =>
        Source == previous.Source && Revision == previous.Revision;
}
