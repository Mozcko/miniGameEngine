// Platform services (#538); mirrors tests/c/test_c_services.c
using Xunit;

namespace Mge.Tests;

public class ServicesTests
{
    [Fact]
    public void LocalServices()
    {
        var folder = Path.Combine(Path.GetTempPath(), "mge-cs-services-" + Guid.NewGuid());
        var achievements = new Achievement[] { new("first_win", "First"), new("rich", Stat: "coins", Goal: 10) };
        using (var s = new PlatformServices(folder, achievements, "Ana", "es"))
        {
            Assert.Equal(("local", "local", "Ana", "es"), (s.Backend, s.PlayerId, s.PlayerName, s.Language));
            Assert.False(s.HasOverlay || s.OpenOverlay(OverlayPage.Friends) || s.OpenUrl("https://example.com"));
            s.Unlock("first_win");
            Assert.Throws<MgeException>(() => s.Unlock("missing"));
            s.SetStat("coins", 9);
            s.AddToStat("coins");
            var events = s.Update(0.1f);
            Assert.Equal(new[] { "first_win", "rich" }, events.Select(e => e.Name));
            Assert.All(events, e => Assert.Equal(ServiceEventKind.AchievementUnlocked, e.Kind));

            s.PlayerName = "Eva";
            s.SubmitScore("lap", 80, ScoreOrder.LowerIsBetter);
            s.PlayerName = "Ana";
            s.SubmitScore("lap", 90, ScoreOrder.LowerIsBetter);
            var request = s.RequestScores("lap", ScoreView.AroundPlayer, 5);
            s.RequestScores("missing");
            events = s.Update(0.1f);
            Assert.True(events[1] is { Kind: ServiceEventKind.ScoreSubmitted, Ok: true, Rank: 2 });
            Assert.Equal((ServiceEventKind.ScoresReceived, request, "lap"), (events[2].Kind, events[2].Request, events[2].Name));
            Assert.Equal(new ScoreEntry[] { new(1, 80, "Eva", false), new(2, 90, "Ana", true) }, events[2].Scores);
            Assert.False(events[3].Ok);

            s.WriteFile("saves/a.sav", "hello"u8);
            s.WriteFile("empty", default);
            Assert.Throws<MgeException>(() => s.WriteFile("../a.sav", default));
            Assert.Equal(new[] { "empty", "saves/a.sav" }, s.Files);
            Assert.Equal("hello"u8.ToArray(), s.ReadFile("saves/a.sav"));
            Assert.Empty(s.ReadFile("empty")!);
            Assert.Null(s.ReadFile("missing"));
            Assert.True(s.DeleteFile("empty"));
            Assert.False(s.DeleteFile("empty"));
            s.SetPresence("status", null);
            s.Sync();
        }
        using (var s = new PlatformServices(folder, achievements))
        {
            Assert.True(s.Unlocked("rich"));
            Assert.Equal(10.0, s.Stat("coins"));
            s.ResetProgress();
            Assert.False(s.Unlocked("rich"));
        }
        Directory.Delete(folder, true);
        Assert.False(PlatformServices.RestartThroughSteam(480));
    }
}
