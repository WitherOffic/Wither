using System.Buffers;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using System.Security.Cryptography;
using System.Security.Principal;
using Microsoft.Win32;
using WitherServerManager;

namespace WitherSetup;

internal sealed record SetupPaths(string Local, string Programs, string Desktop, string RegistryKey)
{
    internal static SetupPaths Current() => new(
        Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
        Environment.GetFolderPath(Environment.SpecialFolder.Programs),
        Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory),
        @"Software\Microsoft\Windows\CurrentVersion\Uninstall\Wither");
    internal string DefaultInstall => Path.Combine(Local, "Programs", "Wither");
    internal string Data => Path.Combine(Local, "Wither", "data");
}
internal sealed record SetupOptions(string Install, bool DesktopShortcut, string? Portable, InstalledWither? Upgrade = null, bool Force = false);
internal sealed record InstalledWither(string Folder, string Id, Version Version);
internal sealed record SetupProgress(int Percent, string Message);
internal sealed record SetupResult(string Exe, bool Imported, string? RecoveryFolder = null);
internal sealed record PortableSource(string Folder, string Version);

internal static partial class SetupEngine
{
    internal const string Exe = "Wither.exe", RemoveExe = "WitherUninstall.exe";
    static readonly Version MinimumInstallerAware = new(0, 27, 30);

    internal static InstalledWither? InspectInstalled(SetupPaths paths)
    {
        using var reg = Registry.CurrentUser.OpenSubKey(paths.RegistryKey);
        if (reg is null) return null;
        if (reg.GetValue("InstallLocation") is not string location ||
            reg.GetValue("WitherId") is not string id ||
            (reg.GetValue("DisplayName") as string) != "Wither")
            throw new IOException("Запись установленного Wither повреждена. Ничего не изменено.");
        string target = ValidateTarget(paths, location);
        string launcher = Path.Combine(target, Exe);
        RejectLinks(launcher);
        RejectLinks(Path.Combine(target, RemoveExe));
        var info = FileVersionInfo.GetVersionInfo(launcher);
        var uninstall = FileVersionInfo.GetVersionInfo(Path.Combine(target, RemoveExe));
        if (uninstall.OriginalFilename != RemoveExe || uninstall.InternalName != RemoveExe)
            throw new IOException("Не удалось подтвердить файл удаления Wither. Ничего не изменено.");
        if (info.ProductName != "Wither" || !IsLauncherImage(info) ||
            !Version.TryParse(info.ProductVersion, out var version) || version.Build < 0 ||
            version.Revision > 0)
            throw new IOException("Не удалось подтвердить версию установленного Wither.exe. Ничего не изменено.");
        // The launcher can self-update. Its executable is authoritative even when DisplayVersion is stale.
        return new(target, id, new Version(version.Major, version.Minor, version.Build));
    }

    internal static bool IsBridgeImage(FileVersionInfo info) =>
        info.ProductName == "Wither" && info.OriginalFilename == "Wither.exe" && info.InternalName == "Wither.exe" &&
        Version.TryParse(info.ProductVersion,out var version) && version >= new Version(0,31,0);

    static bool IsLauncherImage(FileVersionInfo info) => IsBridgeImage(info) ||
        (info.OriginalFilename == "WitherServerManager.dll" && info.InternalName == "WitherServerManager.dll");

    internal static void CheckInstallIntent(InstalledWither? installed, SetupOptions options)
    {
        if (installed != options.Upgrade)
            throw new IOException("Состояние установки изменилось. Закрой и заново открой установщик.");
        if (installed is null)
        {
            if (options.Force) throw new IOException("Принудительное обновление доступно только для установленного Wither.");
            return;
        }
        if (options.Portable is not null || !Equal(options.Install, installed.Folder))
            throw new IOException("Обновление возможно только в зарегистрированной папке и без переноса данных.");
        if (installed.Version > SetupPayload.Version || (installed.Version == SetupPayload.Version && !options.Force))
            throw new IOException(installed.Version == SetupPayload.Version ? "Эта версия Wither уже установлена." :
                "Установлен Wither новее этого установщика. Старую версию не накладываю.");
    }

    internal static string Normalize(string input)
    {
        var path = Environment.ExpandEnvironmentVariables(input.Trim().Trim('"'));
        if (!Path.IsPathFullyQualified(path) || path.StartsWith(@"\\", StringComparison.Ordinal))
            throw new IOException("Выбери обычную локальную папку на диске.");
        string full = Path.TrimEndingDirectorySeparator(Path.GetFullPath(path));
        var root = Path.GetPathRoot(full)!;
        if (Equal(full, root) || new DriveInfo(root).DriveType != DriveType.Fixed ||
            full.AsSpan(root.Length).Contains(':'))
            throw new IOException("Выбери отдельную папку на локальном диске, не корень диска.");
        RejectLinks(full);
        return full;
    }

