using System.Diagnostics;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Text.Json;

namespace WitherServerManager;

internal enum LocalStatusKind { PortUnavailable, TcpOnly, StatusDisabled, Minecraft, DifferentProcess, UnknownOwner }

internal sealed record LocalServerStatus(IPEndPoint Endpoint, LocalStatusKind Kind, long? ResponseMilliseconds = null,
    int? Online = null, int? Capacity = null)
{
    internal string Summary => Kind switch
    {
        LocalStatusKind.PortUnavailable => $"{Endpoint} · TCP-порт недоступен",
        LocalStatusKind.TcpOnly => $"{Endpoint} · TCP-порт открыт, ответа Minecraft нет",
        LocalStatusKind.StatusDisabled => $"{Endpoint} · TCP-порт открыт, статус выключен в server.properties",
        LocalStatusKind.DifferentProcess => $"{Endpoint} · порт занят другим процессом",
        LocalStatusKind.UnknownOwner => $"{Endpoint} · не удалось проверить, какой процесс обслуживает порт",
        _ => $"{Endpoint} · Minecraft отвечает за {ResponseMilliseconds} мс" +
            (Online is int count ? $" · Игроки {count}" + (Capacity is int max ? $" / {max}" : "") : "")
    };
}

internal sealed record NetworkObservation(string Address, int Port, LocalStatusKind Kind, long? ResponseMilliseconds,
    int? Online, int? Capacity, DateTimeOffset ObservedAt)
{
    internal NetworkObservation(LocalServerStatus status) : this(status.Endpoint.Address.ToString(), status.Endpoint.Port,
        status.Kind, status.ResponseMilliseconds, status.Online, status.Capacity, DateTimeOffset.UtcNow) { }

    internal LocalServerStatus ToStatus() => new(new IPEndPoint(IPAddress.Parse(Address), Port), Kind, ResponseMilliseconds, Online, Capacity);
}

internal static class MinecraftStatus
{
    const int MaxPacketLength = 512 * 1024;

    internal static async Task<LocalServerStatus> QueryAsync(IPEndPoint endpoint, bool enabled, CancellationToken ct, Func<int, bool>? owns = null)
    {
        using var client = new TcpClient(endpoint.AddressFamily);
        using var timeout = CancellationTokenSource.CreateLinkedTokenSource(ct);
        timeout.CancelAfter(TimeSpan.FromSeconds(3));
        try { await client.ConnectAsync(endpoint.Address, endpoint.Port, timeout.Token); }
        catch (Exception ex) when (!ct.IsCancellationRequested && (ex is SocketException or OperationCanceledException))
        { return new(endpoint, LocalStatusKind.PortUnavailable); }

        if (owns is not null)
        {
            var pid = TcpConnectionOwner.ServerPid(client.Client);
            if (pid is null && !timeout.IsCancellationRequested)
            {
                await Task.Delay(50, ct);
                pid = TcpConnectionOwner.ServerPid(client.Client);
            }
            if (pid is null) return new(endpoint, LocalStatusKind.UnknownOwner);
            if (!owns(pid.Value)) return new(endpoint, LocalStatusKind.DifferentProcess);
        }
        if (!enabled) return new(endpoint, LocalStatusKind.StatusDisabled);

        var start = Stopwatch.GetTimestamp();
        try
        {
            var stream = client.GetStream();
            var request = BuildRequest(endpoint);
            await stream.WriteAsync(request, timeout.Token);
            var size = await ReadVarIntAsync(stream, timeout.Token);
            if (size is <= 0 or > MaxPacketLength) throw new InvalidDataException("Invalid status frame length.");
            var payload = new byte[size];
            await stream.ReadExactlyAsync(payload, timeout.Token);
            int index = 0;
            if (ReadVarInt(payload, ref index) != 0) throw new InvalidDataException("Unexpected status packet.");
            var jsonLength = ReadVarInt(payload, ref index);
            if (jsonLength <= 0 || jsonLength != size - index) throw new InvalidDataException("Invalid status JSON length.");
            using var json = JsonDocument.Parse(payload.AsMemory(index, jsonLength), new JsonDocumentOptions { MaxDepth = 32 });
            var status = json.RootElement;
            if (status.ValueKind != JsonValueKind.Object || !status.TryGetProperty("description", out _) &&
                !status.TryGetProperty("players", out _) && !status.TryGetProperty("version", out _))
                throw new InvalidDataException("Not a Minecraft status response.");
            int? online = null, capacity = null;
            if (status.TryGetProperty("players", out var players) && players.ValueKind == JsonValueKind.Object)
            {
                online = ReadCount(players, "online");
                capacity = ReadCount(players, "max");
            }
            return new(endpoint, LocalStatusKind.Minecraft, (long)Math.Ceiling(Stopwatch.GetElapsedTime(start).TotalMilliseconds),
                online, capacity);
        }
        catch (Exception ex) when (!ct.IsCancellationRequested &&
            (ex is IOException or InvalidDataException or SocketException or JsonException or OperationCanceledException))
        { return new(endpoint, LocalStatusKind.TcpOnly); }
    }

    static int? ReadCount(JsonElement fields, string name) =>
        fields.TryGetProperty(name, out var value) && value.ValueKind == JsonValueKind.Number &&
        value.TryGetInt32(out var count) && count >= 0 ? count : null;

    static byte[] BuildRequest(IPEndPoint endpoint)
    {
        using var handshake = new MemoryStream();
        handshake.WriteByte(0); // Handshake packet ID.
        WriteVarInt(handshake, -1); // Status discovery does not select a game protocol version.
        var host = Encoding.UTF8.GetBytes(endpoint.Address.ToString());
        WriteVarInt(handshake, host.Length);
        handshake.Write(host);
        handshake.WriteByte((byte)(endpoint.Port >> 8));
        handshake.WriteByte((byte)endpoint.Port);
        handshake.WriteByte(1); // Status state.

        using var frames = new MemoryStream();
        WriteVarInt(frames, (int)handshake.Length);
        handshake.WriteTo(frames);
        frames.WriteByte(1); // One-byte status request body.
        frames.WriteByte(0);
        return frames.ToArray();
    }

    static void WriteVarInt(Stream stream, int number)
    {
        uint value = unchecked((uint)number);
        while (value >= 128)
        {
            stream.WriteByte((byte)((value & 127) | 128));
            value >>= 7;
        }
        stream.WriteByte((byte)value);
    }

    static async ValueTask<int> ReadVarIntAsync(Stream stream, CancellationToken ct)
    {
        uint value = 0;
        var input = new byte[1];
        for (var shift = 0; shift < 35; shift += 7)
        {
            await stream.ReadExactlyAsync(input, ct);
            if (AppendByte(ref value, input[0], shift)) return unchecked((int)value);
        }
        throw new InvalidDataException("Invalid VarInt.");
    }

    static int ReadVarInt(ReadOnlySpan<byte> bytes, ref int index)
    {
        uint value = 0;
        for (var shift = 0; shift < 35 && index < bytes.Length; shift += 7)
        {
            if (AppendByte(ref value, bytes[index++], shift)) return unchecked((int)value);
        }
        throw new InvalidDataException("Invalid VarInt.");
    }

    static bool AppendByte(ref uint value, byte next, int shift)
    {
        if (shift == 28 && next > 15) throw new InvalidDataException("VarInt overflow.");
        value |= (uint)(next & 127) << shift;
        return (next & 128) == 0;
    }
}
