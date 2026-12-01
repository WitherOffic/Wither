using System.Diagnostics;
using System.IO;
using System.Text.Json;

namespace WitherServerManager;

internal sealed class HostedSession(Storage storage, Server server)
{
    readonly object sync = new();
    SessionRecord? active;
    SessionSnapshot? snapshot;
    string[] console = [];
    string? consoleSource;
    long consoleRevision;
    string transportError = "";
    ServerIssue? lastIssue;
    TaskCompletionSource<ServerExit>? completion;
    CancellationTokenSource? observer;

    public bool Running { get { lock (sync) return active is not null; } }
    public bool Ready { get { lock (sync) return active is not null && snapshot?.Ready == true; } }
    public DateTimeOffset? Started { get { lock (sync) return active is not null ? snapshot?.Started : null; } }
    public string LastError { get { lock (sync) return transportError.Length > 0 ? transportError : lastIssue?.Message ?? snapshot?.Error ?? ""; } }
    public ServerIssue? Issue { get { lock (sync) return lastIssue; } }
    public string[] Console { get { lock (sync) return console; } }
    internal ConsoleFrame ConsoleView() { lock (sync) return new(consoleSource, consoleRevision, console); }
    public string[] Players { get { lock (sync) return active is null ? [] : snapshot?.Players ?? []; } }
    public Metrics Sample() { lock (sync) return active is not null && snapshot is not null ? snapshot.Metrics : new(0, 0, TimeSpan.Zero); }
    public Task<ServerExit>? Completion { get { lock (sync) return completion?.Task; } }
    internal ProcessIdentity? Child { get { lock (sync) return active?.Child; } }
    internal NetworkObservation? Network { get { lock (sync) return active is not null ? snapshot?.Network : null; } }
    internal LaunchHeap? CurrentHeap { get { lock (sync) return active?.Heap; } }
    internal int JavaVersion { get { lock (sync) return active?.JavaVersion ?? 0; } }
    internal IdleTickState TickPause { get { lock (sync) return active is null ? IdleTickState.Unobserved : snapshot?.TickPause ?? IdleTickState.Unobserved; } }
    internal BackupStopStatus? BackupStop
    {
        get { lock (sync) return active is { } state && snapshot is { } current ? new(state.Key, current.BackupOperation) : null; }
    }
    public string? NetworkDirectory
    {
        get
        {
            lock (sync)
            {
                if (active is null) return null;
                var root = storage.Root(server);
                return active.WorkingFolder == "." ? root : Storage.Within(root, active.WorkingFolder);
            }
        }
    }
    public event Action<ServerExit>? Exited;

    public bool Attach()
    {
        lock (sync)
        {
            if (active is not null) return true;
            var record = SessionProtocol.ReadRecord(storage, server);
            if (record?.Exit is { } exit)
            {
                lastIssue = GetIssue(exit);
                if (lastIssue is not null && console.Length == 0) SetLogTail(ReadLogTail());
                return false;
            }
            if (record is null || !SessionProtocol.IsActive(storage, server, record)) return false;
            if (!string.Equals(record.Installation, SessionProtocol.Installation(storage), StringComparison.Ordinal))
                throw new IOException("Сессия принадлежит другой папке менеджера. Закройте её перед запуском этой копии.");
            active = record;
            snapshot = null;
            console = [];
            consoleSource = record.Key;
            consoleRevision = 0;
            transportError = "";
            lastIssue = null;
            completion = new(TaskCreationOptions.RunContinuationsAsynchronously);
            var stop = observer = new();
            var token = stop.Token;
            _ = Task.Run(() => WatchAsync(record, token));
            return true;
        }
    }

    public async Task StartAsync(SessionLaunch launch, CancellationToken ct)
    {
        if (Attach()) throw new IOException("Сервер уже запущен. Менеджер подключился к существующей сессии.");
        var key = Guid.NewGuid().ToString("N");
        using var listener = SessionProtocol.Listen(SessionProtocol.SetupPipe(key));
        var info = new ProcessStartInfo(App.ExecutablePath) { UseShellExecute = false, CreateNoWindow = true };
        foreach (var arg in new[] { SessionProtocol.HostArgument, storage.Home, server.Id, key }) info.ArgumentList.Add(arg);
        ct.ThrowIfCancellationRequested();
        using var process = Process.Start(info) ?? throw new IOException("Не удалось запустить контроллер сессии.");
        using var setup = CancellationTokenSource.CreateLinkedTokenSource(ct);
        setup.CancelAfter(TimeSpan.FromSeconds(15));
        SessionReply reply;
        try
        {
            await listener.WaitForConnectionAsync(setup.Token);
            ct.ThrowIfCancellationRequested();
            // Once the launch request has been delivered, observe its outcome even if the UI requests cancellation.
            using var commit = new CancellationTokenSource(TimeSpan.FromSeconds(15));
            await SessionProtocol.WriteAsync(listener, launch, commit.Token);
            reply = await SessionProtocol.ReadAsync<SessionReply>(listener, commit.Token);
        }
        catch (Exception ex) when (ex is IOException or OperationCanceledException)
        {
            if (Attach()) return;
            if (ex is OperationCanceledException && !ct.IsCancellationRequested)
                throw new IOException("Контроллер сессии не ответил вовремя.", ex);
            throw;
        }
        if (reply.Issue is { } issue) throw new ServerLaunchException(issue);
        if (reply.Error is { Length: > 0 } error) throw new IOException(error);
        if (!Attach())
        {
            var record = SessionProtocol.ReadRecord(storage, server);
            if (record?.Key != key || record.Exit is not { } exit)
                throw new IOException("Контроллер запустился, но рабочая сессия недоступна.");
            lock (sync) completion = new(TaskCreationOptions.RunContinuationsAsynchronously);
            Complete(exit);
        }
    }

