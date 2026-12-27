// Fingers, gestures and controls on the screen (mirrors tests/c/test_c_touch.c).
using Xunit;

namespace Mge.Tests;

public class TouchTests
{
    private sealed class Fingers : Game
    {
        private int _frame;
        private (float X, float Y) _stick;
        private TouchButton _jump;
        public bool Done;

        public override bool Init(App app)
        {
            var settings = TouchInput.Settings(app);
            Assert.Equal((0.3f, 50f), (settings.TapSeconds, settings.SwipeDistance));
            (settings.TapSeconds, settings.SwipeSeconds, settings.LongPressSeconds) = (10, 10, 20); // However slow this machine is
            TouchInput.SetSettings(app, settings);
            TouchInput.SetMouseTouch(app, true); // Nothing happens without a window
            return true;
        }

        public override void Update(App app, float dt)
        {
            switch (_frame++)
            {
                case 0:
                    Assert.Empty(TouchInput.Touches(app));
                    app.BindAction("Jump", "Space");
                    app.BindActionGamepad("Jump", 0, "South");
                    Assert.Equal(("Space", "Fly"), (app.ActionLabel("Jump"), app.ActionLabel("Fly")));
                    TouchInput.Inject(app, 1, 500, 100);
                    var touch = Assert.Single(TouchInput.Touches(app));
                    Assert.Equal((1ul, (500f, 100f), true, false), (touch.Id, touch.Position, touch.Began, touch.Ended));
                    Assert.Equal(InputDevice.Touch, app.LastInputDevice);
                    TouchInput.Inject(app, 1, 500, 100, down: false);
                    break;
                case 1:
                    var tap = Assert.Single(TouchInput.Gestures(app));
                    Assert.Equal((GestureType.Tap, 1, (500f, 100f)), (tap.Type, tap.Taps, tap.Position));
                    TouchInput.Inject(app, 2, 100, 300);
                    TouchInput.Inject(app, 3, 740, 540);
                    break;
                case 2:
                    Assert.True(_jump is { Pressed: true, Down: true });
                    TouchInput.Inject(app, 2, 300, 300);
                    Assert.True(TouchInput.WantedByUi(app, TouchInput.Touches(app)[0]));
                    TouchInput.Inject(app, 4, 500, 100);
                    Assert.False(TouchInput.WantedByUi(app, TouchInput.Touches(app)[2]));
                    break;
                case 3:
                    Assert.True(_stick.X > 0.99f && _jump is { Pressed: false, Down: true });
                    Assert.Equal((1, 1f), (TouchInput.Transform(app).Fingers, TouchInput.Transform(app).Scale));
                    TouchInput.Inject(app, 4, 500, 300);
                    TouchInput.Inject(app, 4, 500, 300, down: false);
                    break;
                default:
                    var swipe = Assert.Single(TouchInput.Gestures(app));
                    Assert.Equal((GestureType.Swipe, (0f, 1f)), (swipe.Type, swipe.Direction));
                    Assert.True(swipe.Velocity.Y > 0);
                    Done = true;
                    app.RequestStop();
                    break;
            }
        }

        public override void Render(App app)
        {
            app.UiBegin(800, 600);
            _stick = TouchInput.Stick(app, "move", 0, 100, 400, 500);
            _jump = TouchInput.Button(app, "A", 700, 500, 80, 80);
            app.UiBeginPanel("help", 600, 0, 100, 40);
            app.UiActionGlyph("Jump");
            app.UiEndPanel();
            app.UiDrawActionGlyph("Jump", 400, 300, 64, 0.5f);
            app.UiEnd();
        }
    }

    [Fact]
    public void FingersGesturesAndControls()
    {
        var game = new Fingers();
        Assert.Equal(0, App.Run(new Config { Headless = true }, game));
        Assert.True(game.Done);
    }
}
