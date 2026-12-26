"""Fonts, outlines and shadows of texts (#533); mirrors tests/c/test_c_fonts.c."""

import mge
import pytest


def test_measure() -> None:
    font = mge.Font.load("fonts/inter.json")
    assert font.scalable
    width, height = font.measure("Hello", 20)
    assert 40 < width < 60 and height > 20
    assert font.measure("Hello", 40)[0] == pytest.approx(2 * width, rel=0.01)
    assert font.measure("AV", 100)[0] < font.measure("A", 100)[0] + font.measure("V", 100)[0] - 3  # Kerning
    for missing in ("fonts/missing.json", "fonts/missing.ttf"):
        with pytest.raises(mge.EngineError):
            mge.Font.load(missing)


def test_effects() -> None:
    effects = mge.TextEffects(outline=2, shadow=mge.Vec2(3, 4))
    assert effects.outline == 2 and effects.shadow.y == 4
    assert effects.outline_color.w == 1 and effects.shadow_softness == 0


def test_font_of_the_ui() -> None:
    class Menu(mge.Application):
        def __init__(self) -> None:
            super().__init__(headless=True)
            self.commands = 0

        def on_update(self, dt: float) -> None:
            ui = self.ui
            ui.set_font(mge.Font.load("fonts/inter.json"), 20)  # Kept, also without a name
            ui.text_effects = mge.TextEffects(outline=1)
            ui.set_high_contrast(True)
            assert ui.text_effects.outline == 1
            ui.begin(800, 600)
            ui.label("Hello")
            with pytest.raises(mge.EngineError):
                ui.set_font(None)
            ui.end()
            self.commands = ui.command_count
            ui.set_font(None)
            with pytest.raises(ValueError):
                ui.set_font(None, 0)
            self.request_stop()

    app = Menu()
    assert app.run() == 0
    assert app.commands > 0
