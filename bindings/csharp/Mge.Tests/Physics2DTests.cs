// 2D rigid bodies (mirrors tests/c/test_c_physics2d.c).
using Xunit;

namespace Mge.Tests;

public class Physics2DTests
{
    private const float Dt = 1f / 60f;

    private static Entity Spawn(App app, Body2DDesc body, float x, float y)
    {
        var e = app.CreateEntity();
        app.SetTransform(e, Transform.Identity with { Position = (x, y, 0) });
        PhysicsWorld2D.SetBody(app, e, body);
        return e;
    }

    private sealed class Bodies : Game
    {
        public bool Done;

        public override bool Init(App app)
        {
            // 12 x 6 tiles: ground and a one-way platform
            var tiles = new Tile2D[6, 12];
            for (int x = 0; x < 12; ++x) tiles[5, x] = Tile2D.Solid;
            tiles[2, 2] = Tile2D.OneWay;
            using var world = new PhysicsWorld2D((0, 20), substeps: 6);
            world.SetTiles(tiles);
            world.SetSleep(delay: 0.25f);

            var onPlatform = Spawn(app, Body2DDesc.Polygon([(0, -0.6f), (0.6f, 0.3f), (-0.6f, 0.3f)]), 2.5f, 1);
            var onGround = Spawn(app, Body2DDesc.Box((0.5f, 0.5f)), 6, 4.5f);
            var trigger = Spawn(app, Body2DDesc.Box((0.5f, 0.5f), 0) with { IsTrigger = true }, 2.5f, 1.8f);
            var events = new List<TriggerEvent2D>();
            for (int i = 0; i < 90; ++i)
            {
                world.Step(app, Dt);
                events.AddRange(world.TriggerEvents);
            }
            Assert.Equal([new TriggerEvent2D(trigger, onPlatform, true)], events);
            Assert.Equal(1.7f, app.GetTransform(onPlatform)!.Value.Position.Y, 0.01f);
            var body = PhysicsWorld2D.GetBody(app, onPlatform)!.Value;
            Assert.True(body is { Shape: Shape2D.Polygon, Grounded: true, Sleeping: true, Corners.Length: 3 });
            Assert.Equal(2, world.SleepingCount);

            var hit = world.Raycast((6, 2), (0, 1), 10)!.Value;
            Assert.Equal(onGround, hit.Entity);
            Assert.Equal(2, hit.Distance, 0.01f);
            hit = world.Raycast((8, 2), (0, 1), 10)!.Value;
            Assert.Null(hit.Entity);
            Assert.Equal((0, -1), hit.Normal);
            Assert.Null(world.Raycast((8, 2), (0, 1), 1));

            PhysicsWorld2D.ApplyImpulse(app, onGround, (3, 0), (6, 4));
            Assert.Equal(9, PhysicsWorld2D.GetBody(app, onGround)!.Value.AngularVelocity, 0.05f);
            PhysicsWorld2D.SetVelocity(app, onGround, null, 0);
            Assert.Equal(3, PhysicsWorld2D.GetBody(app, onGround)!.Value.Velocity.X, 0.01f);
            Assert.Equal(0, PhysicsWorld2D.GetBody(app, onGround)!.Value.AngularVelocity);
            PhysicsWorld2D.Wake(app, onPlatform);
            PhysicsWorld2D.RemoveBody(app, onGround);
            Assert.Null(PhysicsWorld2D.GetBody(app, onGround));
            Assert.Throws<MgeException>(() => PhysicsWorld2D.Wake(app, onGround));
            Assert.Throws<MgeException>(() => PhysicsWorld2D.SetBody(app, onGround, Body2DDesc.Polygon([(0, 0), (1, 1)])));
            Done = true;
            app.RequestStop();
            return true;
        }
    }

    private sealed class Joined : Game
    {
        public bool Done;

        public override bool Init(App app)
        {
            using var world = new PhysicsWorld2D();
            world.SetTiles(null);
            var hanging = Spawn(app, Body2DDesc.Capsule(0.1f, 1), 0, 2);
            Assert.NotNull(world.AddJoint(app, hanging, null, Joint2DDesc.For(Joint2DType.Distance) with { Anchor = (0, 2) }));
            var wheel = Spawn(app, Body2DDesc.Circle(0.2f), 5, 0);
            var axle = world.AddJoint(app, wheel, null, Joint2DDesc.For(Joint2DType.Revolute) with { Anchor = (5, 0), Motor = true, MotorSpeed = 1 })!.Value;
            var load = Spawn(app, Body2DDesc.Circle(0.2f), 9, 0);
            var weld = Joint2DDesc.For(Joint2DType.Weld) with { BreakForce = 5 };
            var weak = world.AddJoint(app, load, null, weld)!.Value;
            var broken = new List<Joint>();
            for (int i = 0; i < 60; ++i)
            {
                world.Step(app, Dt);
                broken.AddRange(world.BrokenJoints);
            }
            Assert.Equal([weak], broken);
            Assert.False(world.JointExists(weak));
            Assert.Equal(2, app.GetTransform(hanging)!.Value.Position.Y, 0.01f);
            Assert.Equal(1, world.JointAngle(axle), 0.02f);
            world.SetMotor(axle, false);
            Assert.Throws<MgeException>(() => world.SetMotor(weak, true, 1));
            world.RemoveJoint(axle);
            Assert.False(world.JointExists(axle));
            Assert.Null(world.AddJoint(app, load, load, weld));
            Done = true;
            app.RequestStop();
            return true;
        }
    }

    [Fact]
    public void BodiesRestOnTiles()
    {
        Assert.Throws<ArgumentOutOfRangeException>(() => new PhysicsWorld2D(unit: 0));
        var game = new Bodies();
        Assert.Equal(0, App.Run(Config.HeadlessFrames(1), game));
        Assert.True(game.Done);
    }

    [Fact]
    public void JointsHoldTurnAndBreak()
    {
        var game = new Joined();
        Assert.Equal(0, App.Run(Config.HeadlessFrames(1), game));
        Assert.True(game.Done);
    }
}
