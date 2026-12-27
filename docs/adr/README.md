# Architecture Decision Records

Short documents that capture an important technical decision: the context, what was decided, and
its consequences. Accepted ADRs are not edited. A changed decision gets a new ADR that marks the
old one as *Superseded*.

| ADR | Title | Status |
|-----|-------|--------|
| [0001](0001-sdl3-gpu-api.md) | Use SDL3 and the SDL3 GPU API instead of OpenGL | Accepted |
| [0002](0002-zero-asset-policy.md) | Zero external asset files | Superseded by 0004 |
| [0003](0003-headless-core.md) | Headless core with optional modules | Accepted |
| [0004](0004-procedural-first-assets-optional.md) | Procedural‑first, assets optional | Accepted |
| [0005](0005-interactive-project-wizard-tui.md) | Interactive project wizard (TUI) for mge new | Accepted |
| [0006](0006-language-bindings.md) | Language bindings strategy: C API as stable ABI, Python via nanobind | Accepted |
| [0007](0007-scene-and-save-formats.md) | Scene and save formats: reflected components, JSON text, binary saves | Accepted |
| [0008](0008-immediate-mode-ui.md) | Immediate-mode UI with per-ID state, headless, drawn through a draw list | Accepted |
| [0009](0009-dialogue-yarn-subset.md) | Dialogue: an engine-native runtime for a subset of the Yarn Spinner script language | Accepted |
| [0010](0010-jolt-physics-module.md) | Full rigid-body dynamics: an optional `mge_jolt` module on Jolt Physics | Accepted, partly superseded by 0015 |
| [0011](0011-networking.md) | Networking: an in-house UDP transport, client–server sessions, then replication and rollback | Accepted |
| [0012](0012-lua-scripting.md) | Gameplay scripting: embedded Lua 5.4 bound to the C++ API | Accepted |
| [0013](0013-pbr-materials.md) | PBR materials: per-draw MeshMaterial, derivative tangent frames, opt-in shading | Accepted |
| [0014](0014-narrative-module-and-cpp-focus.md) | Narrative toolkit: an opt-in headless `mge_narrative` module, C++ only | Accepted |
| [0015](0015-own-rigid-body-solver.md) | Rotation, contacts and joints in the engine's own physics, with Jolt still optional | Accepted |
| [0016](0016-webassembly.md) | WebAssembly: the headless engine now, graphics when SDL brings them | Accepted |

## Template

```markdown
# NNNN. Title

- Status: Proposed | Accepted | Superseded by NNNN
- Date: YYYY-MM-DD
- Issues: #N

## Context
What forces are at play? What problem are we solving?

## Decision
What we will do.

## Alternatives considered
Each option and why it was not chosen.

## Consequences
What becomes easier, what becomes harder, follow-up work.
```
