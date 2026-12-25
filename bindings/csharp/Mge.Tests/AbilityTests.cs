// Abilities, effects and tags (mirrors tests/c/test_c_abilities.c).
using Xunit;

namespace Mge.Tests;

public class AbilityTests
{
    private const string Spells = """
        {"format": "mge-abilities", "version": 1,
         "effects": {
             "burning": {"duration": 1, "period": 0.05, "tags": ["status.burning"], "stacking": "stack",
                         "changes": [{"attribute": "health", "by": -1}], "blockedBy": ["immune.fire"]},
             "shield": {"permanent": true, "modifiers": [{"attribute": "armor", "value": 5}]}},
         "abilities": {
             "fireball": {"costs": {"mana": 20}, "cooldown": 30, "castTime": 0.1, "effects": ["burning"]},
             "guard": {"selfEffects": ["shield"], "cooldown": 5, "charges": 2}}}
        """;

    private sealed class Duel : Game
    {
        public readonly List<(AbilityEventKind, string)> Seen = new();
        public float? Health;
        private Entity _enemy;

        private static Entity Fighter(App app)
        {
            var e = app.CreateEntity();
            Attributes.Define(app, e, new AttributeDesc("health", 100));
            Attributes.Define(app, e, new AttributeDesc("mana", 100));
            Attributes.Define(app, e, new AttributeDesc("armor", 0));
            return e;
        }

        public override bool Init(App app)
        {
            var hero = Fighter(app);
            var enemy = _enemy = Fighter(app);
            Assert.Throws<MgeException>(() =>
                Abilities.Add(app, """{"format": "mge-abilities", "abilities": {"x": {"cost": 1}}}"""));
            Assert.Throws<MgeException>(() => Abilities.Load(app, "there/is/no/such.abilities.json"));
            string path = Path.Combine(Path.GetTempPath(), "mge_cs_514.abilities.json");
            File.WriteAllText(path, Spells);
            Abilities.Load(app, path);
            File.Delete(path);
            Abilities.Add(app, Spells);

            foreach (string name in new[] { "fireball", "guard", "dance" }) Abilities.Grant(app, hero, name);
            Assert.Equal(AbilityCheck.Unknown, Abilities.Cast(app, hero, "dance"));
            Assert.True(Abilities.Revoke(app, hero, "dance"));
            Assert.False(Abilities.Revoke(app, hero, "dance"));
            Assert.Equal(new[] { "fireball", "guard" }, Abilities.Known(app, hero));
            Assert.Equal(AbilityCheck.NoTarget, Abilities.CanCast(app, hero, "fireball"));
            Assert.Equal(AbilityCheck.Ok, Abilities.Cast(app, hero, "guard"));
            Assert.Equal(new AbilityStatus(AbilityCheck.Ok, 1, 2, 5, 5), Abilities.Status(app, hero, "guard"));
            Assert.Equal(5, Attributes.Value(app, hero, "armor"));
            var shield = Assert.Single(Abilities.Effects(app, hero));
            Assert.Equal(("shield", (Entity?)hero, 1), (shield.Effect, shield.Source, shield.Stacks));
            Assert.True(Abilities.RemoveId(app, hero, shield.Id));
            Assert.False(Abilities.RemoveId(app, hero, shield.Id));

            Assert.True(Abilities.Apply(app, hero, "burning"));
            Assert.True(Abilities.Apply(app, hero, "burning"));
            var burning = Assert.Single(Abilities.Effects(app, hero));
            Assert.Equal((2, null, 1f), (burning.Stacks, burning.Source, burning.Remaining));
            Assert.True(Abilities.HasTag(app, hero, "status"));
            Assert.Equal(1, Abilities.RemoveTagged(app, hero, "status"));
            Assert.Equal(0, Abilities.Remove(app, hero, "burning"));
            Abilities.AddTag(app, hero, "immune.fire");
            Assert.False(Abilities.Apply(app, hero, "burning", enemy));
            Assert.True(Abilities.RemoveTag(app, hero, "immune.fire"));

            Assert.Null(Abilities.Casting(app, hero));
            Assert.False(Abilities.Cancel(app, hero));
            Assert.Equal(AbilityCheck.Ok, Abilities.Cast(app, hero, "fireball", enemy));
            Assert.Equal(("fireball", 0.1f, 0.1f), Abilities.Casting(app, hero));
            Assert.NotNull(Abilities.OnEvent(app, e =>
            {
                if (e.Name == "fireball") Assert.Equal((hero, (Entity?)enemy), (e.Entity, e.Other));
                Seen.Add((e.Kind, e.Name));
            }));
            return true;
        }

        public override void Update(App app, float dt)
        {
            bool over = Seen.Contains((AbilityEventKind.Used, "fireball")) &&
                Seen[^1] == (AbilityEventKind.EffectEnded, "burning");
            if (!over && app.Elapsed < 10) return;
            Health = Attributes.Value(app, _enemy, "health");
            app.RequestStop();
        }
    }

    [Fact]
    public void AbilitiesAndEffects()
    {
        var duel = new Duel();
        App.Run(new Config { Headless = true }, duel);
        Assert.Equal(new[]
        {
            (AbilityEventKind.Used, "fireball"), (AbilityEventKind.EffectStarted, "burning"),
            (AbilityEventKind.EffectEnded, "burning"),
        }, duel.Seen.TakeLast(3));
        Assert.Equal(80, duel.Health);
    }
}
