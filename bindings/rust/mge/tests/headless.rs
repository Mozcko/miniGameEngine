//! Headless tests of the safe API (no window, GPU or audio device).
use mge::{App, Config, Entity, Game, Transform};
use std::sync::Mutex;

// The engine is main-thread only and keeps per-process state: one app at a time
static ONE_APP: Mutex<()> = Mutex::new(());
fn serial() -> std::sync::MutexGuard<'static, ()> {
    ONE_APP.lock().unwrap_or_else(|e| e.into_inner())
}

#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq)]
struct Velocity {
    x: f32,
    y: f32,
}

#[derive(Default)]
struct Sim {
    frames: u32,
    fixed_steps: u32,
    entity: Option<Entity>,
    velocity: Option<mge::ComponentId<Velocity>>,
    shut_down: bool,
}

impl Game for Sim {
    fn init(&mut self, app: &mut App) -> bool {
        let e = app.create_entity();
        assert!(app.is_valid(e));
        app.set_transform(
            e,
            &Transform {
                position: [1.0, 2.0, 3.0],
                ..Default::default()
            },
        )
        .unwrap();
        let velocity = app.register_component::<Velocity>("Velocity").unwrap();
        app.add_component(e, velocity, Velocity { x: 1.0, y: 0.5 })
            .unwrap();
        assert!(app.has_component(e, velocity));
        // Same name and layout: the same id
        assert!(app.register_component::<Velocity>("Velocity").is_ok());
        self.entity = Some(e);
        self.velocity = Some(velocity);
        true
    }

    fn fixed_update(&mut self, app: &mut App, dt: f32) {
        self.fixed_steps += 1;
        let (e, velocity) = (self.entity.unwrap(), self.velocity.unwrap());
        let v = app.component(e, velocity).unwrap();
        let mut t = app.transform(e).unwrap();
        t.position[0] += v.x * dt;
        t.position[1] += v.y * dt;
        app.set_transform(e, &t).unwrap();
    }

    fn update(&mut self, app: &mut App, _dt: f32) {
        self.frames += 1;
        let (e, velocity) = (self.entity.unwrap(), self.velocity.unwrap());
        assert!(app.update_component(e, velocity, |v| v.x += 1.0));
    }

    fn shutdown(&mut self, _app: &mut App) {
        self.shut_down = true;
    }
}

#[test]
fn runs_headless_with_entities_components_and_callbacks() {
    let _one = serial();
    struct Probe(Sim);
    impl Game for Probe {
        fn init(&mut self, app: &mut App) -> bool {
            self.0.init(app)
        }
        fn fixed_update(&mut self, app: &mut App, dt: f32) {
            self.0.fixed_update(app, dt)
        }
        fn update(&mut self, app: &mut App, dt: f32) {
            self.0.update(app, dt)
        }
        fn shutdown(&mut self, app: &mut App) {
            self.0.shutdown(app);
            let e = self.0.entity.unwrap();
            assert_eq!(self.0.frames, 30);
            // 30 updates added 1 each (fixed steps depend on real time: not counted here)
            assert_eq!(app.component(e, self.0.velocity.unwrap()).unwrap().x, 31.0);
            assert!(app.transform(e).unwrap().position[2] == 3.0);
        }
    }
    assert_eq!(mge::run(&Config::headless(30), Probe(Sim::default())), 0);
}

#[test]
fn errors_come_back_as_results() {
    let _one = serial();
    struct Errors;
    impl Game for Errors {
        fn init(&mut self, app: &mut App) -> bool {
            let missing = Entity(12345);
            assert!(!app.is_valid(missing));
            assert!(app.set_transform(missing, &Transform::default()).is_err());
            let err = app.register_component::<[u8; 4]>("").unwrap_err();
            assert!(!err.message.is_empty());
            assert!(app.load_scene("no/such/scene.json").is_err());
            true
        }
    }
    assert_eq!(mge::run(&Config::headless(2), Errors), 0);
}

