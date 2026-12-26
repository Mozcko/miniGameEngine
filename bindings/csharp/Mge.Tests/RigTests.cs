// 2D characters on skeletons (#534); mirrors tests/c/test_c_rigs.c
using Xunit;

namespace Mge.Tests;

public class RigTests
{
    private const string Arm = """
        {"frameRate":10,"armature":[{"name":"arm","bone":[{"name":"root"},
        {"name":"hand","parent":"root","length":10,"transform":{"x":20}}],
        "animation":[{"name":"point","duration":10,"playTimes":1}]}]}
        """;

    private static void Near((float X, float Y) expected, (float X, float Y) actual)
    {
        Assert.Equal(expected.X, actual.X, 0.01f);
        Assert.Equal(expected.Y, actual.Y, 0.01f);
    }

    [Fact]
    public void ClipsLayersAndPieces()
    {
        Assert.Throws<MgeException>(() => Rig.Load("rigs/missing_ske.json"));
        Assert.Throws<MgeException>(() => Rig.Parse("{"));
        var rig = Rig.Load("rigs/fox_ske.json");
        Assert.Equal("rigs/fox_tex.png", rig.Texture);
        Assert.Equal(5, rig.Clips.Length);
        Assert.True(rig.Clips[0].Name == "idle" && rig.Clips[0].Duration > 1);
        Assert.Equal(new[] { "default", "arctic" }, rig.Skins);

        using var fox = new RigPlayer(rig);
        rig.Dispose();
        Assert.Equal("idle", fox.Clip());
        Assert.Null(fox.Clip(1));
        Assert.True(fox.Finished(1));
        fox.Play("run");
        Assert.Throws<MgeException>(() => fox.Play("swim"));
        Assert.Throws<MgeException>(() => fox.Play("wave", layer: 1, joint: "wing"));
        fox.Play("wave", layer: 1, joint: "body");
        var steps = 0;
        for (var i = 0; i < 60; i++)
        {
            fox.Update(1f / 60);
            if (!fox.Fired("step")) continue;
            steps++;
            Assert.Contains("step", fox.Events);
        }
        Assert.True(steps >= 2);
        fox.SetSpeed(0);
        fox.SetTime(0.25f);
        fox.Stop(1, 0);
        fox.Update(0.1f);
        Assert.Equal(0.25f, fox.Time(), 0.001f);
        Assert.Null(fox.Clip(1));

        fox.SetSkin("arctic");
        Assert.Throws<MgeException>(() => fox.SetSkin("desert"));
        fox.SetPiece("lantern", "");
        fox.SetPiece("lantern", null);
        Assert.Throws<MgeException>(() => fox.SetPiece("lantern", "sword"));
        fox.SetColor("eye", (1, 0, 0, 1));
        Assert.Throws<MgeException>(() => fox.SetColor("hat", (1, 0, 0, 1)));
    }

    [Fact]
    public void JointsAndGoals()
    {
        using var rig = Rig.Parse(Arm, armature: "arm");
        using var arm = new RigPlayer(rig);
        arm.Update(0);
        Near((20, 0), arm.Joint("hand")!.Value.Position);
        Near((30, 0), arm.Joint("hand")!.Value.Tip);
        Assert.Null(arm.Joint("foot"));
        var place = RigPlace.Default with { Position = (100, 50), Scale = (-2, 2) };
        Near((60, 50), arm.Joint("hand", place)!.Value.Position);
        var target = place.ToLocal(60, 90);
        Near((20, 20), target);
        arm.SetGoal("hand", RigGoal.Default with { Target = target });
        Assert.Throws<MgeException>(() => arm.SetGoal("foot", RigGoal.Default));
        arm.Update(0);
        Near((20, 10), arm.Joint("hand")!.Value.Tip);
        arm.SetGoal("hand", null);
        arm.Play("point");
        arm.Update(2);
        Assert.True(arm.Finished());
        Near((30, 0), arm.Joint("hand")!.Value.Tip);
    }
}
