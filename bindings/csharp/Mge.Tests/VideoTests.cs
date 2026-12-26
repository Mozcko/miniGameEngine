// Video files (#532); mirrors tests/c/test_c_video.c
using Xunit;

namespace Mge.Tests;

public class VideoTests
{
    private sealed class Cinema : Game
    {
        private Video? _video;
        private int _pictures;
        public bool Done;

        public override bool Init(App app)
        {
            Assert.Throws<MgeException>(() => Video.Open(app, "videos/missing.mpg"));
            _video = Video.Open(app, "videos/race.mpg", paused: true, volume: 0.5f);
            var info = _video.Info;
            Assert.Equal((320, 180, 30.0), (info.Width, info.Height, info.FrameRate));
            Assert.True(info.HasAudio);
            Assert.InRange(info.Seconds, 5, 15);
            Assert.False(_video.Playing || _video.Ended);
            _video.Play();
            return true;
        }

        public override void Update(App app, float dt)
        {
            if (_video!.Update(0.001f)) _pictures++;
            if (_pictures < 3 && !_video.Ended) return;
            Assert.Equal(3, _pictures);
            Assert.Equal(320 * 180 * 4, _video.Pixels.Length);
            Assert.Equal(255, _video.Pixels[3]);
            Assert.Null(_video.Texture); // Headless there is none
            _video.Pause();
            var now = _video.Time;
            _video.Update(1);
            Assert.Equal(now, _video.Time);
            _video.Seek(3);
            Assert.Equal(3.0, _video.Time);
            _video.Play();
            for (var i = 0; i < 200; i++) _video.Update(0.1f);
            Assert.True(_video.Ended);
            _video.SetLoop(true);
            _video.Play();
            Assert.Equal(0.0, _video.Time);
            for (var i = 0; i < 200; i++) _video.Update(0.1f);
            Assert.True(_video.Playing);
            _video.Dispose();
            Done = true;
            app.RequestStop();
        }
    }

    [Fact]
    public void VideosPlayJumpAndEnd()
    {
        var game = new Cinema();
        Assert.Equal(0, App.Run(new Config { Headless = true }, game));
        Assert.True(game.Done);
    }
}
