using System.Buffers.Binary;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.AccessControl;
using System.Security.Principal;
using System.Text;
using Microsoft.Win32.SafeHandles;

namespace WitherServerManager;

internal sealed class JavaLaunchPaths : IDisposable
{
    const string FileAliasPrefix = ".wither-java-";
    readonly string portable;
    readonly List<(string Source, string Alias)> mappings = [];
    readonly List<string> junctions = [];
    readonly List<string> fileAliases = [];
    string? directory;
    string? adaptedArguments;

    JavaLaunchPaths(string portable) => this.portable = portable;

    internal static JavaLaunchPaths? Prepare(ProcessStartInfo info, string portable, string? unixLoaderArguments = null)
    {
        if (!OperatingSystem.IsWindows()) return null;
        var runtime = info.Environment["JAVA_HOME"]!;
        var work = info.WorkingDirectory;
        if (unixLoaderArguments is null && IsAscii(runtime) && IsAscii(work) && info.ArgumentList.All(IsAscii) &&
            (!info.Environment.TryGetValue("WITHER_STARTUP", out var batch) || batch is null || IsAscii(batch))) return null;

        int loaderIndex = unixLoaderArguments is null ? -1 : info.ArgumentList.IndexOf("@" + unixLoaderArguments);
        var adapted = unixLoaderArguments is null ? null :
            PackInspector.ReadUnixLoaderArguments(work, Path.GetRelativePath(work, unixLoaderArguments));
        if (unixLoaderArguments is not null && (loaderIndex < 0 || adapted is null))
            throw new ServerLaunchException(new(ServerIssueKind.Entry,
                "Не удалось подготовить unix_args.txt для Windows. Проверьте библиотеки сборки или выберите другой файл запуска."));
        var scope = new JavaLaunchPaths(Path.TrimEndingDirectorySeparator(Path.GetFullPath(portable)));
        try
        {
            scope.AddIfNeeded(scope.portable, "profile");
            scope.AddIfNeeded(runtime, "runtime");
            scope.AddIfNeeded(work, "working");
            info.FileName = scope.Map(info.FileName);
            info.WorkingDirectory = scope.Map(work);
            info.Environment["JAVA_HOME"] = scope.Map(runtime);
            var previousBin = Path.Combine(runtime, "bin");
            if (info.Environment["PATH"] is { } path && path.StartsWith(previousBin + ';', StringComparison.OrdinalIgnoreCase))
                info.Environment["PATH"] = Path.Combine(scope.Map(runtime), "bin") + path[previousBin.Length..];
            if (info.Environment.TryGetValue("WITHER_STARTUP", out var script) && script is not null)
                info.Environment["WITHER_STARTUP"] = scope.Map(script);
            for (int i = 0; i < info.ArgumentList.Count; i++)
            {
                var argument = info.ArgumentList[i];
                if (i > 0 && info.ArgumentList[i - 1] is "-cp" or "-classpath" or "--class-path")
                {
                    info.ArgumentList[i] = scope.MapClassPath(argument, i, work);
                    continue;
                }
                var argumentFile = argument.StartsWith('@');
                var argumentPath = argumentFile ? argument[1..] : argument;
                var launchFile = argumentFile || i > 0 && info.ArgumentList[i - 1] == "-jar";
                var mapped = scope.MapArgumentPath(argumentPath, $"arg{i}", launchFile ? work : null);
                info.ArgumentList[i] = argumentFile ? '@' + mapped : mapped;
            }
            if (adapted is not null)
                info.ArgumentList[loaderIndex] = "@" + scope.WriteLoaderArguments(adapted);
            return scope;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or Win32Exception)
        {
            scope.Dispose();
            throw new IOException(adapted is null
                ? "Windows не смогла создать временный путь для Java. Поместите Portable в папку с латинским именем или проверьте доступ к временным файлам."
                : "Windows не смогла подготовить временный файл аргументов загрузчика. Проверьте доступ к временной папке.", ex);
        }
    }

    string WriteLoaderArguments(string[] arguments)
    {
        directory ??= CreateWorkspace();
        adaptedArguments = Path.Combine(directory, "loader-win.args");
        using var writer = new StreamWriter(adaptedArguments, append: false, Encoding.ASCII);
        foreach (var arg in arguments)
            writer.WriteLine("\"" + arg.Replace("\\", "\\\\").Replace("\"", "\\\"") + "\"");
        return adaptedArguments;
    }

    void AddIfNeeded(string source, string name)
    {
        source = Path.TrimEndingDirectorySeparator(Path.GetFullPath(source));
        if (IsAscii(Map(source))) return;
        if (ShortAsciiPath(source) is { } shortPath)
        {
            mappings.Add((source, shortPath));
            return;
        }
        directory ??= CreateWorkspace();
        var link = Path.Combine(directory, name);
        Directory.CreateDirectory(link);
        junctions.Add(link);
        CreateJunction(link, source);
        mappings.Add((source, link));
    }

