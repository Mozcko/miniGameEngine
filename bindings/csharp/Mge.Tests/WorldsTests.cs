// Floating origin and cell streaming (mirrors tests/c/test_c_worlds.c).
using Xunit;

namespace Mge.Tests;

public class WorldsTests
{
    [Fact]
    public void TheFloatingOriginRebasesAndConverts()
    {
        Assert.Null(FloatingOrigin.Create(0, 1));
        using var origin = FloatingOrigin.Create(100, 10)!;
        Assert.Null(origin.Update(null, (50, 0, 0)));
        var shift = origin.Update(null, (1234, 0, -567))!.Value;
        Assert.Equal(1, origin.RebaseCount);
        Assert.Equal(1230.0, origin.Origin.X, 9);
        Assert.Equal(-570.0, origin.Origin.Z, 9);
        Assert.Equal(1230f, shift.X, 3);
        var back = origin.ToWorld(origin.ToLocal((1e7 + 0.25, 2.0, -3.5)));
        Assert.Equal(2.0, back.Y, 6);
        Assert.Equal(-3.5, back.Z, 6);
    }

    private sealed class Cells : Game
    {
        public bool Done;

        public override bool Init(App app)
        {
            using var origin = FloatingOrigin.Create(1000, 10)!;
            var defaults = PartitionSettings.Default;
            Assert.Equal(256.0, defaults.CellSize);
            var settings = defaults with { CellSize = 10, LoadRadius = 15, UnloadRadius = 25, MaxLoadsPerUpdate = 100 };
            int loads = 0;
            // Cells along +x hold one crate each (cell 2 is empty, cell 3 is broken JSON)
            using var streamer = CellStreamer.Create(app, origin, settings, (x, _, _) =>
            {
                loads++;
                return x switch
                {
                    2 => null,
                    3 => "{ not json",
                    _ => """{"format":"mge-scene","entities":[{"id":1,"components":{"Transform":{"position":[5,0,5]}}}]}""",
                };
            })!;

            streamer.Update((5, 0, 5));
            Assert.Equal(0u, streamer.ResidentCount); // Loaded, shown on the next update
            Assert.True(loads > 0);
            streamer.Update((5, 0, 5));
            Assert.True(streamer.ResidentCount > 0);
            Assert.Equal(1, streamer.CellEntities(0, 0, 0));
            Assert.True(streamer.EntityCount > 0);
            Assert.Null(streamer.CellEntities(50, 0, 50));

            streamer.Update((505, 0, 505));
            Assert.Null(streamer.CellEntities(0, 0, 0));
            streamer.Flush((505, 0, 505));
            Assert.Equal(1, streamer.CellEntities(50, 0, 50));
            Done = true;
            return true;
        }

        public override void Update(App app, float dt) => app.RequestStop();
    }

    [Fact]
    public void CellsStreamAroundTheFocus()
    {
        var game = new Cells();
        Assert.Equal(0, App.Run(Config.HeadlessFrames(0), game));
        Assert.True(game.Done);
    }
}
