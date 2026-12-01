using System.IO;
using System.Text.RegularExpressions;

namespace WitherServerManager;

public enum ServerIssueKind { Console, Entry, Java, Memory, Network, Mods, ServerPack, Retry, World, Logs }

public sealed record ServerIssue(ServerIssueKind Kind, string Message, int RequiredJava = 0, int ReportedJava = 0)
{
    public string? AffectedMod { get; init; }
    public string? DependencyMod { get; init; }
    public bool AddressInUse { get; init; }

    internal bool IsJavaVersionMismatch(int launchedJava) => Kind == ServerIssueKind.Java && launchedJava >= 8 &&
        ReportedJava == launchedJava && RequiredJava > launchedJava;
    internal static ServerIssue FromExit(int code, bool wasReady) => new(ServerIssueKind.Console, wasReady
        ? $"Сервер неожиданно завершился (код {code}). Причина может быть в последних строках консоли."
        : $"Процесс завершился до готовности сервера (код {code}). Посмотрите последние строки консоли.");

    internal static ServerIssue? FromOutput(string line)
    {
        static bool Contains(string line, string fragment) => line.Contains(fragment, StringComparison.OrdinalIgnoreCase);

        if (Contains(line, "[F-S-S/ERROR]") &&
            Regex.Match(line, @"\bJava ([0-9]{1,3}) or newer is required\b", RegexOptions.IgnoreCase) is { Success: true } requirement)
            return new(ServerIssueKind.Java, $"Forge Server Starter требует Java {requirement.Groups[1].Value} или новее. Проверьте настройки запуска.");

        if (Contains(line, "UnsupportedClassVersionError"))
        {
            var version = Regex.Match(line, @"class file version (\d{2,3})\.(\d+)", RegexOptions.IgnoreCase);
            if (version.Success && int.Parse(version.Groups[1].Value) >= 52 && version.Groups[2].Value == "0")
            {
                int required = int.Parse(version.Groups[1].Value) - 44;
                var runtime = Regex.Match(line, @"only recognizes class file versions up to ([0-9]{2,3})\.0\b", RegexOptions.IgnoreCase);
                int reported = runtime.Success ? int.Parse(runtime.Groups[1].Value) - 44 : 0;
                return new(ServerIssueKind.Java, $"Компонент сборки требует как минимум Java {required}. Проверьте выбранную версию в настройках запуска.",
                    required, Math.Max(0, reported));
            }
            return new(ServerIssueKind.Java, "Java не смогла загрузить класс сборки. Проверьте совместимость версии Java и загрузчика.");
        }
        if (Contains(line, "ManifestEntryVerifier"))
            return new(ServerIssueKind.Java, "Эта версия Forge конфликтует с выбранной Java. Для Forge 36.x проверьте Java 8.");
        if (Contains(line, "FAILED TO BIND TO PORT") || Contains(line, "Address already in use") || Contains(line, "Cannot assign requested address"))
            return new(ServerIssueKind.Network, "Сервер не смог занять порт. Проверьте адрес привязки и выберите свободный порт во вкладке «Мир и сеть».")
            { AddressInUse = Contains(line, "Address already in use") };
        if (Contains(line, "Could not reserve enough space") || Contains(line, "Could not allocate enough space") || Contains(line, "Java heap space"))
            return new(ServerIssueKind.Memory, Contains(line, "Java heap space")
                ? "Сервер исчерпал выделенную память. Проверьте лимит Xmx и свободную оперативную память."
                : "Java не смогла выделить заданный объём памяти. Уменьшите Xms или Xmx.");
        if (Contains(line, "Unable to access jarfile") || Contains(line, "Invalid or corrupt jarfile") || Contains(line, "no main manifest attribute") ||
            Contains(line, "Could not find or load main class"))
            return new(ServerIssueKind.Entry, "Java не смогла открыть JAR или найти класс запуска. Проверьте файл запуска и комплектность сборки.");
        if (Contains(line, "FATAL]") && Contains(line, "Mixin apply failed") &&
            Contains(line, "mixins.arclight.") && Contains(line, "InvalidInjectionException"))
            return new(ServerIssueKind.Logs, "Ядро Arclight завершило запуск из-за ошибки Mixin. Точное место сбоя указано в журнале сервера.");
        if (Contains(line, "Missing or unsupported mandatory dependencies") || Contains(line, "ModLoadingException") ||
            Contains(line, "Incompatible mods found") || Contains(line, "Mod resolution encountered an incompatible mod set"))
            return new(ServerIssueKind.Mods, "Загрузчик сообщил о несовместимости модов. Сверьте версии и зависимости в консоли и откройте список модов.");
        if (Contains(line, "session.lock") && (Contains(line, "already locked") || Contains(line, "locked by another")))
            return new(ServerIssueKind.World, "Мир уже открыт другим процессом. Остановите другой сервер штатно, затем попробуйте снова.");
        if (Contains(line, "agree to the EULA") && Contains(line, "eula.txt"))
            return new(ServerIssueKind.Entry, "Minecraft запросил подтверждение EULA. Проверьте рабочую папку сценария запуска.");
        return null;
    }
}

internal sealed class ServerLaunchException(ServerIssue issue, Exception? inner = null) : IOException(issue.Message, inner)
{
    public ServerIssue Issue => issue;
}
