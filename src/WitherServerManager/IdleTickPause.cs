using System.Globalization;
using System.Text.RegularExpressions;

namespace WitherServerManager;

internal enum IdleTickState { Unobserved, Paused, Resumed }

internal static partial class IdleTickPause
{
    internal const string Property = "pause-when-empty-seconds";

    internal static int? ReadDelay(string root, PackInfo pack)
    {
        if (pack.Kind != PackKind.Server || pack.Entry?.Kind is not (EntryKind.Jar or EntryKind.Arguments) ||
            !Version.TryParse(pack.Minecraft, out var version) || version < new Version(1, 21, 2))
            return null;

        int? fallback = pack.Loader switch
        {
            "Vanilla" or "Fabric" or "Quilt" or "Forge" or "NeoForge" => 60,
            "Paper" or "Purpur" => -1,
            _ => null
        };
        if (fallback is not int defaultDelay) return null;
        var raw = ServerFiles.Get(root, Property, defaultDelay.ToString(CultureInfo.InvariantCulture));
        return Math.Max(0, int.TryParse(raw, NumberStyles.Integer, CultureInfo.InvariantCulture, out var seconds) ? seconds : defaultDelay);
    }

    internal static string Describe(int? seconds, bool running, IdleTickState state)
    {
        if (running && state == IdleTickState.Paused) return "Тики на паузе · сервер сообщил об отсутствии игроков.";
        if (running && state == IdleTickState.Resumed) return "Тики возобновились после входа игрока.";
        if (seconds is null) return "Поддержка паузы тиков для этой сборки не подтверждена.";
        if (seconds == 0) return "Пауза тиков выключена.";
        if (!running) return $"Пауза тиков через {seconds} с без игроков.";
        return $"Пауза через {seconds} с без игроков. После паузы сервер напишет «Server empty … pausing» в консоли.";
    }

    internal static bool Reported(string line) => PauseMessage().IsMatch(line);

    [GeneratedRegex(@"(?:^|\]:\s*)Server empty for [0-9]+ seconds?, pausing[.!]?\s*$", RegexOptions.CultureInvariant)]
    private static partial Regex PauseMessage();
}
