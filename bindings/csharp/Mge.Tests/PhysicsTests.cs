// Rigid bodies on the engine's own solver (mirrors tests/c/test_c_physics.c).
using Xunit;

namespace Mge.Tests;

public class PhysicsTests
{
    private sealed class Bodies : Game
    {
        public bool Done;

        private static Entity Spawn(App app, BodyDesc body, (float X, float Y, float Z) position)
        {
            var e = app.CreateEntity();
            app.SetTransform(e, Transform.Identity with { Position = position });
            PhysicsWorld.SetBody(app, e, body);
            return e;
        }

        public override bool Init(App app)
        {
            using var blocks = new BlockRegistry();
            ushort stone = blocks.Register(new BlockDesc("Stone", true, true, (1, 1, 1, 1)));
            using var voxels = new VoxelWorld(blocks, (x, y, z) => y < 0 ? stone : (ushort)0);
            using (var mesh = CollisionMesh.Create([10, 1, -9, 30, 1, -9, 30, 1, 9, 10, 1, 9], [0, 2, 1, 0, 3, 2])!)
                Spawn(app, BodyDesc.StaticMesh(mesh), (0, 0, 0)); // The body keeps the triangles

            var ball = BodyDesc.Sphere(0.5f) with { Velocity = (3, 0, 0) };
            var rolling = Spawn(app, ball, (0, 0.5f, 0));
            var onMesh = Spawn(app, ball, (15, 2, 0));
            var domino = Spawn(app, BodyDesc.Box((0.1f, 0.6f, 0.5f)), (0, 0.6f, 5));
            PhysicsWorld.ApplyImpulse(app, domino, (1.5f, 0, 0), (0, 1.1f, 5));

            using var world = new PhysicsWorld(substeps: 6);
            for (int i = 0; i < 90; ++i) world.Step(app, 1f / 60f, voxels);

            Assert.Equal(0.5f, app.GetTransform(rolling)!.Value.Position.Y, 0.02f);
            Assert.Equal(1.5f, app.GetTransform(onMesh)!.Value.Position.Y, 0.02f);
            Assert.Equal(0.1f, app.GetTransform(domino)!.Value.Position.Y, 0.02f);
            Assert.True(MathF.Abs(app.GetTransform(domino)!.Value.Rotation.Z) > 0.69f);
            var body = PhysicsWorld.GetBody(app, rolling)!.Value;
            Assert.Equal(BodyShape.Sphere, body.Shape);
            Assert.True(body.Grounded && body.Rotates && body.AngularVelocity.Z < -3);

            PhysicsWorld.SetVelocity(app, rolling, null, (0, 0, 0));
            body = PhysicsWorld.GetBody(app, rolling)!.Value;
            Assert.True(body.Velocity.X > 1);
            Assert.Equal(0, body.AngularVelocity.Z);

            Assert.True(PhysicsWorld.GetBody(app, domino)!.Value is { CanSleep: true, Sleeping: true });
            Assert.True(world.SleepingCount >= 1);
            PhysicsWorld.Wake(app, domino);
            world.SetSleep(velocity: 0);
            world.Step(app, 1f / 60f, voxels);
            Assert.Equal(0, world.SleepingCount);
            Assert.False(PhysicsWorld.GetBody(app, domino)!.Value.Sleeping);
            Assert.Throws<MgeException>(() => world.SetSleep(-1));

            var empty = app.CreateEntity();
            Assert.Null(PhysicsWorld.GetBody(app, empty));
            Assert.Throws<MgeException>(() => PhysicsWorld.ApplyImpulse(app, empty, (1, 0, 0)));
            Done = true;
            app.RequestStop();
            return true;
        }
    }

    [Fact]
    public void BodiesRollAndTipOver()
    {
        Assert.Null(CollisionMesh.Create([], []));
        Assert.Equal(2, BodyDesc.Capsule(0.3f, 2).Height);
        Assert.Throws<ArgumentOutOfRangeException>(() => new PhysicsWorld(substeps: 0));
        var game = new Bodies();
        Assert.Equal(0, App.Run(Config.HeadlessFrames(1), game));
        Assert.True(game.Done);
    }
}
