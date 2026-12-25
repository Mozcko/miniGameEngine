//! Navigation (headless, no app): mirrors tests/c/test_c_nav.c.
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
