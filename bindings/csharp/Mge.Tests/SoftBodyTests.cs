// Ropes and cloths (mirrors tests/c/test_c_soft_body.c).
using Xunit;

namespace Mge.Tests;

public class SoftBodyTests
{
    private const float Dt = 1f / 60f;

    private sealed class Yard : Game
    {
        public bool Done;

        public override bool Init(App app)
        {
            using var world = new PhysicsWorld();
            Rope(app, world);
            Flag(app, world);
            Done = true;
            app.RequestStop();
            return true;
        }

        private static void Rope(App app, PhysicsWorld world)
        {
            var hook = app.CreateEntity();
            app.SetTransform(hook, Transform.Identity with { Position = (2, 5, 0) });
            var rope = app.CreateEntity();
            SoftBody.SetRope(app, rope, (0, 5, 0), (2, 5, 0), 21, 3);
            Assert.True(SoftBody.Has(app, rope) && !SoftBody.Has(app, hook));
            SoftBody.Pin(app, rope, 0);
            SoftBody.Pin(app, rope, 20, hook);
            Assert.Throws<MgeException>(() => SoftBody.Pin(app, rope, 21));
            Assert.Throws<MgeException>(() => SoftBody.Pin(app, rope, 1, rope)); // It has no Transform

            app.SetTransform(hook, Transform.Identity with { Position = (2, 7, 0) });
            for (int i = 0; i < 120; ++i) world.Step(app, Dt);
            var points = SoftBody.Positions(app, rope);
            Assert.Equal(21, points.Length);
            Assert.Equal(5, points[0].Y, 0.001f);
            Assert.Equal(7, points[20].Y, 0.001f);
            Assert.True(points[10].Y < 5.9f);
            Assert.Equal(new SoftBodyState(21, 1, 2, false), SoftBody.GetState(app, rope));

            SoftBody.Unpin(app, rope, 20);
            SoftBody.SetDesc(app, rope, SoftBodyDesc.Default with { GravityScale = 0, Damping = 100 });
            SoftBody.Shift(app, rope, (0, 10, 0));
            SoftBody.Wake(app, rope);
            for (int i = 0; i < 60; ++i) world.Step(app, Dt);
            points = SoftBody.Positions(app, rope);
            Assert.Equal(15, points[0].Y, 0.001f);
            Assert.True(points[8].Y > 14);

            Assert.Throws<MgeException>(() => SoftBody.SetRope(app, rope, (0, 0, 0), (1, 0, 0), 1));
            SoftBody.Remove(app, rope);
            Assert.Null(SoftBody.GetState(app, rope));
            Assert.Empty(SoftBody.Positions(app, rope));
        }

        private static void Flag(App app, PhysicsWorld world)
        {
            var flag = app.CreateEntity();
            SoftBody.SetCloth(app, flag, (0, 3, 0), (0, 0, 1), (0, -1, 0), 9, 7, SoftBodyDesc.Default with { Stiffness = 0.001f });
            SoftBody.Pin(app, flag, 0);
            SoftBody.Pin(app, flag, 6 * 9);
            world.SetWind((15, 0, 0));
            world.SetSoftSubsteps(10);
            Assert.Throws<MgeException>(() => world.SetSoftSubsteps(0));
            for (int i = 0; i < 90; ++i) world.Step(app, Dt);
            Assert.True(SoftBody.Positions(app, flag)[8].X > 0.4f);

            // Headless it isn't drawn, but it is made all the same
            using var mesh = Mesh.Dynamic(app)!;
            SoftBody.UpdateMesh(app, flag, mesh, app.Alpha);
            SoftBody.UpdateMesh(app, flag, mesh, 1, SoftMeshOptions.Default with { Color = (1, 0, 0, 1), UvScale = (2, 2) });
            using var cube = Mesh.Cube(app, 1)!;
            Assert.Throws<MgeException>(() => SoftBody.UpdateMesh(app, flag, cube, 1));
        }
    }

    [Fact]
    public void ARopeAFlagAndItsMesh()
    {
        var game = new Yard();
        Assert.Equal(0, App.Run(Config.HeadlessFrames(1), game));
        Assert.True(game.Done);
    }
}
