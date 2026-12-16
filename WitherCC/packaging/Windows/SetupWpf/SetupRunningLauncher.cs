using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using WitherServerManager;

namespace WitherSetup;

internal static class SetupRunningLauncher
{
    internal static void Close(SetupPaths paths, InstalledWither installed, bool allowForce,
        Action verifyBeforeForce, IProgress<SetupProgress>? report, CancellationToken ct)
    {
        string resource = Path.Combine(paths.Data, "config", "manager.lock");
        SetupEngine.RejectLinks(resource);
        string launcher = Path.Combine(installed.Folder, SetupEngine.Exe);
        SetupEngine.RejectLinks(launcher);
        using var owner = FindOwner(resource, launcher);
        if (owner is null)
        {
            // The launcher could have completed an ordinary exit between the mutex and process checks.
            try { using var unlocked = File.Open(resource, FileMode.Open, FileAccess.Read, FileShare.None); return; }
            catch (FileNotFoundException) { return; }
            catch (DirectoryNotFoundException) { return; }
            catch (IOException) { throw Unverified(); }
        }
        ct.ThrowIfCancellationRequested();

        // The bridge owns the mutex. It must remain alive until its verified Qt child exits.
        bool managedBridge = SetupEngine.IsBridgeImage(FileVersionInfo.GetVersionInfo(launcher));
        EventWaitHandle? TryOpen(string name)
        {
            try { return EventWaitHandle.OpenExisting(name); }
            catch (WaitHandleCannotBeOpenedException) { return null; }
            catch (UnauthorizedAccessException) { return null; }
        }
        EventWaitHandle? request = managedBridge && allowForce
            ? TryOpen(@"Local\Wither.Setup.ForceClose." + installed.Id) : null;
        request ??= TryOpen(LauncherInstallLocation.MaintenanceEvent(installed.Id));

        if (request is not null)
        {
            using (request)
            {
                // Wither can consume a signal while temporarily busy, so resend at a bounded cadence.
                // Keep waiting on the original process handle even if the user opens a new Wither.
                // A managed force request may close a game and wait for an owned server to save.
                for (int attempt = 0; attempt < (managedBridge ? (allowForce ? 44 : 12) : 8); attempt++)
                {
                    ct.ThrowIfCancellationRequested();
                    if (owner.HasExited) return;
                    request.Set();
                    if (owner.WaitForExit(1000)) return;
                }
            }
        }

        if (owner.HasExited) return;
        if (managedBridge)
            throw new IOException("Wither не завершил работу. Установщик не трогал файлы. Сохрани данные и выйди из Wither через трей, затем повтори.");
        if (!allowForce)
            throw new IOException(request is null
                ? "Этот Wither не поддерживает безопасное закрытие из установщика. Выйди через трей или выбери «Обновить принудительно»."
                : "Wither не ответил на безопасное закрытие. Заверши операции, сохрани настройки и повтори или выбери «Обновить принудительно».");

        ct.ThrowIfCancellationRequested();
        verifyBeforeForce(); // Recheck the registered installation and live-server guard after waiting.
        if (owner.HasExited) return;
        using var current = FindOwner(resource, launcher);
        if (owner.HasExited) return;
        if (current is null || current.Id != owner.Id || current.StartTime != owner.StartTime) throw Unverified();
        report?.Report(new(3, "Закрываем только окно Wither. Запущенная игра останется открытой…"));
        ct.ThrowIfCancellationRequested();
        try { owner.Kill(entireProcessTree: false); }
        catch (Exception ex) when (ex is Win32Exception or InvalidOperationException)
        {
            if (owner.HasExited) return;
            throw new IOException("Windows не разрешила закрыть Wither. Обновление не начато.", ex);
        }
        if (!owner.WaitForExit(5000))
            throw new IOException("Не удалось дождаться закрытия Wither. Обновление не начато.");
    }

    static IOException Unverified() =>
        new("Не удалось подтвердить, что запущен именно установленный Wither. Закрой лаунчер через трей и повтори.");

    internal static Process? FindOwner(string resource, string executable)
    {
        if (!File.Exists(resource)) return null;
        var entries = UsersOfFile(resource);
        if (entries.Length != 1) return null;
        var info = entries[0];
        using var self = Process.GetCurrentProcess();
        if (info.Session != self.SessionId || info.Owner.Pid == self.Id) return null;
        Process? process = null;
        try
        {
            process = Process.GetProcessById(info.Owner.Pid);
            _ = process.Handle; // Keep a handle to the original process, not only its PID.
            long time = ((long)info.Owner.Creation.dwHighDateTime << 32) | (uint)info.Owner.Creation.dwLowDateTime;
            if (process.HasExited || process.StartTime.ToUniversalTime().ToFileTimeUtc() != time ||
                !string.Equals(process.MainModule?.FileName, executable, StringComparison.OrdinalIgnoreCase)) return null;
            var found = process;
            process = null;
            return found;
        }
        catch (Exception ex) when (ex is ArgumentException or InvalidOperationException or Win32Exception) { return null; }
        finally { process?.Dispose(); }
    }

    static Info[] UsersOfFile(string file)
    {
        const int more = 234;
        Check(RmStartSession(out uint session, 0, new StringBuilder(33)));
        try
        {
            Check(RmRegisterResources(session, 1, [file], 0, 0, 0, 0));
            uint count = 0;
            int code = RmGetList(session, out uint need, ref count, null, out _);
            if (code == 0) return [];
            if (code != more || need is 0 or > 32) throw new Win32Exception(code);
            var results = new Info[need];
            count = need;
            Check(RmGetList(session, out _, ref count, results, out _));
            return results[..(int)count];
        }
        finally { RmEndSession(session); }

        static void Check(int result) { if (result != 0) throw new Win32Exception(result); }
    }

    [StructLayout(LayoutKind.Sequential)]
    struct Identity
    {
        public int Pid;
        public System.Runtime.InteropServices.ComTypes.FILETIME Creation;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct Info
    {
        public Identity Owner;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)] public string Name;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 64)] public string Service;
        public uint Type, Status, Session;
        [MarshalAs(UnmanagedType.Bool)] public bool Restartable;
    }

    [DllImport("rstrtmgr.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    static extern int RmStartSession(out uint session, uint flags, StringBuilder key);
    [DllImport("rstrtmgr.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    static extern int RmRegisterResources(uint session, uint files, string[] paths, uint applications, nint app,
        uint services, nint service);
    [DllImport("rstrtmgr.dll", ExactSpelling = true)]
    static extern int RmGetList(uint session, out uint needed, ref uint count, [In, Out] Info[]? apps, out uint reasons);
    [DllImport("rstrtmgr.dll", ExactSpelling = true)]
    static extern int RmEndSession(uint session);
}

