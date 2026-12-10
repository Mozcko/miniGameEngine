# 0010. Full rigid-body dynamics: an optional `mge_jolt` module on Jolt Physics

- Status: Accepted
- Date: 2026-12-10
- Issues: #222

## Context

`mge_physics` moves axis-aligned boxes and spheres without rotation: swept voxel collision, a character
controller, and a small impulse solver. That covers voxel and arcade games. It does not cover props that
tumble, stacks, ragdolls, vehicles or contraptions, which need:

- orientation and inertia tensors;
- contact manifolds with friction;
- sleeping;
- joints with limits and motors.

#222 asked for an ADR: grow the built-in solver, or wrap Jolt Physics behind the engine API.

## Decision

Add an **optional `mge_jolt` module** (`-DMGE_WITH_JOLT=ON`, off by default) that wraps **Jolt Physics v5.7.0**
(MIT). Jolt is fetched with FetchContent and built as a private static library. The built-in `mge_physics` stays
the default for the simple voxel/arcade path.

- **Engine-facing API, Jolt hidden.** Jolt types never appear in public headers (`JoltWorld.h` uses a pimpl).
  Games use `glm` types and engine handles:
  - `BodyDesc`, `BodyId`, `JointId`, plus a descriptor struct per joint kind;
  - ECS through `JoltBody` + `addJoltSystem` (Fixed phase);
  - `createRagdoll` from a core `Skeleton`.
- **Deterministic by default.** Jolt is built with `CROSS_PLATFORM_DETERMINISTIC`, and the default world steps on
  a single thread. `JoltSettings::threads > 0` trades determinism for worker threads. This fits the engine's
  deterministic fixed step and later replays or rollback netcode.
- **Headless.** The module links only `mge_core` and `mge_procgen`: no SDL or GPU (ADR 0003).
- **Joints:** fixed, hinge (limits and motor), slider (limits and motor), ball, cone (swing and twist limits), and
  distance (optionally a spring). Any joint can break at a force threshold, checked after each step in id order
  so breaking stays deterministic.
- **Build options.** Jolt's assertions, debug renderer, profiler, object stream, GPU compute and install rules are
  off. RTTI is off as in upstream, and the wrapper file that subclasses Jolt interfaces is compiled to match.

## Alternatives

- **Extend the built-in solver.** This means orientation, inertia, box–box manifolds (SAT plus clipping),
  warm-started sequential impulses, and six joint types with limits, motors and soft constraints. That is several
  thousand lines of subtle numerical code, and it would take a long time to reach the stability of a shipped
  engine (stacking, sleeping, CCD). Rejected: the cost is high and the result would be weaker.
- **Bullet / PhysX.** Bullet is older, its determinism is weaker, and its API is larger. PhysX is a heavy
  dependency to package. Jolt is MIT-licensed, modern C++17, deterministic, and used in shipped games.

## Consequences

- **Feature tests:** a 10-box stack stays standing and sleeps, a hinge motor holds its speed, a pendulum keeps its
  energy within tolerance, two runs are bit-identical, joints break above their threshold, and ragdolls fall and
  stay connected.
- **Example:** `examples/catapult` (motorised hinge, welded parts, a tower of crates).
- **Optional by default.** Default builds, size budgets and installed packages are unchanged. The CI `jolt` job
  builds and tests the module, and the lint job configures with it on so the module's sources are checked.
- **Not exported yet.** `mge_jolt` is not part of the installed CMake package, because Jolt's own install rules are
  off. In-tree and FetchContent consumers can use it. Exporting it is a follow-up.
- **Some numerical damping.** Jolt's solver loses a little energy each step, first order in the step size.
  `JoltSettings::collisionSteps` reduces it for pendulums and fast stacks.
- **Two physics systems.** `mge_physics` (voxel, AABB) and `mge_jolt` are separate worlds, and a game picks one per
  object. Bridging them, such as voxel terrain as a Jolt mesh, is up to the game for now.
