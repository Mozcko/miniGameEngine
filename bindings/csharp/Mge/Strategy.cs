// Strategy toolkit (#517): fog of war, choosing units on the screen, orders for groups. On the ground plane, x and z,
// over a grid of cells. None of it needs a window.
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>Which cell a place is in: cell (x, y) covers the origin + [x, x + 1) by [y, y + 1), times
/// CellSize.</summary>
[StructLayout(LayoutKind.Sequential)]
public readonly record struct GridMapping(float OriginX, float OriginZ, float CellSize)
{
    public static readonly GridMapping Default = new(0, 0, 1);
}

public enum FogState
{
    Hidden = 0,
    /// <summary>Seen before, not now.</summary>
    Explored = 1,
    Visible = 2,
}

/// <summary>Something that sees the cells around it. Radius: in cells. Team: 0 to 7. EyeHeight: sees over what is up to
/// this much higher than its ground; infinite: over everything.</summary>
[StructLayout(LayoutKind.Sequential)]
public readonly record struct FogViewer(float Radius, int Team = 0, float EyeHeight = 0)
{
    /// <summary>An entity (with a Transform) that sees. null = no longer.</summary>
    public static unsafe void Set(App app, Entity e, FogViewer? viewer)
    {
        FogViewer v = viewer.GetValueOrDefault();
        App.Check(Native.FogViewerSet(app.Raw, e.Value, viewer.HasValue ? &v : null));
    }
}

/// <summary>What each team sees of a map, and what it has seen.</summary>
public sealed unsafe class FogOfWar : SafeHandle
{
    private readonly int bytes;

    /// <summary>All hidden and flat.</summary>
    public FogOfWar(int width, int height) : base(0, true)
    {
        SetHandle(Native.FogCreate(width, height));
        if (IsInvalid) throw new MgeException(-1, Marshal.PtrToStringUTF8(Native.LastError()) ?? "");
        bytes = width * height * 4;
    }
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.FogDestroy(handle);
        return true;
    }

    /// <summary>A cell that is higher than a viewer's eyes can be seen, but not what is behind it. Infinite: nobody sees
    /// over it.</summary>
    public void SetHeight(int x, int y, float height) => Native.FogSetHeight(handle, x, y, height);
    /// <summary>What team sees also counts for forTeam, but not the other way round.</summary>
    public void ShareSight(int team, int forTeam, bool on = true) => Native.FogShareSight(handle, team, forTeam, on);
    public FogState State(int x, int y, int team = 0) => (FogState)Native.FogGetState(handle, x, y, team);
    /// <summary>A viewer of the game's own, by a number that it chooses; call it again whenever it moves. False if there
    /// is no such team.</summary>
    public bool Look(uint viewer, int x, int y, FogViewer how) => Native.FogLook(handle, viewer, x, y, &how);
    public void Forget(uint viewer) => Native.FogForget(handle, viewer);
    /// <summary>In FixedUpdate: looks where all the entities with a FogViewer are now.</summary>
    public void Update(App app, GridMapping? mapping = null)
    {
        GridMapping m = mapping ?? GridMapping.Default;
        Native.FogUpdate(handle, app.Raw, &m);
    }
    /// <summary>As if it had been seen.</summary>
    public void Explore(int x, int y, int team = 0) => Native.FogExplore(handle, x, y, team);
    public void ExploreAll(int team = 0) => Native.FogExploreAll(handle, team);
    /// <summary>What was explored, as JSON.</summary>
    public string Save() => Items.Text(Native.FogSave(handle));
    /// <summary>False, and nothing changes, if it isn't what Save returned, or of another size.</summary>
    public bool Load(string saved) => Native.FogLoad(handle, saved);
    /// <summary>The fog of a team as a picture to draw over the map, with an alpha that fades. Returns whether it
    /// changed.</summary>
    public bool UpdatePicture(int team, float dt) => Native.FogUpdatePicture(handle, team, dt);
    /// <summary>width * height RGBA pixels, first the row y = 0. Empty before the first UpdatePicture.</summary>
    public byte[] Pixels(int team = 0)
    {
        byte* pixels = Native.FogPixels(handle, team);
        return pixels == null ? Array.Empty<byte>() : new ReadOnlySpan<byte>(pixels, bytes).ToArray();
    }
}

