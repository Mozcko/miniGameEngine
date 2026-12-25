// Navigation (headless, no app): mirrors tests/c/test_c_nav.c.
using Xunit;

namespace Mge.Tests;

public class NavTests
{
    // A 10 × 10 floor with a wall from x = 4 to 6, open only at the back (z 8..10)
    private static NavMesh Floor()
    {
        float[] xs = { 0, 4, 6, 10 }, zs = { 0, 8, 10 };
        var positions = new List<float>();
        foreach (var z in zs)
            foreach (var x in xs) positions.AddRange(new[] { x, 0f, z });
        var indices = new List<uint>();
        foreach (var (cx, cz) in new (uint, uint)[] { (0, 0), (0, 1), (1, 1), (2, 0), (2, 1) })
        {
            uint a = cz * 4 + cx, b = a + 1, d = a + 4, e = a + 5;
            indices.AddRange(new[] { a, d, e, a, e, b });
        }
        return NavMesh.Build(positions.ToArray(), indices.ToArray())!;
    }

    [Fact]
    public void NavMeshPathsRaycastsAndLinks()
    {
        using var mesh = Floor();
        Assert.Equal(10, mesh.TriangleCount);
        Assert.Equal(1, mesh.RegionCount);

        var start = (1f, 0f, 1f);
        var end = (9f, 0f, 1f);
        var path = mesh.FindPath(start, end);
        Assert.True(path.Points.Length >= 3);
        Assert.Equal(1f, path.Points[0].X, 3);
        Assert.Equal(9f, path.Points[^1].X, 3);
        Assert.All(path.Links, l => Assert.Null(l));
        Assert.Contains(path.Points, p => p.Z >= 8 - 1e-3f);

        Assert.True(mesh.FindPath((1f, 3f, 1f), end, NavQueryOptions.Default with { MaxSnapDistance = 0.1f }).IsEmpty);

        var hit = mesh.Raycast(start, end, 0.5f)!.Value;
        Assert.InRange(hit.Fraction, 0.3f, 0.5f);
        Assert.Null(mesh.Raycast(start, (3f, 0f, 9f), 0.5f));

        Assert.Equal(0f, mesh.FindNearest((5f, 1f, 2f), 2f)!.Value.Y, 3);
        Assert.Null(mesh.FindNearest((5f, 1f, 2f), 0.5f));

        int link = mesh.AddLink((3.5f, 0f, 1f), (6.5f, 0f, 1f), true, null, 7, 1f)!.Value;
        Assert.Equal(0, link);
        Assert.Contains(link, mesh.FindPath(start, end).Links.Cast<int?>());

        Assert.Null(NavMesh.Build(ReadOnlySpan<float>.Empty, ReadOnlySpan<uint>.Empty));
    }

    [Fact]
    public void GridPathsAndFlowFields()
    {
        var costs = Enumerable.Repeat(1f, 25).ToArray();
        for (int y = 0; y < 4; ++y) costs[y * 5 + 2] = 0;
        var options = GridPathOptions.Default with { AllowDiagonal = false };
        var path = GridPath.Find(5, 5, costs, (0, 0), (4, 0), options);
        Assert.Equal(13, path.Length);
        Assert.Equal((0, 0), path[0]);
        Assert.Equal((4, 0), path[^1]);
        Assert.False(options.UniformCost);
        Assert.Equal(13, GridPath.Find(5, 5, costs, (0, 0), (4, 0), options with { UniformCost = true }).Length);
        Assert.Empty(GridPath.Find(5, 5, costs, (0, 0), (2, 0), options));
        Assert.Throws<ArgumentException>(() => GridPath.Find(0, 5, costs, (0, 0), (4, 0)));

        using var field = FlowField.Build(5, 5, costs, new[] { (4, 0) }, options);
        Assert.Equal(0f, field.Distance(4, 0), 6);
        Assert.Equal(12f, field.Distance(0, 0), 4);
        Assert.True(float.IsInfinity(field.Distance(2, 0)));
        var next = field.Next(0, 0)!.Value;
        Assert.Equal(11f, field.Distance(next.X, next.Y), 4);
        Assert.Null(field.Next(4, 0));
        var dir = field.Direction(1, 1);
        Assert.Equal(0f, dir.X, 6);
        Assert.Equal(1f, dir.Y, 6);
        var s = field.Sample(1.5f, 1.5f);
        Assert.True(s.Y > 0.5f);
        Assert.Throws<MgeException>(() => FlowField.Build(5, 5, costs, new[] { (2, 0) }, options));
    }

    [Fact]
    public void LargeGrids()
    {
        // 64 × 64, a wall in column 32 except the last row
        var costs = Enumerable.Repeat(1f, 64 * 64).ToArray();
        for (int y = 0; y < 63; ++y) costs[y * 64 + 32] = 0;
        using var map = new GridHierarchy(64, 64, costs, new(16, AllowDiagonal: false));
        Assert.True(map.Connected((0, 0), (63, 0)));
        Assert.False(map.Connected((0, 0), (32, 0)));
        var path = map.FindPath((0, 0), (63, 0));
        Assert.Equal(190, path.Length);
        Assert.Equal((63, 0), path[^1]);

        map.SetCost(32, 63, 0);
        Assert.True(map.Connected((0, 0), (63, 0))); // Not yet
        map.Update();
        Assert.False(map.Connected((0, 0), (63, 0)));
        Assert.Empty(map.FindPath((0, 0), (63, 0)));
        Assert.Throws<ArgumentException>(() => new GridHierarchy(64, 64, new float[3]));

        // The same defaults as the engine's: across the corners
        using var open = new GridHierarchy(64, 64, Enumerable.Repeat(1f, 64 * 64).ToArray());
        Assert.Equal(64, open.FindPath((0, 0), (63, 63)).Length);
    }

    [Fact]
    public void Volumes()
    {
        // 20 × 10 × 6 cells of 0.5 from -5, 0, 0, with a wall at x = 10 that is open in the uppermost two rows
        var settings = new NavVolumeSettings((-5, 0, 0), 0.5f);
        using var volume = NavVolume.Create((20, 10, 6), (x, y, _) => x == 10 && y < 8, settings);
        var (start, end) = ((-4f, 1f, 1.5f), (4f, 1f, 1.5f));
        Assert.True(volume.IsFree(start));
        Assert.False(volume.IsFree((0.25f, 1f, 1.5f)));
        Assert.Contains(volume.FindPath(start, end), p => p.Y >= 4f); // Over the wall
        Assert.Equal(0.5f, volume.Raycast(start, end)!.Value.Fraction, 3);

        volume.SetSolid(10, 2, 3, false);
        Assert.NotNull(volume.Raycast(start, end)); // Not yet
        volume.Update();
        Assert.Null(volume.Raycast(start, end));
        Assert.Equal(2, volume.FindPath(start, end).Length);

        float[] wall = [0.1f, 0, 0, 0.1f, 3.9f, 0, 0.1f, 3.9f, 3, 0.1f, 0, 3];
        uint[] triangles = [0, 1, 2, 0, 2, 3];
        using var small = NavVolume.FromTriangles((20, 10, 6), wall, triangles, settings);
        Assert.NotEmpty(small.FindPath(start, end));
        using var large = NavVolume.FromTriangles((20, 10, 6), wall, triangles, settings with { AgentRadius = 1.2f });
        Assert.Empty(large.FindPath(start, end));
        Assert.Throws<MgeException>(() => NavVolume.Create((4, 4, 1025), (_, _, _) => false));
    }
}
