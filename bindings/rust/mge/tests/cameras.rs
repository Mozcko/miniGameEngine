//! Camera rigs (headless math, no app).
use mge::camera_motion::{shake, CameraNoise, Spline};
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

#[test]
fn a_spline_goes_through_its_points() {
    let corners = [
        [0.0, 0.0, 0.0],
        [4.0, 0.0, 0.0],
        [4.0, 0.0, 4.0],
        [0.0, 0.0, 4.0],
    ];
    let far = |a: [f32; 3], b: [f32; 3]| {
        ((a[0] - b[0]).powi(2) + (a[1] - b[1]).powi(2) + (a[2] - b[2]).powi(2)).sqrt()
    };
    let way = Spline::new(&corners, false).unwrap();
    assert!(way.length() > 12.0);
    for corner in corners {
        assert!(far(way.at(way.nearest(corner)), corner) < 1e-2);
    }
    assert!(way.direction(way.length() / 2.0)[2] > 0.99);
    let ring = Spline::new(&corners, true).unwrap();
    assert!(far(ring.at(ring.length()), corners[0]) < 1e-2);
    assert!(Spline::new(&corners[..1], false).is_err());
}

#[test]
fn a_camera_in_the_hand_and_shaken() {
    let noise = CameraNoise::handheld(1.0, 7);
    let (mut position, mut rotation) = ([1.0, 2.0, 3.0], [0.0, 0.0, 0.0, 1.0]);
    noise.apply(2.3, &mut position, &mut rotation).unwrap();
    assert_ne!(position, [1.0, 2.0, 3.0]);
    assert!((position[0] - 1.0).abs() < 0.05);
    assert!(rotation[3] > 0.99);
    assert!(noise.apply(f32::NAN, &mut position, &mut rotation).is_err());
    let before = position;
    shake(1.0, 0.6, 0.6, 0, &mut position, &mut rotation).unwrap();
    assert_eq!(position, before); // It's over
    shake(1.0, 0.03, 0.6, 0, &mut position, &mut rotation).unwrap();
    assert_ne!(position, before);
}