/// <summary>What the player can choose. Radius: around the Transform's position. Kind: those that Selection.KindAt takes
/// together. Priority: a box takes only the ones with the highest: units before buildings. Selected: written by the
/// Selection; Set ignores it.</summary>
public readonly record struct Selectable(float Radius, int Team = 0, int Kind = 0, int Priority = 0, bool Selected = false)
{
    /// <summary>null = no longer.</summary>
    public static unsafe void Set(App app, Entity e, Selectable? selectable)
    {
        Selectable s = selectable.GetValueOrDefault();
        var r = new NativeSelectable { Radius = s.Radius, Team = s.Team, Kind = s.Kind, Priority = s.Priority };
        App.Check(Native.SelectableSet(app.Raw, e.Value, selectable.HasValue ? &r : null));
    }
    public static unsafe Selectable? Get(App app, Entity e)
    {
        NativeSelectable r;
        return Native.SelectableGet(app.Raw, e.Value, &r)
            ? new Selectable(r.Radius, r.Team, r.Kind, r.Priority, r.Selected != 0)
            : null;
    }
}

/// <summary>A camera and the size of what it is drawn to. Points are pixels, origin top left, y down.</summary>
public sealed unsafe class ScreenView
{
    internal NativeScreenView Raw;

    public ScreenView(ReadOnlySpan<float> viewProjection, float width, float height)
    {
        if (viewProjection.Length != 16) throw new ArgumentException("4×4 matrix expected");
        for (int i = 0; i < 16; ++i) Raw.ViewProjection[i] = viewProjection[i];
        (Raw.Width, Raw.Height) = (width, height);
    }
    /// <summary>The camera of App.SetCamera, and the window.</summary>
    public ScreenView(App app)
    {
        fixed (NativeScreenView* r = &Raw) Native.ScreenViewGet(app.Raw, r);
    }
    public (float Width, float Height) Size => (Raw.Width, Raw.Height);

    /// <summary>Where a sphere is on the screen, and its radius there; null behind the camera.</summary>
    public (float X, float Y, float Radius)? Project((float X, float Y, float Z) position, float radius = 0)
    {
        float* p = stackalloc float[] { position.X, position.Y, position.Z };
        float* o = stackalloc float[2];
        float size;
        fixed (NativeScreenView* r = &Raw)
            return Native.ScreenViewProject(r, p, radius, o, &size) ? (o[0], o[1], size) : null;
    }
    /// <summary>Where the line of sight through a point meets the height y; null if it doesn't.</summary>
    public (float X, float Y, float Z)? Ground((float X, float Y) point, float y = 0)
    {
        float* p = stackalloc float[] { point.X, point.Y };
        float* o = stackalloc float[3];
        fixed (NativeScreenView* r = &Raw) return Native.ScreenViewGround(r, p, y, o) ? (o[0], o[1], o[2]) : null;
    }
    /// <summary>The Selectable under a point, of any team, or at most slop pixels from it. Entity.Null if none
    /// is.</summary>
    public Entity EntityAt(App app, (float X, float Y) point, float slop = 4)
    {
        float* p = stackalloc float[] { point.X, point.Y };
        fixed (NativeScreenView* r = &Raw) return new Entity(Native.ScreenViewEntityAt(r, app.Raw, p, slop));
    }
}

public enum SelectMode
{
    Replace = 0,
    Add = 1,
    /// <summary>Those that are in it leave.</summary>
    Toggle = 2,
}