#[test]
fn scenes_round_trip_through_files() {
    let _one = serial();
    let path = std::env::temp_dir().join("mge_rust_scene_test.json");
    let path_text = path.to_string_lossy().into_owned();
    struct Save(String);
    impl Game for Save {
        fn init(&mut self, app: &mut App) -> bool {
            let e = app.create_entity();
            app.set_transform(
                e,
                &Transform {
                    position: [7.0, 8.0, 9.0],
                    ..Default::default()
                },
            )
            .unwrap();
            app.save_scene(&self.0).unwrap();
            true
        }
    }
    struct Load(String);
    impl Game for Load {
        fn init(&mut self, app: &mut App) -> bool {
            assert_eq!(app.load_scene(&self.0).unwrap(), 1);
            true
        }
    }
    assert_eq!(mge::run(&Config::headless(1), Save(path_text.clone())), 0);
    assert_eq!(mge::run(&Config::headless(1), Load(path_text)), 0);
    let _ = std::fs::remove_file(path);
}

#[test]
#[should_panic(expected = "a game callback panicked")]
fn a_panic_stops_the_app_cleanly_and_resumes_after() {
    let _one = serial();
    struct Boom;
    impl Game for Boom {
        fn update(&mut self, _app: &mut App, _dt: f32) {
            panic!("boom");
        }
    }
    mge::run(&Config::headless(10), Boom);
}

#[test]
fn gpu_resources_are_harmless_headless() {
    let _one = serial();
    struct NoGpu;
    impl Game for NoGpu {
        fn init(&mut self, app: &mut App) -> bool {
            // Without a GPU the handle (if any) is inert; creating and dropping it must be harmless
            drop(mge::Mesh::cube(app, 1.0));
            true
        }
    }
    assert_eq!(mge::run(&Config::headless(1), NoGpu), 0);
}

#[test]
fn gamepads_bindings_and_simple_calls_work_headless() {
    let _one = serial();
    #[derive(Default)]
    struct Pad {
        frame: u32,
        done: bool,
    }
    impl Game for Pad {
        fn init(&mut self, app: &mut App) -> bool {
            assert_eq!(app.gamepad_count(), 0);
            assert_eq!(app.gamepad_name(0), "");
            app.inject_gamepad(1, true, "Test Pad");
            assert_eq!(app.gamepad_count(), 1);
            assert!(app.gamepad_connected(1));
            assert_eq!(app.gamepad_name(1), "Test Pad");

            app.bind_action("Jump", "Space").unwrap();
            app.bind_action_gamepad("Jump", 1, "South").unwrap();
            assert!(app.bind_action_gamepad("Jump", 1, "Banana").is_err());
            app.bind_axis("MoveX", "A", "D").unwrap();
            app.bind_axis_gamepad("MoveX", 1, "LeftX", 1.0).unwrap();
            assert!(app.bind_axis_gamepad("MoveX", 9, "LeftX", 1.0).is_err());

            assert_eq!(app.last_input_device(), mge::InputDevice::KeyboardMouse);
            app.inject_gamepad_button(1, "South", true);
            assert!(app.gamepad_button_down(1, "South"));
            assert!(app.gamepad_button_pressed(1, "South"));
            assert!(app.action_pressed("Jump"));
            assert_eq!(app.last_input_device(), mge::InputDevice::Gamepad);
            assert_eq!(app.last_gamepad(), 1);

            app.inject_gamepad_axis(1, "LeftX", 0.05); // Drift: removed by the deadzone
            assert_eq!(app.gamepad_axis(1, "LeftX"), 0.0);
            app.inject_gamepad_axis(1, "LeftX", -1.0);
            assert_eq!(app.axis("MoveX"), -1.0);
            assert_eq!(app.gamepad_stick(1, true), (-1.0, 0.0));
            assert!(!app.gamepad_rumble(1, 0.5, 0.5, 100)); // No window: false, not an error

            assert_eq!(app.mouse_delta(), (0.0, 0.0));
            app.set_cursor_locked(false);
            // Headless: rendering, sky, UI and audio calls are harmless no-ops
            app.set_lighting(&mge::Lighting::default());
            app.set_time_of_day(18.5);
            app.rect_outline(1.0, 2.0, 30.0, 40.0, [1.0; 4], 2.0);
            app.line([0.0, 0.0], [10.0, 10.0], [1.0; 4], 1.0);
            app.set_master_volume(0.8);
            app.set_sfx_volume(0.5);
            app.set_music_volume(0.5);
            app.set_muted(true);
            app.play_song("platformer", 0.5);
            app.stop_song(0.0);
            drop(mge::Mesh::cylinder(app, 0.5, 1.0, 12)); // Inert without a GPU
            true
        }
        fn update(&mut self, app: &mut App, _dt: f32) {
            self.frame += 1;
            if self.frame == 2 {
                // Pressed lasts one frame; held stays down
                assert!(app.gamepad_button_down(1, "South"));
                assert!(!app.gamepad_button_pressed(1, "South"));
                app.inject_gamepad_button(1, "South", false);
                assert!(app.gamepad_button_released(1, "South"));
                app.inject_gamepad(1, false, "");
                assert_eq!(app.gamepad_count(), 0);
                self.done = true;
            }
        }
        fn shutdown(&mut self, _app: &mut App) {
            assert!(self.done);
        }
    }
    assert_eq!(mge::run(&Config::headless(4), Pad::default()), 0);
}

