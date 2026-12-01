using System.IO;
using WitherServerManager;

internal static class IdlePauseChecks
{
    internal static void Run(Storage storage)
    {
        var root = Directory.CreateDirectory(Path.Combine(storage.Home, "idle-pause")).FullName;
        var launch = new LaunchEntry(EntryKind.Jar, "server.jar", [], []);
        var pack = new PackInfo(PackKind.Server, "1.21.2", "Vanilla", "", 21, "", launch, []);
        foreach (var family in new[] { "Vanilla", "Fabric", "Quilt", "Forge", "NeoForge", "Paper", "Purpur" })
        {
            Check(IdleTickPause.ReadDelay(root, pack with { Loader = family, Minecraft = "1.21.1" }) is null,
                $"{family} pre-1.21.2 advertised native pause.");
            Check(IdleTickPause.ReadDelay(root, pack with { Loader = family }) == (family is "Paper" or "Purpur" ? 0 : 60),
                $"{family} default delay was incorrect.");
        }
        Check(IdleTickPause.ReadDelay(root, pack with { Loader = "Spigot" }) is null &&
            IdleTickPause.ReadDelay(root, pack with { Entry = launch with { Kind = EntryKind.Script } }) is null &&
            IdleTickPause.ReadDelay(root, pack with { Kind = PackKind.ClientPack }) is null, "An unknown launch advertised confirmed pause.");
        ServerFiles.Set(root, IdleTickPause.Property, "27");
        Check(IdleTickPause.ReadDelay(root, pack with { Loader = "Paper" }) == 27, "Configured Paper delay was ignored.");
        Check(IdleTickPause.Reported("[01:02:03] [Server thread/INFO] [minecraft/MinecraftServer]: Server empty for 27 seconds, pausing") &&
            !IdleTickPause.Reported("[01:02:03 INFO]: <Player> Server empty for 27 seconds, pausing"), "Pause detection read player chat as a server signal.");

        var args = Directory.CreateDirectory(Path.Combine(root, "libraries", "net", "minecraftforge", "forge", "1.21.11-61.2.4")).FullName;
        File.WriteAllText(Path.Combine(args, "win_args.txt"), "# test arguments");
        File.WriteAllText(Path.Combine(root, "forge-1.21.11-61.2.4-shim.jar"), "");
        var script = Path.Combine(root, "run.bat");
        File.WriteAllText(script, """
            @echo off
            REM An optional user_jvm_args.txt

            java -jar forge-1.21.11-61.2.4-shim.jar --onlyCheckJava
            if %ERRORLEVEL% NEQ 0 (
                echo.
                echo If you're struggling to fix the error above, ask for help on the forums or Discord mentioned in the readme.
                goto :exit
            )
            java @user_jvm_args.txt @libraries/net/minecraftforge/forge/1.21.11-61.2.4/win_args.txt %*
            :exit
            pause
            """);
        Check(PackInspector.ReadScript(root, script) is { Kind: EntryKind.Arguments, ScriptPauses: true, Arguments: ["nogui"] },
            "The Forge shim script did not resolve to its generated file.");
        File.AppendAllText(script, "\r\necho custom setup\r\n");
        Check(PackInspector.ReadScript(root, script)?.Kind == EntryKind.Script, "A customized script lost its setup command.");
        Console.WriteLine("Pause capability, defaults, log recognition and stock Forge shim detection verified.");
    }

    static void Check(bool value, string message)
    {
        if (!value) throw new InvalidOperationException(message);
    }
}
