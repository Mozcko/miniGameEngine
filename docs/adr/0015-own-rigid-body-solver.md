# 0015. Rotation, contacts and joints in the engine's own physics, with Jolt still optional

- Status: Accepted
- Date: 2026-12-25
- Issues: #506, #505

## Context

ADR 0010 put rotation, stacks and joints in the optional `mge_jolt` module, and rejected growing the built-in solver
as too much work for a weaker result. Since then:

- **The common case is out of reach.** A crate that tips over or a ball that rolls needs a build option, a second
  physics world and, for voxel worlds, a bridge that each game has to write.
- **Jolt isn't in the installed package**, the Python wheels or the web build, so most games and every binding user do
  without it.
- **The engine has the parts now**: `MeshCollider` with a BVH and sweeps, swept voxel collision, a deterministic
  broadphase and a job system.

M17 (#505) needs bodies that rotate for vehicles, ropes and physics puzzles.

## Decision

`mge_physics` gets **its own solver for rigid bodies that rotate**, in 3D (#507) and later in 2D (#510), and joints on top
of it (#509). It is part of every build. `mge_jolt` stays as it is, optional.

This supersedes one part of ADR 0010: the rejection of *Extend the built-in solver*. The rest of 0010 stands.

- **Opt-in per body.** `RigidBody::rotates` is off by default, and the old solver keeps handling those bodies: a world
  without rotation gives the same bits as before and costs the same. Both kinds collide with each other.
- **Solver: sequential impulses with warm starting, in substeps, with soft contacts.** Contacts are found once per
  step. Each substep integrates velocities, applies the impulses of the step before, solves with a soft push-out, moves,
  and solves again without the push-out, so that it adds no energy. Restitution comes last.
- **Shapes:** box, sphere, capsule and static triangle mesh. Contacts come from separating axes and face clipping, up to
  4 per pair, and are matched between steps by their position on each body.
- **Voxels stay swept.** Contacts look ahead by the motion of the step. After solving, the core of each body still
  moves through `moveAabb`, so no speed takes it through a block. Meshes and static boxes get a sweep too. The solid
  blocks near a body are joined into larger boxes, so that seams don't catch.
- **Deterministic.** Bodies, pairs and contacts are processed in order of entity id, on one thread. The same build
  gives the same bits. Across compilers and CPUs, results are close but not guaranteed equal.

## Alternatives considered

- **Make Jolt the 3D backend and ship it always.** Better performance and more features today. But it makes every
  build, package and wheel larger, voxel worlds would still need the bridge, and there would be two ways to do the
  simple cases. The owner of the project chose the engine's own solver.
- **Position-based dynamics (XPBD).** Simple, and good for ropes and cloth (#512 may use it for those). Friction and
  restitution in stacks of rigid bodies are harder to get right.
- **Baumgarte push-out with more iterations,** as in the old solver. It adds energy, and needs many more iterations
  than substeps for the same stack.
- **Replace the old solver for every body.** One code path, but voxel games would pay about 20 times more for bodies that
  never turn, and their behaviour would change.

## Consequences

- Rotation works in every build, in the C API and in all the bindings, with the voxel world as solid ground.
- We maintain a few thousand lines of numerical code. Tests cover it by behaviour: stacks, dominoes, friction angles,
  conservation of momentum, fast bodies, determinism.
- A rotating body costs far more than one that doesn't (about 2.6 µs on the floor and 8 µs in a heap, against 0.14 µs),
  so piles need sleeping and islands (#508), which also open the way to solving on several threads.
- Two moving bodies can still pass through each other at high speed. Only what doesn't move is swept against.
- `mge_jolt` remains the choice for ragdolls, for motorised joints until #509, and for thousands of active bodies.
