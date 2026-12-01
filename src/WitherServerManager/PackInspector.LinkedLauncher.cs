using System.IO;

namespace WitherServerManager;

public static partial class PackInspector
{
    sealed record LinkedLauncher(LaunchEntry Plan, string ScriptFolder);

    static string FindLinkedRoot(string input, string best, CancellationToken ct)
    {
        var target = Path.GetRelativePath(input, best);
        if (target == "." || HasLaunchManifest(best)) return best;

        LinkedLauncher? outgoing = null;
        bool ambiguous = false;
        foreach (var file in Directory.EnumerateFiles(best).Where(IsStartScript))
        {
            ct.ThrowIfCancellationRequested();
            if (ReadScript(best, file) is { ScriptIsSimple: true }) return best;
            if (ReadLinkedLauncher(input, file, target) is not { } plan) continue;
            if (outgoing is not null && !outgoing.Plan.WorkingFolder.Equals(plan.WorkingFolder, StringComparison.OrdinalIgnoreCase))
                ambiguous = true;
            outgoing ??= new(plan, best);
        }
        var linked = FindLinkedLauncher(input, target, ct) ?? (ambiguous ? null : outgoing);
        if (linked is null) return best;
        var work = linked.Plan.WorkingFolder == "." ? Path.GetFullPath(input) : Storage.Within(input, linked.Plan.WorkingFolder);
        var root = work;
        var launcherFolder = Path.GetFullPath(linked.ScriptFolder);
        while (!launcherFolder.Equals(root, StringComparison.OrdinalIgnoreCase) &&
            !launcherFolder.StartsWith(Path.EndsInDirectorySeparator(root) ? root : root + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase))
            root = Directory.GetParent(root)!.FullName;
        if (Path.GetRelativePath(root, best) == ".") return best;
        var working = Path.GetRelativePath(root, work);
        var localWork = File.Exists(Path.Combine(root, "server.properties")) ? "." : null;
        if (localWork is not null && working != localWork) return best;
        if (HasLaunchManifest(root) || Directory.EnumerateFiles(root).Where(IsStartScript)
            .Any(file => ReadScript(root, file) is { ScriptIsSimple: true })) return best;
        var chosen = FindLinkedLauncher(root, localWork, ct);
        return working.Equals(chosen?.Plan.WorkingFolder, StringComparison.OrdinalIgnoreCase) ? root : best;
    }

    static bool HasLaunchManifest(string root) => Installer.ReadRecipe(root) is not null || PrismProfile.LooksLike(root) ||
        File.Exists(Path.Combine(root, "modrinth.index.json")) || File.Exists(Path.Combine(root, "manifest.json")) ||
        ServerPackCreatorProfile.HasVariableLayout(root);

    static LinkedLauncher? FindLinkedLauncher(string root, string? target, CancellationToken ct = default)
    {
        LinkedLauncher? best = null;
        var pending = new Queue<(string Folder, int Depth)>();
        pending.Enqueue((root, 0));
        while (pending.TryDequeue(out var candidate))
        {
            ct.ThrowIfCancellationRequested();
            var (folder, depth) = candidate;
            if (depth != 0)
            {
                var initial = Path.GetRelativePath(root, folder);
                foreach (var script in Directory.EnumerateFiles(folder).Where(IsStartScript)
                    .OrderBy(path => ScriptOrder(Path.GetFileName(path))).ThenBy(Path.GetFileName, StringComparer.OrdinalIgnoreCase))
                {
                    ct.ThrowIfCancellationRequested();
                    if (ReadLinkedLauncher(root, script, initial) is not { } plan ||
                        target is not null && !target.Equals(plan.WorkingFolder, StringComparison.OrdinalIgnoreCase)) continue;
                    if (best is not null && !best.Plan.WorkingFolder.Equals(plan.WorkingFolder, StringComparison.OrdinalIgnoreCase))
                        return null;
                    best ??= new(plan, folder);
                }
            }
            // A conventional scripts folder can hold a launcher, but support scripts are not server roots.
            if (depth == 10 || Path.GetFileName(folder).Equals("scripts", StringComparison.OrdinalIgnoreCase)) continue;
            foreach (var child in Directory.EnumerateDirectories(folder).Order(StringComparer.OrdinalIgnoreCase))
            {
                var name = Path.GetFileName(child);
                if (Ignored.Contains(name, StringComparer.OrdinalIgnoreCase) && !name.Equals("scripts", StringComparison.OrdinalIgnoreCase)) continue;
                Storage.RejectLink(child);
                pending.Enqueue((child, depth + 1));
            }
        }
        return best;
    }

    static LaunchEntry? ReadLinkedLauncher(string root, string script, string initialFolder)
    {
        try
        {
            Storage.RejectLink(script);
            var plan = ReadScript(root, script, initialFolder);
            if (plan is not { ScriptIsSimple: true } || plan.WorkingFolder.Equals(initialFolder, StringComparison.OrdinalIgnoreCase))
                return null;
            if (plan.Kind == EntryKind.Jar)
            {
                var work = plan.WorkingFolder == "." ? root : Storage.Within(root, plan.WorkingFolder);
                if (plan.File.EndsWith("-installer.jar", StringComparison.OrdinalIgnoreCase) ||
                    ReadJar(Storage.Within(work, plan.File)) is not { Main.Length: > 0, Java: > 0 }) return null;
            }
            else if (plan.Kind != EntryKind.ClassPath &&
                !(plan.Kind == EntryKind.Arguments && IsLoaderArgumentFile(plan.File))) return null;
            return plan with { OriginalScript = Path.GetRelativePath(root, script) };
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException) { return null; }
    }
}
