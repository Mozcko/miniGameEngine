"""Platform services (#538); mirrors tests/c/test_c_services.c."""

from pathlib import Path

import mge
import pytest

Kind = mge.ServiceEventKind


def start(directory: Path) -> mge.PlatformServices:
    return mge.PlatformServices(
        directory=str(directory),
        achievements=[mge.Achievement("first_win", title="First"), mge.Achievement("rich", stat="coins", goal=10)],
        player_name="Ana",
        language="es",
    )


def test_achievements_and_stats(tmp_path: Path) -> None:
    services = start(tmp_path)
    assert services.backend == "local" and not services.has_overlay
    assert (services.player_name, services.player_id, services.language) == ("Ana", "local", "es")
    assert not services.open_overlay(mge.OverlayPage.FRIENDS) and not services.open_url("https://example.com")
    services.unlock("first_win")
    with pytest.raises(KeyError):
        services.unlock("missing")
    services.set_stat("coins", 9)
    services.add_to_stat("coins")
    assert services.events == []
    services.update(0.1)
    assert [(e.kind, e.name) for e in services.events] == [
        (Kind.ACHIEVEMENT_UNLOCKED, "first_win"),
        (Kind.ACHIEVEMENT_UNLOCKED, "rich"),
    ]
    services.set_presence("status", "testing")
    services.close()
    with pytest.raises(mge.EngineError):
        services.update(0.1)

    services = start(tmp_path)
    assert services.unlocked("rich") and services.stat("coins") == 10
    services.reset_progress()
    assert not services.unlocked("rich") and services.stat("coins") == 0


def test_scores_and_files(tmp_path: Path) -> None:
    services = start(tmp_path)
    services.player_name = "Eva"
    services.submit_score("lap", 80, mge.ScoreOrder.LOWER_IS_BETTER)
    services.player_name = "Ana"
    services.submit_score("lap", 90, mge.ScoreOrder.LOWER_IS_BETTER)
    request = services.request_scores("lap", mge.ScoreView.AROUND_PLAYER, 5)
    services.request_scores("missing")
    services.update(0.1)
    _, sent, received, failed = services.events
    assert sent.kind == Kind.SCORE_SUBMITTED and sent.ok and sent.rank == 2
    assert received.kind == Kind.SCORES_RECEIVED and received.request == request and received.name == "lap"
    assert [(s.rank, s.player, s.score, s.is_self) for s in received.scores] == [
        (1, "Eva", 80, False),
        (2, "Ana", 90, True),
    ]
    assert not failed.ok

    services.write_file("saves/a.sav", b"hello")
    services.write_file("empty", b"")
    with pytest.raises(mge.EngineError):
        services.write_file("../a.sav", b"hello")
    assert services.files == ["empty", "saves/a.sav"]
    assert services.read_file("saves/a.sav") == b"hello" and services.read_file("empty") == b""
    assert services.read_file("missing") is None
    assert services.delete_file("empty") and not services.delete_file("empty")
    assert services.sync()
    assert not mge.restart_through_steam(480)
