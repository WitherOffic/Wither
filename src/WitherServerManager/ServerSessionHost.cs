using System.Diagnostics;
using System.IO;
using System.IO.Pipes;
using System.Text.Json;

namespace WitherServerManager;

internal static class ServerSessionHost
{
    public static async Task<int> RunAsync(string home, string id, string key)
    {
        if (!Guid.TryParseExact(key, "N", out _) || !Guid.TryParseExact(id, "N", out _)) return 2;
        using var bootstrap = new CancellationTokenSource(TimeSpan.FromSeconds(15));
        using var setup = await SessionProtocol.ConnectAsync(SessionProtocol.SetupPipe(key), bootstrap.Token);
        ServerProcess? runtime = null;
        bool published = false;
        try
        {
            var launch = await SessionProtocol.ReadAsync<SessionLaunch>(setup, bootstrap.Token);
            using var manager = SessionProtocol.OpenSetupOwner(setup);
            var storage = new Storage(home);
            var server = storage.Servers.SingleOrDefault(item => item.Id == id) ?? throw new IOException("Сервер не найден в каталоге.");
            var serverRoot = storage.Root(server);
            var work = LocalPath(serverRoot, launch.WorkingDirectory);
            var network = LocalPath(serverRoot, launch.NetworkDirectory);
            var java = LocalPath(Path.Combine(storage.Data, "runtimes"), launch.Java);
            if (!File.Exists(java) || !Path.GetFileName(java).Equals("java.exe", StringComparison.OrdinalIgnoreCase))
                throw new IOException("Портативная Java недоступна.");
            if (ServerRestore.IsPending(storage, server) || !ServerFiles.AcceptedEula(network))
                throw new IOException("Завершите восстановление и проверьте Minecraft EULA перед запуском.");
            var leasePath = SessionProtocol.LeasePath(storage, server);
            Directory.CreateDirectory(Path.GetDirectoryName(leasePath)!);
            using var lease = await OpenLeaseAsync(leasePath, bootstrap.Token);
            var previous = SessionProtocol.ReadRecord(storage, server);
            if (previous is { Exit: null } && (previous.Owner.IsAlive() || previous.Child?.IsAlive() == true))
                throw new IOException("Сервер уже связан с работающим процессом.");

            var info = JavaManager.ProcessInfo(java, work);
            if (launch.Batch is { } path)
            {
                path = LocalPath(serverRoot, path);
                ServerProcess.ValidateBatchRuntime(path);
                if (server.ScriptApproval != await ServerProcess.ScriptDigestAsync(path))
                    throw new IOException("Сценарий запуска изменился. Подтвердите его ещё раз.");
                info = ServerProcess.BatchProcessInfo(java, work, path);
            }
            else
                foreach (var arg in launch.Arguments) info.ArgumentList.Add(arg);

            runtime = new ServerProcess(storage, server);
            SessionJob.ContainController();
            using var self = Process.GetCurrentProcess();
            using var firstPipe = SessionProtocol.Listen(SessionProtocol.CommandPipe(key));
            SessionRecord record;
            using (await LaunchMemory.LockAsync(storage, bootstrap.Token))
            {
                var launchLog = launch.InitialLog.ToList();
                if (launch.Heap is { Managed: true } heapRequest &&
                    (launch.Batch is not null || heapRequest.InsertAt > info.ArgumentList.Count))
                    throw new IOException("Некорректное расположение параметров памяти JVM.");
                var heap = LaunchMemory.Apply(launch.Heap, storage, server, info, launchLog);
                if (manager.HasExited) throw new IOException("Окно менеджера уже закрыто.");
                record = new(key, SessionProtocol.Installation(storage), ProcessIdentity.From(self), null,
                    Path.GetRelativePath(serverRoot, network), Heap: heap, JavaVersion: launch.JavaVersion, Manager: ProcessIdentity.From(manager));
                SessionProtocol.WriteRecord(storage, server, record);
                foreach (var line in launchLog) runtime.AddLaunchLog(line);
                var child = runtime.StartProcess(info, network, heap, launch.JavaVersion, launch.JavaRetry, launch.UnixLoaderArguments,
                    launch.AutomaticPort, launch.PortRetry, launch.TrackTicks);
                record = record with { Child = child };
                SessionProtocol.WriteRecord(storage, server, record);
            }
            published = true;
            using var untilExit = new CancellationTokenSource();
            var persistExit = FinishAsync(runtime.Completion!, storage, server, record, untilExit);
            var managerLifetime = StopWithManagerAsync(manager, runtime, untilExit.Token);
            try { await SessionProtocol.WriteAsync(setup, new SessionReply(), bootstrap.Token); }
            catch (Exception ex) when (ex is IOException or OperationCanceledException) { }
            setup.Dispose();

            try
            {
                await ServeAsync(runtime, storage, server, key, firstPipe, untilExit.Token);
                await persistExit;
            }
            finally
            {
                await untilExit.CancelAsync();
                await managerLifetime;
            }
            return 0;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException or InvalidOperationException
            or System.ComponentModel.Win32Exception or OperationCanceledException or ArgumentException)
        {
            if (runtime?.Running == true)
            {
                try { await runtime.StopAsync(); }
                catch (IOException) { }
            }
            if (!published)
            {
                try { await SessionProtocol.WriteAsync(setup, new SessionReply(ex.Message, Issue: (ex as ServerLaunchException)?.Issue), bootstrap.Token); }
                catch (Exception failure) when (failure is IOException or OperationCanceledException) { }
            }
            return 1;
        }
    }

