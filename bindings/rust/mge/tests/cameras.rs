//! Camera rigs (headless math, no app).
use mge::{Camera2D, ThirdPersonCamera, ThirdPersonConfig};

#[test]
fn third_person_camera_follows_from_behind() {
    let mut config = ThirdPersonConfig::default();
    assert!((config.distance - 5.0).abs() < 1e-6);
    config.follow_smoothing = 0.0;
    config.rotation_smoothing = 0.0;
    let mut rig = ThirdPersonCamera::new(&config, -90.0, 0.0);
    rig.snap([0.0; 3]);
    let pos = rig.position();
    assert!(pos[2] > 4.0); // Behind the target, on +Z
    assert!((pos[1] - 1.5).abs() < 0.5);
    assert!(rig.flat_forward()[2] < -0.99);
    assert!(rig.right()[0] > 0.99);
    // The view matrix moves the camera position to the origin
    let v = rig.view();
    for row in 0..3 {
        let x = v[row] * pos[0] + v[4 + row] * pos[1] + v[8 + row] * pos[2] + v[12 + row];
        assert!(x.abs() < 1e-3);
    }
    rig.update(1.0 / 60.0, [1.0, 0.0, 0.0], [10.0, 0.0], 0.0);
    assert_ne!(rig.position(), pos);
}

#[test]
fn camera2d_maps_follows_and_clamps() {
    let mut cam = Camera2D::new(800.0, 600.0);
    cam.set_position(100.0, 50.0);
    let (sx, sy) = cam.world_to_screen(100.0, 50.0);
    assert!((sx - 400.0).abs() < 1e-3 && (sy - 300.0).abs() < 1e-3);
    cam.set_zoom(2.0);
    let (sx, sy) = cam.world_to_screen(110.0, 50.0);
    assert!((sx - 420.0).abs() < 1e-3);
    let (wx, wy) = cam.screen_to_world(sx, sy);
    assert!((wx - 110.0).abs() < 1e-3 && (wy - 50.0).abs() < 1e-3);
    cam.set_follow(0.0, 0.0, 0.0);
    cam.follow(300.0, 200.0, 1.0 / 60.0);
    let (px, py) = cam.position();
    assert!((px - 300.0).abs() < 1e-3 && (py - 200.0).abs() < 1e-3);
    cam.set_bounds(Some(([0.0, 0.0], [1000.0, 1000.0])));
    cam.follow(-500.0, -500.0, 1.0 / 60.0);
    let (px, py) = cam.position();
    assert!(px >= 199.0 && py >= 149.0); // Half the view stays inside
    cam.set_bounds(None);
    cam.set_viewport(640.0, 480.0);
    cam.shake(5.0, 0.2, 3);
    cam.update(0.05);
}
