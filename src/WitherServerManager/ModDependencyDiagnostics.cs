using System.Text.RegularExpressions;

namespace WitherServerManager;

internal sealed partial class ModDependencyDiagnostics
{
    enum Report { None, Fabric, Forge, NeoForge, Quilt }
    const string ModId = @"[A-Za-z0-9_.-]{1,80}";
    const string FabricMod = @"(?:mod '.{1,220}?' \((?<dependency>" + ModId + @")\)|(?<dependency>" + ModId + @"))";
    Report report;
    int remaining;
    Match? neoForgeRequirement;

    internal void Reset()
    {
        report = Report.None;
        remaining = 0;
        neoForgeRequirement = null;
    }

    internal ServerIssue? Read(string line)
    {
        if (line.Length > 4096) line = "";
        line = line.Trim();
        if (line.StartsWith('[')) line = LogPrefix().Replace(line, "", 1);
        if (line.Contains('§')) line = MinecraftFormatting().Replace(line, "");
        var heading = line switch
        {
            "Incompatible mods found!" or "net.fabricmc.loader.impl.FormattedException: Incompatible mods found!" => Report.Fabric,
            "Missing or unsupported mandatory dependencies:" => Report.Forge,
            "Loading errors encountered:" or "net.neoforged.fml.ModLoadingException: Loading errors encountered:" => Report.NeoForge,
            "---- Quilt Loader: Failed to load ----" => Report.Quilt,
            _ => Report.None
        };
        if (heading != Report.None)
        {
            Reset();
            report = heading;
            remaining = 64;
            return null;
        }
        if (line is "Unsupported installed optional dependencies:" or "Loading warnings encountered:" or
            "-- Plugin State --" or "---- end of report ----" || remaining <= 0)
        {
            Reset();
            return null;
        }
        remaining--;

        switch (report)
        {
            case Report.Fabric:
                var fabric = FabricRequirement().Match(line);
                if (!fabric.Success) return null;
                return Describe(fabric, Problem(fabric.Groups["actual"].Value, fabric.Groups["absent"].Success));
            case Report.Forge:
                var forge = ForgeRequirement().Match(line);
                if (!forge.Success) return null;
                var installed = forge.Groups["actual"].Value;
                return Describe(forge, Problem(installed, installed == "[MISSING]"));
            case Report.NeoForge:
                var pending = neoForgeRequirement;
                neoForgeRequirement = null;
                var requirement = NeoForgeRequirement().Match(line);
                if (requirement.Success)
                {
                    neoForgeRequirement = requirement;
                    return null;
                }
                if (pending is null) return null;
                var actual = NeoForgeInstalled().Match(line);
                if (!actual.Success || actual.Groups["dependency"].Value != pending.Groups["dependency"].Value) return null;
                var version = actual.Groups["actual"].Value;
                return Describe(pending, Problem(version, version == "not installed"));
            case Report.Quilt:
                var quilt = QuiltRequirement().Match(line);
                return quilt.Success ? Describe(quilt, "Подходящая версия зависимости не найдена.") : null;
            default:
                return null;
        }
    }

    static string Problem(string installed, bool missing) => missing
        ? "Зависимость отсутствует."
        : $"Найдена несовместимая версия: {installed}.";

    static ServerIssue Describe(Match requirement, string problem)
    {
        var mod = requirement.Groups["mod"].Value;
        var dependency = requirement.Groups["dependency"].Value;
        var range = requirement.Groups["range"].Value;
        if (range is "*" or "any" or "any version") range = "любая версия";
        else if (range.StartsWith("version ", StringComparison.Ordinal))
        {
            range = range["version ".Length..];
            if (range.EndsWith(" or later", StringComparison.Ordinal))
                range = range[..^" or later".Length] + " или новее";
            else if (range.EndsWith(" or earlier", StringComparison.Ordinal))
                range = range[..^" or earlier".Length] + " или старее";
        }
        else if (range.EndsWith(" or above", StringComparison.Ordinal) && range.IndexOf(' ') == range.Length - " or above".Length)
            range = range[..^" or above".Length] + " или новее";

        return new(ServerIssueKind.Mods, $"Моду «{mod}» требуется «{dependency}» ({range}). {problem}")
        { AffectedMod = mod, DependencyMod = dependency };
    }

    [GeneratedRegex(@"^(?:\[[^\]\r\n]{1,100}\][ \t]*){1,4}:[ \t]*")]
    private static partial Regex LogPrefix();
    [GeneratedRegex(@"§[0-9a-fk-or]", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex MinecraftFormatting();
    [GeneratedRegex(@"^-[ \t]+Mod '.{1,220}?' \((?<mod>" + ModId +
        @")\) [^\s]{1,120} requires (?<range>.{1,180}?) of " + FabricMod +
        @"(?:, which is (?<absent>missing)|, but only the wrong versions? (?:is|are) present: (?<actual>.{1,180}))!$",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex FabricRequirement();
    [GeneratedRegex(@"^Mod ID: '(?<dependency>" + ModId + @")', Requested by: '(?<mod>" + ModId +
        @")', Expected range: '(?<range>[^'\r\n]{1,180})', Actual version: '(?<actual>[^'\r\n]{1,180})'$")]
    private static partial Regex ForgeRequirement();
    [GeneratedRegex(@"^-[ \t]+Mod (?<mod>" + ModId + @") requires (?<dependency>" + ModId + @") (?<range>.{1,180})$")]
    private static partial Regex NeoForgeRequirement();
    [GeneratedRegex(@"^Currently, (?<dependency>" + ModId + @") is (?<actual>.{1,180})$")]
    private static partial Regex NeoForgeInstalled();
    [GeneratedRegex(@"^(?<mod>.{1,160}?) requires (?<range>.{1,180}?) of (?:(?:" + ModId +
        @"):)?(?<dependency>" + ModId + @"), which is missing!$")]
    private static partial Regex QuiltRequirement();
}
