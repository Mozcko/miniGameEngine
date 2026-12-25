// Sessions over the deterministic simulator and ECS replication (mirrors tests/c/test_c_worlds.c).
using Xunit;

namespace Mge.Tests;

public class NetTests
{
    [Fact]
    public void AClientConnectsExchangesMessagesAndIsKicked()
    {
        using var sim = new NetSimulator(7);
        using var serverPort = sim.Endpoint(4000)!;
        using var clientPort = sim.Endpoint(4001)!;
        Assert.Equal(4000, serverPort.Port);
        sim.SetConditions(new NetConditions(20));
        using var server = NetServer.Create(serverPort)!;
        using var client = NetClient.Create(clientPort, NetConfig.Default)!;
        Assert.Throws<MgeException>(() => client.Connect("not an address", 0));
        client.Connect("127.0.0.1:4000", 0);
        Assert.Equal(ClientState.Connecting, client.State);

        uint? connected = null;
        byte[] hello = [];
        for (int i = 0; i < 240 && hello.Length == 0; ++i)
        {
            client.Update(sim.Now);
            server.Update(sim.Now);
            while (server.Poll() is { } e)
                if (e.Kind == NetEventKind.Connected)
                {
                    connected = e.Client;
                    Assert.True(server.Send(e.Client, Channel.Reliable, "hello"u8));
                }
            while (client.Poll() is { } e)
                if (e.Kind == NetEventKind.Message) hello = e.Data;
            sim.Advance(1.0 / 60.0);
        }
        Assert.Equal("hello"u8.ToArray(), hello);
        Assert.Equal(1u, server.ClientCount);
        Assert.Equal(ClientState.Connected, client.State);
        Assert.Equal(connected, client.Id);

        server.Kick(connected!.Value);
        bool kicked = false;
        for (int i = 0; i < 120; ++i)
        {
            server.Update(sim.Now);
            client.Update(sim.Now);
            while (server.Poll() is not null) { }
            while (client.Poll() is { } e) kicked |= e.Kind == NetEventKind.Disconnected && e.Reason == 5;
            sim.Advance(1.0 / 60.0);
        }
        Assert.True(kicked);
        Assert.Equal(0u, server.ClientCount);
        // Disposal runs in reverse order: client, server, ports, simulator
    }

    private sealed class Replication : Game
    {
        public int Result = 1;

        public override bool Init(App app)
        {
            using var sim = new NetSimulator(3);
            using var serverPort = sim.Endpoint(5000)!;
            using var clientPort = sim.Endpoint(5001)!;
            using var server = NetServer.Create(serverPort)!;
            using var client = NetClient.Create(clientPort)!;
            using var rs = ReplicationServer.Create(app, server)!;
            using var rc = ReplicationClient.Create(app, client)!;
            rs.SetInput((_, _, _, _) => { });
            rc.SetInput((_, _, _, _) => { });

            var crate = app.CreateEntity();
            app.SetTransform(crate, Transform.Identity);
            rs.Replicate(crate);
            Assert.Throws<MgeException>(() => rs.Replicate(Entity.Null));

            client.Connect("127.0.0.1:5000", 0);
            for (int i = 0; i < 240 && rc.EntityCount == 0; ++i)
            {
                rc.Update(sim.Now, 1f / 60f);
                rs.Update(sim.Now, 1f / 60f);
                while (server.Poll() is not null) { }
                while (client.Poll() is not null) { }
                sim.Advance(1.0 / 60.0);
            }
            rc.Interpolate(sim.Now);
            Result = rc.EntityCount != 1 ? 2 : rc.OwnedEntity is not null ? 3 : 0;
            return true;
        }

        public override void Update(App app, float dt) => app.RequestStop();
    }

    [Fact]
    public void AServerEntityReachesTheClient()
    {
        var game = new Replication();
        Assert.Equal(0, App.Run(Config.HeadlessFrames(0), game));
        Assert.Equal(0, game.Result);
    }
}
