# mge_jolt – full rigid-body dynamics (#222, ADR 0010)

Optional module (`-DMGE_WITH_JOLT=ON`): Jolt Physics v5.7.0 behind an engine API. It is headless and
deterministic by default. Jolt is fetched at configure time and built as a private static library. No Jolt type
appears in these headers.

| File | What |
|---|---|
| `JoltWorld.h/.cpp` | The physics world and everything in it:<br>• Bodies: `BodyDesc` (box, sphere, capsule, cylinder, convex hull, triangle mesh; static, kinematic or dynamic; mass, friction, restitution, damping, sensor, CCD, collision groups), `JoltWorld` (add and remove; pose and velocity; forces and impulses; `moveKinematic`)<br>• Joints: fixed, hinge, slider, ball, cone, distance. Hinges and sliders take motors; any joint can break at a force threshold (`brokenJoints()`)<br>• Simulation and queries: `step`, contact events, raycast, sphere overlap, `energy()` |
| `JoltBody.h/.cpp` | ECS: the `JoltBody` component plus `addJoltSystem(world, physics)` (Fixed phase). It creates bodies at the entity's Transform, writes dynamic bodies back to it, drives kinematic bodies from it, and removes the bodies of destroyed entities. It also keeps the previous pose for interpolation. |
| `Ragdoll.h/.cpp` | `createRagdoll(physics, skeleton, pose, model)` builds one capsule per bone, linked by cone joints, with no collisions between its own parts. `ragdollPose` reads the result back as a `Pose`, ready for skinning. Also `setRagdollVelocity` and `removeRagdoll`. |

```cpp
mge::JoltWorld physics;                                   // Gravity −9.81 y, single-threaded, deterministic
physics.addBody(mge::BodyDesc::box({40, 1, 40}, mge::MotionType::Static), {0, -0.5f, 0});
auto arm = physics.addBody(mge::BodyDesc::box({4, 0.2f, 0.4f}), {0, 2, 0});
mge::HingeJointDesc hinge;
hinge.anchor = {0, 2, 0};
hinge.axis = {0, 0, 1};
hinge.motor = true;
hinge.motorSpeed = -6.0f;                                 // rad/s
physics.addHingeJoint(arm, {}, hinge);                    // {} = pinned to the world
physics.step(1.0f / 60.0f);
```

Notes:
- Anchors and axes are given in world space at creation. Hinge and slider angles and positions are measured from
  the creation pose.
- `JoltSettings::collisionSteps` sets the sub-steps per step. Raise it for heavy stacks and fast bodies, and to
  reduce numerical damping (a pendulum loses a little energy per step).
- `threads > 0` uses a Jolt thread pool. It is faster, but results are no longer bit-identical across runs.
- Tests: `tests/jolt/` (`mge_jolt_tests`). Example: `examples/catapult`.