#[test]
fn models_animation_players_and_animators_work_headless() {
    let _guard = serial();
    const GLTF: &[u8] = include_bytes!("../../../testdata/skinned.gltf");

    #[derive(Default)]
    struct Models {
        model: Option<mge::Model>,
        controller: Option<mge::AnimatorController>,
        root: Option<Entity>,
        second: Option<Entity>,
        frames: u32,
        phase: u32,
        steps: u32,
        time_advanced: bool,
        elapsed: f32,
    }
    impl Game for Models {
        fn init(&mut self, app: &mut App) -> bool {
            use mge::{AnimatorCondition, AnimatorParameter};
            let mut model = mge::Model::load_memory(app, GLTF).expect("model");
            assert_eq!(model.node_count(), 2);
            assert_eq!(model.mesh_count(), 1);
            assert_eq!(model.clip_count(), 2);
            assert_eq!(model.clip_name(0).as_deref(), Some("Spin"));
            assert_eq!(model.clip_name(2), None);
            assert_eq!(model.find_clip("Idle"), Some(1));
            assert_eq!(model.find_clip("Jump"), None);
            assert!((model.clip_duration(0) - 1.0).abs() < 1e-6);
            assert!(mge::Model::load(app, "does/not/exist.glb").is_none());
            assert!(mge::Model::load_memory(app, b"not gltf").is_none());

            let root = model.instantiate(app).unwrap();
            let body = app.find_node(root, "Body").unwrap();
            assert_ne!(Some(body), app.find_node(root, "Bone"));
            assert_eq!(app.find_node(root, "Nope"), None);
            let plain = app.create_entity();
            assert!(app.play_animation(plain, 0, true, 1.0).is_err());
            app.play_animation(root, 0, true, 2.0).unwrap();

            // Idle → Run while speed > 0.5, back when it drops; "step" event inside Run
            let mut c = mge::AnimatorController::new();
            c.add_parameter("speed", AnimatorParameter::Float).unwrap();
            assert!(c.add_parameter("speed", AnimatorParameter::Bool).is_err());
            c.add_parameter("hit", AnimatorParameter::Trigger).unwrap();
            let idle = c
                .add_state("Idle", 1, model.clip_duration(1), 1.0, true)
                .unwrap();
            let run = c.add_state("Run", 0, 0.1, 1.0, true).unwrap();
            assert_eq!((idle, run), (0, 1));
            assert_eq!(c.add_state("Bad", 0, 0.0, 1.0, true), None);
            c.add_event(run, 0.05, "step").unwrap();
            c.set_default_state(idle).unwrap();
            let to_run = c.add_transition(Some(idle), run, 0.0, None).unwrap();
            let to_idle = c.add_transition(Some(run), idle, 0.0, None).unwrap();
            c.add_condition(to_run, "speed", AnimatorCondition::Greater, 0.5)
                .unwrap();
            c.add_condition(to_idle, "speed", AnimatorCondition::Less, 0.5)
                .unwrap();
            assert!(c
                .add_condition(to_idle, "nope", AnimatorCondition::IsTrue, 0.0)
                .is_err());

            let second = model.instantiate(app).unwrap();
            app.attach_animator(second, &c).unwrap();
            assert_eq!(app.animator_state(second), Some(idle));
            assert_eq!(app.animator_state_name(second).as_deref(), Some("Idle"));
            assert_eq!(app.animator_state(root), None);
            app.set_animator_bool(second, "speed", false); // Wrong type: ignored
            app.set_animator_trigger(second, "hit");

            self.model = Some(model);
            self.controller = Some(c);
            self.root = Some(root);
            self.second = Some(second);
            true
        }
        fn update(&mut self, app: &mut App, dt: f32) {
            let (root, second) = (self.root.unwrap(), self.second.unwrap());
            self.frames += 1;
            self.elapsed += dt;
            if app.animation_time(root) > 0.0 {
                self.time_advanced = true;
            }
            self.steps += app
                .animator_events(second)
                .iter()
                .filter(|e| *e == "step")
                .count() as u32;
            let state = app.animator_state(second);
            if self.phase == 0 && self.frames > 3 {
                app.set_animator_float(second, "speed", 1.0);
                self.phase = 1;
            } else if self.phase == 1 && state == Some(1) && self.steps >= 2 {
                assert!(app.animator_normalized_time(second) >= 0.0);
                app.set_animator_float(second, "speed", 0.0);
                self.phase = 2;
            } else if self.phase == 2 && state == Some(0) {
                self.phase = 3;
                app.stop_animation(root);
            }
            if self.phase == 3 || self.elapsed > 5.0 {
                app.request_stop();
            }
        }
        fn shutdown(&mut self, _app: &mut App) {
            assert_eq!(self.phase, 3);
            assert!(self.time_advanced);
            // Instances go with the model
            self.model = None;
        }
    }
    assert_eq!(mge::run(&Config::headless(0), Models::default()), 0);
}

