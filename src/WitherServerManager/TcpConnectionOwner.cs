using System.Buffers.Binary;
using System.Net;
using System.Net.Sockets;
using System.Runtime.InteropServices;

namespace WitherServerManager;

internal static class TcpConnectionOwner
{
    const int InsufficientBuffer = 122;
    const int OwnerPidConnections = 4;
    const int Established = 5;
    const int MaxTableBytes = 16 * 1024 * 1024;

    internal static int? ServerPid(Socket socket)
    {
        if (socket.RemoteEndPoint is not IPEndPoint server || socket.LocalEndPoint is not IPEndPoint client) return null;
        return FindOwner(server, client);
    }

    static int? FindOwner(IPEndPoint server, IPEndPoint client)
    {
        var ipv4 = server.AddressFamily == AddressFamily.InterNetwork || server.Address.IsIPv4MappedToIPv6;
        if (ipv4 && ReadTable(AddressFamily.InterNetwork) is { } table)
        {
            var pid = Match(table, server.Address.MapToIPv4(), server.Port, client.Address.MapToIPv4(), client.Port, ipv6: false);
            if (pid is not null) return pid;
        }
        return ReadTable(AddressFamily.InterNetworkV6) is { } table6
            ? Match(table6, server.Address.MapToIPv6(), server.Port, client.Address.MapToIPv6(), client.Port, ipv6: true) : null;
    }

    static byte[]? ReadTable(AddressFamily family)
    {
        int size = 0;
        byte[]? buffer = null;
        for (int attempt = 0; attempt < 3; attempt++)
        {
            var result = GetExtendedTcpTable(buffer, ref size, false, (int)family, OwnerPidConnections, 0);
            if (result == 0) return buffer;
            if (result != InsufficientBuffer || size is < 4 or > MaxTableBytes) return null;
            buffer = new byte[size];
        }
        return null;
    }

    static int? Match(ReadOnlySpan<byte> table, IPAddress local, int localPort, IPAddress remote, int remotePort, bool ipv6)
    {
        if (table.Length < 4) return null;
        // The native table begins with a DWORD count followed by MIB_TCPROW_OWNER_PID or MIB_TCP6ROW_OWNER_PID rows.
        var count = BinaryPrimitives.ReadUInt32LittleEndian(table);
        int rowSize = ipv6 ? 56 : 24;
        if (count > (table.Length - 4) / rowSize) return null;
        var localBytes = local.GetAddressBytes();
        var remoteBytes = remote.GetAddressBytes();
        int stateOffset = ipv6 ? 48 : 0;
        int localOffset = ipv6 ? 0 : 4;
        int remoteOffset = ipv6 ? 24 : 12;
        int localPortOffset = ipv6 ? 20 : 8;
        int remotePortOffset = ipv6 ? 44 : 16;
        for (int index = 0; index < count; index++)
        {
            var row = table.Slice(4 + index * rowSize, rowSize);
            if (BinaryPrimitives.ReadUInt16BigEndian(row[localPortOffset..]) != localPort ||
                BinaryPrimitives.ReadUInt16BigEndian(row[remotePortOffset..]) != remotePort ||
                BinaryPrimitives.ReadUInt32LittleEndian(row[stateOffset..]) != Established ||
                !row.Slice(localOffset, localBytes.Length).SequenceEqual(localBytes) ||
                !row.Slice(remoteOffset, remoteBytes.Length).SequenceEqual(remoteBytes)) continue;
            if (ipv6 && (BinaryPrimitives.ReadUInt32BigEndian(row[16..]) != local.ScopeId ||
                BinaryPrimitives.ReadUInt32BigEndian(row[40..]) != remote.ScopeId)) continue;
            var pid = BinaryPrimitives.ReadInt32LittleEndian(row[^4..]);
            return pid > 0 ? pid : null;
        }
        return null;
    }

    [DllImport("iphlpapi.dll", ExactSpelling = true)]
    static extern int GetExtendedTcpTable([Out] byte[]? table, ref int size, [MarshalAs(UnmanagedType.Bool)] bool sort,
        int family, int tableClass, int reserved);
}
