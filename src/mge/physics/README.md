# src/mge/physics/ → target `mge_physics`

**Physics module (headless)**: swept AABB collision against the voxel world, spatial grid queries,
and character movement resolution. Depends only on `mge_core` and `mge_voxel`, so it is compiled in
every configuration (including `-DMGE_BUILD_MODULES=OFF`). Programs that link it define `MGE_HAS_PHYSICS`,
and `<mge/mge.h>` exposes it automatically.

| File | Contents |
|------|----------|
| `PhysicsReflection.h/.cpp` | `registerPhysicsComponents(reflection)`: `RigidBody`, `Vehicle`, `SoftBody` and `CharacterController` for scenes and saves (#208) |
| `GridQuery.h` | `SolidQuery = function<bool(ivec3)>`, `solidQuery(world)` |
| `VoxelNav.h` | `voxelWalkableCost(isSolid, origin, clearance)`: one floor level of a voxel world as a `GridCost` for `findGridPath` / `FlowField` (#209) |
| `VoxelRaycast.h` | Forwarding header for voxel raycasting (`mge::raycastVoxels`) |
| `VoxelCollision.h/.cpp` | `MoveOptions`, `MoveResult`, `moveAabb(box, delta, isSolid/world, options)` |
| `CharacterController.h/.cpp` | `CharacterMode`, `CharacterInput`, `CharacterController`, `CharacterCamera`, `stepCharacter`, ECS systems |
| `MeshCollider.h/.cpp` | `CollisionTriangle`, `Capsule`, `MeshRaycastHit`, `ShapeCastHit`, `ShapeContact`, `MeshCollider` (flat BVH, `queryAabb`, `raycast`, `sphereCast`, `capsuleCast`, `overlapSphere`, `overlapCapsule`). `setHeightfield`: the ground of a terrain (#525), which follows its edits |
| `CollisionWorld.h/.cpp` | `Collider`, `TriggerEvent`, `CollisionWorld` (oriented Box, Sphere, Capsule, Mesh + `VoxelWorld`, layers/masks, `raycast`/`sphereCast`/`capsuleCast`/`overlap*`, deterministic Enter/Stay/Exit triggers, `addCollisionWorldSystem`) |
| `CapsuleCharacterController.h/.cpp` | `moveCapsule`, `CapsuleCharacterController`, `CapsuleCharacterCamera`, slopes, steps, ground snapping (built on `MeshCollider`) |
| `RootMotionSystem.h/.cpp` | `addRootMotionSystem` (#371): Animator + `RootMotion` → `CharacterInput::rootMotion` of a `CharacterController` / `CapsuleCharacterController` (collisions still apply; optional yaw) |
| `SpatialHash.h/.cpp` | `SpatialHash`: 3D uniform-grid broadphase, `computePairs`, `query` |
| `RigidBody.h/.cpp` | `ShapeType` (Box, Sphere, Capsule, Mesh), `RigidBody` component, with or without rotation |
| `Rebase.h/.cpp` | `rebasePhysics(registry, shift)`: moves the interpolation state of characters and rigid bodies with a `FloatingOrigin` rebase (#224) |
| `PhysicsWorld.h/.cpp` | `PhysicsSettings`, `PhysicsWorld`, `addPhysicsSystem` |
| `RotatingBodies.h/.cpp`, `Narrowphase.h/.cpp` | Internal: the solver of the bodies that rotate and its contacts (#507) |
| `SleepingBodies.h/.cpp` | Internal: the rotating bodies at rest, and what wakes them (#508) |
| `Joints.h/.cpp`, `SolverBody.h` | Internal: the joints of those bodies (#509). Descriptors: `<mge/core/physics/JointDesc.h>`, shared with `mge_jolt` |
| `Vehicle.h/.cpp` | `VehicleWheel`, `Vehicle` component, `wheelPose` (#511) |
| `Vehicles.h/.cpp` | Internal: springs, tires, engine and brakes of the vehicles, within `PhysicsWorld::step` (#511) |
| `ShapeRaycast.h/.cpp` | Internal: ray against the shape of a body, for `PhysicsWorld::raycast` (#511) |
| `SoftBody.h/.cpp` | `SoftBody` component (ropes, cloths), `SoftPin`, `buildSoftBodyMesh` (#512) |
| `SoftBodies.h/.cpp` | Internal: the solver of the soft bodies, at the end of `PhysicsWorld::step` (#512) |
| `TileCollision2D.h/.cpp` | 2D tiles (y down): `TileShape` (solid, one-way, slopes, ladders), `TileCollisionMap`, `tileCollisionFromTilemap`, `moveBox2D`, `raycastTiles` (#217) |
| `KinematicController2D.h/.cpp` | Platformer controller: variable jump, coyote time, jump buffer, wall slide/jump, dash, ladders (#217) |
| `Collision2D.h/.cpp` | `Shape2D` (box, circle, capsule, convex polygon), `overlaps`, `raycastShape`, `Collider2D`, `CollisionWorld2D` (layers/masks, triggers, queries, platform displacement), `moveBox2D(scene)` (#217, #510) |
| `PhysicsWorld2D.h/.cpp` | `RigidBody2D`, `PhysicsWorld2D`: 2D bodies, with or without rotation, and their joints (#217, #510) |
| `RotatingBodies2D.h/.cpp`, `Narrowphase2D.h/.cpp`, `Joints2D.h/.cpp` | Internal: the solver of 2D worlds in which something rotates, its contacts and joints (#510) |

## Swept AABB Collision – `<mge/physics/VoxelCollision.h>` (#52)

Resolves axis-by-axis continuous collision (order Y, then X, then Z) against solid voxels:

```cpp
mge::MoveOptions options;
options.stepHeight = 0.6f; // Auto-climb up to 0.6 units (disabled if 0)
options.skin = 1e-4f;      // Separation kept from solid walls

mge::MoveResult res = mge::moveAabb(world, entityAabb, velocity * dt, options);
entityAabb = res.box;
if (res.grounded) {
    velocityY = 0.0f;
}
```

- **Anti-tunnelling**: scans every candidate block across the full swept volume on each axis.
- **Sliding**: resolves Y, then X, then Z independently; hitting a wall along X preserves movement along Z and Y.
- **Stuck tolerance**: blocks that already overlap the box at the start of an axis move are ignored, allowing entities stuck inside terrain to walk out.
- **Step-up**: when a grounded entity's horizontal move is blocked, it attempts `up(stepHeight) -> X -> Z -> down(stepHeight + |delta.y|)`. The stepped trajectory is kept only if horizontal progress improves.
- **Chunk-agnostic**: operates across chunk boundaries in world space; unloaded chunks read as air.

## Character Controller – `<mge/physics/CharacterController.h>` (#53)

Decouples player movement and physics simulation from the camera:

- **Entity Transform convention**: `Transform::position` represents the entity's **feet** (center of the base of the collision bounding box).
- **Bounding box**: `characterAabb(feet, halfExtents)` computes `min = [feet.x - extents.x, feet.y, feet.z - extents.z]`, `max = [feet.x + extents.x, feet.y + 2 * extents.y, feet.z + extents.z]`.
- **Modes**:
  - `CharacterMode::Walk`: planar acceleration towards target horizontal velocity (`flatForward * moveForward + right * moveRight`), gravity (default 28 m/s²), jump (only when grounded), and auto step-up. Air acceleration is reduced (1/4 of ground acceleration).
  - `CharacterMode::Fly`: 3D velocity (`forward * moveForward + right * moveRight + up * moveUp`), no gravity, same collision checks.
- **Fixed-step integration**: `stepCharacter(controller, feet, dt, isSolid)` is a pure, headless function that steps velocity, gravity, and swept AABB collision.
- **ECS Integration**:
  - `addCharacterSystem(world, isSolid)`: runs in `SystemPhase::Fixed`, applies `stepCharacter` to all entities with `Transform` and `CharacterController` when `controller.enabled` is true.
  - `CharacterCamera`: component placed on a camera entity referencing a player entity.
  - `addCharacterCameraSystem(world, time)`: runs in `SystemPhase::Render`, interpolates camera position between `previousPosition` and `currentPosition` using `time.alpha()` and adds `eyeHeight`, aligning camera rotation to `controller.forward()`.

## Spatial-Hash Broadphase – `<mge/physics/SpatialHash.h>` (#54)

Uniform 3D spatial grid broadphase for fast overlap detection and bounding box queries:

- **Rebuilt every step**: `clear()` preserves allocated memory (vector capacities) to eliminate allocations in steady state; entities reinsert each frame via `insert(id, box)`.
- **Touching and overlapping pairs**: `computePairs(outPairs)` finds all unique pairs `(a, b)` with `a < b` whose AABBs touch or overlap (`Aabb::intersects`). Results are sorted lexicographically `(a, b)` and deduplicated across cells.
- **Volume queries**: `query(box, outIds)` returns all inserted IDs whose AABB touches or overlaps `box`, sorted ascending and deduplicated.
- **Large box support**: Boxes spanning multiple cells (e.g. > 8 per axis) insert into all overlapping cells ($O(dx \cdot dy \cdot dz)$). Performance scales with box volume, but all overlap configurations are handled correctly without bounds restrictions.

## Rigid bodies that rotate – `<mge/physics/RigidBody.h>` (#507, ADR 0015)

```cpp
world.registry().add<Transform>(crate).position = {0.0f, 5.0f, 0.0f};              // The center of the body
world.registry().add<RigidBody>(crate, RigidBody::box({0.5f, 0.5f, 0.5f}, 20.0f)); // Half extents, kg
world.registry().add<RigidBody>(level, RigidBody::staticMesh(std::make_shared<MeshCollider>(
                                           MeshCollider::fromMesh(levelMesh))));
body.applyImpulse(impulse, hitPoint - transform.position, transform.rotation);     // Makes it turn
```

- **Factories**: `box`, `sphere`, `capsule(radius, height)` (along local y) and `staticMesh` make bodies with `rotates = true`.
  `RigidBody{}` on its own keeps `rotates = false`: it moves without turning, as below, and costs about 20 times less.
- **State**: `Transform::rotation`, `angularVelocity` (rad/s, world axes), `angularDamping`, `previousRotation` (to interpolate).
- **Static bodies** (`mass` 0) can be ramps, walls or levels; with a velocity they are platforms that nothing stops. Meshes are always
  static and are shared (`std::shared_ptr`).
- **What they collide with**: voxels, each other, and bodies that don't rotate. Seams between blocks or triangles, and the edges of
  holes in a flat floor, don't trip a box that slides over them.
- **Fast bodies** don't go through voxels, meshes or static boxes. Two fast moving bodies can still miss each other.
- **`PhysicsSettings::substeps`** (4): more for tall stacks, chains of contacts and fast spins.
- **Deterministic**: same bodies and steps, same result on the same build.
- **How it works**: contacts are found once per step, a little ahead of the movement. Each substep integrates velocities (with the
  gyroscopic term), starts from the impulses of the step before, solves contacts and friction with soft push-out, moves, and
  solves again without the push-out. Restitution comes last. A surface of many triangles or blocks gives at most four or five points per
  direction, and points that push the same way share the stiffness. Between round shapes the normal is the one of the middle of the step.

### Sleep (#508)

Bodies that rotate and are at rest fall asleep together with those they touch (an island), and then cost almost nothing: 500 in a heap,
about 200 times less than awake. `PhysicsWorld::sleepingCount()` tells how many sleep.

- **At rest** is going nowhere faster than `PhysicsSettings::sleepVelocity` (0.05 m/s; 0 = nobody sleeps) for `sleepDelay` (0.5 s), and
  resting on something. A body that only trembles in its place is at rest.
- **What wakes an island**: a velocity or an impulse, a new `Transform`, contact with something that moves, what it rests on going away
  or moving, blocks changing around it (noticed within 16 steps), or another gravity.
- **`body.wake()`** is for changes that the solver can't see, such as `gravityScale` or a smaller shape. `canSleep = false` keeps a
  body, and those it touches, awake.
- Bodies that don't rotate never sleep, but they can rest on a sleeping one without waking it. A `FloatingOrigin` rebase wakes
  everything for a moment.
- Bodies in contact lose their spin faster than `angularDamping` says the slower they are (below about 1 m/s), as rolling does in
  reality. Otherwise a ball could twirl in its place for a minute. `canSleep = false` or `sleepVelocity = 0` turns that off, for
  example for billiards.

### Joints (#509)

```cpp
HingeJointDesc hinge;                    // Anchors and axes are in world space
hinge.anchor = {0.0f, 1.0f, 0.0f};
hinge.axis = {0.0f, 1.0f, 0.0f};
hinge.minAngle = 0.0f;                   // Radians from where the bodies are now
hinge.maxAngle = 1.6f;
const JointId joint = physics.addHingeJoint(registry, door, frame, hinge); // kNullEntity = held to the world
physics.setMotor(joint, true, 2.0f);     // rad/s
```

| Joint | Leaves free | Options |
|---|---|---|
| `addFixedJoint` | Nothing | |
| `addHingeJoint` | A turn around `axis` | Limits, motor; `hingeAngle(joint)` |
| `addSliderJoint` | A move along `axis` | Limits, motor; `sliderPosition(joint)` |
| `addBallJoint` | Any turn around `anchor` | |
| `addConeJoint` | Leaning up to `coneAngle` from `twistAxis`, and a limited twist: shoulders, hips, necks | `twistMin`, `twistMax` |
| `addDistanceJoint` | Everything between two distances of its anchors: a rod, a rope (`minDistance = 0`) or a spring (`frequency` in Hz) | `damping` |

- The descriptors are those of `mge_jolt`, so a game can change solver. The joint keeps the pose that the bodies have when it's made.
- **`breakForce`** (N): a joint that needs more breaks. It is then in `brokenJoints()` until the next step.
- Two joined bodies don't collide with each other, unless `collideConnected`.
- A joint goes away with its bodies. Copies of the `PhysicsWorld` have the same joints. **Scenes don't save them**: make them again
  after a load.
- Bodies that don't rotate can be in a joint, but only follow it, without turning.
- A chain at rest sleeps as one island. A motor that turns keeps it awake.
- With a `FloatingOrigin`, call `physics.shiftOrigin(shift)` next to `rebasePhysics`: it moves the joints held to the world.

**Tips**

- Joints are a little soft (60 Hz), so a heavy weight stretches a chain of light links: 100 times the mass of a link, about 5 % at
  rest. Add a rope from the weight to the top (`DistanceJointDesc` with `minDistance = 0`) and it stretches no more; `examples/joints`
  does it for a wrecking ball 300 times heavier than each link. More `substeps` help too.
- Give the limbs of a ragdoll some damping (`angularDamping` 1, `linearDamping` 0.3), or one hanging over an edge swings for long.

`examples/joints` has a rope bridge, a wrecking ball, a rotor, a spring and ragdolls.

### Forces and rays (#511)

```cpp
body.addForce({0.0f, 400.0f, 0.0f});                           // N, during the next step. Call it before each one
body.addForce(thrust, nozzle - transform.position);            // Off the center it also turns it
if (const auto hit = physics.raycast(registry, ray, 50.0f, shooter)) { // shooter: the ray goes through it
    // hit->entity (kNullEntity = voxels), distance, point, normal
}
```

`raycast` looks at every body, so it suits some dozens of rays per step in a world of hundreds of bodies.

### Vehicles – `<mge/physics/Vehicle.h>` (#511)

```cpp
registry.add<Transform>(car).position = {0.0f, 1.0f, 0.0f};
registry.add<RigidBody>(car, RigidBody::box({0.9f, 0.35f, 2.1f}, 1200.0f));   // Points to its local -z
registry.add<Vehicle>(car, Vehicle::car(1.6f, 2.6f, -0.1f, 0.35f));           // Track, wheelbase, height, radius

Vehicle& vehicle = registry.get<Vehicle>(car);   // Each fixed step, before physics.step
vehicle.throttle = 1.0f;                         // -1..1; also brake, steer (right is positive) and handbrake
const WheelPose pose = wheelPose(vehicle, 0, transform.position, transform.rotation); // To draw a wheel
```

`PhysicsWorld::step` drives every body that rotates and has a `Vehicle`, on voxels, meshes and other bodies.

- **Any wheels**: a `Vehicle` is a list of them. `steering`, `driven` and `handbrake` say what each one does, so three, six or steering
  rear wheels need no code.
- **Accelerations, not forces**: `acceleration`, `braking` and the suspension don't change with the mass or with where the wheels are.
- **Arcade by default**: `tractionControl`, `antiLock`, `steerAssist` and `stability = 0.5` make it easy to drive. For drifts give the
  rear wheels less `grip`, lower `slideGrip` and turn `steerAssist` off. For a simulation turn all four off.
- **`wheel.grip`** can change at any time: 1.2 on asphalt, 0.6 on grass, 0.15 on ice.
- **To draw and to hear**: `wheel.skid` (m/s at which it slides) is for smoke, marks and sound, `wheel.spin` and `vehicle.speed` for the
  engine.
- It pushes what it drives on, rides on platforms and bridges, and wakes what sleeps under it. It stays awake while it stands on its wheels, also parked.
- Scenes save the settings, not the input or the wheels' state: after a load the springs take a moment to settle.
- A wheel is a fan of rays, so it climbs curbs lower than its radius, but it isn't solid from the side: the chassis is what hits walls.

`mge::ChaseCamera` (`mge_core`) follows it. `examples/racing` is a race with three rivals.

### Ropes and cloths – `<mge/physics/SoftBody.h>` (#512)

```cpp
SoftBody rope = SoftBody::rope(hook, lantern, 25, 3.0f);          // 25 particles, 3 m long: it hangs down
rope.pin(0);                                                       // To the world, where it is now
rope.pin(24, registry, lanternEntity);                             // Follows an entity with a Transform
registry.add<SoftBody>(e, rope);                                   // The entity needs no Transform

SoftBody flag = SoftBody::cloth(top, right, down, 25, 17);         // From a corner; columns, rows
for (int row = 0; row < flag.rows; ++row) flag.pin(flag.particle(0, row));
physics.settings().wind = {9.0f, 0.0f, 2.0f};                      // m/s. Vary it to have gusts

buildSoftBodyMesh(registry.get<SoftBody>(e), app.time().alpha(), meshData); // World space
sheet.update(device, meshData);                                    // A DynamicMesh (mge_graphics), then draw it
```

- **What they collide with**: voxels, every shape of rigid body and both character controllers. Chains slide around edges and corners.
- **They don't push anything**: to hang or tow a rigid body use a `DistanceJointDesc` with `minDistance = 0`, and a rope pinned to both
  bodies to show it. Nor do they collide with themselves or with other soft bodies.
- **They keep their length**: rows and columns are solved whole, so a rope of 200 particles doesn't stretch like rubber. `stretch` makes
  them elastic, `stiffness` resists bending (1 N·m² is a hose, 0.01 N·m canvas), `shear` says how easily a cloth folds on the bias.
- **`mass` matters only against wind**, `stretch` and `stiffness`. `drag` is how much the air holds them, also without wind.
- **They sleep** at rest and wake up when a pin or something near them moves; every 16 steps they look at blocks, wind and gravity.
- **Moving them**: `pin` again, `shift` for teleports. `rebasePhysics` moves them with a `FloatingOrigin`. Scenes save them whole.
- **Sizes**: up to some 300 particles in a rope and 40 × 40 in a cloth. More `PhysicsSettings::softSubsteps` (8) for more, or for very
  fast things: something thinner than what a particle moves in a step can go through between two particles.
- **Cost** (Release, one core): a cloth of 21 × 21 takes about 0.2 ms per step and a rope of 41 particles 6 µs. Asleep, almost nothing.
  `addPhysicsSystem` spreads them over the threads.

`examples/windy_yard` has a flag, curtains, laundry, a lantern and a tablecloth.

## 2D rigid bodies – `<mge/physics/PhysicsWorld2D.h>` (#217, #510)

```cpp
registry.add<Transform>(crate).position = {3.0f, 2.0f, 0.0f};                    // y down
registry.add<Collider2D>(crate, Collider2D::box({0.5f, 0.5f}).rotating());       // Also circle, capsule, polygon(points)
registry.add<RigidBody2D>(crate).mass = 2.0f;

colliders.syncFromRegistry(registry);                      // Each fixed step
physics.step(registry, colliders, &tiles, fixedDt);        // tiles: a TileCollisionMap or nullptr
```

- **A collider with `rotates`** turns with `Transform::rotation` (around z; angles are clockwise on screen). Its body rolls, topples and
  makes stacks. Without it a body only moves: for crates of a platformer and debris.
- **Two solvers.** If nothing rotates, there are no polygons and no joints, a world works exactly as before #510. That
  solver compares every pair, so it suits up to about a hundred bodies.
  Otherwise all its bodies go through the one with substeps, soft contacts and islands that sleep, as in 3D
  (`settings.substeps`, `sleepVelocity`, `sleepDelay`, `body.canSleep`, `sleeping`, `wake()`).
- **`settings.unit`** is the size of a common body, 1 by default. In a world measured in pixels set it to 32 or so, and also
  `maxSpeed` and `restingSpeed`, which are in units per second.
- **`Collider2D::polygon(points)`** is the convex hull, of 3 to 8 corners. Make concave shapes of several bodies and weld them.
- **Static things** are colliders without a `RigidBody2D`, or with mass 0. Those with mass 0 that the game moves by their `Transform` push
  and carry what is on them. One-way boxes and tiles only stop what comes from above.
- **`body.applyImpulse(impulse, point, collider, transform)`**: a hit at a point of the world. `applyImpulse(impulse)` doesn't turn it.
- **Joints**: `addRevoluteJoint` (hinges, wheels and pendulums; limits, motor, `jointAngle`), `addDistanceJoint` (a rod, a rope with
  `minDistance = 0`, or a spring with `frequency`) and `addWeldJoint`. With `breakForce` they break: see `brokenJoints()`. Anchors are
  in world space, and `kNullEntity` holds a body to the world. Scenes don't save them.
- Fast bodies don't go through tiles or static colliders. Two fast bodies can miss each other.
- `KinematicController2D` and `moveBox2D` stop at boxes that are straight, or almost (about 3°), not at tilted ones.

`examples/golden_drop` is a puzzle on it: cut ropes and remove blocks to drop a ball into its cup.

## Bodies that don't rotate – `<mge/physics/RigidBody.h>`, `<mge/physics/PhysicsWorld.h>` (#54)

The default. Simulated against the voxel world and other bodies:

- **Entity Transform convention**: `Transform::position` represents the **center** of the body.
- **Shapes**:
  - `ShapeType::Box`: box aligned with the axes, whatever `Transform::rotation` says, with `halfExtents`.
  - `ShapeType::Sphere`: sphere with `radius`.
- **Properties**: `mass` (0 = static / infinite mass), `restitution` (rebound factor $0..1$), `friction` (Coulomb friction $0..1$), `gravityScale`, `linearDamping`, `velocity`, `previousPosition` (for render interpolation via `time.alpha()`), and `grounded`.
- **Simulation Pipeline (`PhysicsWorld::step`)**:
  1. **Deterministic collection**: collects all `<RigidBody, Transform>` entities sorted by entity ID (`index`, then `generation`), storing `previousPosition = position`.
  2. **Velocity integration**: semi-implicit Euler integration for dynamic bodies (`inverseMass() > 0`) using `settings.gravity * gravityScale` and `linearDamping`.
  3. **Voxel world collision**: dynamic boxes sweep against voxels using `moveAabb(bounds, velocity * dt)` (bouncing on blocked axes with micro-bounces < 0.5 m/s zeroed, plus horizontal Coulomb friction when grounded). Dynamic spheres use an inscribed-cube `moveAabb` sweep for anti-tunnelling followed by sphere-vs-voxel narrowphase against nearby solid blocks (deepest penetration first, closest-point normal, push-out through `moveAabb`), so spheres roll off block edges while staying put on flat floors.
  4. **Broadphase**: `SpatialHash` rebuilt with all bodies' bounds finds sorted, deduplicated collision pairs (`lastPairCount()`).
  5. **Narrowphase & Iterative Solver**:
     - Contact detection for Box–Box (minimum penetration axis), Sphere–Sphere, and Sphere–Box (closest point).
     - Coincident centers resolve along $+Y$ to prevent division by zero.
     - Stack stability & floor support: if a body is grounded on voxels or static and supports another vertically ($n_y > 0.7$), it acts with infinite effective mass so dynamic stacks remain stable on the floor without sinking.
     - Sequential impulses with **accumulated normal and tangential impulses** per contact across `solverIterations` (clamping accumulated normal $\ge 0$ and accumulated tangential impulse to $\mu \cdot \max(j_n, j_{n,\text{gravity}})$ with $\mu = \sqrt{\mu_A \cdot \mu_B}$), so resting stacks experience Coulomb friction. Restitution $e = \min(e_A, e_B)$ applies only for approach speeds $\ge 0.5$ m/s.
     - Baumgarte positional correction split by inverse mass ($\max(\text{penetration} - \text{slop}, 0) \cdot \text{positionCorrection}$), routed through `moveAabb` when voxels are present.
- **ECS Integration**: `addPhysicsSystem(world, physics)` registers the physics step in `SystemPhase::Fixed`.



