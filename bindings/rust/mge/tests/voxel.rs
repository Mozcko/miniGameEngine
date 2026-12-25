//! Voxel world and easing (headless, no app).
use mge::{BlockDesc, BlockRegistry, Ease, VoxelWorld};

#[test]
fn voxel_world_generates_edits_and_raycasts() {
    let mut reg = BlockRegistry::new();
    let stone = reg.register(&BlockDesc {
        name: "Stone".into(),
        solid: true,
        opaque: true,
        color: [0.5, 0.5, 0.5, 1.0],
    });
    assert_eq!(stone, 1);
    let dirt = reg.register(&BlockDesc {
        name: "Dirt".into(),
        solid: true,
        opaque: true,
        color: [0.4, 0.2, 0.1, 1.0],
    });
    assert_eq!(dirt, 2);

    let mut world = VoxelWorld::new(&reg, Some(move |_x, y, _z| if y <= 3 { stone } else { 0 }));
    assert_eq!(world.block(0, 2, 0), stone);
    assert_eq!(world.block(0, 8, 0), 0);
    assert!(world.set_block(0, 8, 0, dirt));
    assert_eq!(world.block(0, 8, 0), dirt);

    let hit = world
        .raycast([0.5, 15.0, 0.5], [0.0, -1.0, 0.0], 20.0)
        .unwrap();
    assert_eq!(hit.block, [0, 8, 0]);
    assert_eq!(hit.block_id, dirt);
    assert_eq!(hit.normal[1], 1);
    assert!(world
        .raycast([0.5, 15.0, 0.5], [0.0, 1.0, 0.0], 20.0)
        .is_none());

    let mut empty = VoxelWorld::new(&reg, None::<fn(i32, i32, i32) -> u16>);
    assert_eq!(empty.block(0, 0, 0), 0);
}

#[test]
fn easing_curves_match_the_engine() {
    assert!((Ease::Linear.apply(0.25) - 0.25).abs() < 1e-6);
    assert!((Ease::InQuad.apply(0.5) - 0.25).abs() < 1e-6);
    assert!((Ease::OutBounce.apply(1.0) - 1.0).abs() < 1e-5);
}
