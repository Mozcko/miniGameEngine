// Networking (#383): transports (UDP or a deterministic simulator), client/server sessions and ECS replication.
// Everything is polled with explicit time. Dispose in reverse order of creation: replication, then the session,
// then its transport, then the simulator.
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

public enum Channel { Unreliable = 0, Reliable = 1 }
public enum NetEventKind { Connected = 0, Disconnected = 1, Message = 2 }
public enum ClientState { Disconnected = 0, Connecting = 1, Connected = 2 }

/// <summary>A session event; Data is a copy of the message bytes. Reason (disconnects): 1 requested, 2 timed out,
/// 3 rejected, 4 server full, 5 kicked.</summary>
public sealed record NetEvent(NetEventKind Kind, uint Client, int Reason, Channel Channel, byte[] Data);

/// <summary>Session settings; both sides must use the same ProtocolId.</summary>
public record struct NetConfig(uint ProtocolId, double Timeout, uint MaxClients)
{
    public static unsafe NetConfig Default
    {
        get
        {
            var raw = new NativeNetConfig { StructSize = (nuint)sizeof(NativeNetConfig) };
            Native.NetConfigDefault(&raw);
            return new NetConfig(raw.ProtocolId, raw.Timeout, raw.MaxClients);
        }
    }

    internal unsafe NativeNetConfig ToNative()
    {
        var raw = new NativeNetConfig { StructSize = (nuint)sizeof(NativeNetConfig) };
        Native.NetConfigDefault(&raw);
        raw.ProtocolId = ProtocolId;
        raw.Timeout = Timeout;
        raw.MaxClients = MaxClients;
        return raw;
    }
}

/// <summary>Simulated network conditions (one-way latency; loss and duplicate in 0..1).</summary>
public record struct NetConditions(float LatencyMs, float JitterMs = 0, float Loss = 0, float Duplicate = 0);

/// <summary>A deterministic in-memory network for tests; its clock only moves with Advance.</summary>
public sealed unsafe class NetSimulator : SafeHandle
{
    public NetSimulator(ulong seed) : base(0, true) => SetHandle(Native.NetSimulatorCreate(seed));
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.NetSimulatorDestroy(handle);
        return true;
    }
    /// <summary>A transport bound to port on the simulated network.</summary>
    public Transport? Endpoint(ushort port) => Transport.Wrap(Native.NetSimulatorEndpoint(handle, port));
    public void SetConditions(NetConditions conditions) => Native.NetSimulatorSetConditions(handle, &conditions);
    public void Advance(double seconds) => Native.NetSimulatorAdvance(handle, seconds);
    /// <summary>The simulated clock, in seconds.</summary>
    public double Now => Native.NetSimulatorNow(handle);
}

/// <summary>Sends and receives datagrams: a UDP socket or a simulator endpoint.</summary>
public sealed class Transport : SafeHandle
{
    private Transport(nint raw) : base(0, true) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    internal nint Raw => handle;
    protected override bool ReleaseHandle()
    {
        Native.NetTransportDestroy(handle);
        return true;
    }
    internal static Transport? Wrap(nint raw) => raw == 0 ? null : new Transport(raw);
    /// <summary>Opens a UDP socket (port 0 = any free port).</summary>
    public static Transport? Udp(ushort port) => Wrap(Native.NetUdpOpen(port));
    public ushort Port => Native.NetTransportPort(handle);
}

/// <summary>Accepts clients over a transport.</summary>
public sealed unsafe class NetServer : SafeHandle
{
    private NetServer(nint raw) : base(0, true) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    internal nint Raw => handle;
    protected override bool ReleaseHandle()
    {
        Native.NetServerDestroy(handle);
        return true;
    }
    public static NetServer? Create(Transport transport, NetConfig? config = null)
    {
        nint raw;
        if (config is { } c)
        {
            var n = c.ToNative();
            raw = Native.NetServerCreate(transport.Raw, &n);
        }
        else
        {
            raw = Native.NetServerCreate(transport.Raw, null);
        }
        return raw == 0 ? null : new NetServer(raw);
    }
    public void Update(double now) => Native.NetServerUpdate(handle, now);
    public NetEvent? Poll()
    {
        NativeNetEvent e;
        return Native.NetServerPoll(handle, &e) ? e.ToEvent() : null;
    }
    public bool Send(uint client, Channel channel, ReadOnlySpan<byte> data)
    {
        fixed (byte* p = data) return Native.NetServerSend(handle, client, (int)channel, p, (nuint)data.Length);
    }
    public void Broadcast(Channel channel, ReadOnlySpan<byte> data)
    {
        fixed (byte* p = data) Native.NetServerBroadcast(handle, (int)channel, p, (nuint)data.Length);
    }
    public void Kick(uint client) => Native.NetServerKick(handle, client);
    public uint ClientCount => Native.NetServerClientCount(handle);
}

