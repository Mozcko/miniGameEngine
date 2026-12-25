//! Navigation (headless, no app): mirrors tests/c/test_c_nav.c.
use mge::navigation::{GridHierarchy, GridHierarchyOptions, NavVolume, NavVolumeSettings};
use mge::{FlowField, GridPathOptions, NavMesh, NavQueryOptions};

/// A 10 × 10 floor with a wall from x = 4 to 6, open only at the back (z 8..10)
fn floor() -> NavMesh {
    let xs = [0.0, 4.0, 6.0, 10.0];
    let zs = [0.0, 8.0, 10.0];
    let mut positions = Vec::new();
    for z in zs {
        for x in xs {
            positions.push([x, 0.0, z]);
        }
    }
    let mut indices = Vec::new();
    for (cx, cz) in [(0u32, 0u32), (0, 1), (1, 1), (2, 0), (2, 1)] {
        let a = cz * 4 + cx;
        let (b, d, e) = (a + 1, a + 4, a + 5);
        indices.extend_from_slice(&[a, d, e, a, e, b]);
    }
    NavMesh::build(&positions, &indices, 0.0).unwrap()
}

#[test]
fn navmesh_paths_raycasts_and_links() {
    let mut mesh = floor();
    assert_eq!(mesh.triangle_count(), 10);
    assert_eq!(mesh.region_count(), 1);

    let (start, end) = ([1.0, 0.0, 1.0], [9.0, 0.0, 1.0]);
    let path = mesh
        .find_path(start, end, &NavQueryOptions::default())
        .unwrap();
    assert!(path.points.len() >= 3); // Around through the gap
    assert!((path.points[0][0] - 1.0).abs() < 1e-3);
    assert!((path.points.last().unwrap()[0] - 9.0).abs() < 1e-3);
    assert!(path.links.iter().all(|l| l.is_none()));
    assert!(path.points.iter().any(|p| p[2] >= 8.0 - 1e-3));

    let tight = NavQueryOptions {
        max_snap_distance: 0.1,
        ..Default::default()
    };
    assert!(mesh
        .find_path([1.0, 3.0, 1.0], end, &tight)
        .unwrap()
        .is_empty());

    let hit = mesh.raycast(start, end, 0.5).unwrap();
    assert!(hit.fraction > 0.3 && hit.fraction < 0.5);
    assert!(mesh.raycast(start, [3.0, 0.0, 9.0], 0.5).is_none());

    let nearest = mesh.find_nearest([5.0, 1.0, 2.0], 2.0).unwrap();
    assert!(nearest[1].abs() < 1e-3);
    assert!(mesh.find_nearest([5.0, 1.0, 2.0], 0.5).is_none());

    let link = mesh
        .add_link([3.5, 0.0, 1.0], [6.5, 0.0, 1.0], true, None, 7, 1.0)
        .unwrap();
    assert_eq!(link, 0);
    let linked = mesh
        .find_path(start, end, &NavQueryOptions::default())
        .unwrap();
    assert!(linked.links.contains(&Some(link)));

    assert!(NavMesh::build(&[], &[], 0.0).is_none());
}

#[test]
fn grid_paths_and_flow_fields() {
    // 5 × 5, wall in column 2 except row 4
    let mut costs = [1.0f32; 25];
    for y in 0..4 {
        costs[y * 5 + 2] = 0.0;
    }
    let options = GridPathOptions {
        allow_diagonal: false,
        ..Default::default()
    };
    let path = mge::grid_find_path(5, 5, &costs, (0, 0), (4, 0), &options).unwrap();
    assert_eq!(path.len(), 13);
    assert_eq!(path[0], (0, 0));
    assert_eq!(*path.last().unwrap(), (4, 0));
    assert!(path.iter().all(|&(x, y)| costs[(y * 5 + x) as usize] > 0.0));
    assert!(!options.uniform_cost);
    let uniform = GridPathOptions {
        uniform_cost: true,
        ..options
    };
    let path = mge::grid_find_path(5, 5, &costs, (0, 0), (4, 0), &uniform).unwrap();
    assert_eq!(path.len(), 13);
    assert!(mge::grid_find_path(5, 5, &costs, (0, 0), (2, 0), &options)
        .unwrap()
        .is_empty());
    assert!(mge::grid_find_path(0, 5, &costs, (0, 0), (4, 0), &options).is_err());

    let field = FlowField::build(5, 5, &costs, &[(4, 0)], &options).unwrap();
    assert!(field.distance(4, 0).abs() < 1e-6);
    assert!((field.distance(0, 0) - 12.0).abs() < 1e-4);
    assert!(field.distance(2, 0).is_infinite());
    let (nx, ny) = field.next(0, 0).unwrap();
    assert!((field.distance(nx, ny) - 11.0).abs() < 1e-4);
    assert!(field.next(4, 0).is_none());
    let (dx, dy) = field.direction(1, 1);
    assert!(dx.abs() < 1e-6 && (dy - 1.0).abs() < 1e-6);
    let (dx, dy) = field.sample(1.5, 1.5);
    assert!(dy > 0.5 && (dx * dx + dy * dy - 1.0).abs() < 1e-4);

    let err = FlowField::build(5, 5, &costs, &[(2, 0)], &options)
        .err()
        .unwrap();
    assert!(!err.message.is_empty());
}

