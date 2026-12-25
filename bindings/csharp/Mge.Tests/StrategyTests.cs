// Fog of war, selection and group orders (mirrors tests/c/test_c_strategy.c).
using Xunit;

namespace Mge.Tests;

public class StrategyTests
{
    [Fact]
    public void Fog()
    {
        Assert.Throws<MgeException>(() => new FogOfWar(0, 1));
        using var fog = new FogOfWar(6, 1);
        fog.SetHeight(2, 0, float.PositiveInfinity);
        Assert.True(fog.Look(1, 0, 0, new FogViewer(3)));
        Assert.False(fog.Look(1, 0, 0, new FogViewer(3, 8)));
        Assert.Equal((FogState.Visible, FogState.Hidden), (fog.State(2, 0), fog.State(3, 0)));
        Assert.True(fog.Look(2, 0, 0, new FogViewer(9, 1, float.PositiveInfinity)));
        fog.ShareSight(1, 0);
        Assert.Equal(FogState.Visible, fog.State(5, 0));
        fog.ShareSight(1, 0, false);
        Assert.Empty(fog.Pixels());
        Assert.True(fog.UpdatePicture(0, 0));
        Assert.False(fog.UpdatePicture(0, 0));
        byte[] pixels = fog.Pixels();
        Assert.Equal((24, 0, 255), (pixels.Length, pixels[3], pixels[23]));
        fog.Forget(1);
        Assert.Equal(FogState.Explored, fog.State(0, 0));

        using var other = new FogOfWar(6, 1);
        Assert.False(other.Load("{}"));
        Assert.True(other.Load(fog.Save()));
        Assert.Equal((FogState.Explored, FogState.Hidden), (other.State(2, 0), other.State(3, 0)));
        other.Explore(3, 0);
        Assert.Equal((FogState.Explored, FogState.Hidden), (other.State(3, 0), other.State(4, 0)));
        other.ExploreAll();
        Assert.Equal(FogState.Explored, other.State(4, 0));
    }

    private sealed class Outpost : Game
    {
        private static readonly GridMapping Mapping = new(-4, -4, 0.5f);
        private readonly Entity[] units = new Entity[4];
        private readonly FogOfWar fog = new(16, 16);
        private GroupOrders orders = null!;
        private int step;
        public bool Done;

        public override bool Init(App app)
        {
            for (int i = 0; i < 4; ++i)
            {
                units[i] = app.CreateEntity();
                Transform t = Transform.Identity;
                t.Position = (-2.5f + i, 0, -2.5f);
                app.SetTransform(units[i], t);
                Assert.Null(NavAgent.Get(app, units[i]));
                NavAgent.Set(app, units[i], NavAgent.Default with { MaxSpeed = 4 });
            }
            Choose(app);

            Assert.Equal(new[] { (0f, 1f), (-1f, -1f), (1f, -1f) },
                GroupOrders.FormationOffsets(Formation.Wedge, 3, 2));
            var costs = new float[256];
            Array.Fill(costs, 1);
            Assert.Throws<ArgumentException>(() => new GroupOrders(16, 15, costs));
            orders = new GroupOrders(16, 16, costs, Mapping);
            for (int x = 0; x < 14; ++x) orders.SetCost(x, 6, 0); // A wall, open to the right
            MoveOptions options = MoveOptions.Default with { Formation = Formation.Line, Facing = (0, 1) };
            Assert.True(options.KeepTogether);
            Assert.Equal(4, orders.Move(app, units, (2.5f, 0, 0.5f), options));
            Assert.Equal(0.5f, GroupOrders.Place(app, units[0])!.Value.Z);
            Assert.Equal(1, orders.Move(app, units.AsSpan(3), (2.5f, 0, 0.5f), options with { Queue = true }));
            Assert.Equal(2, GroupOrders.Moves(app, units[3]));
            orders.Stop(app, units.AsSpan(3));
            Assert.Null(GroupOrders.Place(app, units[3]));
            Assert.True(GroupOrders.Hold(app, units[2], true));
            Assert.False(GroupOrders.Hold(app, Entity.Null, true));
            FogViewer.Set(app, units[0], new FogViewer(4, 2));
            return true;
        }

        private void Choose(App app)
        {
            // From above: 100 pixels for a unit, x to the right and z down
            var matrix = new float[] { 0.25f, 0, 0, 0, 0, 0, -0.01f, 0, 0, -0.25f, 0, 0, 0, 0, 0.5f, 1 };
            Assert.True(new ScreenView(app).Size.Width >= 0);
            var view = new ScreenView(matrix, 800, 800);
            var (x, y, radius) = view.Project((1, 0, -2), 0.5f)!.Value;
            Assert.Equal((500.0, 200.0, 50.0), (Math.Round(x, 2), Math.Round(y, 2), Math.Round(radius, 2)));
            var place = view.Ground((x, y))!.Value;
            Assert.Equal((1.0, -2.0), (Math.Round(place.X, 3), Math.Round(place.Z, 3)));
            for (int i = 0; i < 4; ++i) Selectable.Set(app, units[i], new Selectable(0.4f, i == 3 ? 1 : 0, i % 2, 1));

            var (first, second, nothing) = ((150f, 150f), (250f, 150f), (700f, 700f));
            using var chosen = new Selection();
            Assert.Equal(1, chosen.Click(app, view, first));
            Assert.Equal(new Selectable(0.4f, 0, 0, 1, true), Selectable.Get(app, units[0]));
            Assert.Equal(2, chosen.Click(app, view, second, SelectMode.Add));
            Assert.Equal(units[..2], chosen.Entities(app));
            chosen.Store(app, 4);
            Assert.Equal(1, chosen.Click(app, view, second, SelectMode.Toggle));
            Assert.Equal(0, chosen.Recall(app, 5));
            Assert.Equal(2, chosen.Recall(app, 4));
            Assert.Equal(2, chosen.KindAt(app, view, first));
            Assert.Equal(new[] { units[0], units[2] }, chosen.Entities(app));
            Assert.Equal(2, chosen.Box(app, view, (300, 300), (100, 100)));
            Assert.Equal(3, chosen.Select(app, units));
            Assert.Equal(0, chosen.Select(app, default));
            Assert.Equal(units[0], view.EntityAt(app, first));
            Assert.Equal(Entity.Null, view.EntityAt(app, nothing));
            Selectable.Set(app, units[0], null);
            Assert.Null(Selectable.Get(app, units[0]));
        }

        public override void FixedUpdate(App app, float dt)
        {
            orders.Step(app, dt);
            fog.Update(app, Mapping);
            if (++step == 1) Assert.Equal(FogState.Visible, fog.State(3, 3, 2));
            if (step == 30) Assert.True(NavAgent.Get(app, units[0])!.Value.Velocity.X > 1);
            if (step < 400) return;
            float Z(int i) => app.GetTransform(units[i])!.Value.Position.Z;
            Assert.InRange(Z(0), 0.4f, 0.6f);
            Assert.InRange(Z(1), 0.4f, 0.6f);
            Assert.True(Z(2) < -2 && Z(3) < -2);
            Assert.Equal(1, GroupOrders.Moves(app, units[2]));
            Assert.Equal(FogState.Explored, fog.State(3, 3, 2));
            orders.Dispose();
            fog.Dispose();
            Done = true;
            app.RequestStop();
        }
    }

    [Fact]
    public void ASmallOutpost()
    {
        var game = new Outpost();
        App.Run(new Config { Headless = true }, game);
        Assert.True(game.Done);
    }
}