    string Map(string value)
    {
        if (!Path.IsPathFullyQualified(value)) return value;
        var normal = value.Replace('/', '\\');
        for (var index = mappings.Count - 1; index >= 0; index--)
        {
            var (source, alias) = mappings[index];
            if (string.Equals(normal, source, StringComparison.OrdinalIgnoreCase)) return alias;
            if (normal.StartsWith(source + '\\', StringComparison.OrdinalIgnoreCase)) return alias + normal[source.Length..];
        }
        return value;
    }

    string MapClassPath(string value, int index, string work)
    {
        var paths = value.Split(Path.PathSeparator);
        for (int i = 0; i < paths.Length; i++)
        {
            bool wildcard = Path.GetFileName(paths[i]) == "*";
            var path = wildcard ? Path.GetDirectoryName(paths[i]) ?? "" : paths[i];
            if (wildcard && !Path.IsPathFullyQualified(path)) continue;
            var mapped = MapArgumentPath(path, $"classpath{index}-{i}", wildcard ? null : work);
            paths[i] = wildcard ? Path.Combine(mapped, "*") : mapped;
        }
        return string.Join(Path.PathSeparator, paths);
    }

    string MapArgumentPath(string value, string alias, string? launchDirectory = null)
    {
        var mapped = Map(value);
        if (IsAscii(mapped)) return mapped;
        if (!Path.IsPathFullyQualified(value))
        {
            if (launchDirectory is null || Path.IsPathRooted(value)) return mapped;
            value = Path.GetFullPath(value, launchDirectory);
        }
        var original = Path.GetFullPath(value);
        if (!IsWithin(portable, original)) return mapped;
        if (ShortAsciiPath(mapped) is { } shortPath) return shortPath;
        if (Directory.Exists(original)) AddIfNeeded(original, alias);
        else if (File.Exists(original))
        {
            AddIfNeeded(Path.GetDirectoryName(original)!, alias);
            if (launchDirectory is not null && !IsAscii(Map(original))) return Map(CreateFileAlias(original));
        }
        return Map(original);
    }

    string CreateFileAlias(string source)
    {
        source = Storage.Within(portable, Path.GetRelativePath(portable, source));
        // A JAR's manifest Class-Path is resolved relative to that JAR, so keep its alias beside the original.
        var extension = Path.GetExtension(source);
        var alias = Path.Combine(Path.GetDirectoryName(source)!, FileAliasPrefix + Guid.NewGuid().ToString("N") +
            (IsAscii(extension) ? extension : ""));
        var attributes = File.GetAttributes(source);
        if ((attributes & FileAttributes.ReadOnly) == 0 && CreateHardLink(alias, source, IntPtr.Zero))
        {
            fileAliases.Add(alias);
            return alias;
        }
        using var input = File.OpenRead(source);
        Storage.RequireSpace(alias, input.Length);
        using var output = new FileStream(alias, FileMode.CreateNew, FileAccess.Write, FileShare.None);
        fileAliases.Add(alias);
        input.CopyTo(output);
        return alias;
    }

    internal static bool IsFileAlias(string path)
    {
        var name = Path.GetFileNameWithoutExtension(path);
        return name.StartsWith(FileAliasPrefix, StringComparison.Ordinal) &&
            Guid.TryParseExact(name.AsSpan(FileAliasPrefix.Length), "N", out _);
    }

    static bool IsWithin(string parent, string path) => string.Equals(parent, path, StringComparison.OrdinalIgnoreCase) ||
        path.StartsWith(Path.EndsInDirectorySeparator(parent) ? parent : parent + '\\', StringComparison.OrdinalIgnoreCase);

