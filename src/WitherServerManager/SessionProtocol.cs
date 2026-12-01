using System.Buffers.Binary;
using System.Diagnostics;
using System.IO;
using System.IO.Pipes;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace WitherServerManager;

internal sealed record ProcessIdentity(int Id, long StartTicks)
{
    public static ProcessIdentity From(Process process) => new(process.Id, process.StartTime.ToUniversalTime().Ticks);

    public Process? Open()
    {
        Process? process = null;
        try
        {
            process = Process.GetProcessById(Id);
            if (!process.HasExited && process.StartTime.ToUniversalTime().Ticks == StartTicks) return process;
        }
        catch (Exception ex) when (ex is ArgumentException or InvalidOperationException or System.ComponentModel.Win32Exception) { }
        process?.Dispose();
        return null;
    }

    public bool IsAlive()
    {
        using var process = Open();
        return process is not null;
    }
}

internal sealed record SessionRecord(string Key, string Installation, ProcessIdentity Owner, ProcessIdentity? Child, string WorkingFolder,
    ServerExit? Exit = null, LaunchHeap? Heap = null, int JavaVersion = 0, ProcessIdentity? Manager = null);
internal sealed record SessionLaunch(string Java, string WorkingDirectory, string NetworkDirectory, string? Batch,
    string[] Arguments, string[] InitialLog, HeapRequest? Heap = null, int JavaVersion = 0, bool JavaRetry = false,
    string? UnixLoaderArguments = null, AutomaticLocalPort? AutomaticPort = null, bool PortRetry = false, bool TrackTicks = true);
internal sealed record SessionRequest(string Action, long Revision = -1, string? Line = null, bool ConsoleDelta = false);
internal sealed record SessionSnapshot(bool Ready, DateTimeOffset? Started, string Error, Metrics Metrics,
    string[] Players, long Revision, string[]? Lines, NetworkObservation? Network = null, string? BackupOperation = null,
    IdleTickState TickPause = IdleTickState.Unobserved, int? ConsoleLineCount = null);
internal sealed record SessionReply(string? Error = null, SessionSnapshot? Snapshot = null, ServerIssue? Issue = null);
internal sealed record BackupStopStatus(string Session, string? Operation);

internal static class SessionProtocol
{
    const int MaxMessage = 4 * 1024 * 1024;
    const PipeOptions Options = PipeOptions.Asynchronous | PipeOptions.CurrentUserOnly;
    public const string HostArgument = "--server-session-host";

    public static string SetupPipe(string key) => $"WitherServerManager.setup.{key}";
    public static string CommandPipe(string key) => $"WitherServerManager.session.{key}";
    public static string Installation(Storage storage) => Convert.ToHexString(
        SHA256.HashData(Encoding.UTF8.GetBytes(Path.TrimEndingDirectorySeparator(storage.Home).ToUpperInvariant())));

    public static NamedPipeServerStream Listen(string name) =>
        new(name, PipeDirection.InOut, 1, PipeTransmissionMode.Byte, Options);

    public static async Task<NamedPipeClientStream> ConnectAsync(string name, CancellationToken ct)
    {
        var pipe = new NamedPipeClientStream(".", name, PipeDirection.InOut, Options);
        try
        {
            await pipe.ConnectAsync(ct).ConfigureAwait(false);
            return pipe;
        }
        catch { pipe.Dispose(); throw; }
    }

    internal static Process OpenSetupOwner(NamedPipeClientStream setup)
    {
        if (!GetNamedPipeServerProcessId(setup.SafePipeHandle, out uint pid) || pid == (uint)Environment.ProcessId)
            throw new IOException("Не удалось определить процесс менеджера.");
        Process? parent = null;
        try
        {
            parent = Process.GetProcessById((int)pid);
            parent.EnableRaisingEvents = true;
            using var self = Process.GetCurrentProcess();
            if (!parent.HasExited && parent.StartTime <= self.StartTime) return parent;
        }
        catch (Exception ex) when (ex is ArgumentException or InvalidOperationException or System.ComponentModel.Win32Exception) { }
        parent?.Dispose();
        throw new IOException("Окно менеджера уже закрыто.");
    }

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool GetNamedPipeServerProcessId(Microsoft.Win32.SafeHandles.SafePipeHandle pipe, out uint processId);

    public static async Task WriteAsync<T>(Stream stream, T message, CancellationToken ct)
    {
        var content = JsonSerializer.SerializeToUtf8Bytes(message);
        if (content.Length is < 1 or > MaxMessage) throw new IOException("Размер сообщения сессии превышает допустимый.");
        var prefix = new byte[4];
        BinaryPrimitives.WriteInt32LittleEndian(prefix, content.Length);
        await stream.WriteAsync(prefix, ct).ConfigureAwait(false);
        await stream.WriteAsync(content, ct).ConfigureAwait(false);
        await stream.FlushAsync(ct).ConfigureAwait(false);
    }

    public static async Task<T> ReadAsync<T>(Stream stream, CancellationToken ct)
    {
        var prefix = new byte[4];
        await stream.ReadExactlyAsync(prefix, ct).ConfigureAwait(false);
        var size = BinaryPrimitives.ReadInt32LittleEndian(prefix);
        if (size is < 1 or > MaxMessage) throw new IOException("Некорректный размер сообщения сессии.");
        var buffer = new byte[size];
        await stream.ReadExactlyAsync(buffer, ct).ConfigureAwait(false);
        return JsonSerializer.Deserialize<T>(buffer) ?? throw new IOException("Пустое сообщение сессии.");
    }

    public static string RecordPath(Storage storage, Server server) => ControlPath(storage, server, ".json");
    public static string LeasePath(Storage storage, Server server) => ControlPath(storage, server, ".lock");

    static string ControlPath(Storage storage, Server server, string extension)
    {
        if (!Guid.TryParseExact(server.Id, "N", out _)) throw new IOException("Некорректный идентификатор сессии.");
        return Storage.Within(Path.Combine(storage.Data, "config"), $"sessions/{server.Id}{extension}");
    }

    public static SessionRecord? ReadRecord(Storage storage, Server server)
    {
        var path = RecordPath(storage, server);
        if (!File.Exists(path)) return null;
        if (new FileInfo(path).Length > 32 * 1024) throw new IOException("Слишком большой файл сессии.");
        using var file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
        var record = JsonSerializer.Deserialize<SessionRecord>(file);
        return record is not null && Guid.TryParseExact(record.Key, "N", out _) && record.Owner is not null &&
            !string.IsNullOrEmpty(record.WorkingFolder) && record.Installation?.Length == 64
            ? record : throw new IOException("Повреждены сведения о запущенной сессии.");
    }

    public static void WriteRecord(Storage storage, Server server, SessionRecord record) =>
        Storage.ReplaceText(RecordPath(storage, server), JsonSerializer.Serialize(record));

    public static bool IsActive(Storage storage, Server server, SessionRecord? record)
    {
        if (record?.Exit is not null) return false;
        if (record?.Owner.IsAlive() == true || record?.Child?.IsAlive() == true) return true;
        var path = LeasePath(storage, server);
        if (!File.Exists(path)) return false;
        try { using var lease = File.Open(path, FileMode.Open, FileAccess.Read, FileShare.None); return false; }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return true; }
    }

    public static void RequireStopped(Storage storage, Server server)
    {
        if (IsActive(storage, server, ReadRecord(storage, server)))
            throw new IOException("Остановите сервер перед копированием или восстановлением его файлов.");
    }
}