/// <summary>What one player has chosen, of one team (-1 = any). The methods return how many that are. Entities that are
/// gone leave by themselves.</summary>
public sealed unsafe class Selection : SafeHandle
{
    public Selection(int team = 0) : base(0, true) => SetHandle(Native.SelectionCreate(team));
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.SelectionDestroy(handle);
        return true;
    }

    public int Click(App app, ScreenView view, (float X, float Y) point, SelectMode mode = SelectMode.Replace)
    {
        float* p = stackalloc float[] { point.X, point.Y };
        fixed (NativeScreenView* r = &view.Raw) return Native.SelectionClick(handle, app.Raw, r, p, (int)mode);
    }
    /// <summary>All that the box between two opposite corners touches.</summary>
    public int Box(App app, ScreenView view, (float X, float Y) from, (float X, float Y) to,
        SelectMode mode = SelectMode.Replace)
    {
        float* a = stackalloc float[] { from.X, from.Y };
        float* b = stackalloc float[] { to.X, to.Y };
        fixed (NativeScreenView* r = &view.Raw) return Native.SelectionBox(handle, app.Raw, r, a, b, (int)mode);
    }
    /// <summary>All on the screen of the same kind as the one there (a double click).</summary>
    public int KindAt(App app, ScreenView view, (float X, float Y) point, SelectMode mode = SelectMode.Replace)
    {
        float* p = stackalloc float[] { point.X, point.Y };
        fixed (NativeScreenView* r = &view.Raw) return Native.SelectionKindAt(handle, app.Raw, r, p, (int)mode);
    }
    /// <summary>None clears it.</summary>
    public int Select(App app, ReadOnlySpan<Entity> entities, SelectMode mode = SelectMode.Replace)
    {
        fixed (Entity* e = entities)
            return Native.SelectionSet(handle, app.Raw, e, (nuint)entities.Length, (int)mode);
    }
    public Entity[] Entities(App app)
    {
        var all = new Entity[Native.SelectionEntities(handle, app.Raw, null, 0)];
        fixed (Entity* e = all) Native.SelectionEntities(handle, app.Raw, e, (nuint)all.Length);
        return all;
    }
    /// <summary>Keeps what is chosen as a group, 0 to 9.</summary>
    public void Store(App app, int group) => Native.SelectionStore(handle, app.Raw, group);
    /// <summary>Chooses it again; 0, and nothing changes, if nobody is left.</summary>
    public int Recall(App app, int group, SelectMode mode = SelectMode.Replace) =>
        Native.SelectionRecall(handle, app.Raw, group, (int)mode);
}

/// <summary>How a unit moves. Start from NavAgent.Default.</summary>
public record struct NavAgent
{
    public float MaxSpeed;
    public float MaxAccel;
    /// <summary>They keep twice this between them.</summary>
    public float Radius;
    /// <summary>How hard they push each other away.</summary>
    public float Separation;
    /// <summary>Written by the GroupOrders; Set ignores it.</summary>
    public (float X, float Z) Velocity;

    public static unsafe NavAgent Default
    {
        get
        {
            NativeNavAgent r;
            Native.NavAgentDefault(&r);
            return FromNative(r);
        }
    }
    private static NavAgent FromNative(in NativeNavAgent r) => new()
    {
        MaxSpeed = r.MaxSpeed, MaxAccel = r.MaxAccel, Radius = r.Radius, Separation = r.Separation,
        Velocity = (r.VelocityX, r.VelocityZ),
    };

    /// <summary>null = no longer.</summary>
    public static unsafe void Set(App app, Entity e, NavAgent? agent)
    {
        NavAgent a = agent.GetValueOrDefault();
        var r = new NativeNavAgent
        {
            MaxSpeed = a.MaxSpeed, MaxAccel = a.MaxAccel, Radius = a.Radius, Separation = a.Separation,
        };
        App.Check(Native.NavAgentSet(app.Raw, e.Value, agent.HasValue ? &r : null));
    }
    public static unsafe NavAgent? Get(App app, Entity e)
    {
        NativeNavAgent r;
        return Native.NavAgentGet(app.Raw, e.Value, &r) ? FromNative(r) : null;
    }
}

public enum Formation
{
    Box = 0,
    /// <summary>About four times as wide as deep.</summary>
    Line = 1,
    /// <summary>About four times as deep as wide.</summary>
    Column = 2,
    Wedge = 3,
    Circle = 4,
}

/// <summary>Start from MoveOptions.Default.</summary>
public record struct MoveOptions
{
    public Formation Formation;
    /// <summary>Between units; 0 = 2.5 times the largest radius.</summary>
    public float Spacing;
    /// <summary>(0, 0) = the way they are going.</summary>
    public (float X, float Z) Facing;
    /// <summary>After what they are doing, instead of now.</summary>
    public bool Queue;
    /// <summary>All as fast as the slowest one.</summary>
    public bool KeepTogether;

