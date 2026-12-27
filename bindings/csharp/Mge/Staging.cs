// Characters that go to their marks (#546), over the C API
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>The marks of a scene, and its floor. The characters keep nothing of it. What fails throws MgeException.</summary>
public sealed unsafe class StageSet : SafeHandle
{
    public StageSet() : base(0, true) => SetHandle(Native.StageCreate());
    public override bool IsInvalid => handle == 0;
    internal nint Raw => handle;
    protected override bool ReleaseHandle()
    {
        Native.StageDestroy(handle);
        return true;
    }

    /// <summary>Adds it, or changes the one with that name. yaw: to where one looks from there, in degrees: 0 along +Z, 90
    /// along +X. pose: what one does there, of Actor.SetStagingPose; null: stand.</summary>
    public void SetMark(string name, (float X, float Y, float Z) position, float yaw = 0, string? pose = null)
    {
        var p = stackalloc float[] { position.X, position.Y, position.Z };
        App.Check(Native.StageSetMark(handle, name, p, yaw, pose));
    }
    /// <summary>Where one can walk, which it copies. null: everywhere, in straight lines.</summary>
    public void SetFloor(NavMesh? floor) => App.Check(Native.StageSetFloor(handle, floor?.Raw ?? 0));
}

public readonly partial record struct Actor
{
    /// <summary>It can go to marks. idle: a clip for when it stands; null: its animation goes on. root: the joint that takes
    /// the body with it in the clips; null: the first one.</summary>
    public void SetStaging(string? idle = null, string? root = null) =>
        App.Check(Native.StagingSetup(Raw, Id, idle, root));
    /// <summary>A way to walk; "walk" is the usual one. clip: of both steps. speed: metres per second; 0: that of the clip,
    /// if its root moves, or 1.4.</summary>
    public void SetGait(string name, string? clip = null, float speed = 0) =>
        App.Check(Native.StagingSetGait(Raw, Id, name, clip, speed));
    /// <summary>Something it does at a mark, such as "sit". Clips: to get there, meanwhile, and to leave; without enter or
    /// exit, the other one backwards. approach: metres in front of the mark, from where it enters; &lt; 0: as far as the
    /// clip goes, or 0.45.</summary>
    public void SetStagingPose(string name, string? enter = null, string? loop = null, string? exit = null,
        float approach = -1) =>
        App.Check(Native.StagingSetPose(Raw, Id, name, enter, loop, exit, approach));
    /// <summary>Goes there, instead of what it was doing: it leaves its pose, turns, walks, and takes the pose of the mark.
    /// seconds: to be there after them; 0: as long as it takes.</summary>
    public void WalkTo(StageSet stage, string mark, string gait = "walk", float seconds = 0) =>
        App.Check(Native.StagingWalk(Raw, Id, stage.Raw, mark, gait, seconds));
    /// <summary>The same to a point. yaw: how it stands there; null: as it arrives. shortOf: metres before the point, to go
    /// to somebody and not into them.</summary>
    public unsafe void WalkTo((float X, float Y, float Z) point, StageSet? stage = null, float? yaw = null,
        float shortOf = 0, string gait = "walk", float seconds = 0)
    {
        var p = stackalloc float[] { point.X, point.Y, point.Z };
        var facing = yaw ?? 0;
        App.Check(Native.StagingWalkTo(Raw, Id, stage?.Raw ?? 0, p, yaw.HasValue ? &facing : null, shortOf, gait,
            seconds));
    }
    /// <summary>On the spot. seconds 0: as long as it takes.</summary>
    public unsafe void TurnTo((float X, float Y, float Z) point, float seconds = 0)
    {
        var p = stackalloc float[] { point.X, point.Y, point.Z };
        App.Check(Native.StagingTurn(Raw, Id, p, seconds));
    }
    /// <summary>Leaves its pose.</summary>
    public void Stand() => App.Check(Native.StagingStand(Raw, Id));
    /// <summary>It is there at once.</summary>
    public void PlaceAt(StageSet stage, string mark) => App.Check(Native.StagingPlace(Raw, Id, stage.Raw, mark));
    /// <summary>As if the time had passed.</summary>
    public void FinishStaging() => Native.StagingFinish(Raw, Id);
    /// <summary>Where it is; it leaves its pose, too.</summary>
    public void StopStaging() => Native.StagingStop(Raw, Id);
    /// <summary>Until it is there and has turned or sat down. 0: it isn't going anywhere.</summary>
    public float StagingSecondsLeft => Native.StagingSecondsLeft(Raw, Id);
    /// <summary>The pose that it has or is taking.</summary>
    public string? StagingPose => Marshal.PtrToStringUTF8(Native.StagingPose(Raw, Id));
}
