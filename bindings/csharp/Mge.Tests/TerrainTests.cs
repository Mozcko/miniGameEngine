// Terrain (mirrors tests/c/test_c_terrain.c).
using Xunit;

namespace Mge.Tests;

public class TerrainTests
{
    private sealed class Ground : Game
    {
        public bool Done;

        public override bool Init(App app)
        {
            Heights(app);
            Layers(app);
            Standing(app);
            Done = true;
            app.RequestStop();
            return true;
        }

        private static void Heights(App app)
        {
            using var t = new Terrain(app, 33, 33, 1, (-16, 5, -16));
            Assert.Throws<MgeException>(() => new Terrain(null, 1, 33));
            Assert.Throws<MgeException>(() => Terrain.FromPng(null, "no/such/file.png", 0, 1));
            Assert.Equal((33, 33), t.Size);
            t.Raise(0, 0, 6, 3);
            Assert.Equal(8, t.HeightAt(0, 0));
            Assert.Equal(5, t.HeightAt(9, 0));
            var hit = t.Raycast((0.5f, 50, 0.5f), (0, -2, 0), 100);
            Assert.InRange(hit!.Value.Point.Y, 7, 8);
            Assert.True(hit.Value.Normal.Y > 0.5f);
            Assert.Null(t.Raycast((0.5f, 50, 0.5f), (0, -2, 0), 10));
            Assert.True(t.NormalAt(3, 0).X > 0.1f);
            t.SmoothAll(2);
            t.Smooth(0, 0, 3);
            Assert.True(t.HeightAt(0, 0) < 8);
            t.Flatten(0, 0, 8, 6);
            var heights = t.GetHeights();
            Assert.Equal(1, heights[16 * 33 + 16]);

            for (int i = 0; i < heights.Length; ++i) heights[i] = i % 33;
            t.SetHeights(heights);
            Assert.Throws<MgeException>(() => t.SetHeights(heights.AsSpan(1)));
            var noise = TerrainNoise.Default with { Height = 4, Size = 20, Bend = 3 };
            t.AddNoise(noise);
            Assert.InRange(t.HeightAt(-6, 2), 11, 19);
            Assert.NotEqual(15, t.HeightAt(-6, 2));
            Assert.Throws<MgeException>(() => t.AddNoise(noise with { Octaves = 0 }));
            t.SetOrigin((0, 0, 0));
            Assert.Equal(t.GetHeights()[33 + 2], t.HeightAt(2, 1));
        }

        private static void Layers(App app)
        {
            using var t = new Terrain(app, 65, 65);
            t.Raise(32, 32, 20, 30);
            t.ApplyRules(TerrainRule.For(1) with { MinSlope = 35 }, TerrainRule.For(2) with { MinHeight = 26 });
            Assert.Throws<MgeException>(() => t.ApplyRules(TerrainRule.For(8)));
            t.Paint(2, 2, 4, 5);
            Assert.Equal((0, 1, 2, 5), (t.LayerAt(60, 2), t.LayerAt(22, 32), t.LayerAt(32, 32), t.LayerAt(2, 2)));
            t.SetSettings(TerrainSettings.Default with { Pbr = true });
            t.SetLayer(0, TerrainLayer.Default);
            Assert.Throws<MgeException>(() => t.SetLayer(8, TerrainLayer.Default));
            t.Draw(app); // Nothing without a GPU
        }

        private static void Standing(App app)
        {
            using var t = new Terrain(null, 65, 65);
            t.Raise(32, 32, 20, 6);
            TerrainMove move = default;
            move = move with { Feet = (8, 0, 32) };
            for (int i = 0; i < 480; ++i)
                move = t.MoveCapsule(move.Feet, 0.3f, 1.8f, (0.1f, -0.05f, 0), 45, move.Grounded);
            Assert.True(move.Grounded && move.Feet.X > 50);

            var ground = app.CreateEntity();
            app.SetTransform(ground, Transform.Identity);
            t.SetBody(app, ground);
            var box = app.CreateEntity();
            app.SetTransform(box, Transform.Identity with { Position = (32, 8, 32) });
            PhysicsWorld.SetBody(app, box, BodyDesc.Box((0.5f, 0.5f, 0.5f)));
            using var world = new PhysicsWorld();
            for (int i = 0; i < 120; ++i) world.Step(app, 1f / 60f);
            Assert.Equal(6.5f, app.GetTransform(box)!.Value.Position.Y, 0.1f);
        }
    }

    [Fact]
    public void HeightsLayersAndStandingOnIt()
    {
        var game = new Ground();
        Assert.Equal(0, App.Run(new Config { Headless = true }, game));
        Assert.True(game.Done);
    }
}
