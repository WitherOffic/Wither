using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Windows.Controls;
using WitherServerManager;

internal static partial class UiChecks
{
    internal static Task RunJavaRecoveryAsync(string work, string java8, string java17) =>
        OnUiThreadAsync(() => CheckJavaRecoveryAsync(work, java8, java17), 45);

    internal static void CheckJavaMismatchDiagnostics()
    {
        const string line = "java.lang.UnsupportedClassVersionError: Runtime17 has been compiled by a more recent version of the Java Runtime " +
            "(class file version 61.0), this version of the Java Runtime only recognizes class file versions up to 52.0";
        var issue = ServerIssue.FromOutput(line);
        Check(issue is { Kind: ServerIssueKind.Java, RequiredJava: 17, ReportedJava: 8 } && issue.IsJavaVersionMismatch(8) &&
            !issue.IsJavaVersionMismatch(11), "The class-version evidence did not distinguish the actual launching runtime.");
        Check(ServerIssue.FromOutput(line.Replace("61.0", "61.65535")) is { RequiredJava: 0 } &&
            ServerIssue.FromOutput(line.Split(',')[0])?.IsJavaVersionMismatch(8) == false &&
            ServerIssue.FromOutput(line.Replace("52.0", "61.0"))?.IsJavaVersionMismatch(17) == false,
            "Preview, incomplete, or equal version errors scheduled an upgrade.");
        Console.WriteLine("Exact Java class compatibility diagnosis and conservative retry conditions verified.");
    }

