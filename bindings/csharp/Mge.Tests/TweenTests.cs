// Tweens, sequences and events in a headless app (mirrors tests/c/test_c_fx.c).
using Xunit;

namespace Mge.Tests;

public class TweenTests
{
    private sealed class Fx : Game
    {
        public int TweenUpdates, TweenCompletes, SequenceCalls, Frames;
        public float LastValue, DuringLast;
        public bool GateOpen;
        public readonly List<(uint Type, byte[] Payload)> Events = new();
        public Sequence? Sequence;
        private TweenId? _forever;
        private Subscription? _sub;
        private float _elapsed;

        public override bool Init(App app)
        {
            var tween = new Tween(2, 4, 0.05f) { Ease = Ease.OutQuad };
            var id = app.Tween(tween, v => { TweenUpdates++; LastValue = v; }, () => TweenCompletes++)!.Value;
            Assert.True(app.TweenActive(id));
            _forever = app.Tween(tween with { Plays = -1, Yoyo = true }, _ => { });
            Assert.True(app.TweenCount >= 2);

            Sequence = new Sequence(app)
                .Call(() => SequenceCalls++)
                .Wait(0.02f)
                .During(0.03f, t => DuringLast = t)
                .WaitUntil(() => GateOpen)
                .Call(() => SequenceCalls++)
                .SetLoop(false);
            Sequence.Play();

            _sub = app.Subscribe(7, (t, payload) => Events.Add((t, payload.ToArray())));
            app.Publish(7, BitConverter.GetBytes(42)); // Delivered now
            Assert.Single(Events);
            return true;
        }

        public override void Update(App app, float dt)
        {
            Frames++;
            _elapsed += dt;
            if (Frames == 2)
            {
                app.Emit(7, BitConverter.GetBytes(5)); // Queued: after this update
                Assert.Single(Events);
            }
            if (Frames == 3)
            {
                Assert.Equal(2, Events.Count);
                Assert.True(app.Unsubscribe(_sub!.Value));
                app.Emit(7);
            }
            if (_elapsed > 0.1f) GateOpen = true;
            bool done = TweenCompletes == 1 && Sequence!.Finished && Frames > 4;
            if (done || _elapsed > 5)
            {
                if (_forever is { } f) Assert.True(app.CancelTween(f));
                _forever = null;
                app.RequestStop();
            }
        }
    }

    [Fact]
    public void TweensSequencesAndEventsRunOnTheAppClock()
    {
        var fx = new Fx();
        Assert.Equal(0, App.Run(Config.HeadlessFrames(0), fx));
        Assert.True(fx.TweenUpdates >= 2);
        Assert.Equal(1, fx.TweenCompletes);
        Assert.Equal(4f, fx.LastValue, 5);
        Assert.Equal(2, fx.SequenceCalls);
        Assert.Equal(1f, fx.DuringLast, 6);
        Assert.Equal(2, fx.Events.Count);
        Assert.Equal(42, BitConverter.ToInt32(fx.Events[0].Payload));
        Assert.Equal(5, BitConverter.ToInt32(fx.Events[1].Payload));
        fx.Sequence!.Dispose();
    }
}