    async Task WatchAsync(SessionRecord record, CancellationToken ct)
    {
        long revision = -1;
        try
        {
            while (!ct.IsCancellationRequested)
            {
                try
                {
                    var state = SessionProtocol.ReadRecord(storage, server);
                    if (state?.Key != record.Key)
                    {
                        Complete(new(-1, false, Ready, false));
                        return;
                    }
                    if (state.Exit is { } exit)
                    {
                        Complete(exit);
                        return;
                    }
                    if (!SessionProtocol.IsActive(storage, server, state))
                    {
                        Complete(new(-1, false, Ready, false));
                        return;
                    }
                    var reply = await RequestAsync(record.Key, new("status", revision, ConsoleDelta: true), ct);
                    if (reply.Snapshot is not { } next) throw new IOException("Контроллер не вернул состояние.");
                    lock (sync)
                    {
                        snapshot = next;
                        if (next.Lines is { } output && next.ConsoleLineCount is int count)
                        {
                            var keep = count - output.Length;
                            if (keep >= 0 && keep <= console.Length && next.Revision - revision == output.Length)
                            {
                                console = [.. console.AsSpan(console.Length - keep), .. output];
                                consoleRevision = next.Revision;
                            }
                            else
                            {
                                revision = -1;
                                continue;
                            }
                        }
                        else if (next.Lines is not null)
                        {
                            console = next.Lines;
                            consoleRevision = next.Revision;
                        }
                        revision = next.Revision;
                        transportError = "";
                    }
                }
                catch (Exception ex) when (!ct.IsCancellationRequested &&
                    (ex is IOException or UnauthorizedAccessException or JsonException or OperationCanceledException))
                {
                    lock (sync) transportError = "Связь с контроллером прервана. Менеджер пробует подключиться снова.";
                }
                await Task.Delay(350, ct);
            }
        }
        catch (OperationCanceledException) when (ct.IsCancellationRequested) { }
        catch (IOException) when (ct.IsCancellationRequested) { }
    }

    void Complete(ServerExit result)
    {
        var tail = ReadLogTail();
        TaskCompletionSource<ServerExit>? finished;
        lock (sync)
        {
            active = null;
            if (tail.Length != 0) SetLogTail(tail);
            lastIssue = GetIssue(result);
            transportError = "";
            snapshot = null;
            finished = completion;
            observer?.Dispose();
            observer = null;
        }
        finished?.TrySetResult(result);
        Exited?.Invoke(result);
    }

    void SetLogTail(string[] tail)
    {
        consoleSource = null;
        consoleRevision++;
        console = tail;
    }

    static ServerIssue? GetIssue(ServerExit result) => !result.Requested && (result.Code != 0 || !result.WasReady)
        ? result.Issue ?? ServerIssue.FromExit(result.Code, result.WasReady) : null;

    string[] ReadLogTail()
    {
        try
        {
            using var file = new FileStream(storage.ServerLog(server), FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
            var start = Math.Max(0, file.Length - 500_000);
            file.Seek(start, SeekOrigin.Begin);
            using var reader = new StreamReader(file);
            if (start != 0) reader.ReadLine();
            return reader.ReadToEnd().Split('\n', StringSplitOptions.RemoveEmptyEntries)
                .TakeLast(2000).Select(line => ConsoleFrame.DisplayLine(line.TrimEnd('\r'))).ToArray();
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return []; }
    }

    public Task SendAsync(string command) => DoAsync(new("command", Line: command));

    public async Task<ServerExit?> StopAsync(TimeSpan? timeout, BackupRecovery? backup)
    {
        var ended = Completion;
        if (!Running || ended is null) return null;
        try { await DoAsync(backup is null ? new("stop") : new("backup-stop", Line: backup.Operation), backup?.Session); }
        catch (IOException)
        {
            if (ended.IsCompleted) return await ended;
            if (await Task.WhenAny(ended, Task.Delay(1200)) == ended) return await ended;
            throw;
        }
        try { return await ended.WaitAsync(timeout ?? TimeSpan.FromMinutes(3)); }
        catch (TimeoutException ex) { throw new IOException("Сервер не завершился после stop. Проверьте консоль.", ex); }
    }

    public Task TerminateAsync() => DoAsync(new("terminate"));

    public void Detach()
    {
        lock (sync)
        {
            observer?.Cancel();
            observer?.Dispose();
            observer = null;
        }
    }

    async Task DoAsync(SessionRequest request, string? expectedKey = null)
    {
        string key;
        lock (sync) key = active?.Key ?? throw new IOException("Сервер остановлен.");
        if (expectedKey is not null && key != expectedKey) throw new IOException("Сессия сервера изменилась перед остановкой.");
        try { await RequestAsync(key, request, default); }
        catch (OperationCanceledException ex) { throw new IOException("Контроллер сессии не ответил вовремя.", ex); }
    }

    static async Task<SessionReply> RequestAsync(string key, SessionRequest request, CancellationToken cancellation)
    {
        using var deadline = CancellationTokenSource.CreateLinkedTokenSource(cancellation);
        deadline.CancelAfter(TimeSpan.FromSeconds(2));
        using var pipe = await SessionProtocol.ConnectAsync(SessionProtocol.CommandPipe(key), deadline.Token);
        await SessionProtocol.WriteAsync(pipe, request, deadline.Token);
        var reply = await SessionProtocol.ReadAsync<SessionReply>(pipe, deadline.Token);
        if (reply.Error is { Length: > 0 } error) throw new IOException(error);
        return reply;
    }
}
