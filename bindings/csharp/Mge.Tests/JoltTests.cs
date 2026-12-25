// Jolt worlds (mirrors tests/c/test_c_worlds.c); only the stubs without Jolt.
using Xunit;

namespace Mge.Tests;

public class JoltTests
{
    [Fact]
    public void BodiesFallRaysHitAndJointsBreak()
    {
        if (!JoltWorld.Available)
        {
            Assert.Null(JoltWorld.Create());
            return;
        }
        using var world = JoltWorld.Create()!;
        Assert.NotNull(world.AddBody(JoltBodyDesc.Default with { Motion = JoltMotion.Static, HalfExtents = (20, 0.5f, 20) }, (0, -0.5f, 0)));
        var sphere = world.AddBody(JoltBodyDesc.Default with { Shape = JoltShape.Sphere, Radius = 0.5f }, (0, 5, 0))!.Value;
        Assert.Equal(2u, world.BodyCount);
        for (int i = 0; i < 180; ++i) world.Step(1f / 60f);
        Assert.Equal(0.5f, world.GetTransform(sphere).Position.Y, 0.1f); // Resting on the floor

        var hit = world.Raycast((0, 10, 0), (0, -1, 0), 100)!.Value;
        Assert.Equal(sphere, hit.Body);
        Assert.Equal(1f, hit.Point.Y, 0.1f);

        var joint = world.AddJoint(sphere, null, JoltJointDesc.For(JoltJointType.Hinge) with { Anchor = (0, 0.5f, 0), BreakForce = 1 })!.Value;
        world.AddImpulse(sphere, (0, 500, 0));
        for (int i = 0; i < 10; ++i) world.Step(1f / 60f);
        Assert.True(world.JointBroken(joint));
        world.SetVelocity(sphere, (1, 0, 0));
        world.GetVelocity(sphere);

        world.RemoveBody(sphere);
        Assert.Throws<MgeException>(() => world.GetTransform(sphere));
    }

    private sealed class Falling : Game
    {
        public JoltWorld? World;
        public Entity Body;
        public bool Fell;
        private int _steps;

        public override bool Init(App app)
        {
            World = JoltWorld.Create();
            Body = app.CreateEntity();
            app.SetTransform(Body, Transform.Identity with { Position = (0, 10, 0) });
            JoltWorld.SetComponent(app, Body, JoltBodyDesc.Default);
            return true;
        }

        public override void Update(App app, float dt)
        {
            World!.StepApp(app, 1f / 60f); // A fixed step per frame keeps the test independent of the wall clock
            if (++_steps == 30)
            {
                Assert.NotNull(JoltWorld.ComponentBody(app, Body));
                Fell = app.GetTransform(Body)!.Value.Position.Y < 10;
                app.RequestStop();
            }
        }

        public override void Shutdown(App app) => World?.Dispose();
    }

    [Fact]
    public void AnEntityBodyMovesItsTransform()
    {
        if (!JoltWorld.Available) return;
        var game = new Falling();
        Assert.Equal(0, App.Run(Config.HeadlessFrames(0), game));
        Assert.True(game.Fell);
    }
}
