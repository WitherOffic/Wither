using System.Diagnostics;
using System.IO;
using System.Net;
using System.Net.Http;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace WitherServerManager;

public static class Downloads
{
    static readonly HttpClient Http = new(new HttpClientHandler { AllowAutoRedirect = false })
        { Timeout = TimeSpan.FromMinutes(3) };

    static Downloads() => Http.DefaultRequestHeaders.UserAgent.ParseAdd("WitherServerManager/1.0 (Minecraft server manager for Windows)");

    static async Task<HttpResponseMessage> OpenAsync(string address, Func<Uri, bool>? allowed, CancellationToken ct)
    {
        if (!Uri.TryCreate(address, UriKind.Absolute, out var uri)) throw new IOException("Некорректный URL источника.");
        for (var attempts = 0; attempts < 8; attempts++)
        {
            if (uri.Scheme != Uri.UriSchemeHttps || uri.UserInfo.Length != 0 || !uri.IsDefaultPort || allowed?.Invoke(uri) == false)
                throw new IOException($"Источник загрузки запрещён: {uri.Host}.");
            var response = await Http.GetAsync(uri, HttpCompletionOption.ResponseHeadersRead, ct);
            if ((int)response.StatusCode is >= 300 and < 400 && response.Headers.Location is { } location)
            {
                using (response) uri = new Uri(uri, location);
                continue;
            }
            if (!response.IsSuccessStatusCode)
            {
                var code = (int)response.StatusCode;
                response.Dispose();
                throw new HttpRequestException($"Источник {uri.Host} вернул HTTP {code}.", null, (HttpStatusCode)code);
            }
            return response;
        }
        throw new IOException("Слишком много перенаправлений.");
    }

    public static Task<string> TextAsync(string url, CancellationToken ct = default) =>
        TextAsync(url, ct, allowed: null, 16 * 1024 * 1024);

    internal static async Task<string> TextAsync(string url, CancellationToken ct, Func<Uri, bool>? allowed, int maxBytes)
    {
        using var response = await OpenAsync(url, allowed, ct);
        await response.Content.LoadIntoBufferAsync(maxBytes, ct);
        return await response.Content.ReadAsStringAsync(ct);
    }

    internal static async Task<byte[]> BytesAsync(string url, CancellationToken ct, Func<Uri, bool> allowed, int maxBytes)
    {
        using var response = await OpenAsync(url, allowed, ct).ConfigureAwait(false);
        await response.Content.LoadIntoBufferAsync(maxBytes, ct).ConfigureAwait(false);
        return await response.Content.ReadAsByteArrayAsync(ct).ConfigureAwait(false);
    }

    public static async Task<JsonDocument> JsonAsync(string url, CancellationToken ct = default) =>
        JsonDocument.Parse(await TextAsync(url, ct));