    static async Task CheckJavaRecoveryAsync(string work, string java8, string java17)
    {
        var storage = new Storage(Path.Combine(work, "java-recovery-" + Guid.NewGuid().ToString("N")));
        var java = new JavaManager(storage);
        foreach (var (version, source) in new[] { (8, java8), (17, java17) }) Storage.CopyTree(source, java.Runtime(version));
        var pack = Path.Combine(storage.Home, "fixture");
        await ConsoleFixturePack.CreateAsync(pack);

        foreach (var name in new[] { "Runtime17", "Runtime21" })
            File.WriteAllText(Path.Combine(pack, name + ".java"), $"public final class {name} {{ }}");
        var compiler = new ProcessStartInfo("javac") { UseShellExecute = false, WorkingDirectory = pack };
        foreach (var arg in new[] { "--release", "17", "Runtime17.java", "Runtime21.java" }) compiler.ArgumentList.Add(arg);
        using (var child = Process.Start(compiler) ?? throw new IOException("Could not compile the JVM recovery fixture."))
        {
            await child.WaitForExitAsync();
            Check(child.ExitCode == 0, "JVM recovery fixture compilation failed.");
        }
        using (var zip = ZipFile.Open(Path.Combine(pack, "server.jar"), ZipArchiveMode.Update))
        {
            zip.CreateEntryFromFile(Path.Combine(pack, "Runtime17.class"), "Runtime17.class");
            var newer = File.ReadAllBytes(Path.Combine(pack, "Runtime21.class"));
            newer[7] = 65; // Give the otherwise empty class the Java 21 class file version.
            using var entry = zip.CreateEntry("Runtime21.class").Open();
            entry.Write(newer);
        }
        ServerFiles.Set(pack, "server-ip", "127.0.0.1");
        ServerFiles.Set(pack, "server-port", (ServerFiles.FindFreeGamePort(25587, new HashSet<int>()) ?? 25587).ToString());
        var auto = await AddFixtureAsync("Автоматическая Java", 0, "");
        var manual = await AddFixtureAsync("Ручная Java", 8, "");
        var exhausted = await AddFixtureAsync("Два разных требования", 0, " --load-fixture-class=Runtime21");
        var preflight = new List<Server>();
        foreach (var loader in new[] { "Fabric", "Quilt" })
        {
            File.WriteAllText(Path.Combine(pack, Installer.RecipeFile), System.Text.Json.JsonSerializer.Serialize(
                new Installer.Recipe("1.16.5", loader, "", 8, "server.jar")));
            var mods = Directory.CreateDirectory(Path.Combine(pack, "mods")).FullName;
            // Quilt can load the same Fabric metadata, as covered by the separate Quilt-specific fixtures.
            var path = Path.Combine(mods, "runtime-requirement.jar");
            if (!File.Exists(path))
            {
                using var archive = ZipFile.Open(path, ZipArchiveMode.Create);
                using var entry = new StreamWriter(archive.CreateEntry("fabric.mod.json").Open());
                entry.Write("""{"schemaVersion":1,"id":"runtime_requirement","version":"1.0.0","depends":{"java":">=17 <18"}}""");
            }
            preflight.Add(await AddFixtureAsync($"Требования модов {loader}", 0, ""));
        }
        storage.Save();

        var window = NewWindow(storage);
        window.Show();
        var view = (Dashboard)window.DataContext;
        try
        {
            await SettleAsync(window);
            var item = view.Servers.Single(x => x.Model.Id == auto.Id);
            Check(item.Pack.Java == 8, "The requisite Java version was not hidden behind a Java 8 main class.");
            Click(TileAction(window, "ServerToggle", item.Name));
            await ObserveAsync(() => item.Session.Ready && item.Session.ActiveJava == 17, () => view.Message, seconds: 14);
            var log = File.ReadAllText(storage.ServerLog(auto));
            Check(log.Contains("UnsupportedClassVersionError", StringComparison.Ordinal) &&
                log.Contains("Повторный запуск на Java 17", StringComparison.Ordinal) && item.OverviewJava.StartsWith("17 ·", StringComparison.Ordinal) &&
                auto.Java == 0 && item.RetryAt is null && item.ConsecutiveFailures == 0,
                "The automatic retry lost the original failure or changed the manual runtime setting.");
            Check(await item.Session.StopAsync() is { Saved: true, JavaVersion: 17, JavaRetry: true }, "The recovered Java process did not save on stop.");

            await VerifyFailedStartAsync(manual, expectedRequired: 17, expectedUsed: 8, attemptedUpgrade: false);
            await VerifyFailedStartAsync(exhausted, expectedRequired: 21, expectedUsed: 17, attemptedUpgrade: true);
            Console.WriteLine("A real Java 8 class-version failure retried successfully on Java 17. A pinned JVM and a second mismatch retained their actionable errors.");
            foreach (var model in preflight)
            {
                await GoToCatalogueAsync();
                var prepared = view.Servers.Single(x => x.Model.Id == model.Id);
                Check(prepared.Pack.Java == 17 && prepared.Pack.JavaEvidence.Contains("runtime-requirement.jar", StringComparison.Ordinal),
                    "Java 17 was not inferred from the mod before starting the server.");
                Click(TileAction(window, "ServerToggle", prepared.Name));
                await ObserveAsync(() => prepared.Session.Ready && prepared.Session.ActiveJava == 17, () => view.Message);
                Check(await prepared.Session.StopAsync() is { Saved: true, JavaVersion: 17, JavaRetry: false },
                    "A runtime declared by a mod still needed a retry to start.");
            }
            Console.WriteLine("Fabric and Quilt metadata selected portable Java 17 before the first attempt on running fixtures.");
        }
        finally
        {
            foreach (var item in view.Servers.Where(item => item.IsRunning)) await item.Session.StopAsync();
            window.Close();
        }

        async Task<Server> AddFixtureAsync(string name, int version, string additional)
        {
            File.WriteAllText(Path.Combine(pack, "run.bat"), "java -Xms128M -Xmx256M -Dfixture.java=17 -jar server.jar nogui " +
                "--load-fixture-class=Runtime17" + additional + "\r\npause\r\n");
            var created = await storage.ImportAsync(pack, name);
            created.EulaApproved = true; // Only the synthetic console fixture is run.
            created.Java = version;
            created.RestartOnCrash = true;
            ServerFiles.AcceptEula(storage.Root(created));
            return created;
        }

        async Task VerifyFailedStartAsync(Server model, int expectedRequired, int expectedUsed, bool attemptedUpgrade)
        {
            await GoToCatalogueAsync();
            var item = view.Servers.Single(x => x.Model.Id == model.Id);
            Click(TileAction(window, "ServerToggle", item.Name));
            await ObserveAsync(() => !view.Busy && item.LaunchIssue?.RequiredJava == expectedRequired &&
                view.Message.Contains($"Java {expectedRequired}", StringComparison.Ordinal), () => view.Message, seconds: 14);
            var result = SessionProtocol.ReadRecord(storage, model)?.Exit;
            Check(result is { WasReady: false } && result.JavaVersion == expectedUsed && result.JavaRetry == attemptedUpgrade &&
                item.PendingJavaRetry == 0 && item.RetryAt is null, "An explicit or exhausted runtime choice scheduled another retry.");
        }

        async Task GoToCatalogueAsync()
        {
            if (view.AtCatalogue) return;
            Click(Descendants(window).OfType<Button>().Single(button =>
                System.Windows.Automation.AutomationProperties.GetName(button) == "Каталог серверов"));
            await LayoutAsync(window);
        }
    }
}
