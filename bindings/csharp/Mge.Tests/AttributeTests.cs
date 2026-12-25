// Attributes and modifiers (mirrors tests/c/test_c_attributes.c).
using Xunit;

namespace Mge.Tests;

public class AttributeTests
{
    private sealed class Hero : Game
    {
        public readonly List<(string, float, float)> Changes = new();
        private Entity _hero;
        private bool _hit;

        public override bool Init(App app)
        {
            var hero = _hero = app.CreateEntity();
            Attributes.Define(app, hero, new AttributeDesc("maxHealth", 100));
            Attributes.Define(app, hero, new AttributeDesc("health", 100, 0, MaxFrom: "maxHealth"));
            Attributes.Define(app, hero, new AttributeDesc("strength", 10));
            Assert.Throws<MgeException>(() => Attributes.Define(app, hero, new AttributeDesc("", 1)));
            Assert.Equal(new AttributeDesc("health", 100, 0, MaxFrom: "maxHealth"), Attributes.All(app, hero)[1]);

            var id = Attributes.AddModifier(app, hero, new Modifier("strength", ModifierOp.Add, 5, Source: "sword"));
            var sharp = new Modifier("strength", ModifierOp.Percent, 0.2f, Source: "sword");
            Attributes.AddModifier(app, hero, sharp);
            Assert.Null(Attributes.AddModifier(app, hero, new Modifier("", ModifierOp.Add, 1)));
            Assert.Equal(18, Attributes.Value(app, hero, "strength"));
            Assert.Equal(10, Attributes.Base(app, hero, "strength"));
            Assert.Null(Attributes.Value(app, hero, "luck"));
            Attributes.UpdateModifier(app, hero, id!.Value, 10, 0);
            Assert.Equal(24, Attributes.Value(app, hero, "strength"));
            var active = Attributes.Modifiers(app, hero);
            Assert.Equal(2, active.Length);
            Assert.Equal((id.Value, 10f), (active[0].Id, active[0].Modifier.Value));
            Assert.Equal(sharp, active[1].Modifier);
            Assert.True(Attributes.RemoveModifier(app, hero, id.Value));
            Assert.False(Attributes.RemoveModifier(app, hero, id.Value));
            Assert.Equal(1, Attributes.RemoveModifiers(app, hero, "sword"));

            Assert.Equal(-100, Attributes.Change(app, hero, "health", -120));
            Assert.Throws<MgeException>(() => Attributes.Change(app, hero, "luck", 1));
            Attributes.SetBase(app, hero, "health", 500);
            Assert.Equal(100, Attributes.Value(app, hero, "health"));

            var other = app.CreateEntity();
            Attributes.Define(app, other, new AttributeDesc("a", 1));
            Attributes.Define(app, other, new AttributeDesc("b", 1));
            Assert.True(Attributes.Remove(app, other, "a"));
            Assert.Single(Attributes.All(app, other));
            Assert.True(Attributes.RemoveAll(app, other));
            Assert.Empty(Attributes.All(app, other));

            Assert.NotNull(Attributes.OnChange(app, (entity, name, before, after) =>
            {
                Assert.Equal(hero, entity);
                Changes.Add((name, before, after));
            }));
            return true;
        }

        public override void Update(App app, float dt)
        {
            if (!_hit && app.Elapsed > 0.05)
            {
                _hit = true;
                Attributes.AddModifier(app, _hero, new Modifier("strength", ModifierOp.Add, 7, 0.1f));
                Attributes.Change(app, _hero, "health", -10);
            }
            if (Changes.Count == 3 || app.Elapsed > 10) app.RequestStop();
        }
    }

    [Fact]
    public void AttributesAndModifiers()
    {
        var hero = new Hero();
        App.Run(new Config { Headless = true }, hero);
        Assert.Equal(new[] { ("health", 100f, 90f), ("strength", 10f, 17f), ("strength", 17f, 10f) }, hero.Changes);
    }
}