    public static async Task FileAsync(string url, string dest, string expected,
        IProgress<string>? progress = null, Func<Uri, bool>? allowed = null, CancellationToken ct = default)
    {
        expected = expected.ToUpperInvariant();
        if (expected.Length != 0 && (!Regex.IsMatch(expected, "^[0-9A-F]+$") || expected.Length is not (32 or 40 or 64 or 128)))
            throw new IOException("Неверная контрольная сумма источника.");
        var algorithm = expected.Length switch
        {
            32 => HashAlgorithmName.MD5, 40 => HashAlgorithmName.SHA1,
            128 => HashAlgorithmName.SHA512, _ => HashAlgorithmName.SHA256
        };
        var temp = dest + "." + Guid.NewGuid().ToString("N") + ".part";
        using var limit = CancellationTokenSource.CreateLinkedTokenSource(ct);
        limit.CancelAfter(TimeSpan.FromMinutes(25));
        ct = limit.Token;
        try
        {
            using var response = await OpenAsync(url, allowed, ct);
            using var hash = IncrementalHash.CreateHash(algorithm);
            await using var input = await response.Content.ReadAsStreamAsync(ct);
            var size = response.Content.Headers.ContentLength;
            const long maxSize = 4L * 1024 * 1024 * 1024;
            if (size > maxSize) throw new IOException("Файл слишком большой для менеджера загрузок.");
            if (size is > 0) Storage.RequireSpace(dest, size.Value + 64L * 1048576);
            Directory.CreateDirectory(Path.GetDirectoryName(dest)!);
            await using (var output = new FileStream(temp, FileMode.CreateNew, FileAccess.Write, FileShare.None, 131072, true))
            {
                var buffer = new byte[131072];
                long total = 0;
                long next = 0;
                int count;
                while ((count = await input.ReadAsync(buffer, ct)) != 0)
                {
                    total += count;
                    if (total > maxSize) throw new IOException("Файл слишком большой для менеджера загрузок.");
                    hash.AppendData(buffer, 0, count);
                    await output.WriteAsync(buffer.AsMemory(0, count), ct);
                    if (total >= next)
                    {
                        progress?.Report($"Загрузка {Path.GetFileName(dest)} · {total / 1048576:N0} МиБ" +
                            (size is > 0 ? $" / {size.Value / 1048576:N0} МиБ" : ""));
                        next = total + 4L * 1048576;
                    }
                }
                if (size is > 0 && total != size) throw new IOException("Получен неполный файл.");
            }
            var actual = Convert.ToHexString(hash.GetHashAndReset());
            if (expected.Length != 0 && actual != expected) throw new IOException("Контрольная сумма не совпадает. Файл отклонён.");
            File.Move(temp, dest);
        }
        finally { File.Delete(temp); }
    }
}

public sealed class JavaManager(Storage storage)
{
    readonly System.Collections.Concurrent.ConcurrentDictionary<int, SemaphoreSlim> gates = new();
    public string Runtime(int version) => Path.Combine(storage.Data, "runtimes", $"java{version}");
    public string Executable(int version) => Path.Combine(Runtime(version), "bin", "java.exe");

