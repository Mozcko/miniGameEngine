//! A window with a spinning cube, text and a sound: `cargo run --example hello`.
//! Space plays a coin sound, Esc quits. MGE_MAX_FRAMES=n stops after n frames (smoke tests).
use mge::math;

struct Hello {
    cube: Option<mge::Mesh>,
    coin: Option<mge::Sound>,
    angle: f32,
    plays: u32,
}

impl mge::Game for Hello {
    // GPU and audio resources are released before the engine shuts its device down
    fn shutdown(&mut self, _app: &mut mge::App) {
        self.cube = None;
        self.coin = None;
    }

    fn init(&mut self, app: &mut mge::App) -> bool {
        app.bind_action("Quit", "Escape").expect("bind Quit");
        app.bind_action("Play", "Space").expect("bind Play");
        self.cube = mge::Mesh::cube(app, 1.0);
        self.coin = mge::Sound::preset(app, mge::SfxPreset::Coin, 7);
        true
    }

    fn update(&mut self, app: &mut mge::App, dt: f32) {
        self.angle += dt;
        if app.action_pressed("Quit") {
            app.request_stop();
        }
        if app.action_pressed("Play") {
            if let Some(coin) = &self.coin {
                app.play(coin, 0.6, 0.0);
                self.plays += 1;
            }
        }
    }

    fn render(&mut self, app: &mut mge::App) {
        let view = math::look_at([0.0, 1.5, 4.0], [0.0, 0.0, 0.0], [0.0, 1.0, 0.0]);
        let proj = math::perspective(60f32.to_radians(), 16.0 / 9.0, 0.1, 100.0);
        app.set_camera(&view, &proj);
        if let Some(cube) = &self.cube {
            let model = math::mul(
                &math::rotation_y(self.angle),
                &math::rotation_x(self.angle * 0.5),
            );
            app.draw_mesh(cube, &model, [0.95, 0.55, 0.25, 1.0]);
        }
        app.text(16.0, 16.0, "HELLO FROM RUST", 2.0, [1.0, 1.0, 1.0, 1.0]);
        app.text(
            16.0,
            44.0,
            &format!("SPACE: COIN ({})   ESC: QUIT", self.plays),
            1.0,
            [0.8, 0.8, 0.9, 1.0],
        );
    }
}

fn main() {
    let mut config = mge::Config::new("miniGameEngine - Rust");
    if let Some(frames) = std::env::var("MGE_MAX_FRAMES")
        .ok()
        .and_then(|v| v.parse().ok())
    {
        config.max_frames = frames;
    }
    let code = mge::run(
        &config,
        Hello {
            cube: None,
            coin: None,
            angle: 0.0,
            plays: 0,
        },
    );
    std::process::exit(code);
}
