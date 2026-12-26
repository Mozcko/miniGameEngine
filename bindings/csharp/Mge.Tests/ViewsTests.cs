// Split screen, minimaps and mirrors (mirrors tests/c/test_c_views.c).
using Xunit;

namespace Mge.Tests;

public class ViewsTests
{
    private sealed class Views : Game
    {
        public bool Done;

        public override bool Init(App app)
        {
            var view = new View();
            Assert.Null(view.Target);
            Assert.Equal((0f, 0f, 1f, 1f), view.Rect);
            Assert.True(view.Layers == uint.MaxValue && view.Sky && view.Shadows && !view.Mirrored);
            (int width, int height) = view.Size(app);
            view.SetSplit(2, 1);
            Assert.Equal((0.5f, 0f, 0.5f, 1f), view.Rect);
            Assert.Equal((width / 2, height), view.Size(app));
            view.SetSplit(2, 1, rows: true);
            Assert.Equal((0f, 0.5f, 1f, 0.5f), view.Rect);

            Assert.False(view.SetMirror((0, 1, -3), (0, 1, 0), (1, 0, 0), (0, 1, 0)));
            Assert.False(view.Mirrored);
            Assert.True(view.SetMirror((0.4f, 1.5f, 3), (0, 1, 0), (1, 0, 0), (0, 1, 0)));
            Assert.True(view.Mirrored);
            Assert.Equal(-1, view.ViewMatrix[0], 1e-4f);
            Assert.Equal(-1.5f, view.ViewMatrix[13], 1e-4f);
            view.SetCamera(MathF4.Identity(), MathF4.Identity());
            Assert.Equal(MathF4.Identity(), view.Projection);

            Assert.Throws<MgeException>(() => view.SetEntity(app, app.CreateEntity()));
            Assert.Null(Texture.Render(app, 32, 32)); // Headless
            app.AddView(view);
            app.SetDrawLayers(3);
            Done = true;
            app.RequestStop();
            return true;
        }
    }

    [Fact]
    public void SplitScreenAndMirrors()
    {
        var game = new Views();
        App.Run(new Config { Headless = true, MaxFrames = 1 }, game);
        Assert.True(game.Done);
    }
}
