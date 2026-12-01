using System.IO;
using WitherServerManager;

internal static class ConsoleChecks
{
    internal static void Run(Storage storage)
    {
        var model = new Server();
        var process = new ServerProcess(storage, model);
        process.AddLaunchLog("line before the large burst");
        var baseline = process.Snapshot(-1);
        process.AddLaunchLog("new one");
        process.AddLaunchLog("new two");
        var updates = process.Snapshot(baseline.Revision, delta: true);
        Check(updates is { ConsoleLineCount: 3, Lines: ["new one", "new two"] }, "The controller resent unchanged console lines.");
        Check(process.Snapshot(baseline.Revision) is { ConsoleLineCount: null, Lines.Length: 3 },
            "A controller client without delta support did not receive a full snapshot.");
        Check(process.Snapshot(updates.Revision, delta: true) is { Lines: null }, "An idle console sent its text again.");
        for (int i = 0; i < 2048; i++) process.AddLaunchLog($"sample {i}");
        var full = process.Snapshot(updates.Revision, delta: true);
        Check(full is { ConsoleLineCount: null, Lines.Length: 2000 } && full.Lines[^1] == "sample 2047",
            "A lagging client did not recover to the bounded tail.");
        Check(File.ReadLines(storage.ServerLog(model)).First() == "line before the large burst",
            "Evicting old console text truncated the persisted log.");
        var longLine = new string('x', 12000) + "end of the original line";
        process.AddLaunchLog(longLine);
        Check(process.Snapshot(full.Revision, delta: true).Lines?.Single().EndsWith(" …", StringComparison.Ordinal) == true &&
            File.ReadLines(storage.ServerLog(model)).Last() == longLine, "The full on-disk log truncated a long line.");
        Console.WriteLine("Incremental console messages, full-snapshot compatibility and rollover recovery verified.");
    }

    static void Check(bool condition, string message)
    {
        if (!condition) throw new InvalidOperationException(message);
    }
}