#[test]
fn rendering_setup_lights_textures_and_assets_work_headless() {
    let _guard = serial();
    #[derive(Default)]
    struct Render {
        done: bool,
    }
    impl Game for Render {
        fn init(&mut self, app: &mut App) -> bool {
            use mge::{PointLight, PostSettings, ShadowSettings, SpotLight};
            // Lights are plain components and work without a GPU
            let lamp = app.create_entity();
            let mut point = PointLight::default();
            assert!(point.enabled && point.range > 0.0);
            point.color = [1.0, 0.5, 0.25];
            point.cast_shadow = true;
            app.set_point_light(lamp, &point).unwrap();
            assert!(app.has_point_light(lamp));
            assert_eq!(app.point_light(lamp), Some(point));
            app.remove_point_light(lamp);
            assert!(!app.has_point_light(lamp));
            assert_eq!(app.point_light(lamp), None);

            let mut spot = SpotLight::default();
            assert!(spot.inner_angle <= spot.outer_angle);
            spot.intensity = 3.0;
            app.set_spot_light(lamp, &spot).unwrap();
            assert_eq!(app.spot_light(lamp), Some(spot));
            app.remove_spot_light(lamp);
            assert!(!app.has_spot_light(lamp));
            let probe = mge::water::ReflectionProbe::new([4.0, 3.0, 5.0]);
            app.set_reflection_probe(lamp, &probe).unwrap();
            assert_eq!(app.reflection_probe(lamp), Some(probe));
            app.remove_reflection_probe(lamp);
            assert!(!app.has_reflection_probe(lamp));
            app.refresh_probes();
            app.set_screen_reflections(Some(&mge::water::ScreenReflections::default()))
                .unwrap();
            app.set_screen_reflections(None).unwrap();
            let fog = mge::fog::VolumetricFog {
                noise: 0.5,
                ..Default::default()
            };
            assert_eq!(fog.cells, [160, 90, 64]);
            app.set_volumetric_fog(Some(&fog)).unwrap();
            app.set_volumetric_fog(None).unwrap();

            let mut lights_2d = mge::lighting2d::Lighting2D::new();
            lights_2d.set_ambient([0.0, 0.1, 0.0]);
            lights_2d.set_depth(0.0).unwrap();
            assert!(lights_2d.set_depth(-1.0).is_err());
            let light_2d = mge::lighting2d::Light2D {
                color: [1.0; 3],
                range: 100.0,
                height: 0.0,
                softness: 0.0,
                ..Default::default()
            };
            lights_2d.add_light(&light_2d, 40.0, 40.0, 0.0);
            lights_2d
                .add_occluder(&[[60.0, 0.0], [60.0, 45.0]], false)
                .unwrap();
            lights_2d
                .add_tiles(&[true, false, true], 3, [10.0, 10.0], [30.0, 70.0])
                .unwrap();
            assert!(lights_2d
                .add_tiles(&[], 0, [10.0, 10.0], [0.0, 0.0])
                .is_err());
            lights_2d.build([0.0, 0.0], [200.0, 100.0]);
            assert!((lights_2d.light_at(44.0, 90.0)[0] - 0.558).abs() < 0.01);
            assert_eq!(lights_2d.light_at(34.0, 90.0)[0], 0.0);
            assert_eq!(lights_2d.light_at(90.0, 40.0)[0], 0.0);
            app.set_lighting_2d(&mut lights_2d, None);
            app.set_lit(false);
            assert_eq!(mge::lighting2d::Sprite::default().pivot, [0.5, 0.5]);
            let mut water = mge::water::Water::default();
            assert!((0..50).any(|x| water.height_at(x as f32, 0.0, 1.0) > 0.01));
            assert!(water.normal_at(0.0, 0.0, 1.0)[1] > 0.9);
            water.wave_height = 0.0;
            assert_eq!(water.height_at(3.0, 0.0, 1.0), 0.0);
            app.set_decal_material("hole", &mge::DecalMaterial::default())
                .unwrap();
            let mut hole = mge::Decal::new("hole", [0.1, 0.1, 0.2]);
            hole.order = -3;
            app.set_decal(lamp, &hole).unwrap();
            assert_eq!(app.decal(lamp), Some(hole.clone()));
            app.remove_decal(lamp);
            assert!(!app.has_decal(lamp));
            let placed = app.place_decal(&hole, [1.0, 2.0, 3.0], [0.0, 1.0, 0.0], 0.0);
            assert_eq!(app.decal(placed).unwrap().material, "hole");

            // Settings round-trip through the C defaults; headless set calls are harmless
            let off = PostSettings::default();
            assert!(!off.bloom);
            let modern = PostSettings::modern();
            assert!(modern.bloom);
            assert_eq!(modern.tonemap, mge::Tonemap::Aces);
            let _ = app.set_post(Some(&modern));
            let film = PostSettings {
                antialiasing: mge::Antialiasing::Taa,
                motion_blur: 0.5,
                ..modern
            };
            let _ = app.set_post(Some(&film));
            app.reset_history().unwrap();
            let _ = app.set_post(None);
            let shadows = ShadowSettings::default();
            assert!(shadows.enabled && (1..=4).contains(&shadows.cascade_count));
            let _ = app.set_shadows(&shadows);
            assert!(app.set_gpu_driven(true).is_ok());

            app.set_sky_enabled(true);
            app.set_time_of_day(9.0);
            assert!((app.time_of_day() - 9.0).abs() < 1e-3);
            app.set_day_length(0.0);
            app.set_sky_auto_lighting(false);
            let lighting = mge::Lighting {
                fog_density: 0.25,
                ..Default::default()
            };
            app.set_lighting(&lighting);
            assert!((app.lighting().fog_density - 0.25).abs() < 1e-6);

            // No GPU: textures can't be created, missing files fail, progress starts full
            assert!(mge::Texture::from_rgba(app, 2, 2, &[255; 3]).is_none()); // Wrong size
            assert!(mge::Texture::load(app, "does/not/exist.png").is_none());
            assert!(!mge::asset_exists("does/not/exist.png"));
            assert!(mge::mount_asset_pack("does/not/exist.pak").is_err());
            mge::unmount_asset_packs();
            app.reset_asset_progress();
            app.finish_assets();
            let progress = app.asset_progress();
            assert_eq!(progress.requested, 0);
            assert_eq!(progress.fraction, 1.0);
            self.done = true;
            true
        }
        fn shutdown(&mut self, _app: &mut App) {
            assert!(self.done);
        }
    }
    assert_eq!(mge::run(&Config::headless(2), Render::default()), 0);
}

