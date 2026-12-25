// Raw P/Invoke declarations for networking in mge_c.h (#383). Use the safe API in Net.cs.
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public struct NativeNetConfig
{
    public nuint StructSize;
    public uint ProtocolId;
    public double Timeout;
    public uint MaxClients;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeNetEvent
{
    public int Type;
    public uint Client;
    public int Reason;
    public int Channel;
    public byte* Data;
    public nuint Size;

    internal NetEvent ToEvent() =>
        new((NetEventKind)Type, Client, Reason, (Channel)Channel,
            Data == null || Size == 0 ? Array.Empty<byte>() : new ReadOnlySpan<byte>(Data, (int)Size).ToArray());
}

public static unsafe partial class Native
{
    public const uint NetNoClient = 0xFFFFFFFFu;

    [LibraryImport(Library, EntryPoint = "mge_net_config_default")] public static partial void NetConfigDefault(NativeNetConfig* config);
    [LibraryImport(Library, EntryPoint = "mge_net_udp_open")] public static partial nint NetUdpOpen(ushort port);
    [LibraryImport(Library, EntryPoint = "mge_net_simulator_create")] public static partial nint NetSimulatorCreate(ulong seed);
    [LibraryImport(Library, EntryPoint = "mge_net_simulator_destroy")] public static partial void NetSimulatorDestroy(nint sim);
    [LibraryImport(Library, EntryPoint = "mge_net_simulator_endpoint")] public static partial nint NetSimulatorEndpoint(nint sim, ushort port);
    [LibraryImport(Library, EntryPoint = "mge_net_simulator_set_conditions")] public static partial void NetSimulatorSetConditions(nint sim, NetConditions* conditions);
    [LibraryImport(Library, EntryPoint = "mge_net_simulator_advance")] public static partial void NetSimulatorAdvance(nint sim, double seconds);
    [LibraryImport(Library, EntryPoint = "mge_net_simulator_now")] public static partial double NetSimulatorNow(nint sim);
    [LibraryImport(Library, EntryPoint = "mge_net_transport_port")] public static partial ushort NetTransportPort(nint transport);
    [LibraryImport(Library, EntryPoint = "mge_net_transport_destroy")] public static partial void NetTransportDestroy(nint transport);

    [LibraryImport(Library, EntryPoint = "mge_net_server_create")] public static partial nint NetServerCreate(nint transport, NativeNetConfig* config);
    [LibraryImport(Library, EntryPoint = "mge_net_server_destroy")] public static partial void NetServerDestroy(nint server);
    [LibraryImport(Library, EntryPoint = "mge_net_server_update")] public static partial void NetServerUpdate(nint server, double now);
    [LibraryImport(Library, EntryPoint = "mge_net_server_poll")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool NetServerPoll(nint server, NativeNetEvent* e);
    [LibraryImport(Library, EntryPoint = "mge_net_server_send")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool NetServerSend(nint server, uint client, int channel, byte* data, nuint size);
    [LibraryImport(Library, EntryPoint = "mge_net_server_broadcast")] public static partial void NetServerBroadcast(nint server, int channel, byte* data, nuint size);
    [LibraryImport(Library, EntryPoint = "mge_net_server_kick")] public static partial void NetServerKick(nint server, uint client);
    [LibraryImport(Library, EntryPoint = "mge_net_server_client_count")] public static partial uint NetServerClientCount(nint server);

    [LibraryImport(Library, EntryPoint = "mge_net_client_create")] public static partial nint NetClientCreate(nint transport, NativeNetConfig* config);
    [LibraryImport(Library, EntryPoint = "mge_net_client_destroy")] public static partial void NetClientDestroy(nint client);
    [LibraryImport(Library, EntryPoint = "mge_net_client_connect", StringMarshalling = StringMarshalling.Utf8)]
    public static partial int NetClientConnect(nint client, string address, double now);
    [LibraryImport(Library, EntryPoint = "mge_net_client_disconnect")] public static partial void NetClientDisconnect(nint client);
    [LibraryImport(Library, EntryPoint = "mge_net_client_update")] public static partial void NetClientUpdate(nint client, double now);
    [LibraryImport(Library, EntryPoint = "mge_net_client_poll")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool NetClientPoll(nint client, NativeNetEvent* e);
    [LibraryImport(Library, EntryPoint = "mge_net_client_send")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool NetClientSend(nint client, int channel, byte* data, nuint size);
    [LibraryImport(Library, EntryPoint = "mge_net_client_get_state")] public static partial int NetClientGetState(nint client);
    [LibraryImport(Library, EntryPoint = "mge_net_client_get_id")] public static partial uint NetClientGetId(nint client);
    [LibraryImport(Library, EntryPoint = "mge_net_client_rtt_ms")] public static partial float NetClientRttMs(nint client);

    [LibraryImport(Library, EntryPoint = "mge_replication_server_create")] public static partial nint ReplicationServerCreate(nint app, nint server, nint* components, nuint count);
    [LibraryImport(Library, EntryPoint = "mge_replication_server_destroy")] public static partial void ReplicationServerDestroy(nint replication);
    [LibraryImport(Library, EntryPoint = "mge_replication_server_replicate")] public static partial int ReplicationServerReplicate(nint replication, ulong entity, uint owner);
    [LibraryImport(Library, EntryPoint = "mge_replication_server_set_input")] public static partial void ReplicationServerSetInput(nint replication, delegate* unmanaged<nint, ulong, byte*, nuint, float, nint, void> fn, nint user);
    [LibraryImport(Library, EntryPoint = "mge_replication_server_update")] public static partial void ReplicationServerUpdate(nint replication, double now, float dt);
    [LibraryImport(Library, EntryPoint = "mge_replication_client_create")] public static partial nint ReplicationClientCreate(nint app, nint client, nint* components, nuint count);
    [LibraryImport(Library, EntryPoint = "mge_replication_client_destroy")] public static partial void ReplicationClientDestroy(nint replication);
    [LibraryImport(Library, EntryPoint = "mge_replication_client_set_input")] public static partial void ReplicationClientSetInput(nint replication, delegate* unmanaged<nint, ulong, byte*, nuint, float, nint, void> fn, nint user);
    [LibraryImport(Library, EntryPoint = "mge_replication_client_update")] public static partial void ReplicationClientUpdate(nint replication, double now, float dt, byte* input, nuint size);
    [LibraryImport(Library, EntryPoint = "mge_replication_client_interpolate")] public static partial void ReplicationClientInterpolate(nint replication, double now);
    [LibraryImport(Library, EntryPoint = "mge_replication_client_owned_entity")] public static partial ulong ReplicationClientOwnedEntity(nint replication);
    [LibraryImport(Library, EntryPoint = "mge_replication_client_entity_count")] public static partial uint ReplicationClientEntityCount(nint replication);
}
