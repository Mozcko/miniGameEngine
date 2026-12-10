// A window with a spinning cube, text and a sound: `dotnet run --project Hello`. Space plays a coin sound, Esc
// quits; MGE_MAX_FRAMES=n stops after n frames (smoke tests). No unsafe code here.
using Mge;

var config = new Config { Title = "miniGameEngine - C#" };
if (int.TryParse(Environment.GetEnvironmentVariable("MGE_MAX_FRAMES"), out int frames)) config.MaxFrames = frames;
return App.Run(config, new HelloGame());

sealed class HelloGame : Game
{
    private Mesh? _cube;
    private Sound? _coin;
    private float _angle;
    private int _plays;

    public override bool Init(App app)
    {
        app.BindAction("Quit", "Escape");
        app.BindAction("Play", "Space");
        _cube = Mesh.Cube(app, 1f);
        _coin = Sound.Preset(app, SfxPreset.Coin, 7);
        return true;
    }

    public override void Update(App app, float dt)
    {
        _angle += dt;
        if (app.ActionPressed("Quit")) app.RequestStop();
        if (app.ActionPressed("Play") && _coin != null)
        {
            app.Play(_coin, 0.6f);
            _plays++;
        }
    }

    public override void Render(App app)
    {
        app.SetCamera(MathF4.LookAt((0, 1.5f, 4), (0, 0, 0)), MathF4.Perspective(MathF.PI / 3, 16f / 9f, 0.1f, 100f));
        if (_cube != null)
            app.DrawMesh(_cube, MathF4.Multiply(MathF4.RotationY(_angle), MathF4.RotationX(_angle * 0.5f)), (0.95f, 0.55f, 0.25f, 1f));
        app.Text(16, 16, "HELLO FROM C#", 2f, (1, 1, 1, 1));
        app.Text(16, 44, $"SPACE: COIN ({_plays})   ESC: QUIT", 1f, (0.8f, 0.8f, 0.9f, 1));
    }

    // GPU and audio resources go before the engine shuts its device down
    public override void Shutdown(App app)
    {
        _cube?.Dispose();
        _coin?.Dispose();
    }
}