#[test]
fn ui_toolkit_navigates_with_an_injected_gamepad() {
    let _guard = serial();
    #[derive(Default)]
    struct Menu {
        frame: i32,
        play_clicks: i32,
        sound: bool,
        sound_changes: i32,
        volume: f32,
        name: String,
        commands: usize,
        outside_ignored: bool,
    }
    impl Game for Menu {
        fn update(&mut self, app: &mut App, _dt: f32) {
            if self.frame == 0 {
                app.inject_gamepad(0, true, "Test Pad");
            }
            // Frame 1: focus the first widget; 2: confirm it; 3: move to the toggle; 4: confirm it
            app.inject_gamepad_button(0, "DpadDown", self.frame == 1 || self.frame == 3);
            app.inject_gamepad_button(0, "South", self.frame == 2 || self.frame == 4);
        }
        fn render(&mut self, app: &mut App) {
            self.outside_ignored = !app.ui_button("Outside");
            app.ui_begin(320.0, 240.0);
            app.ui_set_scale(1.0);
            app.ui_begin_panel_anchored("menu", mge::UiAnchor::Center, 200.0, 0.0);
            app.ui_label("Main menu");
            if app.ui_button("Play") {
                self.play_clicks += 1;
            }
            if app.ui_toggle("Sound", &mut self.sound) {
                self.sound_changes += 1;
            }
            app.ui_slider("Volume", &mut self.volume, 0.0, 1.0, 0.1);
            app.ui_text_field("Name", &mut self.name, 16);
            app.ui_begin_row();
            app.ui_progress_bar(0.5, Some("50%"));
            app.ui_spacer(4.0);
            app.ui_progress_bar(0.25, None);
            app.ui_end_layout();
            app.ui_end_panel();
            app.ui_begin_panel("hud", 0.0, 0.0, 0.0, 0.0);
            app.ui_begin_column();
            app.ui_label("HUD");
            app.ui_end_layout();
            app.ui_end_panel();
            let _ = (
                app.ui_back_pressed(),
                app.ui_wants_mouse(),
                app.ui_wants_text_input(),
            );
            app.ui_end();
            self.commands = app.ui_command_count();
            self.frame += 1;
        }
        fn shutdown(&mut self, _app: &mut App) {
            assert_eq!(self.frame, 6);
            assert!(self.commands > 4);
            assert_eq!(self.play_clicks, 1);
            assert_eq!(self.sound_changes, 1);
            assert!(self.sound);
            assert!(self.outside_ignored);
            assert_eq!(self.name, "Bob");
        }
    }
    let menu = Menu {
        volume: 0.5,
        name: "Bob".into(),
        ..Default::default()
    };
    assert_eq!(mge::run(&Config::headless(6), menu), 0);
}

