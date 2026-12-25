"""Localization tables and the Yarn-subset dialogue runner (#383). Headless: no Application needed."""

import json

import pytest

import mge
from mge import Dialogue, DialogueStep, Localization

SCRIPT = """title: Gate
---
Guard: Halt! Who goes there? #line:gate_halt
-> A friend. #line:gate_friend
    <<set $friendly to true>>
    Guard: Pass, friend.
-> Someone with gold. <<if $gold >= 10>> #line:gate_gold
    <<give_gold 10 "to the guard">>
<<jump Inside>>
===
title: Inside
---
Narrator: You are in. Gold left: {$gold}
===
"""

CSV = """key,en,es
gate_halt,Halt! Who goes there?,¡Alto! ¿Quién va?
gate_friend,A friend.,Un amigo.
apples.one,{n} apple,{n} manzana
apples.other,{n} apples,{n} manzanas
"""


def test_localization_languages_and_plurals():
    loc = Localization()
    loc.load_csv(CSV)
    assert loc.language() == "en"
    assert loc.tr("gate_halt") == "Halt! Who goes there?"
    assert loc.tr_plural("apples", 1) == "1 apple"
    assert loc.tr_plural("apples", 3) == "3 apples"
    loc.set_language("es")
    assert loc.language() == "es"
    assert loc.tr("gate_friend") == "Un amigo."
    assert loc.tr_plural("apples", 2) == "2 manzanas"
    assert loc.tr("missing_key") == "missing_key"
    with pytest.raises(mge.EngineError):
        loc.load_csv_file("does/not/exist.csv")


def test_dialogue_lines_options_commands_and_variables():
    d = Dialogue(SCRIPT)
    assert d.has_node("Gate") and d.has_node("Inside")
    assert not d.has_node("Nope")
    assert not d.start("Nope")
    d.set_number("gold", 12)
    assert d.start("Gate")
    assert d.running
    assert d.advance() == DialogueStep.Line
    assert d.current_step() == DialogueStep.Line
    assert d.line_speaker() == "Guard"
    assert d.line_text() == "Halt! Who goes there?"
    assert d.line_id() == "gate_halt"
    assert d.advance() == DialogueStep.Options
    assert d.option_count() == 2
    assert d.options() == ["A friend.", "Someone with gold."]
    assert d.option_text(1) == "Someone with gold."
    assert d.option_available(1)
    with pytest.raises(IndexError):
        d.option_text(5)
    d.choose(1)
    assert d.advance() == DialogueStep.Command
    assert d.command_name() == "give_gold"
    assert d.command_arg_count() == 2
    assert d.command_arg(0) == "10"
    assert d.command_args() == ["10", "to the guard"]
    d.set_number("gold", 2)  # The game applies the command
    assert d.advance() == DialogueStep.Line
    assert d.current_node == "Inside"
    assert d.line_speaker() == "Narrator"
    assert d.line_text() == "You are in. Gold left: 2"
    assert d.advance() == DialogueStep.End
    assert not d.running
    assert d.visit_count("Gate") == 1
    assert d.get_number("gold") == 2


def test_dialogue_unavailable_option_bool_and_string_variables():
    d = Dialogue(SCRIPT)
    d.set_number("gold", 3)
    d.set_string("name", "Ash")
    d.start("Gate")
    d.advance()
    assert d.advance() == DialogueStep.Options
    assert not d.option_available(1)
    d.choose(0)
    assert d.advance() == DialogueStep.Line
    assert d.get_bool("friendly")
    assert d.get_string("name") == "Ash"
    d.set_bool("friendly", False)
    assert not d.get_bool("friendly")
    with pytest.raises(IndexError):
        d.choose(0)  # Not at options any more


def test_dialogue_localization_and_save_restore():
    loc = Localization()
    loc.load_csv(CSV)
    loc.set_language("es")
    d = Dialogue(SCRIPT)
    d.set_localization(loc)
    del loc  # The dialogue keeps the table alive
    d.set_number("gold", 12)
    d.start("Gate")
    d.advance()
    assert d.line_text() == "¡Alto! ¿Quién va?"
    assert d.advance() == DialogueStep.Options
    assert d.option_text(0) == "Un amigo."

    state = d.save()
    assert json.loads(state)["node"] == "Gate"
    other = Dialogue(SCRIPT)
    assert other.restore(state)
    assert other.current_step() == DialogueStep.Options
    assert other.get_number("gold") == 12
    assert not other.restore("{not json")
    assert not Dialogue("title: Other\n---\nHi\n===\n").restore(state)

    d.set_localization(None)
    assert d.option_text(0) == "Un amigo."  # The step on screen keeps its text
    d.choose(0)
    assert d.advance() == DialogueStep.Line
    assert d.line_text() == "Pass, friend."  # No #line id: always the script's text


def test_dialogue_errors():
    with pytest.raises(mge.EngineError, match="line"):
        Dialogue("title: Broken\n---\n<<if $x>>\nnever closed\n===\n")
    with pytest.raises(mge.EngineError):
        Dialogue.load("does/not/exist.yarn")
