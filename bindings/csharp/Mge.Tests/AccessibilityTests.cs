// Colour vision, contrast and subtitles (#535); mirrors tests/c/test_c_accessibility.c
using Xunit;

namespace Mge.Tests;

public class AccessibilityTests
{
    private const string Track = "1\n00:00:01,000 --> 00:00:02,000\nANA: Hello\n\n2\n00:00:03,000 --> 00:00:04,000\n[Thunder]\n";

    private sealed class Talk : Game
    {
        private int _frame;
        public bool Done;

        public override void Update(App app, float dt)
        {
            switch (_frame++)
            {
                case 0:
                    Accessibility.SetColorVision(app, new ColorVision(ColorDeficiency.Deutan));
                    Accessibility.SetColorVision(app, null);
                    Accessibility.SetTextScale(app, 2);
                    Accessibility.SetHighContrast(app, true);
                    var settings = SubtitleSettings.Default;
                    Assert.True(settings is { Enabled: true, Lines: 2, TextScale: 1 });
                    settings.Captions = false;
                    Subtitles.SetSettings(app, settings);
                    Subtitles.Say(app, "Ana", "Hello", 60);
                    Subtitles.Say(app, null, "Later", delay: 60);
                    Subtitles.Caption(app, "Door creaks");
                    break;
                case 1:
                    Assert.Equal(new Subtitle("Ana", "Hello", false), Assert.Single(Subtitles.Visible(app))); // Captions are off
                    Subtitles.SetSpeakerColor(app, "Ana", 1, 0.5f, 0);
                    break;
                default:
                    Subtitles.Clear(app);
                    Assert.Empty(Subtitles.Visible(app));
                    using (var track = SubtitleTrack.Parse(Track)) Subtitles.Follow(app, track, 1.5f);
                    Assert.Equal("Hello", Assert.Single(Subtitles.Visible(app)).Text); // Also without the track
                    Subtitles.Follow(app, null);
                    Assert.Empty(Subtitles.Visible(app));
                    Done = true;
                    app.RequestStop();
                    break;
            }
        }

        public override void Render(App app)
        {
            app.UiBegin(800, 600);
            Subtitles.Draw(app);
            app.UiEnd();
        }
    }

    [Fact]
    public void ColoursAndContrast()
    {
        Assert.InRange(Accessibility.ContrastRatio((1, 1, 1), (0, 0, 0)), 20.9f, 21.1f);
        var grey = Accessibility.Apply(new ColorVision(ColorDeficiency.Achromat, Simulate: true), (0.9f, 0.5f, 0.1f));
        Assert.Equal(grey.R, grey.B, 0.01f);
    }

    [Fact]
    public void SubtitlesAreSaidDrawnAndFollowed()
    {
        using (var track = SubtitleTrack.Parse(Track)) Assert.Equal(2, track.Count);
        Assert.Throws<MgeException>(() => SubtitleTrack.Parse("no subtitles"));
        Assert.Throws<MgeException>(() => SubtitleTrack.Load("missing.srt"));
        var game = new Talk();
        Assert.Equal(0, App.Run(new Config { Headless = true }, game));
        Assert.True(game.Done);
    }
}