#[test]
fn particles_and_camera_components_work_headless() {
    let _guard = serial();
    use mge::{Camera, ParticleEmitter, ParticleParams, ParticlePreset};
    #[derive(Default)]
    struct Fx {
        sparks: Option<ParticleEmitter>,
        custom: Option<ParticleEmitter>,
        frame: u32,
        peak: usize,
        stopped: bool,
        finished: bool,
        elapsed: f32,
    }
    impl Game for Fx {
        fn init(&mut self, app: &mut App) -> bool {
            let eye = app.create_entity();
            let camera = Camera {
                fov_y: 1.0,
                ..Default::default()
            };
            app.set_camera_component(eye, &camera).unwrap();
            assert!(app.has_camera_component(eye));
            assert_eq!(app.camera_component(eye), Some(camera));
            app.remove_camera_component(eye);
            assert_eq!(app.camera_component(eye), None);

            let mut sparks = ParticleEmitter::preset(app, ParticlePreset::Sparks).unwrap();
            sparks.set_position([1.0, 2.0, 3.0]);
            let mut params = ParticleParams::preset(ParticlePreset::Smoke);
            params.capacity = 8;
            params.rate = 1000.0; // Saturates the pool
            params.size_end = 3.0;
            params.gpu = true; // No GPU here: on the CPU
            params.collide = true;
            assert_eq!((params.collide_bounce, params.collide_dies), (0.3, false));
            let mut custom = ParticleEmitter::new(app, &params).unwrap();
            custom.attach(Some(eye));
            custom.attach(None);
            custom.play();
            self.sparks = Some(sparks);
            self.custom = Some(custom);
            true
        }
        fn update(&mut self, app: &mut App, dt: f32) {
            self.frame += 1;
            self.elapsed += dt;
            let sparks = self.sparks.as_mut().unwrap();
            if self.frame == 2 {
                sparks.burst(10);
            }
            self.peak = self.peak.max(sparks.alive());
            if self.frame >= 3 && !self.stopped {
                sparks.stop();
                self.stopped = true;
            }
            if self.stopped && sparks.finished() {
                self.finished = true;
            }
            if self.finished || self.elapsed > 5.0 {
                app.request_stop();
            }
        }
        fn shutdown(&mut self, _app: &mut App) {
            assert!(self.peak >= 40);
            assert!(self.finished);
            assert!(self.custom.as_ref().unwrap().alive() <= 8);
        }
    }
    assert_eq!(mge::run(&Config::headless(0), Fx::default()), 0);
}