/// <summary>Connects to a server over a transport.</summary>
public sealed unsafe class NetClient : SafeHandle
{
    private NetClient(nint raw) : base(0, true) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    internal nint Raw => handle;
    protected override bool ReleaseHandle()
    {
        Native.NetClientDestroy(handle);
        return true;
    }
    public static NetClient? Create(Transport transport, NetConfig? config = null)
    {
        nint raw;
        if (config is { } c)
        {
            var n = c.ToNative();
            raw = Native.NetClientCreate(transport.Raw, &n);
        }
        else
        {
            raw = Native.NetClientCreate(transport.Raw, null);
        }
        return raw == 0 ? null : new NetClient(raw);
    }
    /// <summary>Starts connecting to "host:port"; throws MgeException on a bad address.</summary>
    public void Connect(string address, double now) => App.Check(Native.NetClientConnect(handle, address, now));
    public void Disconnect() => Native.NetClientDisconnect(handle);
    public void Update(double now) => Native.NetClientUpdate(handle, now);
    public NetEvent? Poll()
    {
        NativeNetEvent e;
        return Native.NetClientPoll(handle, &e) ? e.ToEvent() : null;
    }
    public bool Send(Channel channel, ReadOnlySpan<byte> data)
    {
        fixed (byte* p = data) return Native.NetClientSend(handle, (int)channel, p, (nuint)data.Length);
    }
    public ClientState State => (ClientState)Native.NetClientGetState(handle);
    /// <summary>The id the server gave this client; null until connected.</summary>
    public uint? Id => Native.NetClientGetId(handle) is var id && id != Native.NetNoClient ? id : null;
    public float RttMs => Native.NetClientRttMs(handle);
}

/// <summary>Applies one player's input to its entity, on both sides (prediction and authority).</summary>
public delegate void NetInputHandler(App app, Entity entity, ReadOnlySpan<byte> input, float dt);

internal static unsafe class ReplicationInterop
{
    [UnmanagedCallersOnly]
    public static void Input(nint app, ulong entity, byte* input, nuint size, float dt, nint user)
    {
        var f = (NetInputHandler)GCHandle.FromIntPtr(user).Target!;
        App.With(app, a => AppCallbacksStore.Guard(() =>
            f(a, new Entity(entity), input == null ? ReadOnlySpan<byte>.Empty : new ReadOnlySpan<byte>(input, (int)size), dt)));
    }

    public static nint Create(string[] components, Func<nint, nuint, nint> create)
    {
        var names = components.Select(Marshal.StringToCoTaskMemUTF8).ToArray();
        try
        {
            fixed (nint* p = names) return create((nint)p, (nuint)names.Length);
        }
        finally
        {
            foreach (var n in names) Marshal.FreeCoTaskMem(n);
        }
    }
}

/// <summary>Server side of ECS replication: snapshots of replicated entities (their Transform plus the named
/// reflected components) and client input.</summary>
public sealed unsafe class ReplicationServer : SafeHandle
{
    private GCHandle _input;

    private ReplicationServer(nint raw) : base(0, true) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.ReplicationServerDestroy(handle);
        if (_input.IsAllocated) _input.Free();
        return true;
    }
    public static ReplicationServer? Create(App app, NetServer server, params string[] components)
    {
        nint raw = ReplicationInterop.Create(components,
            (p, n) => Native.ReplicationServerCreate(app.Raw, server.Raw, (nint*)p, n));
        return raw == 0 ? null : new ReplicationServer(raw);
    }
    /// <summary>owner null = server-owned.</summary>
    public void Replicate(Entity entity, uint? owner = null)
    {
        if (entity == Entity.Null) throw new MgeException(-2, "null entity");
        App.Check(Native.ReplicationServerReplicate(handle, entity.Value, owner ?? Native.NetNoClient));
    }
    public void SetInput(NetInputHandler handler)
    {
        var old = _input;
        _input = GCHandle.Alloc(handler);
        Native.ReplicationServerSetInput(handle, &ReplicationInterop.Input, GCHandle.ToIntPtr(_input));
        if (old.IsAllocated) old.Free();
    }
    /// <summary>Updates the session too (no separate NetServer.Update).</summary>
    public void Update(double now, float dt) => Native.ReplicationServerUpdate(handle, now, dt);
}

/// <summary>Client side of ECS replication: mirrors the server's entities, predicts its own and interpolates the rest.</summary>
public sealed unsafe class ReplicationClient : SafeHandle
{
    private GCHandle _input;

    private ReplicationClient(nint raw) : base(0, true) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.ReplicationClientDestroy(handle);
        if (_input.IsAllocated) _input.Free();
        return true;
    }
    public static ReplicationClient? Create(App app, NetClient client, params string[] components)
    {
        nint raw = ReplicationInterop.Create(components,
            (p, n) => Native.ReplicationClientCreate(app.Raw, client.Raw, (nint*)p, n));
        return raw == 0 ? null : new ReplicationClient(raw);
    }
    public void SetInput(NetInputHandler handler)
    {
        var old = _input;
        _input = GCHandle.Alloc(handler);
        Native.ReplicationClientSetInput(handle, &ReplicationInterop.Input, GCHandle.ToIntPtr(_input));
        if (old.IsAllocated) old.Free();
    }
    /// <summary>Sends this step's input (may be empty) and applies snapshots; updates the session too.</summary>
    public void Update(double now, float dt, ReadOnlySpan<byte> input = default)
    {
        fixed (byte* p = input) Native.ReplicationClientUpdate(handle, now, dt, p, (nuint)input.Length);
    }
    /// <summary>Moves remote entities to their interpolated poses; call before drawing.</summary>
    public void Interpolate(double now) => Native.ReplicationClientInterpolate(handle, now);
    /// <summary>The entity this client owns (predicted locally), if any.</summary>
    public Entity? OwnedEntity => new Entity(Native.ReplicationClientOwnedEntity(handle)) is var e && e != Entity.Null ? e : null;
    public uint EntityCount => Native.ReplicationClientEntityCount(handle);
}