    internal static void RejectLinks(string path)
    {
        for (string? p = path; p is not null; p = Path.GetDirectoryName(p))
        {
            try
            {
                if ((File.GetAttributes(p) & FileAttributes.ReparsePoint) != 0)
                    throw new IOException("Папка или файл является ссылкой. Выбери обычную папку.");
            }
            catch (Exception ex) when (ex is FileNotFoundException or DirectoryNotFoundException) { }
        }
    }

    static bool Equal(string a, string b) => string.Equals(a, b, StringComparison.OrdinalIgnoreCase);
    static bool Inside(string path, string root) => Equal(path, root) ||
        path.StartsWith(Path.TrimEndingDirectorySeparator(root) + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase);

    internal static string ValidateTarget(SetupPaths f, string input)
    {
        string target = Normalize(input);
        if (Inside(target, f.Data) || Inside(f.Data, target) ||
            new[] { Environment.GetFolderPath(Environment.SpecialFolder.Windows), Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),
                    Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86) }
                .Where(x => !string.IsNullOrEmpty(x)).Any(x => Inside(target, x)))
            throw new IOException("Папка программы не должна совпадать с данными, Windows или Program Files.");
        using var reg = Registry.CurrentUser.OpenSubKey(f.RegistryKey);
        if (reg is not null)
        {
            var known = reg.GetValue("InstallLocation") as string;
            var id = reg.GetValue("WitherId") as string;
            if (known is null || id is null || !Guid.TryParseExact(id, "N", out _) ||
                !Equal(Normalize(known), target) || !ReceiptMatches(target, id))
                throw new IOException("Wither уже зарегистрирован в другой папке или не удалось проверить старую установку.");
            if (!File.Exists(Path.Combine(target, Exe)) || !File.Exists(Path.Combine(target, RemoveExe)))
                throw new IOException("Файлы старой установки отсутствуют. Не перезаписываю её автоматически.");
        }
        else if (Directory.Exists(target) && Directory.EnumerateFileSystemEntries(target).Any() && !IsRecoverableUpdateRemainder(f, target))
            throw new IOException("Выбери новую или пустую папку. Чужие файлы не будут перезаписаны.");
        return target;
    }

    // Old uninstallers could leave the launcher's inert update log and rollback copy.
    // Permit only the default registered install path and exact known files. Never follow a link
    // or move a live stage (the worker executable and all in-flight markers are deliberately excluded).
    static bool IsRecoverableUpdateRemainder(SetupPaths f, string target)
        => Equal(target, f.DefaultInstall) && ReadInertUpdateTree(target) is not null;

    static Dictionary<string, string[]>? ReadInertUpdateTree(string target)
    {
        if (!Directory.Exists(target)) return null;
        RejectLinks(target);
        var stages = new DirectoryInfo(target).EnumerateFileSystemInfos().Take(17).ToArray();
        if (stages.Length is 0 or > 16) return null;
        const string prefix = ".wither-update-";
        var allowed = new HashSet<string>(StringComparer.OrdinalIgnoreCase) { "target.name", "update.log", "previous.exe" };
        var validated = new Dictionary<string, string[]>(StringComparer.OrdinalIgnoreCase);
        foreach (var item in stages)
        {
            RejectLinks(item.FullName);
            if (item is not DirectoryInfo directory || !item.Name.StartsWith(prefix, StringComparison.Ordinal) ||
                !Guid.TryParseExact(item.Name[prefix.Length..], "N", out _)) return null;
            var files = directory.EnumerateFileSystemInfos().Take(4).ToArray();
            if (files.Length is 0 or > 3) return null;
            bool marker = false;
            foreach (var entry in files)
            {
                RejectLinks(entry.FullName);
                if (entry is not FileInfo file || !allowed.Contains(entry.Name)) return null;
                // Validate exclusivity as well as names; sharing violations fail recovery before the commit.
                using var read = file.Open(FileMode.Open, FileAccess.Read, FileShare.None);
                if (entry.Name.Equals("target.name", StringComparison.OrdinalIgnoreCase))
                {
                    if (read.Length != Exe.Length) return null;
                    using var reader = new StreamReader(read);
                    if (reader.ReadToEnd() != Exe) return null;
                    marker = true;
                }
                else if (entry.Name.Equals("previous.exe", StringComparison.OrdinalIgnoreCase))
                {
                    if (read.Length < 4096 || read.ReadByte() != 'M' || read.ReadByte() != 'Z') return null;
                    read.Dispose();
                    var version = FileVersionInfo.GetVersionInfo(file.FullName);
                    if (version.ProductName != "Wither" || !IsLauncherImage(version) ||
                        !Version.TryParse(version.ProductVersion, out _)) return null;
                }
            }
            if (!marker) return null;
            validated.Add(directory.FullName, files.Select(file => file.FullName).ToArray());
        }
        return validated;
    }

    static bool TryClearReinstallBackup(string backup)
    {
        try
        {
            if (ReadInertUpdateTree(backup) is not { } validated) return false;
            foreach (var (stage, files) in validated)
            {
                RejectLinks(stage);
                foreach (string path in files.OrderBy(path => Path.GetFileName(path) == "target.name"))
                {
                    RejectLinks(path);
                    File.Delete(path);
                }
                Directory.Delete(stage, recursive: false);
            }
            Directory.Delete(backup, recursive: false);
            return true;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or System.Security.SecurityException)
        { return false; }
    }

    internal static PortableSource InspectPortable(SetupPaths f, string input, string target)
    {
        if (string.IsNullOrWhiteSpace(input))
            throw new IOException("Укажи папку, где лежит портативный Wither.");
        string source = Normalize(input);
        if (!Directory.Exists(source))
            throw new IOException("Этой папки нет. Проверь путь или нажми «Обзор…».");
        string marker = Path.Combine(source, LauncherInstallLocation.Marker);
        RejectLinks(marker);
        if (File.Exists(marker) || Directory.Exists(marker))
            throw new IOException("Это установленный Wither, а не портативный.");
        if (Inside(source, target) || Inside(target, source) || Inside(f.Data, source) || Inside(source, f.Data))
            throw new IOException("Портативная копия должна лежать отдельно от папки установки и её данных.");

        string? foundVersion = null;
        bool hasNamedExe = false;
        foreach (var name in new[] { Exe, "WitherServerManager.exe" })
        {
            string file = Path.Combine(source, name);
            RejectLinks(file);
            if (!File.Exists(file)) continue;
            hasNamedExe = true;
            var info = FileVersionInfo.GetVersionInfo(file);
            if ((IsBridgeImage(info) || (info.ProductName is "Wither" or "Wither Server Manager" &&
                info.OriginalFilename == "WitherServerManager.dll" && info.InternalName == "WitherServerManager.dll")) &&
                Version.TryParse(info.ProductVersion?.Split('+', 2)[0], out var version) && version.Build >= 0)
            {
                foundVersion = version.ToString(3);
                break;
            }
        }
        if (foundVersion is null)
            throw new IOException(hasNamedExe
                ? "EXE найден, но Windows не распознала в нём Wither."
                : "В папке нет Wither.exe или WitherServerManager.exe.");

        string data = Path.Combine(source, "data");
        string config = Path.Combine(data, "config");
        RejectLinks(config);
        if (!Directory.Exists(config) || !HasPortableData(data))
            throw new IOException("Wither найден, но рядом нет распознанных данных. Выбери папку портативной копии со своими мирами и настройками.");
        return new(source, foundVersion);
    }

    static bool HasPortableData(string data)
    {
        foreach (var (relative, kind) in new[] { ("config/servers.json", JsonValueKind.Array), ("config/ui.json", JsonValueKind.Object),
                    ("config/journals.json", JsonValueKind.Object), ("game/instances.json", JsonValueKind.Array), ("game/profile.json", JsonValueKind.Object) })
        {
            string path = Path.Combine(data, relative.Replace('/', Path.DirectorySeparatorChar));
            RejectLinks(path);
            if (!File.Exists(path) || new FileInfo(path).Length > 4 * 1024 * 1024) continue;
            try
            {
                using var stream = File.OpenRead(path);
                using var json = JsonDocument.Parse(stream);
                if (json.RootElement.ValueKind == kind) return true;
            }
            catch (JsonException) { }
        }
        // Older builds and a new, already launched profile can have no saved JSON yet.
        return new[] { "logs", "runtimes", "servers", "backups", "cache" }.All(name =>
        {
            string path = Path.Combine(data, name);
            RejectLinks(path);
            return Directory.Exists(path);
        });
    }

    internal static IReadOnlyList<PortableSource> FindPortable(SetupPaths f, string target, string installerFolder, params string[] roots)
    {
        var result = new List<PortableSource>();
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        void Probe(string path)
        {
            try
            {
                if (!seen.Add(Normalize(path))) return;
                result.Add(InspectPortable(f, path, target));
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException or
                System.Security.SecurityException or NotSupportedException) { }
        }
        Probe(installerFolder);
        foreach (var location in roots.Where(path => !string.IsNullOrWhiteSpace(path)).Distinct(StringComparer.OrdinalIgnoreCase))
        {
            Probe(location);
            try
            {
                // Check only same-level folders with a Wither-like name; arbitrary locations use Browse.
                string root = Normalize(location);
                foreach (string candidate in Directory.EnumerateDirectories(root, "*", SearchOption.TopDirectoryOnly).Take(256)
                    .Where(p => Path.GetFileName(p).Contains("wither", StringComparison.OrdinalIgnoreCase)).Take(24))
                    Probe(candidate);
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException or
                System.Security.SecurityException or NotSupportedException) { }
        }
        return result;
    }

    internal static string ValidatePortable(SetupPaths f, string input, string target)
    {
        var source = InspectPortable(f, input, target);
        RejectLinks(Path.Combine(source.Folder, "data", "config", "manager.lock"));
        RequireEmptyImportDestination(f);
        return source.Folder;
    }

    internal static void RequireEmptyImportDestination(SetupPaths f)
    {
        if (Directory.Exists(f.Data) && Directory.EnumerateFileSystemEntries(f.Data).Any())
            throw new IOException("В установленной версии уже есть данные. Не буду их перезаписывать или смешивать с portable.");
    }

    static bool ReceiptMatches(string target, string id)
    {
        string file = Path.Combine(target, LauncherInstallLocation.Marker);
        RejectLinks(file);
        return File.Exists(file) && new FileInfo(file).Length == LauncherInstallLocation.MarkerPrefix.Length + 32 &&
               File.ReadAllText(file) == LauncherInstallLocation.MarkerPrefix + id;
    }

    internal static SetupResult Install(SetupPaths f, SetupOptions options, IProgress<SetupProgress>? report, CancellationToken ct)
    {
        if (SetupPayload.Version < MinimumInstallerAware) throw new IOException("Эта версия не поддерживает установленное хранилище.");
        using var transaction = new Mutex(false, @"Local\Wither.Setup." + Environment.UserName);
        bool locked;
        try { locked = transaction.WaitOne(0); } catch (AbandonedMutexException) { locked = true; }
        if (!locked) throw new IOException("Установка Wither уже запущена.");
        try
        {
            // Cover the check/copy window too: a portable app must not reopen halfway through migration.
            if (f.RegistryKey != SetupPaths.Current().RegistryKey)
                return InstallLocked(f, options, report, ct, allowReinstallRecovery: true);
            bool recovering = options.Upgrade is null && Equal(Normalize(options.Install), f.DefaultInstall) &&
                Directory.Exists(f.DefaultInstall) && Directory.EnumerateFileSystemEntries(f.DefaultInstall).Any();
            if (options.Portable is null && options.Upgrade is null && !recovering)
                return InstallLocked(f, options, report, ct, allowReinstallRecovery: false);
            using var user = WindowsIdentity.GetCurrent();
            var sid = user.User?.Value ?? Environment.UserName;
            var suffix = Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(sid)))[..24];
            using var launcher = new Mutex(false, @"Local\Wither.Desktop." + suffix);
            bool Acquire(int timeout)
            {
                try { return launcher.WaitOne(timeout); }
                catch (AbandonedMutexException) { return true; }
            }
            if (!Acquire(0))
            {
                if (options.Upgrade is not { } expected)
                    throw new IOException("Сначала выйди из Wither через трей или выбери «Обновить принудительно».");
                CheckInstallIntent(InspectInstalled(f), options);
                // Verify payload and active-server state before sending a shutdown request.
                SetupPayload.Verify();
                // An updated managed bridge can stop its own local server gracefully.
                // InstallLocked rechecks all server receipts before changing any files.
                if (!options.Force || !IsBridgeImage(FileVersionInfo.GetVersionInfo(Path.Combine(expected.Folder, Exe))))
                    RequireStoppedServers(f.Data);
                report?.Report(new(2, "Закрываем установленный Wither…"));
                SetupRunningLauncher.Close(f, expected, options.Force, () =>
                {
                    CheckInstallIntent(InspectInstalled(f), options);
                    RequireStoppedServers(f.Data);
                }, report, ct);
                if (!Acquire(3000)) throw new IOException("Wither успел запуститься заново. Обновление не начато.");
            }
            try { return InstallLocked(f, options, report, ct, allowReinstallRecovery: true); }
            finally { launcher.ReleaseMutex(); }
        }
        finally { transaction.ReleaseMutex(); }
    }

    static SetupResult InstallLocked(SetupPaths f, SetupOptions options, IProgress<SetupProgress>? report, CancellationToken ct, bool allowReinstallRecovery)
    {
        ct.ThrowIfCancellationRequested();
        int lastPercent = -1;
        string? lastMessage = null;
        void Phase(int p, string line)
        {
            if (p == lastPercent && line == lastMessage) return;
            (lastPercent, lastMessage) = (p, line);
            report?.Report(new(p, line));
        }
        Phase(4, "Проверяем папки и файлы…");
        var installed = InspectInstalled(f);
        CheckInstallIntent(installed, options);
        string target = ValidateTarget(f, options.Install);
        string? source = options.Portable is null ? null : ValidatePortable(f, options.Portable, target);
        using var sourceLock = source is null ? null : OpenPortableLock(source);
        if (source is not null) RequireStoppedServers(Path.Combine(source, "data"));
        if (installed is not null) RequireStoppedServers(f.Data);
        bool updating = installed is not null;
        string id = installed?.Id ?? Guid.NewGuid().ToString("N");
        string parent = Path.GetDirectoryName(target)!;
        string stage = Path.Combine(parent, ".wither-setup-" + Guid.NewGuid().ToString("N"));
        string dataStage = Path.Combine(Path.GetDirectoryName(f.Data)!, ".wither-migrate-" + Guid.NewGuid().ToString("N"));
        string main = Path.Combine(target, Exe), remove = Path.Combine(target, RemoveExe);
        string menuLink = Path.Combine(f.Programs, "Wither.lnk"), desktopLink = Path.Combine(f.Desktop, "Wither.lnk");
        string? menuStage = null, desktopStage = null, reinstallBackup = null;
        bool placed = false, dataPlaced = false, wroteRegistration = false, wroteMenu = false, wroteDesktop = false;
        bool keepRecovery = false, removedEmptyTarget = false, removedEmptyData = false, createdEmptyData = false;
        void Complete(string message)
        {
            // Progress is informational; after commit it cannot undo a successful transaction.
            try { Phase(100, message); }
            catch (Exception ex) { Debug.WriteLine(ex); }
        }
        Directory.CreateDirectory(parent);
        RejectLinks(parent);
        Directory.CreateDirectory(stage);
        try
        {
            ct.ThrowIfCancellationRequested();
            Phase(10, "Проверяем и распаковываем Wither…");
            SetupPayload.Extract(stage, fraction =>
            {
                ct.ThrowIfCancellationRequested();
                Phase(10 + (int)(fraction * (source is null ? 62 : 34)), "Распаковываем файлы программы…");
            });
            File.WriteAllText(Path.Combine(stage, LauncherInstallLocation.Marker), LauncherInstallLocation.MarkerPrefix + id, Encoding.ASCII);
            if (source is not null)
            {
                Phase(47, "Копируем сборки, миры и настройки…");
                RejectLinks(f.Data);
                Directory.CreateDirectory(dataStage);
                CopyData(Path.Combine(source, "data"), dataStage, ct, n =>
                    Phase(47 + (int)(35 * n), "Копируем сборки, миры и настройки…"));
            }
            ct.ThrowIfCancellationRequested();
            if (!updating)
            {
                RejectLinks(menuLink);
                if (options.DesktopShortcut) RejectLinks(desktopLink);
                menuStage = CreateLinkStage(menuLink, main, target);
                if (options.DesktopShortcut) desktopStage = CreateLinkStage(desktopLink, main, target);
            }
            ValidateTarget(f, target);
            CheckInstallIntent(InspectInstalled(f), options);
            ct.ThrowIfCancellationRequested();
            Phase(86, updating ? "Заменяем файлы Wither…" : "Завершаем установку и создаём ярлыки…");
            if (updating)
            {
                RejectLinks(main);
                RejectLinks(remove);
                using var registered = Registry.CurrentUser.OpenSubKey(f.RegistryKey, writable: true)
                    ?? throw new IOException("Запись установки исчезла. Обновление отменено.");
                if ((registered.GetValue("WitherId") as string) != id)
                    throw new IOException("Запись установки изменилась. Обновление отменено.");
                // Preserve data, shortcuts, and all registration choices; only the two binaries and displayed version change.
                File.Replace(Path.Combine(stage, Exe), main, Path.Combine(stage, "old-launcher"));
                File.Replace(Path.Combine(stage, RemoveExe), remove, Path.Combine(stage, "old-uninstaller"));
                registered.SetValue("DisplayVersion", SetupPayload.Version.ToString(3));
                // A previously registered launcher without a slot can enroll
                // after this ordinary manual replacement. Existing slots are
                // refused without touching the prior ownership receipt.
                _ = SetupRetailUpdateEnrollment.EnrollFreshInstall(f,target,id,SetupPayload.Version.ToString(3));
                Complete("Wither обновлён");
                return new(main, false);
            }
            else
            {
                if (Directory.Exists(target))
                {
                    if (Directory.EnumerateFileSystemEntries(target).Any())
                    {
                        if (!allowReinstallRecovery || !IsRecoverableUpdateRemainder(f, target))
                            throw new IOException("Папка установки изменилась. Чужие файлы не будут перезаписаны.");
                        RequireStoppedServers(f.Data);
                        string quarantine = Path.Combine(parent, ".wither-reinstall-" + Guid.NewGuid().ToString("N"));
                        RejectLinks(quarantine);
                        Directory.Move(target, quarantine);
                        reinstallBackup = quarantine;
                    }
                    else
                    {
                        Directory.Delete(target, recursive: false);
                        removedEmptyTarget = true;
                    }
                }
                Directory.Move(stage, target);
                placed = true;
            }
            if (source is not null)
            {
                RejectLinks(f.Data);
                if (Directory.Exists(f.Data))
                {
                    Directory.Delete(f.Data, recursive: false);
                    removedEmptyData = true;
                }
                Directory.Move(dataStage, f.Data);
                dataPlaced = true;
            }
            if (!Directory.Exists(f.Data))
            {
                RejectLinks(f.Data);
                Directory.CreateDirectory(f.Data);
                createdEmptyData = true;
            }
            wroteMenu = PublishLink(menuStage!, menuLink, main);
            if (desktopStage is not null) wroteDesktop = PublishLink(desktopStage, desktopLink, main);
            wroteRegistration = true;
            Register(f, target, id, options.DesktopShortcut || OwnedLink(desktopLink, main));
            // Only a new normal installation may reserve its approved update scope.
            // Disabled or refused enrollment never prevents manual install.
            // A fresh normal install may also reserve an owned slot.
            if (!updating && source is null && reinstallBackup is null)
                _=SetupRetailUpdateEnrollment.EnrollFreshInstall(f,target,id,SetupPayload.Version.ToString(3));
#if WITHER_UPDATE_SLOT_PROVISIONING
            if (!updating && source is null)
                SetupUpdateSlot.TryReserve(f,target,id,SetupPayload.Version.ToString(3),SetupPayload.Hashes().Launcher);
#endif
            if (reinstallBackup is not null && TryClearReinstallBackup(reinstallBackup))
                reinstallBackup = null;
            Complete("Wither готов");
            return new(main, source is not null, reinstallBackup);
        }
        catch
        {
            if (!updating)
            {
                if (wroteRegistration) Try(() => Registry.CurrentUser.DeleteSubKey(f.RegistryKey, false));
                if (wroteMenu) Try(() => File.Delete(menuLink));
                if (wroteDesktop) Try(() => File.Delete(desktopLink));
                if (placed)
                {
                    Try(() => File.Delete(main));
                    Try(() => File.Delete(remove));
                    Try(() => File.Delete(Path.Combine(target, LauncherInstallLocation.Marker)));
                    Try(() => Directory.Delete(target, recursive: false));
                }
                if (reinstallBackup is not null && !Directory.Exists(target) && !File.Exists(target))
                    Try(() => Directory.Move(reinstallBackup, target));
                if (removedEmptyTarget) Try(() => Directory.CreateDirectory(target));
            }
            else
            {
                Exception? rollbackError = null;
                try { Restore("old-launcher", main); }
                catch (Exception ex) { rollbackError = ex; }
                try { Restore("old-uninstaller", remove); }
                catch (Exception ex) { rollbackError ??= ex; }
                if (rollbackError is not null)
                {
                    keepRecovery = true;
                    throw new IOException($"Не удалось полностью отменить обновление. Резервные файлы оставлены в {stage}.", rollbackError);
                }
            }
            if (dataPlaced)
            {
                // Return only our newly imported tree to its staging path; the portable source was never changed.
                Directory.Move(f.Data, dataStage);
            }
            if (removedEmptyData) Directory.CreateDirectory(f.Data);
            if (createdEmptyData) Try(() => Directory.Delete(f.Data, recursive: false));
            throw;
        }
        finally
        {
            Try(() => { if (menuStage is not null) File.Delete(menuStage); });
            Try(() => { if (desktopStage is not null) File.Delete(desktopStage); });
            if (!keepRecovery) ClearStage(stage, ".wither-setup-");
            ClearStage(dataStage, ".wither-migrate-");
        }
        void Restore(string name, string dest)
        {
            string backup = Path.Combine(stage, name);
            if (File.Exists(backup)) File.Replace(backup, dest, null);
        }
    }

    static FileStream OpenPortableLock(string source)
    {
        var lockPath = Path.Combine(source, "data", "config", "manager.lock");
        try
        {
            if (File.Exists(lockPath))
                return new FileStream(lockPath, FileMode.Open, FileAccess.Read, FileShare.None);
            // A portable directory with no prior instance can still be imported. Use a scoped
            // read handle on the catalogue if it exists; don't create anything in the source.
            string catalogue = Path.Combine(source, "data", "config", "servers.json");
            return File.Open(File.Exists(catalogue) ? catalogue :
                File.Exists(Path.Combine(source, Exe)) ? Path.Combine(source, Exe) : Path.Combine(source, "WitherServerManager.exe"),
                FileMode.Open, FileAccess.Read, FileShare.Read);
        }
        catch (IOException) { throw new IOException("Сначала выйди из portable Wither через трей и останови игры и серверы."); }
    }

    static void RequireStoppedServers(string data)
    {
        string sessions = Path.Combine(data, "config", "sessions");
        RejectLinks(sessions);
        if (!Directory.Exists(sessions)) return;
        foreach (var lease in Directory.EnumerateFiles(sessions, "*.lock"))
        {
            RejectLinks(lease);
            try { using var file = File.Open(lease, FileMode.Open, FileAccess.Read, FileShare.None); }
            catch (IOException) { throw new IOException("Останови запущенные серверы Wither. Ничего не изменено."); }
        }
    }

    internal static void CopyData(string source, string destination, CancellationToken ct, Action<double> progress)
    {
        var files = new List<(string Source, string Destination, long Size)>();
        var transient = new HashSet<string>(StringComparer.OrdinalIgnoreCase)
        {
            "manager.lock", "session.lock", "session-record.json", "session.request",
            "microsoft-session.bin", "microsoft-session.bin.lock", "active-java-run.v1.bin",
            ".wither-launcher-window.lock"
        };
        ct.ThrowIfCancellationRequested();
        RejectLinks(source);
        RejectLinks(destination);
        if (Inside(destination, source) || Inside(source, destination) || !Directory.Exists(destination) ||
            Directory.EnumerateFileSystemEntries(destination).Any())
            throw new IOException("Для переноса нужна отдельная пустая временная папка.");
        long totalBytes = 0, copiedBytes = 0;
        Plan(source, destination, 0);
        var buffer = ArrayPool<byte>.Shared.Rent(1024 * 1024);
        try
        {
            foreach (var (from, to, size) in files)
            {
                ct.ThrowIfCancellationRequested();
                RejectLinks(from);
                RejectLinks(to);
                using var input = new FileStream(from, FileMode.Open, FileAccess.Read, FileShare.Read, 1, FileOptions.SequentialScan);
                if (input.Length != size) throw Changed();
                using var output = new FileStream(to, FileMode.CreateNew);
                long remaining = size;
                while (remaining > 0)
                {
                    ct.ThrowIfCancellationRequested();
                    int read = input.Read(buffer, 0, (int)Math.Min(buffer.Length, remaining));
                    if (read == 0) throw Changed();
                    output.Write(buffer, 0, read);
                    remaining -= read;
                    copiedBytes += read;
                    if (totalBytes > 0) progress(Math.Min(1, (double)copiedBytes / totalBytes));
                }
                if (input.ReadByte() != -1) throw Changed();
                ct.ThrowIfCancellationRequested();
            }
        }
        finally { ArrayPool<byte>.Shared.Return(buffer, clearArray: true); }
        if (copiedBytes != totalBytes) throw Changed();
        progress(1);
        ct.ThrowIfCancellationRequested();

        static IOException Changed() => new("Размер исходного файла изменился во время переноса.");

        void Plan(string from, string to, int depth)
        {
            if (depth > 128) throw new IOException("Слишком глубокая вложенность папок для переноса.");
            foreach (var item in new DirectoryInfo(from).EnumerateFileSystemInfos())
            {
                ct.ThrowIfCancellationRequested();
                if (depth == 0 && (Equal(item.Name, "cache") || Equal(item.Name, "runtimes") || Equal(item.Name, "sessions"))) continue;
                if (depth == 1 && Equal(Path.GetFileName(from), "config") && Equal(item.Name, "sessions")) continue;
                if (transient.Contains(item.Name)) continue;
                if ((item.Attributes & FileAttributes.ReparsePoint) != 0)
                    throw new IOException("В данных есть папка-ссылка. Перенос остановлен, исходные файлы не изменены.");
                var next = Path.Combine(to, item.Name);
                if (item is DirectoryInfo)
                {
                    RejectLinks(next);
                    Directory.CreateDirectory(next);
                    Plan(item.FullName, next, depth + 1);
                }
                else if (item is FileInfo file)
                {
                    totalBytes = checked(totalBytes + file.Length);
                    files.Add((file.FullName, next, file.Length));
                }
            }
        }
    }

    static void ClearStage(string path, string prefix)
    {
        if (!Path.GetFileName(path).StartsWith(prefix, StringComparison.Ordinal) ||
            !Guid.TryParseExact(Path.GetFileName(path)[prefix.Length..], "N", out _)) return;
        Try(() => { if (Directory.Exists(path)) { RejectLinks(path); Directory.Delete(path, recursive: true); } });
    }

    static void Register(SetupPaths f, string target, string id, bool desktop)
    {
        using var reg = Registry.CurrentUser.CreateSubKey(f.RegistryKey);
        string main = Path.Combine(target, Exe), uninstall = Path.Combine(target, RemoveExe);
        reg.SetValue("DisplayName", "Wither");
        reg.SetValue("DisplayVersion", SetupPayload.Version.ToString(3));
        reg.SetValue("Publisher", "WitherOffic");
        reg.SetValue("InstallLocation", target);
        reg.SetValue("DisplayIcon", main + ",0");
        reg.SetValue("WitherId", id);
        reg.SetValue("WitherDesktop", desktop ? 1 : 0, RegistryValueKind.DWord);
        reg.SetValue("UninstallString", "\"" + uninstall + "\"");
        reg.SetValue("NoModify", 1, RegistryValueKind.DWord);
        reg.SetValue("NoRepair", 1, RegistryValueKind.DWord);
        reg.SetValue("EstimatedSize", (int)(new FileInfo(main).Length / 1024), RegistryValueKind.DWord);
    }

    static string CreateLinkStage(string path, string exe, string workingDirectory)
    {
        if (string.IsNullOrWhiteSpace(Path.GetDirectoryName(path))) throw new IOException("Не найдена папка ярлыков Windows.");
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        if (File.Exists(path) && !OwnedLink(path, exe)) throw new IOException("Ярлык Wither уже занят другим приложением.");
        string stage = Path.Combine(Path.GetDirectoryName(path)!, ".wither-link-" + Guid.NewGuid().ToString("N") + ".lnk");
        WithLink(stage, link =>
        {
            link.TargetPath = exe;
            link.WorkingDirectory = workingDirectory;
            link.Description = "Wither";
            link.IconLocation = exe + ",0";
            link.Save();
            return true;
        });
        return stage;
    }
    static bool PublishLink(string stage, string path, string exe)
    {
        RejectLinks(path);
        if (File.Exists(path))
        {
            if (!OwnedLink(path, exe)) throw new IOException("Ярлык Wither уже занят другим приложением.");
            // Preserve a matching existing shortcut and any user settings it carries.
            return false;
        }
        File.Move(stage, path, overwrite: false);
        return true;
    }
    static bool OwnedLink(string path, string exe)
    {
        if (!File.Exists(path)) return false;
        RejectLinks(path);
        return WithLink(path, link => Equal((string)link.TargetPath, exe));
    }
    static bool WithLink(string path, Func<dynamic, bool> action)
    {
        object shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell", throwOnError: true)!)!;
        object? link = null;
        try { link = ((dynamic)shell).CreateShortcut(path); return action(link); }
        finally
        {
            if (link is not null) Marshal.FinalReleaseComObject(link);
            Marshal.FinalReleaseComObject(shell);
        }
    }

    static void Try(Action action)
    {
        try { action(); } catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or System.Security.SecurityException or COMException) { }
    }
}