    public static unsafe MoveOptions Default
    {
        get
        {
            NativeMoveOptions r;
            Native.MoveOptionsDefault(&r);
            return new MoveOptions
            {
                Formation = (Formation)r.Formation, Spacing = r.Spacing, Facing = (r.FacingX, r.FacingZ),
                Queue = r.Queue != 0, KeepTogether = r.KeepTogether != 0,
            };
        }
    }
    internal readonly unsafe NativeMoveOptions ToNative() => new()
    {
        StructSize = (nuint)sizeof(NativeMoveOptions), Formation = (int)Formation, Spacing = Spacing,
        FacingX = Facing.X, FacingZ = Facing.Z, Queue = (byte)(Queue ? 1 : 0),
        KeepTogether = (byte)(KeepTogether ? 1 : 0),
    };
}

/// <summary>Walks groups of units (entities with a Transform and a NavAgent) around the obstacles of a grid, each one to
/// its own place in a formation.</summary>
public sealed unsafe class GroupOrders : SafeHandle
{
    /// <summary>costs: as for GridPath.Find.</summary>
    public GroupOrders(int width, int height, ReadOnlySpan<float> costs, GridMapping? mapping = null) : base(0, true)
    {
        if (width <= 0 || height <= 0 || costs.Length != (long)width * height)
            throw new ArgumentException("costs must hold width * height values", nameof(costs));
        GridMapping m = mapping ?? GridMapping.Default;
        fixed (float* c = costs) SetHandle(Native.GroupOrdersCreate(width, height, c, &m));
        if (IsInvalid) throw new MgeException(-1, Marshal.PtrToStringUTF8(Native.LastError()) ?? "");
    }
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.GroupOrdersDestroy(handle);
        return true;
    }

    /// <summary>The places of count units around (0, 0), the front ones first: X (right), Y (forward).</summary>
    public static (float X, float Y)[] FormationOffsets(Formation formation, int count, float spacing)
    {
        var floats = new float[2 * count];
        fixed (float* f = floats) App.Check(Native.FormationOffsets((int)formation, (nuint)count, spacing, f));
        var places = new (float X, float Y)[count];
        for (int i = 0; i < count; ++i) places[i] = (floats[2 * i], floats[2 * i + 1]);
        return places;
    }

    /// <summary>Something was built or torn down: units on their way go around it.</summary>
    public void SetCost(int x, int y, float cost) => Native.GroupOrdersSetCost(handle, x, y, cost);
    /// <summary>Those that can't get there go as close as they can. Returns how many obey.</summary>
    public int Move(App app, ReadOnlySpan<Entity> units, (float X, float Y, float Z) target, MoveOptions? options = null)
    {
        float* t = stackalloc float[] { target.X, target.Y, target.Z };
        NativeMoveOptions o = (options ?? MoveOptions.Default).ToNative();
        if (units.IsEmpty) return 0;
        fixed (Entity* e = units)
        {
            int obey = Native.GroupOrdersMove(handle, app.Raw, e, (nuint)units.Length, t, &o);
            return obey >= 0 ? obey : throw new MgeException(-1, Marshal.PtrToStringUTF8(Native.LastError()) ?? "");
        }
    }
    /// <summary>They stay where they are. Also for units that the game puts elsewhere.</summary>
    public void Stop(App app, ReadOnlySpan<Entity> units)
    {
        fixed (Entity* e = units) Native.GroupOrdersStop(handle, app.Raw, e, (nuint)units.Length);
    }
    /// <summary>Moves all the units. In FixedUpdate.</summary>
    public void Step(App app, float dt) => Native.GroupOrdersStep(handle, app.Raw, dt);

    /// <summary>How many places a unit still has to go to (more than one with Queue).</summary>
    public static int Moves(App app, Entity unit) => Native.UnitMoves(app.Raw, unit.Value, null);
    /// <summary>The next of them, or null.</summary>
    public static (float X, float Z)? Place(App app, Entity unit)
    {
        float* p = stackalloc float[2];
        return Native.UnitMoves(app.Raw, unit.Value, p) > 0 ? (p[0], p[1]) : null;
    }
    /// <summary>Stands still for now, because it shoots or so, and goes on later. False if it never got an
    /// order.</summary>
    public static bool Hold(App app, Entity unit, bool hold) => Native.UnitSetHold(app.Raw, unit.Value, hold);
}
