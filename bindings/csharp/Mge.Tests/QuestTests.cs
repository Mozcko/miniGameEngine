// Quests and objectives (mirrors tests/c/test_c_quests.c).
using Xunit;

namespace Mge.Tests;

public class QuestTests
{
    private const string Data = """
        {"format": "mge-quests", "version": 1, "quests": {"wolves": {
            "title": "Wolves at the gate", "data": {"gold": 50}, "objectives": [
                {"name": "hunt", "title": "Kill the wolves", "timeLimit": 60,
                 "count": {"event": "killed", "of": "wolf", "times": 3},
                 "failWhen": [{"variable": "shepherd_dead"}]},
                {"name": "reward", "after": ["hunt"]},
                {"name": "revenge", "afterFailed": ["hunt"]}]}}}
        """;

    private sealed class Story : Game
    {
        public readonly List<QuestEvent> Seen = new();
        public bool Done;

        public override bool Init(App app)
        {
            Assert.NotNull(Quests.OnEvent(app, Seen.Add));
            Assert.Throws<MgeException>(() =>
                Quests.Add(app, """{"format": "mge-quests", "quests": {"x": {"objectives": []}}}"""));
            Assert.Throws<MgeException>(() => Quests.Load(app, "there/is/no/such.quests.json"));
            string path = Path.Combine(Path.GetTempPath(), "mge_cs_516.quests.json");
            File.WriteAllText(path, Data);
            Quests.Load(app, path);
            File.Delete(path);
            Assert.Null(Quests.Info(app, "dragons"));

            Assert.True(Quests.CanStart(app, "wolves"));
            Assert.True(Quests.Start(app, "wolves"));
            Assert.False(Quests.Start(app, "wolves"));
            Assert.Equal(new[] { "wolves" }, Quests.Started(app));
            Assert.Equal(0, Quests.Report(app, "killed", "bear"));
            Assert.Equal(1, Quests.Report(app, "killed", "wolf.white", 2));
            QuestInfo wolves = Quests.Info(app, "wolves")!;
            Assert.Equal(("Wolves at the gate", """{"gold":50}""", QuestState.Active),
                (wolves.Title, wolves.Data, wolves.State));
            Assert.Equal(3, wolves.Objectives.Count);
            Assert.Equal(new QuestObjective("hunt", "Kill the wolves", "", "null", QuestState.Active, 2, 3, 60, false),
                wolves.Objectives[0]);
            string saved = Quests.Save(app);
            Assert.Equal(1, Quests.Report(app, "killed", "wolf"));
            Assert.Equal(QuestState.Skipped, Quests.State(app, "wolves", "revenge"));
            Assert.True(Quests.Complete(app, "wolves", "reward"));
            Assert.Equal(QuestState.Done, Quests.State(app, "wolves"));

            Assert.False(Quests.Restore(app, "{}"));
            Assert.True(Quests.Restore(app, saved));
            Quests.Set(app, "shepherd_dead", true);
            Assert.Equal(QuestState.Active, Quests.State(app, "wolves", "revenge"));
            Assert.True(Quests.Fail(app, "wolves"));
            Assert.Equal(QuestState.Failed, Quests.State(app, "wolves"));
            Assert.True(Quests.Reset(app, "wolves"));

            Quests.Set(app, "level", 2.5);
            Quests.Set(app, "name", "Ana");
            Quests.Set(app, "shepherd_dead", false);
            Assert.Equal((2.5, "Ana", false), (Quests.GetNumber(app, "level"), Quests.GetString(app, "name"),
                Quests.GetBool(app, "shepherd_dead")));

            using Dialogue talk = Dialogue.Parse("""
                title: A
                ---
                <<if $quest_wolves == "inactive">>
                <<set $rude to true>>
                <<quest start wolves>>
                <<endif>>
                Shepherd: It is {$quest_wolves_hunt}.
                <<wave>>
                ===

                """);
            Quests.ShareWithDialogue(app, talk);
            Assert.True(talk.Start("A"));
            Assert.Equal(DialogueStep.Command, talk.Advance());
            Assert.True(Quests.RunCommand(app, talk));
            Assert.True(Quests.GetBool(app, "rude"));
            Assert.Equal(DialogueStep.Line, talk.Advance());
            Assert.Equal("It is active.", talk.LineText);
            Assert.Equal(DialogueStep.Command, talk.Advance());
            Assert.False(Quests.RunCommand(app, talk));
            return Done = true;
        }
    }

    [Fact]
    public void QuestsAndDialogues()
    {
        var story = new Story();
        App.Run(new Config { Headless = true, MaxFrames = 3 }, story);
        Assert.True(story.Done);
        Assert.Equal(new QuestEvent(QuestEventKind.Started, "wolves", "", 0, 0), story.Seen[0]);
        Assert.Equal(new QuestEvent(QuestEventKind.Started, "wolves", "hunt", 0, 3), story.Seen[1]);
        Assert.Equal(new QuestEvent(QuestEventKind.Progress, "wolves", "hunt", 2, 3), story.Seen[2]);
    }
}
