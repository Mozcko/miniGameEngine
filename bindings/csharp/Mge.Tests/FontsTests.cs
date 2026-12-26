// Fonts, outlines and shadows of texts (#533); mirrors tests/c/test_c_fonts.c
using Xunit;

namespace Mge.Tests;

public class FontsTests
{
    private sealed class Menu : Game
    {
        public bool Done;

        public override void Update(App app, float dt)
        {
            Assert.Equal((48f, 20f), Font.MeasureBuiltin("abc", 16));
            Assert.Throws<MgeException>(() => Font.Load(app, "fonts/missing.json"));
            Assert.Throws<MgeException>(() => Font.Load(app, "fonts/missing.ttf", 20));
            using var font = Font.Load(app, "fonts/inter.json");
            var (width, height) = font.Measure("Hello", 20);
            Assert.InRange(width, 40, 60);
            Assert.True(height > 20);
            Assert.True(font.Measure("AV", 100).Width < font.Measure("A", 100).Width + font.Measure("V", 100).Width - 3); // Kerning

            var effects = new TextEffects { Outline = 2 };
            Assert.Equal((0f, 0f, 0f, 1f), effects.OutlineColor);
            Font.SetUiEffects(app, effects);
            Font.SetUi(app, font, 20);
            app.UiBegin(800, 600);
            app.UiLabel("Hello");
            Assert.Throws<MgeException>(() => Font.SetUi(app, null));
            app.UiEnd();
            Font.SetUiEffects(app, null);
            Done = true;
            app.RequestStop();
        }
    }

    [Fact]
    public void FontsMeasureAndStyleTheUi()
    {
        var game = new Menu();
        Assert.Equal(0, App.Run(new Config { Headless = true }, game));
        Assert.True(game.Done);
    }
}
