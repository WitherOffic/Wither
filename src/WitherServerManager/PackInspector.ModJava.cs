using System.IO;
using System.IO.Compression;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace WitherServerManager;

public static partial class PackInspector
{
    static readonly Regex JavaVersionTerm = new(@"\A(>=|<=|=|>|<|~|\^)?([0-9]{1,3})(?:\.([0-9]{1,3}))?(?:\.([0-9]{1,3}))?(?:\.([xX*]))?\z",
        RegexOptions.CultureInvariant | RegexOptions.NonBacktracking);

    static (int Version, string Source)? ModJavaVersion(string work, string loader, LaunchEntry entry, int baseline, List<string> findings)
    {
        bool quilt = loader == "Quilt";
        if (entry.Jvm.Any(ChangesModDiscovery)) return null;
        var constraints = new List<(string File, Func<int, bool> Matches)>();
        var modIds = new HashSet<string>(StringComparer.Ordinal);
        try
        {
            if (HasModOverrides(Storage.Within(work, "config/fabric_loader_dependencies.json")) ||
                quilt && HasModOverrides(Storage.Within(work, "config/quilt-loader-overrides.json"))) return null;
            var folder = Storage.Within(work, "mods");
            if (!Directory.Exists(folder)) return null;
            foreach (var file in Directory.EnumerateFiles(folder, "*.jar"))
            {
                var name = Path.GetFileName(file);
                if (!name.EndsWith(".jar", StringComparison.Ordinal) || name.StartsWith('.') ||
                    (File.GetAttributes(file) & (FileAttributes.Hidden | FileAttributes.ReparsePoint)) != 0) continue;
                using var jar = ZipFile.OpenRead(file);
                bool isQuilt = quilt && jar.GetEntry("quilt.mod.json") is not null;
                var metadata = ReadEntry(jar, isQuilt ? "quilt.mod.json" : "fabric.mod.json");
                if (metadata.Length == 0) continue;
                using var document = JsonDocument.Parse(metadata, new JsonDocumentOptions { MaxDepth = 32 });
                var root = document.RootElement;
                if (ModEnvironment(root, isQuilt) == "client") continue;
                var info = isQuilt ? Property(root, "quilt_loader") : root;
                var id = Value(info, "id");
                if (id.Length == 0) continue;
                // When alternative versions of one mod are present, the loader chooses which candidate to activate.
                if (!modIds.Add(id)) return null;
                if (!CollectModJavaConstraints(info, isQuilt, name, constraints)) return null;
            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException or JsonException) { return null; }

        if (constraints.Count == 0) return null;
        var startingJava = Math.Max(8, baseline);
        bool Matches(int java) => constraints.All(requirement => requirement.Matches(java));
        if (Matches(startingJava)) return null;
        for (int java = startingJava + 1; java <= 999; java++)
        {
            if (!Matches(java)) continue;
            var source = constraints.First(requirement => !requirement.Matches(java - 1)).File;
            // Prefer a supported LTS runtime when all declarations permit it.
            if (java is 9 or 10 && Matches(11)) java = 11;
            return (java, source);
        }
        var names = constraints.Select(requirement => requirement.File).Distinct(StringComparer.OrdinalIgnoreCase).Take(3);
        findings.Add("Не удалось подобрать Java по требованиям модов: " + string.Join(", ", names) + ".");
        return null;
    }

    static bool HasModOverrides(string file)
    {
        if (!File.Exists(file)) return false;
        if (new FileInfo(file).Length > 1024 * 1024) return true;
        using var document = JsonDocument.Parse(File.ReadAllText(file));
        var rules = Property(document.RootElement, "overrides");
        return rules.ValueKind switch
        {
            JsonValueKind.Array => rules.GetArrayLength() != 0,
            JsonValueKind.Object => rules.EnumerateObject().Any(),
            _ => true
        };
    }

    internal static bool ChangesModDiscovery(string argument) => argument.Split('=', 2)[0] is
        "-Dfabric.modsFolder" or "-Dfabric.addMods" or "-Dfabric.debug.disableModIds" or "-Dfabric.debug.replaceVersion" or
        "-Dfabric.skipMcProvider" or "-Dloader.modsDir" or "-Dloader.addMods" or "-Djava.specification.version";

    internal static string ModEnvironment(JsonElement root, bool quilt)
    {
        var game = quilt ? Value(Property(root, "minecraft"), "environment") : "";
        return (game.Length == 0 ? Value(root, "environment") : game) switch
        {
            "dedicated_server" when quilt => "server",
            var value => value
        };
    }

    static JsonElement Property(JsonElement element, string name) =>
        element.ValueKind == JsonValueKind.Object && element.TryGetProperty(name, out var value) ? value : default;

    static bool CollectModJavaConstraints(JsonElement info, bool quilt, string name, List<(string File, Func<int, bool> Matches)> constraints)
    {
        foreach (var key in new[] { "depends", "breaks" })
        {
            var relations = Property(info, key);
            bool required = key == "depends";
            if (!quilt)
            {
                if (!AddJavaConstraint(Property(relations, "java"), quilt, required, name, constraints)) return false;
                continue;
            }
            if (relations.ValueKind != JsonValueKind.Array) continue;
            foreach (var relation in relations.EnumerateArray())
            {
                // An alternative or conditional dependency requires the loader's dependency solver.
                if (relation.ValueKind == JsonValueKind.Array)
                {
                    if (MentionsQuiltJava(relation)) return false;
                    continue;
                }
                if (!IsQuiltJava(Value(relation, "id")))
                {
                    if (!required && relation.ValueKind == JsonValueKind.String && IsQuiltJava(relation.GetString()))
                        constraints.Add((name, _ => false));
                    continue;
                }
                if (Property(relation, "unless").ValueKind != JsonValueKind.Undefined ||
                    Property(relation, "environment").ValueKind != JsonValueKind.Undefined) return false;
                var version = Property(relation, "versions");
                if (version.ValueKind == JsonValueKind.Undefined && !required) constraints.Add((name, _ => false));
                if (!AddJavaConstraint(version, quilt, required, name, constraints)) return false;
            }
        }
        return true;
    }

    static bool MentionsQuiltJava(JsonElement element) => element.ValueKind switch
    {
        JsonValueKind.Array => element.EnumerateArray().Any(MentionsQuiltJava),
        JsonValueKind.String => IsQuiltJava(element.GetString()),
        JsonValueKind.Object => IsQuiltJava(Value(element, "id")),
        _ => false
    };

    static bool IsQuiltJava(string? id) => id is "java" or "builtin:java";

    static bool AddJavaConstraint(JsonElement range, bool quilt, bool required, string name, List<(string File, Func<int, bool> Matches)> constraints)
    {
        if (range.ValueKind == JsonValueKind.Undefined) return true;
        if (range.GetRawText().Length > 4096 || ParseJavaRange(range, quilt) is not { } matches) return false;
        constraints.Add((name, required ? matches : java => !matches(java)));
        return true;
    }

    static Func<int, bool>? ParseJavaRange(JsonElement range, bool quilt)
    {
        if (range.ValueKind == JsonValueKind.String)
        {
            var text = range.GetString()!;
            var terms = quilt ? [text.Trim()] : text.Split(' ', StringSplitOptions.RemoveEmptyEntries);
            var checks = terms.Select(ParseJavaTerm).ToArray();
            return checks.Length != 0 && checks.All(check => check is not null) ? java => checks.All(check => check!(java)) : null;
        }
        bool requireAll = false;
        if (quilt && range.ValueKind == JsonValueKind.Object)
        {
            var fields = range.EnumerateObject().ToArray();
            if (fields is not [var field] || field.Name is not ("all" or "any")) return null;
            requireAll = field.Name == "all";
            range = field.Value;
        }
        if (range.ValueKind != JsonValueKind.Array || range.GetArrayLength() == 0) return null;
        var parts = range.EnumerateArray().Select(value => !quilt && value.ValueKind != JsonValueKind.String ? null : ParseJavaRange(value, quilt)).ToArray();
        if (parts.Any(check => check is null)) return null;
        return requireAll ? java => parts.All(check => check!(java)) : java => parts.Any(check => check!(java));
    }

    static Func<int, bool>? ParseJavaTerm(string text)
    {
        if (text == "*") return _ => true;
        if (JavaVersionTerm.Match(text) is not { Success: true } token) return null;
        int major = int.Parse(token.Groups[2].Value);
        int minor = token.Groups[3].Success ? int.Parse(token.Groups[3].Value) : 0;
        int patch = token.Groups[4].Success ? int.Parse(token.Groups[4].Value) : 0;
        var op = token.Groups[1].Value;
        if (token.Groups[5].Success) return op.Length == 0 ? java => java == major && minor == 0 && patch == 0 : null;
        const int scale = 1_000_000;
        int version = major * scale + minor * 1000 + patch;
        return op switch
        {
            ">=" => java => java * scale >= version,
            "<=" => java => java * scale <= version,
            ">" => java => java * scale > version,
            "<" => java => java * scale < version,
            "^" or "~" => java => java == major && java * scale >= version,
            _ => java => java * scale == version
        };
    }
}
