// Camera rigs (headless math, no app).
using Xunit;

namespace Mge.Tests;

public class CameraTests
{
    [Fact]
    public void ThirdPersonCameraFollowsFromBehind()
    {
        var config = ThirdPersonConfig.Default;
        Assert.Equal(5f, config.Distance, 5);
        config.FollowSmoothing = 0;
        config.RotationSmoothing = 0;
        using var rig = new ThirdPersonCamera(config, -90, 0);
        rig.Snap((0, 0, 0));
        var pos = rig.Position;
        Assert.True(pos.Z > 4); // Behind the target, on +Z
        Assert.True(MathF.Abs(pos.Y - 1.5f) < 0.5f);
        Assert.True(rig.FlatForward.Z < -0.99f);
        Assert.True(rig.Right.X > 0.99f);
        var v = rig.View;
        for (int row = 0; row < 3; ++row)
            Assert.True(MathF.Abs(v[row] * pos.X + v[4 + row] * pos.Y + v[8 + row] * pos.Z + v[12 + row]) < 1e-3f);
        rig.Update(1f / 60, (1, 0, 0), 10, 0);
        Assert.NotEqual(pos, rig.Position);
    }

    [Fact]
    public void Camera2DMapsFollowsAndClamps()
    {
        using var cam = new Camera2D(800, 600);
        cam.Position = (100, 50);
        var s = cam.WorldToScreen(100, 50);
        Assert.Equal(400f, s.X, 3);
        Assert.Equal(300f, s.Y, 3);
        cam.SetZoom(2);
        s = cam.WorldToScreen(110, 50);
        Assert.Equal(420f, s.X, 3);
        var w = cam.ScreenToWorld(s.X, s.Y);
        Assert.Equal(110f, w.X, 3);
        cam.SetFollow(0, 0, 0);
        cam.Follow(300, 200, 1f / 60);
        Assert.Equal(300f, cam.Position.X, 3);
        cam.SetBounds(0, 0, 1000, 1000);
        cam.Follow(-500, -500, 1f / 60);
        Assert.True(cam.Position.X >= 199 && cam.Position.Y >= 149);
        cam.ClearBounds();
        cam.SetViewport(640, 480);
        cam.Shake(5, 0.2f, 3);
        cam.Update(0.05f);
    }

    [Fact]
    public void ASplineGoesThroughItsPoints()
    {
        var corners = new (float X, float Y, float Z)[] { (0, 0, 0), (4, 0, 0), (4, 0, 4), (0, 0, 4) };
        using var way = new Spline(corners);
        Assert.True(way.Length > 12);
        foreach (var corner in corners)
        {
            var there = way.At(way.Nearest(corner));
            Assert.Equal(corner.X, there.X, 0.01f);
            Assert.Equal(corner.Z, there.Z, 0.01f);
        }
        Assert.True(way.Direction(way.Length / 2).Z > 0.99f);
        using var ring = new Spline(corners, closed: true);
        Assert.True(ring.Length > way.Length);
        Assert.Throws<MgeException>(() => new Spline(corners[..1]));
    }

    [Fact]
    public void ACameraInTheHandAndShaken()
    {
        var noise = CameraNoise.Handheld(1, 7);
        Assert.Equal(7u, noise.Seed);
        (float X, float Y, float Z) position = (1, 2, 3);
        (float X, float Y, float Z, float W) rotation = (0, 0, 0, 1);
        noise.Apply(2.3f, ref position, ref rotation);
        Assert.NotEqual((1f, 2f, 3f), position);
        Assert.True(MathF.Abs(position.X - 1) < 0.05f);
        Assert.True(rotation.W > 0.99f);
        var before = position;
        CameraNoise.Shake(1, 0.6f, ref position, ref rotation);
        Assert.Equal(before, position); // It's over
        CameraNoise.Shake(1, 0.03f, ref position, ref rotation);
        Assert.NotEqual(before, position);
    }
}
