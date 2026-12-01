using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using WitherServerManager;

internal static class ForgeStarterChecks
{
    internal static async Task RunAsync(Storage storage)
    {
        var work = Directory.CreateDirectory(Path.Combine(storage.Home, "Forge Starter fixture")).FullName;
        const string jarName = "minecraft_server-3.7.0.jar";
        using (var jar = ZipFile.Open(Path.Combine(work, jarName), ZipArchiveMode.Create))
        {
            using var manifest = new StreamWriter(jar.CreateEntry("META-INF/MANIFEST.MF").Open());
            manifest.Write("Manifest-Version: 1.0\r\nMain-Class: de.hellbz.forge.ServerStarter\r\nBuild-Jdk-Spec: 1.8\r\n\r\n");
        }
        File.WriteAllText(Path.Combine(work, "start_server.bat"), $"@echo off\r\njava -Xmx6024M -Xms1024M -jar {jarName} nogui\r\npause\r\n");
        var profile = Path.Combine(work, "forge-auto-install.txt");
        File.WriteAllText(profile, "minecraftVersion=1.20.1\nloaderType=forge\nloaderVersion=47.4.13\n");
        var item = await storage.ImportAsync(work);
        var root = storage.Root(item);
        Check(PackInspector.Inspect(root) is { Kind: PackKind.Server, Minecraft: "1.20.1", Loader: "Forge", LoaderVersion: "47.4.13",
            Java: 17, UsesForgeStarter: true, Entry: { Kind: EntryKind.Jar, File: jarName, ScriptPauses: true } },
            "Forge Server Starter was identified by its own version or Java 8 class format.");
        var target = Path.Combine(root, "forge-auto-install.txt");
        File.WriteAllText(target, "minecraftVersion=1.21.1\nloaderType=NeoForge\nloaderVersion=21.1.200\n");
        Check(PackInspector.Inspect(root) is { Loader: "NeoForge", LoaderVersion: "21.1.200", Java: 21 }, "NeoForge wrapper profile was ignored.");
        File.WriteAllText(target, "minecraftVersion=latest\nloaderType=Forge\nloaderVersion=latest\n");
        Check(PackInspector.Inspect(root) is { Minecraft: "", Java: 0 }, "Unknown target silently fell back to the wrapper JVM.");
        var message = ConsoleFrame.DisplayLine("[05:26:33] \u001b[31m[F-S-S/ERROR]\u001b[0m Java 17 or newer is required for Forge.");
        Check(!message.Contains('\u001b') && message.Contains("[F-S-S/ERROR] Java 17", StringComparison.Ordinal) &&
            ServerIssue.FromOutput(message) is { Kind: ServerIssueKind.Java }, "ANSI markers hid the actionable Java error.");
        Console.WriteLine("Forge Server Starter metadata, Java choice, and readable diagnostics verified.");
    }

    internal static async Task RunLiveAsync(Storage storage, JavaManager java, string source)
    {
        var info = PackInspector.Inspect(source);
        Check(info is { Minecraft: "1.20.1", Loader: "Forge", LoaderVersion: "47.4.13", Java: 17, Entry.Kind: EntryKind.Jar },
            "The original TerraFirmaGreg server pack did not resolve Java 17.");
        var stage = Directory.CreateDirectory(Path.Combine(storage.Home, "Isolated starter")).FullName;
        foreach (var name in new[] { "forge-auto-install.txt", info.Entry!.File })
            File.Copy(Storage.Within(source, name), Storage.Within(stage, name));
        var runtime = await java.EnsureAsync(info.Java);
        var start = JavaManager.ProcessInfo(runtime, stage);
        foreach (var arg in new[] { "-Xms128M", "-Xmx768M", "-jar", info.Entry.File, "nogui" }) start.ArgumentList.Add(arg);
        using var process = Process.Start(start) ?? throw new IOException("Could not start the real wrapper.");
        process.StandardInput.Close();
        using var deadline = new CancellationTokenSource(TimeSpan.FromMinutes(2));
        var stdout = process.StandardOutput.ReadToEndAsync(deadline.Token);
        var stderr = process.StandardError.ReadToEndAsync(deadline.Token);
        try
        {
            await process.WaitForExitAsync(deadline.Token);
            var logs = (await stdout) + (await stderr);
            Check(logs.Contains("Minecraft-Version 1.20.1 and Forge 47.4.13", StringComparison.Ordinal) &&
                logs.Contains("EULA", StringComparison.OrdinalIgnoreCase) && !logs.Contains("or newer is required", StringComparison.OrdinalIgnoreCase) &&
                !ServerFiles.AcceptedEula(stage), "The real Forge Starter did not pass Java validation and reach its EULA step.");
            Console.WriteLine("Original launcher: Minecraft 1.20.1, Forge 47.4.13, Java 17, reached EULA without accepting.");
        }
        finally { if (!process.HasExited) process.Kill(entireProcessTree: true); }
    }

    static void Check(bool value, string error)
    {
        if (!value) throw new InvalidOperationException(error);
    }
}
