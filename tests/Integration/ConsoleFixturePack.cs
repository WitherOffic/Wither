using System.Diagnostics;
using System.IO;
using System.IO.Compression;

internal static class ConsoleFixturePack
{
    public static async Task CreateAsync(string source, bool pauses = false, bool quietReady = false)
    {
        Directory.CreateDirectory(source);
        var code = Path.Combine(AppContext.BaseDirectory, "ConsoleFixture.java");
        var compiler = new ProcessStartInfo("javac") { UseShellExecute = false, WorkingDirectory = source };
        foreach (var arg in new[] { "--release", "8", "-d", ".", code }) compiler.ArgumentList.Add(arg);
        using (var child = Process.Start(compiler) ?? throw new IOException("Could not start javac."))
        {
            await child.WaitForExitAsync();
            if (child.ExitCode != 0) throw new IOException("Could not compile test fixture.");
        }
        using (var zip = ZipFile.Open(Path.Combine(source, "server.jar"), ZipArchiveMode.Create))
        {
            using (var writer = new StreamWriter(zip.CreateEntry("META-INF/MANIFEST.MF").Open()))
                writer.Write("Manifest-Version: 1.0\r\nMain-Class: ConsoleFixture\r\n\r\n");
            zip.CreateEntryFromFile(Path.Combine(source, "ConsoleFixture.class"), "ConsoleFixture.class");
        }
        await File.WriteAllTextAsync(Path.Combine(source, "run.bat"), "java -Xms128M -Xmx256M -jar server.jar nogui" +
            (quietReady ? " --quiet-ready" : "") + "\r\n" +
            (pauses ? "@PAUSE >NUL\r\n" : ""));
    }
}