#[test]
fn large_grids() {
    // 64 × 64, a wall in column 32 except the last row
    let mut costs = vec![1.0f32; 64 * 64];
    for y in 0..63 {
        costs[y * 64 + 32] = 0.0;
    }
    assert_eq!(GridHierarchyOptions::default().chunk_size, 32);
    let options = GridHierarchyOptions {
        chunk_size: 16,
        allow_diagonal: false,
        ..Default::default()
    };
    let mut map = GridHierarchy::new(64, 64, &costs, &options).unwrap();
    assert!(map.connected((0, 0), (63, 0)) && !map.connected((0, 0), (32, 0)));
    let path = map.find_path((0, 0), (63, 0));
    assert_eq!(path.len(), 190);
    assert_eq!((path[0], path[189]), ((0, 0), (63, 0)));

    map.set_cost((32, 63), 0.0);
    assert!(map.connected((0, 0), (63, 0))); // Not yet
    map.update();
    assert!(!map.connected((0, 0), (63, 0)));
    assert!(map.find_path((0, 0), (63, 0)).is_empty());
    assert!(GridHierarchy::new(64, 64, &costs[1..], &options).is_err());

    // More cells than the first buffer holds: 32 columns up and down
    let snake: Vec<f32> = (0..64 * 64)
        .map(|i| {
            let (x, y) = (i % 64, i / 64);
            let gap = if x % 4 == 1 { 63 } else { 0 };
            if x % 2 == 0 || y == gap {
                1.0
            } else {
                0.0
            }
        })
        .collect();
    let map = GridHierarchy::new(64, 64, &snake, &options).unwrap();
    assert_eq!(map.find_path((0, 0), (62, 0)).len(), 32 * 64 + 31);
}

#[test]
fn volumes() {
    // 20 × 10 × 6 cells of 0.5 from -5, 0, 0, with a wall at x = 10 that is open in the uppermost two rows
    let settings = NavVolumeSettings {
        origin: [-5.0, 0.0, 0.0],
        cell_size: 0.5,
        ..Default::default()
    };
    let size = [20, 10, 6];
    let mut volume = NavVolume::new(size, |c| c[0] == 10 && c[1] < 8, &settings).unwrap();
    let (start, end) = ([-4.0, 1.0, 1.5], [4.0, 1.0, 1.5]);
    let options = NavQueryOptions::default();
    assert!(volume.is_free(start) && !volume.is_free([0.25, 1.0, 1.5]));
    let path = volume.find_path(start, end, &options);
    assert!(path.iter().any(|p| p[1] >= 4.0)); // Over the wall
    let hit = volume.raycast(start, end).unwrap();
    assert!((hit.fraction - 0.5).abs() < 1e-3);

    volume.set_solid([10, 2, 3], false);
    assert!(volume.raycast(start, end).is_some()); // Not yet
    volume.update();
    assert!(volume.raycast(start, end).is_none());
    assert_eq!(volume.find_path(start, end, &options).len(), 2);

    let wall = [
        [0.1, 0.0, 0.0],
        [0.1, 3.9, 0.0],
        [0.1, 3.9, 3.0],
        [0.1, 0.0, 3.0],
    ];
    for (agent_radius, found) in [(0.0, true), (1.2, false)] {
        let settings = NavVolumeSettings {
            agent_radius,
            ..settings
        };
        let volume =
            NavVolume::from_triangles(size, &wall, &[0, 1, 2, 0, 2, 3], &settings).unwrap();
        assert_eq!(!volume.find_path(start, end, &options).is_empty(), found);
    }
    assert!(NavVolume::new([0, 4, 4], |_| false, &settings).is_err());
    assert!(NavVolume::new([4, 4, 1025], |_| false, &settings).is_err());
}
