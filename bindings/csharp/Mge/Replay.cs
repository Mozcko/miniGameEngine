// Replays (#537): the input and the time of each frame in a file; played back, the game does the same again. Without
// code: MGE_RECORD=<file> and then `mge replay <file>`.
using Mge.Interop;

namespace Mge;

public enum ReplayMode { Off, Recording, Playing }

public static unsafe class Replay
{
    /// <summary>In Game.Init. The file has what was recorded up to a crash.</summary>
    public static void Record(App app, string path) => App.Check(Native.ReplayRecord(app.Raw, path));
    /// <summary>In Game.Init. The application stops at its end, and App.Run returns 1 if the state was another in some
    /// frame. realTime: as fast as it was, to watch it; if not, as fast as it can.</summary>
    public static void Play(App app, string path, bool realTime = false) => App.Check(Native.ReplayPlay(app.Raw, path, realTime));
    public static ReplayMode Mode(App app) => (ReplayMode)Native.ReplayGetMode(app.Raw);
    /// <summary>Something that is different each time: a seed, the date. Recording or without a replay this returns now;
    /// playing, what it was then. Ask in the same order for the same name.</summary>
    public static ulong Value(App app, string name, ulong now) => Native.ReplayValue(app.Raw, name, now);
    /// <summary>In Game.Update: this is part of the state that is compared after each frame, for a game that keeps it
    /// outside of entities. Plain values without padding, as many times as needed. Without any call, what is compared is
    /// the Transform of every entity.</summary>
    public static void AddState<T>(App app, T value) where T : unmanaged => Native.ReplayAddState(app.Raw, &value, (nuint)sizeof(T));
    public static void AddState<T>(App app, ReadOnlySpan<T> values) where T : unmanaged
    {
        fixed (T* data = values) Native.ReplayAddState(app.Raw, data, (nuint)(values.Length * sizeof(T)));
    }
    /// <summary>Recorded or played so far.</summary>
    public static ulong Frame(App app) => Native.ReplayFrame(app.Raw);
    /// <summary>Of the file that is played.</summary>
    public static ulong FrameCount(App app) => Native.ReplayFrameCount(app.Raw);
    /// <summary>The first frame that had another state (from 1), or 0.</summary>
    public static ulong DivergedAt(App app) => Native.ReplayDivergedAt(app.Raw);
}
