// Voxel world and easing (headless, no app).
using Xunit;

namespace Mge.Tests;

public class VoxelTests
{
    [Fact]
    public void VoxelWorldGeneratesEditsAndRaycasts()
    {
        using var reg = new BlockRegistry();
        ushort stone = reg.Register(new BlockDesc("Stone", true, true, (0.5f, 0.5f, 0.5f, 1f)));
        ushort dirt = reg.Register(new BlockDesc("Dirt", true, true, (0.4f, 0.2f, 0.1f, 1f)));
        Assert.Equal(1, stone);
        Assert.Equal(2, dirt);

        using var world = new VoxelWorld(reg, (x, y, z) => y <= 3 ? stone : (ushort)0);
        Assert.Equal(stone, world.GetBlock(0, 2, 0));
        Assert.Equal(0, world.GetBlock(0, 8, 0));
        Assert.True(world.SetBlock(0, 8, 0, dirt));
        Assert.Equal(dirt, world.GetBlock(0, 8, 0));

        var hit = world.Raycast((0.5f, 15f, 0.5f), (0, -1, 0), 20)!.Value;
        Assert.Equal((0, 8, 0), hit.Block);
        Assert.Equal(dirt, hit.BlockId);
        Assert.Equal(1, hit.Normal.Y);
        Assert.Null(world.Raycast((0.5f, 15f, 0.5f), (0, 1, 0), 20));

        using var empty = new VoxelWorld(reg, null);
        Assert.Equal(0, empty.GetBlock(0, 0, 0));
    }

    [Fact]
    public void EasingCurvesMatchTheEngine()
    {
        Assert.Equal(0.25f, Ease.Linear.Apply(0.25f), 6);
        Assert.Equal(0.25f, Ease.InQuad.Apply(0.5f), 6);
        Assert.Equal(1f, Ease.OutBounce.Apply(1f), 5);
    }
}
