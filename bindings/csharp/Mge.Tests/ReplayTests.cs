// Replays (mirrors tests/c/test_c_replay.c).
using Xunit;

namespace Mge.Tests;

public class ReplayTests
{
    private sealed class Dice(string path, bool play, int wrong = -1) : Game
    {
        public ulong State, Frames, FrameCount, DivergedAt;
        public int Steps;

        public override bool Init(App app)
        {
            Assert.Throws<MgeException>(() => Replay.Play(app, "no such file"));
            Assert.Equal(ReplayMode.Off, Replay.Mode(app));
            if (play) Replay.Play(app, path);
            else Replay.Record(app, path);
            Assert.Equal(play ? ReplayMode.Playing : ReplayMode.Recording, Replay.Mode(app));
            State = Replay.Value(app, "seed", play ? 1u : 1234567890123u);
            return true;
        }

        public override void FixedUpdate(App app, float dt)
        {
            State = unchecked(State * 6364136223846793005u + 1442695040888963407u);
            if (Steps++ == wrong) State++;
        }

        public override void Update(App app, float dt)
        {
            Replay.AddState(app, State);
            Replay.AddState<int>(app, [Steps, 7]);
            if (!play && Steps >= 5) app.RequestStop();
        }

        public override void Shutdown(App app) =>
            (Frames, FrameCount, DivergedAt) = (Replay.Frame(app), Replay.FrameCount(app), Replay.DivergedAt(app));
    }

    [Fact]
    public void RecordedPlayedAndAnotherState()
    {
        var path = Path.GetTempFileName();
        try
        {
            var config = new Config { Headless = true };
            var first = new Dice(path, play: false);
            Assert.Equal(0, App.Run(config, first));
            Assert.True(first.Frames > 0);

            var again = new Dice(path, play: true);
            Assert.Equal(0, App.Run(config, again));
            Assert.Equal((first.Frames, first.Frames, 0ul), (again.Frames, again.FrameCount, again.DivergedAt));
            Assert.Equal((first.State, first.Steps), (again.State, again.Steps));

            var other = new Dice(path, play: true, wrong: 2);
            Assert.Equal(1, App.Run(config, other));
            Assert.InRange(other.DivergedAt, 1ul, first.Frames);
        }
        finally
        {
            File.Delete(path);
        }
    }
}