    static async Task StopWithManagerAsync(Process manager, ServerProcess runtime, CancellationToken stopped)
    {
        try { await manager.WaitForExitAsync(stopped); }
        catch (OperationCanceledException) when (stopped.IsCancellationRequested) { return; }
        if (stopped.IsCancellationRequested || !runtime.Running) return;
        runtime.AddLaunchLog("[Менеджер] Окно закрыто. Сохранение мира и остановка сервера.");
        try { await runtime.StopOnManagerExitAsync().WaitAsync(TimeSpan.FromSeconds(30)); }
        catch (Exception ex) when (ex is IOException or TimeoutException or InvalidOperationException or System.ComponentModel.Win32Exception)
        {
            runtime.AddLaunchLog("[Менеджер] Штатная остановка не завершилась. Завершаю процессы сервера.");
            try { await runtime.TerminateAsync(); }
            catch (Exception failure) when (failure is IOException or InvalidOperationException or System.ComponentModel.Win32Exception)
            { Environment.Exit(1); } // Closing the controller also closes its job handle.
        }
    }

    static async Task<FileStream> OpenLeaseAsync(string path, CancellationToken ct)
    {
        var deadline = Stopwatch.GetTimestamp();
        while (true)
        {
            try { return new FileStream(path, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None); }
            catch (IOException) when (Stopwatch.GetElapsedTime(deadline) < TimeSpan.FromSeconds(4))
            { await Task.Delay(100, ct); }
        }
    }

    static async Task FinishAsync(Task<ServerExit> running, Storage storage, Server server, SessionRecord record,
        CancellationTokenSource untilExit)
    {
        try
        {
            var result = await running;
            SessionProtocol.WriteRecord(storage, server, record with { Exit = result });
        }
        finally { await untilExit.CancelAsync(); }
    }

    static async Task ServeAsync(ServerProcess runtime, Storage storage, Server server, string key,
        NamedPipeServerStream firstPipe, CancellationToken stopped)
    {
        var listener = firstPipe;
        try
        {
            while (!stopped.IsCancellationRequested)
            {
                try
                {
                    await listener.WaitForConnectionAsync(stopped);
                    using var deadline = new CancellationTokenSource(TimeSpan.FromSeconds(3));
                    var request = await SessionProtocol.ReadAsync<SessionRequest>(listener, deadline.Token);
                    SessionReply reply;
                    try
                    {
                        switch (request.Action)
                        {
                            case "status": reply = new(Snapshot: runtime.Snapshot(request.Revision, request.ConsoleDelta)); break;
                            case "command":
                                if (request.Line is null || request.Line.Length > 8192) throw new IOException("Некорректная команда консоли.");
                                await runtime.SendAsync(request.Line).WaitAsync(deadline.Token);
                                reply = new();
                                break;
                            case "stop":
                                await runtime.RequestStopAsync().WaitAsync(deadline.Token);
                                reply = new();
                                break;
                            case "backup-stop":
                                var backup = BackupRecovery.Read(storage, server);
                                if (backup is null || backup.Session != key || backup.Operation != request.Line ||
                                    backup.Installation != SessionProtocol.Installation(storage))
                                    throw new IOException("Запись резервного копирования отсутствует или относится к другой сессии.");
                                await runtime.RequestStopAsync(backup.Operation).WaitAsync(deadline.Token);
                                reply = new();
                                break;
                            case "terminate":
                                await runtime.TerminateAsync();
                                reply = new();
                                break;
                            default: reply = new("Неизвестная команда сессии."); break;
                        }
                    }
                    catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException or InvalidOperationException
                        or ArgumentException or System.ComponentModel.Win32Exception)
                    { reply = new(ex.Message); }
                    await SessionProtocol.WriteAsync(listener, reply, deadline.Token);
                }
                catch (Exception ex) when (ex is IOException or JsonException or OperationCanceledException) { }
                finally
                {
                    try { listener.Disconnect(); }
                    catch (InvalidOperationException) { }
                    catch (IOException) { }
                }
            }
        }
        catch (IOException) when (stopped.IsCancellationRequested) { }
    }

    static string LocalPath(string root, string path)
    {
        if (!Path.IsPathFullyQualified(path)) throw new IOException("Ожидался абсолютный локальный путь.");
        var relative = Path.GetRelativePath(root, path);
        return relative == "." ? root : Storage.Within(root, relative);
    }
}