#[test]
fn time_input_components_and_sounds_work_headless() {
    let _guard = serial();
    use mge::{CharacterController, MoveMode, RigidBody, SfxParams, Sound};
    #[derive(Default)]
    struct Basics {
        frame: u64,
        released: bool,
    }
    impl Game for Basics {
        fn init(&mut self, app: &mut App) -> bool {
            assert!(app.fixed_delta() > 0.0);
            app.set_time_scale(1.0);
            let e = app.create_entity();
            app.set_transform(e, &mge::Transform::default()).unwrap();
            assert!(app.has_transform(e));
            app.remove_transform(e);
            assert!(!app.has_transform(e));

            let cc = CharacterController {
                mode: MoveMode::Fly,
                speed: 7.0,
                ..Default::default()
            };
            app.set_character_controller(e, &cc).unwrap();
            assert!(app.has_character_controller(e));
            let back = app.character_controller(e).unwrap();
            assert_eq!(back.mode, MoveMode::Fly);
            assert_eq!(back.speed, 7.0);
            app.remove_character_controller(e);
            assert!(app.character_controller(e).is_none());

            let body = RigidBody {
                velocity: [1.0, 2.0, 3.0],
                ..Default::default()
            };
            app.set_rigid_body(e, &body).unwrap();
            assert!(app.has_rigid_body(e));
            assert_eq!(app.rigid_body(e).unwrap().velocity, [1.0, 2.0, 3.0]);
            app.remove_rigid_body(e);
            assert!(!app.has_rigid_body(e));

            // Headless meshes may be inert handles; uploading must not crash
            let _ = mge::Mesh::upload(
                app,
                &[[0.0; 3], [1.0, 0.0, 0.0], [0.0, 1.0, 0.0]],
                &[0, 1, 2],
            );

            let blip = SfxParams {
                wave_type: 0,
                sustain_time: 0.1,
                decay_time: 0.1,
                start_frequency: 0.4,
                square_duty: 0.5,
                lp_filter_cutoff: 1.0,
                ..Default::default()
            };
            if let Some(sound) = Sound::custom(app, &blip) {
                assert!(sound.rms() > 0.0);
            }
            assert!(Sound::load_wav(app, "does/not/exist.wav").is_none());

            app.bind_action("jump", "Space").unwrap();
            true
        }
        fn update(&mut self, app: &mut App, _dt: f32) {
            self.frame = app.frame_count();
            app.inject_key("Space", self.frame == 1);
            if app.action_released("jump") {
                self.released = true;
            }
            let _ = (app.alpha(), app.elapsed());
        }
        fn shutdown(&mut self, _app: &mut App) {
            assert!(self.released);
            assert!(self.frame >= 5);
        }
    }
    assert_eq!(mge::run(&Config::headless(6), Basics::default()), 0);
}