    public async Task<string> EnsureAsync(int version, IProgress<string>? progress = null, CancellationToken ct = default)
    {
        if (version is < 8 or > 999) throw new InvalidOperationException("Не определена Java. Выберите основную версию в настройках запуска.");
        var gate = gates.GetOrAdd(version, _ => new(1, 1));
        await gate.WaitAsync(ct);
        try
        {
            var executable = Executable(version);
            if (File.Exists(executable) && await TestAsync(executable, version, ct, storage.Home)) return executable;
            var stage = Path.Combine(storage.Data, "cache", "java-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(stage);
            try
            {
                progress?.Report($"Поиск Temurin Java {version} для Windows x64…");
                JsonDocument? assets = null;
                JsonElement package = default;
                foreach (var image in new[] { "jre", "jdk" })
                {
                    try
                    {
                        assets = await Downloads.JsonAsync($"https://api.adoptium.net/v3/assets/latest/{version}/hotspot?architecture=x64&image_type={image}&os=windows&vendor=eclipse", ct);
                        if (assets.RootElement.GetArrayLength() != 0)
                        {
                            package = assets.RootElement[0].GetProperty("binary").GetProperty("package").Clone();
                            break;
                        }
                    }
                    catch (HttpRequestException ex) when (ex.StatusCode == HttpStatusCode.NotFound) { }
                    finally { assets?.Dispose(); assets = null; }
                }
                if (package.ValueKind == JsonValueKind.Undefined)
                {
                    try
                    {
                        using var archived = await Downloads.JsonAsync($"https://api.adoptium.net/v3/assets/feature_releases/{version}/ga?architecture=x64&image_type=jdk&os=windows&vendor=eclipse&page_size=1", ct);
                        if (archived.RootElement.GetArrayLength() != 0)
                            package = archived.RootElement[0].GetProperty("binaries")[0].GetProperty("package").Clone();
                    }
                    catch (HttpRequestException ex) when (ex.StatusCode == HttpStatusCode.NotFound) { }
                }
                if (package.ValueKind == JsonValueKind.Undefined)
                    throw new IOException($"Eclipse Adoptium не публикует Temurin Java {version} для Windows x64.");
                {
                    var link = PackInspector.Value(package, "link");
                    var checksum = PackInspector.Value(package, "checksum");
                    if (!Regex.IsMatch(checksum, "^[0-9a-fA-F]{64}$")) throw new IOException("Adoptium не прислал корректный SHA-256.");
                    var archive = Path.Combine(stage, $"java{version}.zip");
                    await Downloads.FileAsync(link, archive, checksum, progress, uri => uri.Host is "github.com"
                        or "release-assets.githubusercontent.com" or "objects.githubusercontent.com" or "api.adoptium.net"
                        or "adoptium.net" or "download.eclipse.org", ct);
                    progress?.Report($"Проверен SHA-256. Распаковка Java {version}…");
                    var unpacked = Path.Combine(stage, "unpacked");
                    await Task.Run(() => Storage.Extract(archive, unpacked), ct);
                    var bin = Storage.Files(unpacked).Where(p => Path.GetFileName(p).Equals("java.exe", StringComparison.OrdinalIgnoreCase)
                        && string.Equals(Path.GetFileName(Path.GetDirectoryName(p)), "bin", StringComparison.OrdinalIgnoreCase))
                        .MinBy(p => p.Length);
                    if (bin is null || !await TestAsync(bin, version, ct, storage.Home)) throw new IOException("Загруженная Java не прошла проверку java -version.");
                    if (Directory.Exists(Runtime(version)))
                        Directory.Move(Runtime(version), Runtime(version) + ".previous-" + Guid.NewGuid().ToString("N"));
                    Directory.Move(Path.GetDirectoryName(Path.GetDirectoryName(bin))!, Runtime(version));
                    storage.Log($"Установлена Temurin Java {version}. SHA-256 {checksum}.");
                    return executable;
                }
            }
            finally { Directory.Delete(stage, recursive: true); }
        }
        finally { gate.Release(); }
    }

    public static ProcessStartInfo ProcessInfo(string java, string work)
    {
        var psi = new ProcessStartInfo(java)
        {
            WorkingDirectory = work, UseShellExecute = false, CreateNoWindow = true,
            RedirectStandardOutput = true, RedirectStandardError = true, RedirectStandardInput = true,
            StandardInputEncoding = new System.Text.UTF8Encoding(false)
        };
        psi.Environment["JAVA_HOME"] = Path.GetDirectoryName(Path.GetDirectoryName(java))!;
        psi.Environment["PATH"] = Path.GetDirectoryName(java) + ";" + Environment.GetEnvironmentVariable("PATH");
        foreach (var key in new[] { "JAVA_TOOL_OPTIONS", "_JAVA_OPTIONS", "JDK_JAVA_OPTIONS" }) psi.Environment.Remove(key);
        return psi;
    }

    public static async Task<bool> TestAsync(string java, int expected, CancellationToken ct, string? portable = null)
    {
        var psi = ProcessInfo(java, Path.GetDirectoryName(java)!);
        psi.ArgumentList.Add("-version");
        using var paths = JavaLaunchPaths.Prepare(psi, portable ?? psi.Environment["JAVA_HOME"]!);
        using var process = Process.Start(psi) ?? throw new IOException("Не удалось запустить Java.");
        using var limit = CancellationTokenSource.CreateLinkedTokenSource(ct);
        limit.CancelAfter(TimeSpan.FromSeconds(20));
        var stderr = process.StandardError.ReadToEndAsync(limit.Token);
        var stdout = process.StandardOutput.ReadToEndAsync(limit.Token);
        try
        {
            await process.WaitForExitAsync(limit.Token);
            return process.ExitCode == 0 && Regex.Match((await stderr) + (await stdout),
                "version \"(?:1\\.)?(\\d+)") is { Success: true } match && int.Parse(match.Groups[1].Value) == expected;
        }
        catch (OperationCanceledException) when (!ct.IsCancellationRequested) { return false; }
        finally { if (!process.HasExited) process.Kill(entireProcessTree: true); }
    }
}
