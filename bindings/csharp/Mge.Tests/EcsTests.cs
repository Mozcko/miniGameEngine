// Runtime components: iteration, reflected fields in scenes and systems.
using System.Runtime.InteropServices;
using Xunit;

namespace Mge.Tests;

public class EcsTests
{
    [StructLayout(LayoutKind.Sequential)]
    private struct Health
    {
        public float Current, Max;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Velocity
    {
        public float X, Y, Z;
    }

    private sealed class Ecs : Game
    {
        public int Systems, Frames;

        public override bool Init(App app)
        {
            var health = app.RegisterComponent<Health>("Health");
            var velocity = app.RegisterComponent<Velocity>("Velocity");
            app.AddComponentField(health, nameof(Health.Current), FieldType.F32, "current");
            app.AddComponentField(health, nameof(Health.Max), FieldType.F32, "max");
            Assert.Throws<MgeException>(() => app.AddComponentField(health, nameof(Health.Max), FieldType.Vec4, "too_far"));

            var a = app.CreateEntity();
            var b = app.CreateEntity();
            app.AddComponent(a, health, new Health { Current = 5, Max = 10 });
            app.AddComponent(b, health, new Health { Current = 1, Max = 3 });
            app.AddComponent(b, velocity, new Velocity { X = 1 });

            int seen = 0;
            app.Each(health, (Entity _, ref Health h) => { h.Current = h.Max; seen++; });
            Assert.Equal(2, seen);
            Assert.Equal(10f, app.GetComponent(a, health)!.Value.Current);

            var pairs = new List<Entity>();
            Assert.ThrowsAny<Exception>(() => app.Group(health, health));
            app.Group(health, velocity);
            app.Each(health, velocity, (Entity e, ref Health h, ref Velocity v) => { v.Y = h.Current; pairs.Add(e); });
            Assert.Equal([b], pairs);
            Assert.Equal(3f, app.GetComponent(b, velocity)!.Value.Y);
            Assert.Throws<InvalidOperationException>(() => app.Each(health, (Entity _, ref Health _) => throw new InvalidDataException()));

            // Reflected fields round-trip through a scene file
            var path = Path.Combine(Path.GetTempPath(), $"mge_cs_ecs_{Environment.ProcessId}.json");
            app.SaveScene(path);
            var text = File.ReadAllText(path);
            Assert.Contains("Health", text);
            Assert.Contains("\"max\"", text);
            int before = Count(app, health);
            Assert.Equal(2, app.LoadScene(path));
            Assert.Equal(before + 2, Count(app, health));
            File.Delete(path);

            app.AddSystem(SystemPhase.Update, "count", (_, dt) => { Assert.True(dt >= 0); Systems++; });
            return true;
        }

        private static int Count(App app, ComponentId<Health> id)
        {
            int n = 0;
            app.Each(id, (Entity _, ref Health _) => n++);
            return n;
        }

        public override void Update(App app, float dt)
        {
            if (++Frames == 3) app.RequestStop();
        }
    }

    [Fact]
    public void RuntimeComponentsIterateSaveAndRunSystems()
    {
        var game = new Ecs();
        Assert.Equal(0, App.Run(Config.HeadlessFrames(0), game));
        Assert.True(game.Systems >= 2);
    }
}
