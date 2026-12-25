"""Quests and objectives (mirrors tests/c/test_c_quests.c)"""

import pytest

import mge
from mge import QuestEventKind, QuestState

QUESTS = """{"format": "mge-quests", "version": 1, "quests": {
    "wolves": {"title": "Wolves at the gate", "data": {"gold": 50}, "objectives": [
        {"name": "hunt", "title": "Kill the wolves", "timeLimit": 60,
         "count": {"event": "killed", "of": "wolf", "times": 3},
         "failWhen": [{"variable": "shepherd_dead"}]},
        {"name": "reward", "after": ["hunt"], "data": "map"},
        {"name": "revenge", "afterFailed": ["hunt"]}]},
    "race": {"objectives": [{"name": "run", "timeLimit": 1}, {"name": "win", "optional": true}]}}}"""


@pytest.fixture
def quests():
    app = mge.Application(headless=True)
    app.quests.add(QUESTS)
    yield app.quests


def test_the_data(quests, tmp_path):
    with pytest.raises(ValueError, match="/quests/x/objectives: "):
        quests.add('{"format": "mge-quests", "quests": {"x": {"objectives": []}}}')
    with pytest.raises(mge.EngineError):
        quests.load("there/is/no/such.quests.json")
    path = tmp_path / "game.quests.json"
    path.write_text(QUESTS.replace("Kill the wolves", "Kill them"))
    other = mge.Application(headless=True).quests
    other.load(str(path))
    assert other.quest("wolves").objectives[0].title == "Kill them"
    wolves = quests.quest("wolves")
    assert (wolves.name, wolves.title, wolves.description) == ("wolves", "Wolves at the gate", "")
    assert wolves.data == {"gold": 50} and wolves.state == QuestState.INACTIVE
    hunt, reward, _ = wolves.objectives
    assert (hunt.name, hunt.title, hunt.count, hunt.times, hunt.left) == ("hunt", "Kill the wolves", 0, 3, None)
    assert (reward.title, reward.data, reward.times, reward.optional) == ("reward", "map", 0, False)
    assert quests.quest("race").data is None and quests.quest("race").objectives[1].optional
    assert quests.quest("dragons") is None


def test_both_ways(quests):
    assert quests.can_start("wolves") and quests.start("wolves")
    assert not quests.can_start("wolves") and not quests.start("wolves") and not quests.start("dragons")
    assert quests.started == ["wolves"]
    assert quests.report("killed", "bear") == 0 and quests.report("killed") == 0
    assert quests.report("killed", "wolf.white", 2) == 1
    hunt = quests.quest("wolves").objectives[0]
    assert (hunt.state, hunt.count, hunt.left) == (QuestState.ACTIVE, 2, 60)
    saved = quests.save()
    quests.report("killed", "wolf")
    assert quests.state("wolves", "hunt") == QuestState.DONE
    assert quests.state("wolves", "revenge") == QuestState.SKIPPED
    assert quests.complete("wolves", "reward") and quests.state("wolves") == QuestState.DONE
    assert not quests.complete("wolves")

    assert not quests.restore("{") and not quests.restore("{}")
    assert quests.restore(saved)
    quests.set("shepherd_dead", True)
    assert quests.state("wolves", "revenge") == QuestState.ACTIVE
    assert quests.fail("wolves", "revenge") and quests.state("wolves") == QuestState.FAILED
    assert quests.reset("wolves") and not quests.reset("wolves")
    assert quests.state("wolves") == QuestState.INACTIVE

    quests.start("race")
    quests.update(0.75)
    assert quests.quest("race").objectives[0].left == 0.25
    quests.update(0.25)
    assert quests.state("race") == QuestState.FAILED


def test_variables(quests):
    for value in (True, False, 2.5, 3, "Ana"):
        quests.set("x", value)
        assert quests.get("x") == value and isinstance(quests.get("x"), bool) == isinstance(value, bool)
    assert quests.get("nothing") is None
    with pytest.raises(TypeError):
        quests.set("x", [])


def test_in_a_dialogue(quests):
    talk = mge.Dialogue(
        "title: A\n---\n<<if $quest_wolves == \"inactive\">>\n<<set $rude to true>>\n<<quest start wolves>>\n"
        "<<endif>>\nShepherd: It is {$quest_wolves_hunt}.\n<<wave>>\n===\n"
    )
    quests.share_with_dialogue(talk)
    assert not quests.run_command(talk)
    talk.start("A")
    assert talk.advance() == mge.DialogueStep.Command and quests.run_command(talk)
    assert quests.get("rude") is True and quests.state("wolves") == QuestState.ACTIVE
    assert talk.advance() == mge.DialogueStep.Line and talk.line_text() == "It is active."
    assert talk.advance() == mge.DialogueStep.Command and not quests.run_command(talk)
    with pytest.raises(TypeError):
        quests.run_command("A")


def test_events():
    seen = []

    class Story(mge.Application):
        def on_init(self):
            self.on_quest_event(lambda e: seen.append((e.kind, e.quest, e.objective, e.count, e.times)))
            self.quests.add(QUESTS)
            self.quests.start("wolves")
            self.quests.report("killed", "wolf")
            return True

    Story(headless=True, max_frames=3).run()
    assert seen == [
        (QuestEventKind.STARTED, "wolves", "", 0, 0),
        (QuestEventKind.STARTED, "wolves", "hunt", 0, 3),
        (QuestEventKind.PROGRESS, "wolves", "hunt", 1, 3),
    ]