    string CreateWorkspace()
    {
        var bases = new List<string> { Path.GetTempPath() };
        for (var parent = Directory.GetParent(portable); parent is not null; parent = parent.Parent) bases.Add(parent.FullName);
        bases.Add(Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData));
        using var identity = WindowsIdentity.GetCurrent();
        var user = identity.User ?? throw new IOException("Windows не вернула идентификатор пользователя.");
        var security = new DirectorySecurity();
        security.SetAccessRuleProtection(isProtected: true, preserveInheritance: false);
        security.AddAccessRule(new FileSystemAccessRule(user, FileSystemRights.FullControl,
            InheritanceFlags.ContainerInherit | InheritanceFlags.ObjectInherit, PropagationFlags.None, AccessControlType.Allow));
        foreach (var parent in bases.Distinct(StringComparer.OrdinalIgnoreCase))
        {
            if (parent.Length == 0) continue;
            var full = Path.TrimEndingDirectorySeparator(Path.GetFullPath(parent));
            if (IsWithin(portable, full)) continue;
            var ascii = IsAscii(parent) ? parent : ShortAsciiPath(parent);
            if (ascii is null) continue;
            try
            {
                var drive = new DriveInfo(Path.GetPathRoot(ascii)!);
                if (drive.DriveFormat is not ("NTFS" or "ReFS")) continue;
                var created = new DirectoryInfo(Path.Combine(ascii, "wither-java-" + Guid.NewGuid().ToString("N")));
                created.Create(security);
                return created.FullName;
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException or Win32Exception) { }
        }
        throw new IOException("Не найдена доступная папка Windows для временной ссылки.");
    }

    static bool IsAscii(string value) => value.All(character => char.IsAscii(character));

    static string? ShortAsciiPath(string path)
    {
        var required = GetShortPathName(path, null, 0);
        if (required is 0 or > 32768) return null;
        var buffer = new StringBuilder((int)required);
        var length = GetShortPathName(path, buffer, required);
        var result = length > 0 && length < required ? buffer.ToString() : null;
        return result is not null && IsAscii(result) ? Path.TrimEndingDirectorySeparator(result) : null;
    }

    static void CreateJunction(string link, string target)
    {
        const uint mountPointTag = 0xA0000003;
        const uint setReparsePoint = 0x000900A4;
        const uint openReparsePoint = 0x00200000;
        const uint backupSemantics = 0x02000000;
        const uint genericWrite = 0x40000000;
        var substitute = target.StartsWith(@"\\", StringComparison.Ordinal) ? @"\??\UNC\" + target[2..] : @"\??\" + target;
        var substituteLength = Encoding.Unicode.GetByteCount(substitute);
        var printLength = Encoding.Unicode.GetByteCount(target);
        var names = Encoding.Unicode.GetBytes(substitute + '\0' + target + '\0');
        if (names.Length + 16 > 16 * 1024) throw new IOException("Путь к папке слишком длинный для временной ссылки Windows.");
        var buffer = new byte[16 + names.Length];
        // REPARSE_DATA_BUFFER for a mount point. Offsets are relative to the first WCHAR of PathBuffer.
        BinaryPrimitives.WriteUInt32LittleEndian(buffer, mountPointTag);
        BinaryPrimitives.WriteUInt16LittleEndian(buffer.AsSpan(4), (ushort)(8 + names.Length));
        BinaryPrimitives.WriteUInt16LittleEndian(buffer.AsSpan(10), (ushort)substituteLength);
        BinaryPrimitives.WriteUInt16LittleEndian(buffer.AsSpan(12), (ushort)(substituteLength + 2));
        BinaryPrimitives.WriteUInt16LittleEndian(buffer.AsSpan(14), (ushort)printLength);
        names.CopyTo(buffer, 16);
        using var handle = CreateFile(link, genericWrite, 7, IntPtr.Zero, 3, openReparsePoint | backupSemantics, IntPtr.Zero);
        if (handle.IsInvalid || !DeviceIoControl(handle, setReparsePoint, buffer, buffer.Length,
            IntPtr.Zero, 0, out _, IntPtr.Zero)) throw new Win32Exception(Marshal.GetLastWin32Error());
    }

    public void Dispose()
    {
        foreach (var file in fileAliases)
        {
            try { File.Delete(file); }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
        }
        if (adaptedArguments is not null)
        {
            try { File.Delete(adaptedArguments); }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
        }
        foreach (var link in junctions) RemoveEmptyDirectory(link);
        if (directory is not null) RemoveEmptyDirectory(directory);
    }

    static void RemoveEmptyDirectory(string path)
    {
        // Non-recursive deletion of a junction removes the link itself, never its contents.
        try { Directory.Delete(path, recursive: false); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
    }

    [DllImport("kernel32.dll", EntryPoint = "GetShortPathNameW", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern uint GetShortPathName(string path, StringBuilder? output, uint size);

    [DllImport("kernel32.dll", EntryPoint = "CreateHardLinkW", CharSet = CharSet.Unicode, SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    static extern bool CreateHardLink(string newName, string existing, nint reserved);

    [DllImport("kernel32.dll", EntryPoint = "CreateFileW", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern SafeFileHandle CreateFile(string path, uint access, uint share, IntPtr security, uint creation, uint flags, IntPtr template);

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    static extern bool DeviceIoControl(SafeFileHandle handle, uint code, byte[] input, int inputLength, IntPtr output,
        int outputLength, out int returned, IntPtr overlapped);
}
