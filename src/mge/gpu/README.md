# src/mge/gpu/  →  target `mge_gpu`

**Low‑level GPU access on the SDL3 GPU API** (Vulkan today; Metal and D3D12 later), per
[ADR 0001](../../../docs/adr/0001-sdl3-gpu-api.md):
- move‑only RAII wrappers;
- `GpuDevice` (device and resource factory, uploads, readback);
- `CommandBuffer` with scoped render and copy passes;
- `GpuModule`, which owns the device and the window's swapchain.

It depends on `mge_core`, `mge_procgen` (for `MeshData`), `mge_platform` (the window) and SDL3.
Programs that link it see `MGE_HAS_GPU`, and `<mge/mge.h>` then includes it.

The high‑level renderer (textures, mesh drawing) is [`mge_graphics`](../graphics/README.md).

| File | Contents |
|------|----------|
| `Shader.h` | `ShaderCode` (embedded SPIR‑V + stage), `ShaderResources` (resource counts) and the binding convention |
| `Pipeline.h` | `GraphicsPipelineDesc` (shaders, colour/depth formats, `GpuVertex` input or none, cull, blend, `depthClip`) |
| `Handles.h` | `GpuHandle<T, Release>` and the aliases `GpuBuffer`, `GpuTransferBuffer`, `GpuTexture`, `GpuSampler`, `GpuShader`, `GpuGraphicsPipeline`, `GpuComputePipeline` |
| `GpuDevice.h/.cpp` | `GpuDeviceOptions`, `GpuDevice` |
| `CommandBuffer.h/.cpp` | `CommandBuffer`, `RenderPass`, `CopyPass`, `ColorTarget`, `DepthTarget` |
| `GpuMesh.h/.cpp` | `GpuVertex` (48 B), `interleave(MeshData)`, vertex layout for pipelines, `GpuMesh`; `GpuSkinVertex` (24 B, slot 1) + `GpuSkinnedMesh` and their layout (`GraphicsPipelineDesc::skinnedVertexInput`) (#201) |
| `GpuModule.h/.cpp` | `GpuModule`, `GpuFrame` |
| `ColorVisionFilter.h/.cpp` | The filter of `GpuModule::setColorVision` (#535), [below](#colour-blindness-535) |
| `GpuTimer.h/.cpp` | `GpuScope` (names a pass), `GpuTimer` (how long the GPU takes for each) (#530) |
| `Swapchain.h/.cpp` | `choosePresentMode`, `chooseDepthFormat`, `presentModeName` (pure selection logic, tested without a GPU) |

## Using it in a game

```cpp
MyGame() : mge::Application(config) {
    addModule<mge::PlatformModule>();        // the window
    addModule<mge::GpuModule>();             // AFTER the platform: it needs the window
}

void onRender() override {
    const mge::GpuFrame* frame = getModule<mge::GpuModule>()->frame();
    if (!frame) return;                      // minimised window: no image this frame
    mge::ColorTarget target;
    target.texture = frame->swapchain;
    target.clearColor = {0.1f, 0.2f, 0.3f, 1.0f};
    mge::RenderPass pass = frame->cmd->beginRenderPass(target);   // ends at scope exit
    SDL_BindGPUGraphicsPipeline(pass.get(), m_pipeline.get());
    SDL_DrawGPUPrimitives(pass.get(), 3, 1, 0, 0);
}
```

**`GpuModule` lifecycle:**
1. `onInit` needs a `PlatformModule`, added before it. It creates the device
   and claims the window.
2. `onFrameBegin` runs after the platform has polled events. It acquires a command buffer and the
   swapchain image.
3. The game records into `frame()->cmd` in `onUpdate`/`onRender`.
4. `onFrameEnd` submits.
5. `onShutdown` waits for the GPU, releases the window, then destroys the device. Shutdown runs in
   reverse order, so this happens before the platform destroys the window.

`frame()->width/height` is the real swapchain size, which follows window resizes.
`frame()->displayScale` is `SDL_GetWindowDisplayScale` (DPI plus the user's scaling preference, 1 if
unknown), for `Renderer2D::begin` (#42). `frame()->acquireMs` is how long this frame blocked in
`SDL_WaitAndAcquireGPUSwapchainTexture` (vsync or a busy GPU), for the performance overlay (#43).

## Presentation, depth and device info (#37)
- **Vsync:**
  - `ApplicationConfig::vsync` (default true, `MGE_VSYNC=0|1` overrides it) picks the present
    mode at init.
  - **On:** VSYNC (no tearing, capped at the monitor's Hz).
  - **Off:** MAILBOX if the window supports it, else IMMEDIATE, else VSYNC with a warning (`choosePresentMode`).
  - `GpuModule::setVsync(bool)` switches at runtime; `gpu_triangle` toggles it with **V** and logs FPS.
- **Depth:** `GpuDevice::depthFormat()` is chosen once: D32_FLOAT, else D24_UNORM, else D16
  (`chooseDepthFormat`). `createDepthTarget(w, h)` creates a depth buffer, passed to
  `beginRenderPass(color, &depth)`.
- **Startup log:** the GPU name, driver, version and depth format, e.g.
  `Device vulkan: Intel(R) Iris(R) Xe Graphics (… Mesa 26.2.3), depth D32`.
- **Validation:** `MGE_GPU_DEBUG=0|1` overrides `GpuDeviceOptions::debug` (on by default in Debug builds).

## Shaders and pipelines (#29)

GLSL is compiled to SPIR‑V at build time and embedded with `mge_add_shaders(target SHADERS a.vert
b.frag)` (see `docs/BUILDING.md` → Shaders). Each shader becomes `mge::shaders::k<Name><Stage>`, so
no files are read at runtime.

```cpp
#include <shaders/triangle_vert.h>
#include <shaders/triangle_frag.h>

mge::ShaderResources vsResources;
vsResources.uniformBuffers = 1;                      // uniform block at set 1, binding 0
mge::GpuShader vs = device.createShader(mge::shaders::kTriangleVert, vsResources);
mge::GpuShader fs = device.createShader(mge::shaders::kTriangleFrag);

mge::GraphicsPipelineDesc desc;
desc.vertexShader = &vs;
desc.fragmentShader = &fs;
desc.colorFormat = gpuModule->swapchainFormat();
desc.gpuVertexInput = false;                          // true (default): GpuVertex buffers in slot 0
m_pipeline = device.createGraphicsPipeline(desc);     // the shaders can be released afterwards
```

**`GraphicsPipelineDesc` fields:**
- `depthFormat`: `INVALID` means no depth buffer. Also `depthTest` and `depthWrite`.
- `primitive`, `cullMode` (back by default) and `frontFace` (counter‑clockwise).
- `blend`: `None`, `Alpha` or `Additive`.

Uniforms are pushed per draw with `SDL_PushGPUVertexUniformData` / `SDL_PushGPUFragmentUniformData`
(slot = binding). The **binding convention** is in `Shader.h`:

| Stage | Read-only resources (sampled textures, storage) | Read-write storage (textures, buffers) | Uniform buffers |
|-------|------------------------------------------------|---------------------------------------|-----------------|
| vertex | set 0 | — | set 1 |
| fragment | set 2 | — | set 3 |
| compute | set 0 | set 1 | set 2 |

For compute (SPIR-V):
- **Set 0:** Sampled textures, followed by read-only storage textures, followed by read-only storage buffers.
- **Set 1:** Read-write storage textures, followed by read-write storage buffers.
- **Set 2:** Uniform buffers.

`ShaderResources` (for graphics shaders) and `ComputePipelineDesc` (for compute pipelines) must declare
how many of each resource the shader uses. SDL doesn't deduce them from the SPIR‑V, so a mismatch is
reported by the validation layers.

## Resources and ownership
- **Handles are move‑only.** Copying a `GpuBuffer` doesn't compile, and moving it transfers
  ownership. `reset()` releases a handle early.
- **Release order.** SDL waits until the GPU has finished with a resource before freeing it. Every
  handle must still be released **before its `GpuDevice`**; the module and the game's members
  ensure this.
- **`GpuDevice::create(options)`:**
  - requires SDL's video subsystem (Vulkan is loaded through it);
  - returns `nullptr` when there's no compatible GPU, with the reason in the log;
  - `options.debug` defaults to on in Debug builds. It enables the validation layers when they
    are installed (`vulkan-validation-layers` on Fedora, `vulkan-validationlayers` on Ubuntu).
- **Factories:** `createBuffer`, `createTransferBuffer`, `createTexture`, `createRenderTarget`
  (2D RGBA8 colour target that can also be sampled), `createSampler`, `createShader`,
  `createGraphicsPipeline`, `createComputePipeline`.
- **`uploadToBuffer(buffer, data, size, cycle)` / `updateBuffer(buffer, data, size, offset, cycle)`:**
  uploads CPU bytes to a GPU buffer (or a `[offset, offset + size)` range) via a transfer buffer and copy pass without blocking. `cycle = true` (only when `offset == 0`) avoids overwriting data the GPU is still reading. Those buffers are rewritten every frame, so their transfer buffers are kept, one per size (4 KiB to 16 MiB), and used again (#641).
- **`uploadMesh(MeshData)`:**
  - interleaves the mesh into `GpuVertex {position, normal, color, uv}`. Shader locations are
    0, 1, 2, 3; colour is included, unlike the GL path (KI#13).
  - uploads vertices and `uint32` indices through transfer buffers on its own command buffer,
    without waiting;
  - an empty mesh gives an empty `GpuMesh`.
- **`downloadTexture(texture, w, h)`:** reads RGBA8 back to the CPU. It blocks, and is meant for
  tests and screenshots.
- **`downloadBuffer(buffer, bytes)`:** reads buffer bytes back to the CPU via a transfer buffer and fence.
  It blocks, and is meant for tests and tools.
- **`CommandBuffer`:**
  - `submit()`, or `submitAndWait()` (fence);
  - destroyed without submitting, it is cancelled. When a swapchain image was acquired, SDL
    doesn't allow cancelling, so it's submitted empty.
  - `beginRenderPass(color, depth*)`, `beginCopyPass()` and `beginComputePass(...)` return passes
    that end at scope exit.
  - Compute operations: `beginComputePass`, `bindComputePipeline`, `bindStorageBuffers`,
    `pushComputeUniform`, `dispatch`, `endComputePass`.

## GPU times (#530)
How long the GPU takes for each pass:
```bash
mge inspect --gpu                    # or MGE_GPU_TIMING=1 with any game, also in C, Python, Rust, C#…
```
```
  gpu.frame: 68.652 / 133.053, 1
  gpu.post: 39.798 / 69.559, 1       # The ones below are part of it
  gpu.scene: 21.965 / 34.586, 1
  gpu.post.bloom: 11.691 / 22.196, 1
  gpu.post.ssao: 10.126 / 17.217, 1
  gpu.shadows: 5.151 / 22.023, 1
```
They are lines of the [profiler](../core/README.md), so the performance overlay shows them as well, and
`getModule<GpuModule>()->setTiming(true)` turns them on while playing.
- **The passes of the engine have names:** `shadows`, `scene` (`MeshRenderer`), `post` with its parts, `ui` (`Renderer2D`),
  `environment`. What is in `gpu.frame` and in none of them are uploads and passes without a name.
- **For the game's own passes:** a scope around the pass, not inside of it. The name is a literal.
  ```cpp
  const mge::GpuScope scope(*frame->cmd, "fog");      // "gpu.fog"
  mge::RenderPass pass = frame->cmd->beginRenderPass(target);
  ```
  Work that has to come first while a pass is open goes into a command buffer of its own:
  `frame->cmd->submitBefore(other, "name")`, which is timed as well (#520).
  Scopes nest, and the outer one includes the others. `GpuScope::Kind::Whole` doesn't time the ones inside.
- **SDL GPU has no timestamps,** so the work of each scope is submitted and waited for. The image is the same, but the
  frame rate drops and passes that would overlap don't: compare the passes with each other, and with themselves after a
  change. When it's off a scope costs next to nothing. While it's on, the native command buffer changes at every scope: take
  `cmd->get()` when it's needed instead of keeping it.
- **For exact times, down to each draw,** open the game in a graphics debugger. The scopes are its debug groups (Vulkan needs
  `VK_EXT_debug_utils`, which such tools provide; D3D12 needs `WinPixEventRuntime.dll` next to the game):
  - **RenderDoc** (Linux and Windows): launch the game from it, F12 captures a frame. In the Event Browser, the clock button
    measures the duration of every event and group.
  - **NVIDIA Nsight Graphics** ("GPU Trace") and **AMD Radeon GPU Profiler** (capture with the Radeon Developer Panel): times of
    the frame as it really runs, with the overlaps.
  - **Xcode** (macOS): "Capture GPU Workload" in the debug bar, grouped by encoder.
- What was looked at, and its limits: [`docs/KNOWN_ISSUES.md`](../../../docs/KNOWN_ISSUES.md#gpu-times-530).

## Coordinate conventions
SDL GPU uses the same conventions on every backend, converting for Vulkan internally:
- **NDC:** Y up, Z in [0, 1].
- **Viewport and texture coordinates:** origin at the top‑left.

So use `glm::perspectiveRH_ZO` and the usual `glm::lookAt`. MeshData's counter‑clockwise winding
is then front‑facing, matching the pipeline default.

## Tests and examples
- **`tests/gpu/` → `mge_gpu_tests`** (label `gpu`): clear and read back, mesh upload, move
  semantics, cancelled command buffers, embedded SPIR‑V (magic number, stage, alignment), and a
  triangle with a fragment uniform drawn and read back.
- **Validation in CI.** The tests request the Vulkan validation layers, which print errors to the
  test's output. Every GPU test and GPU smoke test has the CTest property
  `FAIL_REGULAR_EXPRESSION "Validation Error"`, so API misuse, or a resource still alive when the
  device is destroyed, fails the test.
  - `MGE_REQUIRE_VALIDATION=1` (CI) fails if the layers aren't active.
  - `gpu_validation_probe` triggers a real error on purpose and passes only if its VUID appears in
    the output, which proves the mechanism works.
  - Locally, without the layers installed, the probe is skipped.
  - They run **without a window** (SDL `offscreen` video driver, rendering into textures).
  - With no compatible GPU they're skipped with a message. `MGE_REQUIRE_GPU=1`, set in CI, turns
    that into a failure.
  - CI uses Mesa **lavapipe** (software Vulkan). Locally the real GPU is used; to try lavapipe:
    `VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json`.
- **`tests/render/` → `render_tests`:** golden‑image scenes (see `tests/README.md`).
- **`examples/gpu_triangle`:** a rotating triangle (embedded shaders, a vertex uniform) on a
  pulsing background. Its smoke test runs 60 frames offscreen and fails if no frame was presented.

## Colour blindness (#535)

About one man in twelve doesn't see some colours apart. A filter over the whole image, the UI too, for any game:

```cpp
gpu->setColorVision({mge::ColorDeficiency::Deutan});       // An option for the player: moves what can't be told apart
gpu->setColorVision({mge::ColorDeficiency::Deutan, true}); // To check the game: what somebody with it sees
gpu->setColorVision({});                                   // Off, and free
```

`MGE_COLOR_VISION=protan|deutan|tritan|achromat` starts a game with it, or in a snapshot test; with `-correct` at the end it
corrects instead of simulating. `strength` is for those who see a colour weakly, which is most of them. The game draws into a
texture, and one pass from there writes the window. The simulation is that of Machado et al. (2009).

The filter is a help, not the solution: don't tell anything by the colour alone. Give the enemy's bar another shape or place, too,
and check a palette with `applyColorVision` and `contrastRatio` ([`ColorVision.h`](../core/ColorVision.h)).
