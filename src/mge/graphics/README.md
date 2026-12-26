# src/mge/graphics/  →  target `mge_graphics`

**The high‑level renderer on SDL3 GPU** (see [`mge_gpu`](../gpu/README.md)): textures and mesh
drawing with a camera, depth and transparency. It depends on `mge_gpu` and `mge_procgen`. Programs
that link it see `MGE_HAS_GRAPHICS`, and `<mge/mge.h>` then includes it. `mge_add_game` links it
by default (`MODULES platform gpu graphics audio`).

| File | Contents |
|------|----------|
| `Texture2D.h/.cpp` | `Texture2D`: RGBA8 texture from a file (stb_image) or from pixels, region updates, tile copies from the original image; KTX2 files (BC7 / ASTC / RGBA8 + mips, `fromKtx2`, #385); generated mip chains (`TextureOptions::mipmaps`, #407) |
| `TextureCache.h/.cpp` | `TextureCache`: decodes and uploads each image file (or embedded image) once and shares it between models; pass it to `uploadModel` |
| `ParticleDraw.h/.cpp` | `drawParticles2D` (Batch2D quads/sprites) and `ParticleRenderer` (3D billboards, alpha/additive pipelines, `particle.vert/.frag`) (#213) |
| `GpuParticles.h/.cpp` | `GpuParticleEmitter`, `GpuParticleRenderer` (#522): particles that live on the GPU, by the hundred thousand, and collide with the scene (below) |
| `MeshRenderer.h/.cpp` | `MeshRenderer`, `RenderStats`: draws `GpuMesh`es with texture × vertex colour, camera, depth, in three passes; `drawSkinned` for `GpuSkinnedMesh` (#201); `setLocalLights` (any number of point/spot lights, #212) |
| `LightClusters.h/.cpp` | `LightClusters` (#520): the local lights of a camera sorted into the clusters of a `LightGrid` by a compute shader (`light_clusters.comp`); used by `MeshRenderer` |
| `DecalSet.h/.cpp` | `DecalSet`, `DecalMaterial` (#524): pictures on the surfaces inside a box, such as bullet holes (below) |
| `Terrain.h/.cpp`, `detail/MaterialLayers.h/.cpp` | `Terrain`, `TerrainLayer`, `TerrainSettings` (#525): draws a `Heightfield` (below) |
| `Water.h` | `WaterMaterial` for `MeshRenderer::drawWater` (#526, below) |
| `VolumetricFog.h/.cpp` | `VolumetricFogSettings` for `MeshRenderer::setVolumetricFog` (#527, below), and the volume on the GPU |
| `ReflectionProbes.h/.cpp`, `detail/EnvironmentFilter.h/.cpp` | `ReflectionProbes` (#526): takes and keeps the pictures of the `ReflectionProbe` components (below) |
| `SceneCopy.h/.cpp` | The image and the depth of the scene so far, for water and reflections; used by `MeshRenderer` (#526) |
| `detail/MeshFragment.h` | How many textures and buffers every shader with the lighting of meshes takes: meshes, terrain, water |
| `InspectRenderer.h/.cpp` | `InspectRenderer`, `InspectLightRig`: draws an inspected prop over the frame (`MeshRenderer::beginOverlay`: colour kept, depth cleared) with key/fill/rim lighting; `screenAnchor` for overlay labels (#414) |
| `DynamicMesh.h/.cpp` | `DynamicMesh`: a mesh that changes every frame (ropes, cloths, trails); keeps its buffers, `update(device, meshData)` before `begin`, `mesh()` to draw (#512) |
| `GpuScene.h/.cpp` | `GpuScene` (#521): meshes that stay on the GPU, which culls them for each camera and writes the draw commands (below) |
| `InstanceBuffer.h/.cpp` | `MeshInstance`, `InstanceBuffer` (per-frame instances, frustum culling), `batchQueue` (RenderQueue → instanced batches) (#214); skinned crowds with `MeshRenderer::drawSkinnedInstanced` (one pose per instance in the `JointPalette`) |
| `RenderTexture.h/.cpp` | `RenderTexture`: a texture to draw into, that meshes and the UI can show (#528) |
| `SceneViews.h/.cpp` | `SceneView`, `SceneFrame`, `SceneViews`: draws a scene from several cameras, with a shadow map for each (#528) |
| `AssetLoaders.h/.cpp` | `registerGraphicsAssetLoaders(assets, device)`: AssetManager loaders for `Texture2D` (`decodeImageFile` on a worker) and `GpuModel` (glTF parse on a worker) (#219) |
| `PostProcess.h/.cpp` | `PostProcess`: HDR scene target + bloom, tonemap (ACES/AgX), grading LUT, vignette, palette quantize/dither, low-res render scale, FXAA, SMAA 1x (#369) or TAA (#523) (`antialiasing`), motion blur (`motionBlur`, #523), SSAO from the scene depth (`setDepth(renderer.depthTexture(), projection)`, #366), depth of field (`dof`, #408) and game passes (`mge/post.glsl`; LDR or HDR stage with optional depth, #408); `PostSettings::modern()/ps1()` (#215) |
| `MotionVectors.h/.cpp` | `MotionVectors`: where each pixel was in the last frame, for TAA and motion blur (#523) |
| `ShadowMap.h/.cpp` | `ShadowMap`, `ShadowPass`: cascaded sun shadow maps (depth array, casters per cascade), sampled by MeshRenderer; `drawSkinnedModels(registry, pass, palette)` for skinned glTF casters (#211); shadowed spot and point lights in an atlas (last layer, `atlasTiles`² tiles): `render(cmd, cascades, casters, lights, camera)` (#365; the single-spot overload of #212 remains) |
| `JointPalette.h/.cpp` | `JointPalette`: joint matrices of all skinned instances of a frame in one storage buffer (`clear`, `add`, `upload` before the render pass) (#201) |
| `DebugDraw.h/.cpp` | `DebugLines` (CPU line builder: line, aabb, sphere, axes, frustum) and `DebugDraw` (+ GPU buffer, `flush(renderer)`) |
| `TtfFont.h/.cpp` | `loadTtfFont(bytes, px)`, `loadTtfFontFile(path, px)`: optional TTF → `mge::Font` with stb_truetype (no SDL_ttf) |
| `Batch2D.h/.cpp` | `Rect2D`, `Draw2DCommand`, `Batch2D`: CPU 2D batch (rects, outlines, lines, images, text, clip stack) |
| `TilemapDraw.h/.cpp` | `drawTilemap` / `drawTilemapLayer` (camera-culled tiles into a Batch2D: animated tiles, flips, parallax, opacity) and `drawSpriteFrame` (a sheet frame at a world point through a `Camera2D`) (#216) |
| `RigDraw.h/.cpp` | `drawRig2D`: a 2D character on a skeleton (`RigPlayer2D`) into a Batch2D, with colours and a normal map (#534) |
| `Renderer2D.h/.cpp` | `GpuFont` (font + atlas texture), `Renderer2D`: the batch on the GPU, pixel‑space UI drawn over the scene |
| `DebugOverlay.h/.cpp` | `DebugOverlay`: FPS, frame‑time graph and named counters, drawn with `Renderer2D` |
| `shaders/ui.vert/.frag` | 2D: orthographic projection in logical pixels; `texture × colour`, white when `uv.x < 0` |
| `shaders/ui_lit.vert/.frag`, `include/mge/lighting2d.glsl` | The same with 2D lights (#529) |
| `Lighting.h` | `Lighting`: sun, hemisphere ambient, linear fog; `Lighting::unlit()` |
| `MorphTargets.h/.cpp` | `GpuMorphTargets` (target deltas in a vertex storage buffer), `uploadMorphTargets`, `MorphDraw::select` (8 largest weights) for `MeshRenderer::drawMorphed`/`drawSkinnedMorphed` (#368) |
| `RenderQueue.h/.cpp` | `MeshPass`, `DrawItem`, `RenderQueue`: per‑frame draw list, sorted by pass and depth; `cull(frustum, occlusion)` drops items outside the view or hidden behind `OcclusionBuffer` occluders (#367) |
| `shaders/debug_lines.vert/.frag` | Line list: `viewProjection * position`, vertex colour |
| `DayNight.h/.cpp` | `DayNight`, `SkySettings`: procedural day/night cycle, sun position and sky/lighting keyframe interpolation (#35) |
| `Sky.h/.cpp` | `SkyRenderer`: procedural sky pass, fullscreen triangle before opaque geometry (#35) |
| `SdfRenderer.h/.cpp` | `SdfRenderer`, `SdfFrame`: SDF raymarching pass, fullscreen triangle with depth test and write, intersecting meshes (#36) |
| `GpuModel.h/.cpp` | `GpuModel`, `uploadModel(device, gltfModel)`, `ModelMeshComponent`, `instantiateModel(world, model)`, `enqueueModelEntities(world, queue)` (#200); a model's primitives share one vertex/index (+ skin) buffer (`GpuMesh::shared`, #448); skinned models: `SkinnedModelComponent`, `AnimationPlayer`, `updateSkinnedModels`/`prepareSkinnedModels`/`drawSkinnedModels` (#201) |
| `shaders/mesh.vert/.frag`, `mesh_cutout.frag` | Embedded GLSL (`mge_add_shaders`): `viewProjection * model * position`; `texture(albedo, uv) * color`, lit and fogged; the cutout variant discards alpha < 0.5 |
| `shaders/include/mge/` | Shared GLSL libraries (`lighting.glsl`, `sdf.glsl`, `raymarch.glsl`, see [`shaders/README.md`](shaders/README.md)) |


and fog (#33), procedural materials (#34) and debug drawing (#38).

## `Texture2D`

```cpp
mge::GpuDevice& device = getModule<mge::GpuModule>()->device();
mge::Texture2D atlas = mge::Texture2D::fromFile(device, "textures/atlas.png");   // relative to asset root
mge::Texture2D noise = mge::Texture2D::fromPixels(device, 64, 64, pixels.data());               // code path
mge::Texture2D wall = mge::Texture2D::fromFile(device, "textures/wall.ktx2");  // KTX2 (BC7/ASTC + mips, #385)
```

Both paths are supported ([ADR 0004](../../../docs/adr/0004-procedural-first-assets-optional.md)).
Pixels are RGBA8 with **row 0 at the top** (image order).

**UV convention** (the engine's, unchanged from the OpenGL renderer):
- UV (0, 0) is the image's **bottom‑left** and v grows upwards. MeshData, the primitives and
  `mge_voxel`'s `TextureAtlas` all use it.
- SDL GPU's texture origin is the top‑left, so `Texture2D` stores the image flipped vertically.
  Callers never see this: the pixel coordinates in this API are image coordinates.

| Member | Notes |
|--------|-------|
| `fromFile(device, path, keepCpuCopy)` | Any format stb_image reads, converted to RGBA. Invalid (`!texture`) on failure, logged |
| `fromPixels(device, w, h, rgba, keepCpuCopy)` | Generated textures |
| `white(device)` | 1×1 white (used for untextured meshes) |
| `updateRegion(device, x, y, w, h, rgba)` | Replace a rectangle (image coordinates). False if out of bounds |
| `copyFromOriginal(device, srcX, srcY, w, h, dstX, dstY)` | Copy a region of the **original** image (needs `keepCpuCopy`) somewhere else, e.g. animated atlas tiles |
| `width()`, `height()`, `gpu()`, `originalPixels()` | |

stb_image is compiled here with `STB_IMAGE_STATIC`, so another copy in the same program (e.g. the
render tests) doesn't clash.

## `MeshRenderer`

```cpp
m_renderer = std::make_unique<mge::MeshRenderer>(device, gpuModule->swapchainFormat());
mge::GpuMesh mesh = device.uploadMesh(mge::primitives::box(glm::vec3(1.0f)));

void onRender() override {
    const mge::GpuFrame* frame = gpuModule->frame();
    if (!frame || !m_renderer->begin(*frame->cmd, frame->swapchain, frame->width, frame->height, sky)) return;
    m_renderer->setCamera(glm::perspectiveRH_ZO(fov, aspect, 0.1f, 500.0f) * view);   // Z in [0, 1]
    m_queue.clear();
    m_queue.add({&mesh, model, &atlas, mge::MeshPass::Opaque, center});
    m_queue.add({&leaves, model, &atlas, mge::MeshPass::Cutout, center});
    m_queue.add({&water, model, &atlas, mge::MeshPass::Transparent, center});
    m_queue.sort(cameraPosition, cameraForward);   // by pass, then by depth
    m_renderer->submit(m_queue);                   // or draw(mesh, model, &tex, pass) yourself, in pass order
    m_renderer->end();
}
```

| Feature | Behaviour |
|---------|-----------|
| **Passes** (#31) | **`Opaque`**: depth test + write, no blending. **`Cutout`**: like opaque, but pixels with alpha < 0.5 are discarded (leaves, plants), so holes need no sorting. **`Transparent`**: alpha blending, depth test **without** write (water, glass). Draw in that order |
| **`RenderQueue`** | `add({mesh, model, texture, pass, center})` skips empty meshes. `sort(cameraPosition, cameraForward)` orders by pass, then opaque/cutout **front‑to‑back** (early depth rejection) and transparent **back‑to‑front** (correct blending), by each item's centre. Intra‑chunk transparent face order is handled per chunk via `sortQuadsBackToFront` + `GpuDevice::updateBuffer` (#180) |
| **Culling** | Back faces culled in every pass, counter‑clockwise = front (MeshData's winding). Double‑sided things, like cross plants, carry both faces as separate quads |
| **Shading** | `base = texture(albedo, uv) * vertexColor`. No texture → 1×1 white, so only the vertex colour shows (colour‑only meshes, AO). Then lighting and fog (below) |
| **Procedural detail** (#34) | `MeshMaterial {detailScale, detailStrength}`, per draw (`draw(…, material)` or `DrawItem::material`). It adds world‑space value noise to the brightness, sampled slightly inside each face so every block has a stable pattern. Meant for **colour‑only** meshes, whose greedy faces would otherwise be large and flat. Default strength 0 = off |
| **PBR** (#363, ADR 0013) | `MeshMaterial::pbr(metallic, roughness, emissive)` or `shading = Shading::Pbr`: Cook-Torrance (GGX, Smith, Schlick) for the sun and local lights, hemisphere ambient with a split-sum BRDF fit, or image-based lighting (below). Default `Shading::Lambert` keeps the procedural look. Maps (glTF channels, nullptr = factor alone): `metallicRoughnessTexture` (G roughness, B metallic), `normalTexture` (tangent space, derivative-based frame, `normalScale`), `occlusionTexture` (R, ambient only, `occlusionStrength`), `emissiveTexture` (× `emissive`); these and `doubleSided` (cull-none pipeline, flipped back-face normals) work with both shading models. glTF models get these from `uploadModel` (`GpuModelPrimitive::material`; `ModelMeshComponent::useModelMaterial = false` opts out) |
| **Image-based lighting** (#364) | `EnvironmentMap env(device, settings)`; `env.bake(cmd, sky)` or per frame `env.update(cmd, dayNight.sky())` (rebakes after `changeThreshold`, `stepsPerUpdate` compute steps per call: 6 sky faces, mips, irradiance, one per specular mip), or `bakeEquirect(cmd, rgb, w, h)` / `loadHdr(cmd, "sky.hdr")`. Record outside any pass, before `renderer.begin`. Then `lighting.environment = &env;` `renderer.setLighting(lighting)`: once `ready()`, diffuse ambient (Lambert and PBR) is the irradiance cubemap and PBR specular is the prefiltered cubemap at mip `roughness × (specularMips − 1)` × the BRDF LUT (split sum). The sun disc and stars are left out of sky bakes (the sun is a direct light). SDFs keep the hemisphere |
| **Flash** | `MeshMaterial::flash` (rgb colour, a amount): the lit colour is mixed toward a solid colour, ignoring lighting and fog. For hit flashes and highlights; static, skinned and instanced draws (instanced batches split by flash). Default a = 0 = off |
| **Lighting** (#33) | `setLighting(Lighting)`. **Default `Lighting::unlit()`**: base as is. Lit: `base × (ambient(n) + sunColor × max(n·toSun, 0))`, where `ambient` mixes `groundAmbient` → `skyAmbient` by the normal's Y. **Fog**: linear from `fogStart` to `fogEnd` (distance to the camera passed in `setCamera(viewProjection, position)`), towards `fogColor`; use the sky/clear colour |
| **Local lights** (#212, #520) | `gatherLocalLights(registry, lights)` → `setLocalLights(lights)`: hundreds of `PointLight`s and `SpotLight`s are fine. The view is cut into 16 × 9 × 24 clusters, a compute shader lists the lights that may reach each one, and a pixel adds up those of its own cluster (up to 126). It runs once for each camera of a frame, just before the first draw after `setCamera`, and costs nothing without lights in view (`stats().localLights`, `gpu.light clusters`). Ranges matter more than the number of lights: where many overlap, each pixel pays for all of them |
| **Sampler** | Nearest filtering, clamp to edge (pixel‑art look, as the GL renderer) |
| **Depth** | Owned by the renderer, `device.depthFormat()` (D32/D24), recreated when the target size changes (window resize) |
| **Uniforms** | Vertex set 1 binding 0 `{viewProjection, model, material}`, pushed per draw. Fragment set 2 binding 0 `albedo`; set 3 binding 0 `Lighting` (all `vec4`, so std140 rules don't matter), pushed when it changes or the command buffer is new; the other bindings of set 2 are in `mesh_shading.glsl`, `reflections.glsl` and `decals.glsl`: 15 textures (the last one is the volumetric fog), then the storage buffers of the local lights, the decals and their clusters |
| **Stats** | `stats()`: draw calls and triangles **per pass** (`RenderStats`, indexed by `MeshPass`), plus totals; `drawCalls()` and `triangles()` are shortcuts |

`begin` also works on any colour target, not only the swapchain; the render tests draw into
offscreen textures this way.

**Cameras.** `MeshRenderer` expects projections with Z in [0, 1]. The core's `Camera` component
produces them: `cameraMatrices(…).viewProjection` (see `src/mge/core/README.md` → Cameras).

## GPU-driven drawing – `<mge/graphics/GpuScene.h>` (#521)
For thousands of meshes per frame, when recording their draws takes the CPU too long. The image is the same.

```cpp
m_scene = std::make_unique<mge::GpuScene>(device);   // Release it before the device
m_renderer->setGpuScene(m_scene.get());              // submit(queue) goes through it from now on
m_shadowMap->setGpuScene(m_scene.get());             // Shadows as well (SceneViews does this for its own)
```

- With a `RenderQueue`, add the same items in the same order each frame: one that didn't change is not sent again. `cull()`
  is not needed. Without a queue, `add`, `setModel` and `remove` keep the objects, and `renderer.submit(*m_scene)` draws them.
- It takes opaque and cutout meshes. Transparent ones and those with morph targets are drawn as before.
- What is behind large objects is left out. Their depth is drawn first, in the same frame, so nothing appears late.
  `occluderSize` says how large, `occlusion = false` turns it off.
- One draw call for all objects with the same buffers, textures, samplers, pass and `doubleSided`; colours, roughness and the
  like are in a table and don't split it. Meshes share buffers when they come from `uploadMeshesPacked` (glTF models do).
- Where two opaque surfaces are exactly in the same place, another one may win than on the CPU: the order is by batch.
- `stats().gpuObjects` counts the objects tested. Only the GPU knows how many of them it drew: `readDrawn()` waits for that.
- 10,000 meshes, 1% of them moving: about 80 ns of CPU time each with their queue, instead of 410 (`mge_bench --filter
  "render queue"`).

Per camera: `scene_cull.comp` tests the objects, `scene_count.comp`, `scene_list.comp` and `scene_commands.comp` turn the
result into a list without gaps and the indirect draws, always in the same order. For occlusion that runs twice: first for the
large objects, whose depth becomes a pyramid (`scene_depth.comp`, `scene_pyramid.comp`), then for all. `mesh_scene.vert` reads
the object and its material. GPU times: `gpu.culling`.

## Particles on the GPU – `<mge/graphics/GpuParticles.h>` (#522)
For snow, rain, embers or dust by the hundred thousand. `ParticleEmitter` (CPU) stays the better choice for small effects, and
for particles that the game has to know about.

```cpp
mge::ParticleEmitterDesc desc = …;        // The same as for ParticleEmitter; desc.capacity = 120000
m_snow = mge::GpuParticleEmitter(device, desc);      // Release it before the device
m_snow.collision.enabled = true;                     // With what the camera sees
m_gpuParticles = std::make_unique<mge::GpuParticleRenderer>(device, colorFormat);

m_snow.update(dt, position);                                             // Also burst, play, stop, setDesc
m_gpuParticles->simulate(*frame->cmd, m_snow, &m_renderer->sceneDepth()); // Before begin()
m_renderer->begin(…);  /* opaque */  m_gpuParticles->draw(*m_renderer, m_snow, camera);
```

- It looks the same as on the CPU, but the particles fly other ways: each draws its random numbers from its own number.
- `capacity` ≥ rate × longest life never drops one. The CPU only knows how many there can be (`aliveAtMost`); `read` waits for
  the GPU and returns them all, for tests and tools.
- Particles with alpha are sorted by distance for each camera. Additive ones don't need it.
- `ParticleCollision` works with the depth buffer of the last frame, of its first camera to the window: `bounce`, `friction`,
  `dies`. The whole way of a step is tested, so fast drops don't tunnel. What the camera doesn't see isn't there: behind or
  outside of the image particles fall on through the ground. Transparent things don't stop them either.
- Nor are they lit or fogged, like those on the CPU.

A ring buffer holds them, so a step needs no list of free places: `particles_simulate.comp` starts and moves them,
`particles_sort.comp` is a bitonic sort, and `particles_gpu.vert` makes the billboards without vertex buffers. GPU times:
`gpu.particles`, `gpu.particle order`. Example: `examples/blizzard`.

## Decals – `<mge/graphics/DecalSet.h>` (#524)

```cpp
DecalSet decals(device);
decals.setMaterial("hole", {&albedo, &normal});       // The alpha of the albedo cuts out all of it

Decal hole;
hole.material = "hole";
hole.size = {0.1f, 0.1f, 0.1f};                       // Width, height, depth of the box
placeDecal(registry, hole, hit.point, hit.normal);    // An entity with a Transform

// Each frame, before renderer.begin()
decals.update(registry);
renderer.setDecals(&decals);
```

- **On what:** every mesh that is inside the box, however `MeshRenderer` draws it: one by one, in batches, by a `GpuScene`,
  skinned or morphed. With `MeshMaterial::receivesDecals = false` a mesh stays clean, e.g. a character who walks over a blood
  stain. On a transparent mesh the picture is as transparent as the mesh, and SDFs don't get any.
- **On things that move:** give the entity of the decal a `Parent`. On a skinned character a decal follows the entity, not
  the skin.
- **Material:** colour, normal and roughness or metallic, each optional. `albedoStrength = 0` leaves the colour as it is,
  e.g. for a crack or a puddle; `emissive` makes it shine. Roughness and metallic matter for `Shading::Pbr`.
- **Edges:** `maxAngle` cuts it off where the surface turns away, so that a hole near a corner doesn't smear over the next wall.
- **Over each other:** by `order`, then the newer one on top.
- **Lifetime:** `lifetime` and `fade`, with `addDecalSystem(world)`.
- **How:** all materials are packed into two texture arrays (`DecalSettings::textureSize` each), and the compute shader of the
  lights also lists the decals of each cluster (`LightClusters`). A pixel only looks at those of its cluster: up to 126, and
  65536 in total. Without decals nothing of this runs.

The example is `examples/target_range`.

## Terrain – `<mge/graphics/Terrain.h>` (#525)

```cpp
Terrain terrain(device);
terrain.setHeightfield(field);               // std::shared_ptr<Heightfield>, mge_procgen
terrain.setSplatMap(splat);                  // std::shared_ptr<SplatMap>: where each of the 8 layers is
terrain.setLayer(0, {&grass, &grassNormal}); // The textures are copied
TerrainLayer cliff{&rock, &rockNormal};
cliff.triplanar = true;                      // Not stretched on what is steep
terrain.setLayer(1, cliff);

// Each frame
terrain.update(&jobs());                     // Before renderer.begin(): uploads what was edited since the last time
pass.draw(terrain, cameraPosition);          // In ShadowMap::render
renderer.setCamera(viewProjection, cameraPosition); // The position decides about the detail
renderer.draw(terrain);
```

- **Detail:** the ground is cut into patches of 16 × 16 squares, each twice as large as the next finer one, and the vertex shader
  moves the vertices of a patch onto the coarser grid before it changes, so there are neither cracks nor jumps
  (`TerrainLod`, CDLOD). `TerrainSettings::detail` samples around the camera are all drawn. Patches outside the view are skipped.
- **Edits:** only the rectangle that changed is uploaded, for heights and layers.
- **Layers:** colour, normal, roughness and metallic of each are packed into texture arrays of `textureSize`. A pixel reads only those
  that are there. Plain colours work without any texture; `variation` hides that a picture repeats.
- **Lighting:** the same as meshes: `Shading::Lambert` or `Pbr`, shadows, local lights, decals, fog, SSAO, TAA. With several
  views each one chooses its own detail.
- **Size:** 2049 × 2049 samples take 16 MB for the heights and normals each, and 32 MB for the layers with a texel per
  sample: `SplatMap::over(field, 2)` needs a quarter.

The example is `examples/highlands`.

## Water and reflections (#526)

```cpp
WaterMaterial sea;
sea.waves.height = 0.5f;
renderer.drawWater(grid, model, sea, time);         // After everything opaque, before what is blended
boat.y = level + waterHeight(sea.waves, {x, z}, time); // <mge/core/Water.h>

ScreenReflectionSettings screen;
screen.enabled = true;
renderer.setScreenReflections(screen);

ReflectionProbe hall;                               // Component, <mge/core/ReflectionProbe.h>
hall.size = {20.0f, 8.0f, 30.0f};                   // Ends at the walls
registry.add<ReflectionProbe>(entity, hall);
probes.update(renderer, sceneFrame, registry, draw, castShadows); // Each frame, before SceneViews::render
renderer.setReflectionProbes(&probes);
```

What a smooth surface mirrors comes from the first of these that knows it: the image (screen-space reflections), the smallest
probe around it, the larger ones, the `EnvironmentMap`, and the hemisphere light.

- **Water** reads the image and the depth of the scene drawn so far, which are copied once per camera. So the target has to be one
  that shaders can read (`PostProcess::beginScene`, a `RenderTexture`); right on the window it is only blended over what is
  there. Its mesh is flat; the waves need a vertex every metre or so, the ripples none.
- **Probes** see everything the `draw` callback draws for their `SceneView::layers`, six times, once: another picture is
  taken only when the probe moves, its `revision` changes or after `invalidate()`, and at most `perFrame` in a frame. Leave out
  what moves. `boxProjection` places the picture on the sides of the box, so that a floor mirrors the walls where they are.
  `diffuse` also takes the ambient light from it, for rooms that the sky doesn't reach.
- **Screen-space reflections** are for `Shading::Pbr` below `maxRoughness`, terrain and water. They look into the frame before
  (water: into this one), so there are none in the first frame, nor of what is out of view or hidden. The image fades out at its borders.
- **Cost:** with probes and screen reflections off the shaders skip them. The rays cost the most: fewer `steps`, a lower
  `maxRoughness`.

The example is `examples/lagoon_hall`.

## Volumetric fog (#527)

```cpp
VolumetricFogSettings fog;
fog.enabled = true;
fog.density = 0.04f;        // Of the light, lost in each metre
fog.heightFalloff = 0.3f;   // Thinner above baseHeight
fog.noise = 0.6f;           // Banks, which `wind` moves
renderer.setVolumetricFog(fog, time().elapsed()); // Before the draws of the frame
```

The view up to `distance` is divided into `cells`. A compute shader (`fog_scatter.comp`) asks in each one how much light of the
sun, with its shadow cascades, of the local lights around it and of the ambient reaches it; a second one (`fog_integrate.comp`)
adds them up from the camera on. The shaders of meshes, terrain, water, particles, `SdfRenderer` and `SkyRenderer` read the sum
at their own depth (`mge/fog.glsl`), so what is blended has the right fog too.

- It is made at the first draw after `setCamera`, once per camera, with the lighting, the lights and the shadows of then. The
  pass that is open is paused for it, and its image is kept.
- **Shafts** need something that casts a shadow: `ShadowMap` for the sun, `castsShadow` for the local lights. A higher
  `anisotropy` shows them best when looking towards the light.
- What is farther away than `distance`, the sky included, gets the fog up to there. For a horizon that disappears add the fog of
  `Lighting`, which is mixed in first.
- The ambient light in the fog is the hemisphere of `Lighting`, also with an `EnvironmentMap`.
- **Cost:** that of the cells, not of the resolution: 160 × 90 × 64 with 2 samples by default. Half as many across and up is
  enough for even fog; thin shafts need more `samples`. Off, the shaders skip it.
- `Renderer2D`, `DebugDraw` lines have none, nor do hit flashes (`MeshMaterial::flash`).

The example is `examples/misty_chapel`.

## Several cameras – `<mge/graphics/SceneViews.h>` (#528)

Split screen, minimaps, mirrors and security cameras: the same scene from several cameras. `SceneViews` does the
order, the passes, the viewports and the shadows; the game says once how to draw the scene.

```cpp
m_views = std::make_unique<mge::SceneViews>(device);
m_views->shadows.enabled = true;
m_map = mge::RenderTexture(device, 256, 256);

// Each frame
std::vector<mge::SceneView> views;
mge::SceneView map;
map.texture = &m_map;                                                        // Not the window
map.camera = *mge::viewCamera(registry, m_mapCamera, map.size(window));      // An orthographic Camera
views.push_back(map);
for (int i = 0; i < 2; i++) {
    mge::SceneView player;
    player.rect = mge::splitScreen(2, i);
    player.camera = *mge::viewCamera(registry, m_cameras[i], player.size(window));
    views.push_back(player);
}
m_views->render(*m_renderer, scene, views,                                   // scene: SceneFrame
    [&](mge::MeshRenderer& r, const mge::SceneView& view) { … r.draw(…); },
    [&](mge::ShadowPass& pass, const mge::SceneView& view) { … pass.draw(…); });
m_ui->image(&m_map.texture(), {10, 10}, {128, 128});
```

- **Order:** views with a texture first, as they are listed; then those of the window, in one pass. So what is drawn later
  can show a texture of the same frame. A view that shows its own texture gets the image of the last frame.
- **`layers`** is for the game: skip what a view shouldn't show (`view.layers & …`).
- **Mirrors:** `mirrorCamera(eye, {center, right, up})` gives the camera, with the near plane on the glass, so that what is
  behind the mirror isn't in its image. Set `mirrored`, and draw the texture on a rectangle of that size. Each view needs its
  own mirror texture, because each one sees something else in it.
- **`RenderTexture`** alone: `renderer.begin(cmd, texture, clearColor)` … `end()`, then `texture.finish(cmd)`. It takes the
  colour format of the renderer; `texture()` keeps its address.
- **Cost:** everything is drawn again for each view. `stats()` counts them all. The views of one pass need a shadow map each.

The example [`split_screen`](../../../examples/split_screen/SplitScreenApp.cpp) has all of them.

## Temporal antialiasing and motion blur – `PostProcess` (#523)

```cpp
PostSettings settings = PostSettings::modern();
settings.antialiasing = Antialiasing::Taa;
settings.motionBlur = 0.5f; // The shutter is open half of the frame, as in films
post.setSettings(settings);

// Each frame
SDL_GPUTexture* scene = post.beginScene(frame->width, frame->height);
const CameraMatrices camera = post.setCamera(viewCamera(view, projection)); // Draw everything with this one
renderer.setMotion(post.motion());
renderer.begin(*frame->cmd, scene, post.sceneWidth(), post.sceneHeight());
renderer.setCamera(camera.viewProjection, eye);
// …
renderer.end();
post.setDepth(renderer.depthTexture(), projection);
post.apply(*frame->cmd, frame->swapchain, time);
```

With `SceneViews`, set `SceneFrame::post` instead: it makes the calls between `beginScene` and `apply`. The calls do nothing
while neither effect is on, so they can stay in the frame.

- **How:** TAA draws each frame a fraction of a pixel aside and mixes it with the average of the last ones
  (`taaBlend`: the share of the new frame). Each pixel looks for its colour where it was in the last frame. What the
  pixels around it don't show now is not kept, so nothing leaves a trail.
- **What moves:** the camera, and opaque and cutout meshes whose model, joints or morph weights changed, whether they are
  drawn alone, by a `RenderQueue` or by a `GpuScene`. A mesh is found again by `DrawItem::object` (`enqueueModelEntities`
  sets it), else by its place in the queue, else by how many times it was drawn before in the frame. Set `object` if what
  you draw comes and goes.
- **What doesn't:** instanced meshes and crowds (`InstanceBuffer`) count as resting, and particles and blended meshes move
  with what is behind them.
- **Cuts:** call `post.resetHistory()` when the camera jumps to another place. If it turns more than 30° in a frame, that
  happens by itself.
- **One camera:** with split screen, or without `setCamera` or a depth, TAA is FXAA and there is no motion blur.
- **`MGE_DETERMINISTIC=1`** turns the jitter off (`setJitter`): a still image is then the same as without antialiasing, and
  snapshots don't depend on the number of the frame.
- **Cost:** an image of motions, two of history, and the meshes that moved drawn once more.

The example [`postfx`](../../../examples/postfx/README.md) has both (key 5).

## Debug draw – `<mge/graphics/DebugDraw.h>` (#38)

```cpp
m_debug = std::make_unique<mge::DebugDraw>(device);
// every frame, between renderer.begin and end (after submit):
m_debug->clear();
m_debug->aabb(chunkBounds, {0.3f, 1, 0.4f, 0.5f});
m_debug->frustum(frozenViewProjection, {1, 0.5f, 0.1f, 1});
m_debug->axes(origin, 2.0f);
m_debug->flush(*m_renderer);
```

- **`DebugLines`** builds the vertices on the CPU (testable without a GPU) as pairs of
  `GpuVertex` (position + colour):
  - `line`;
  - `aabb`: 12 edges, nothing for an empty box;
  - `sphere`: 3 circles;
  - `axes`: X red, Y green, Z blue;
  - `frustum(viewProjection)`: 12 edges from the inverse matrix, for Z in [0, 1].
- **`DebugDraw::flush`** uploads to a buffer that grows as needed, with `uploadToBuffer(…, cycle =
  true)` so the previous frame's data isn't overwritten while in use, then calls
  `MeshRenderer::drawLines`.
- **The line pipeline** is a line list, depth‑tested but not depth‑writing, with no culling and
  alpha blending. Lines are hidden by the scene, and later mesh draws are unaffected.

## 2D UI – `<mge/graphics/Renderer2D.h>` (#42)
An immediate‑mode 2D batch in **logical pixels**: origin top‑left, y down.

```cpp
mge::Renderer2D ui(device, gpu.swapchainFormat());      // once; release in onShutdown
// each frame, after the 3D pass:
ui.begin(frame->width, frame->height, std::round(frame->displayScale));
ui.rect({8, 8}, {200, 40}, {0, 0, 0, 0.6f});
ui.text({12, 12}, "FPS: 60", {1, 0.9f, 0.3f, 1}, 2.0f); // built-in 8x8 font, integer scale = crisp
ui.flush(*frame->cmd, frame->swapchain);                 // draws on top, then clears the batch
```

- **`Batch2D`** (CPU, testable without a GPU) collects the vertices and draw commands:
  - shapes: `rect`, `rectOutline` (inside the rect), `line` (a quad of any thickness), `polygon` (convex, filled)
    and `circle` (#510);
  - `image(texture, pos, size, uvMin, uvMax, tint, nearest)`;
  - `sprite(texture, SpriteDraw{position, size, pivot, rotation, scale, flipX, flipY, uvMin, uvMax, tint, nearest})` (#233):
    rotated/scaled/flipped quads around a pivot; batches with `image()` and is clipped exactly (GPU scissor);
  - sort layers (#216): `setLayer(n)` tags what comes next (default 0); `sortLayers()` (called by
    `Renderer2D::flush`) draws lower layers first and keeps the submission order inside a layer, re-merging
    draw commands; free when everything is on one layer or already in order;
  - `text(font, atlasTexture, pos, string, colour, scale)` returns the size it took; `\n` starts a
    new line;
  - `pushClip/popClip` nest by intersection, and anything fully clipped adds no vertices.
- **Batching:** every quad is 6 vertices in one buffer. A new draw command starts only when the
  texture, filter or clip changes. Untextured quads carry `uv = kNoTexture` and the shader uses
  white for them, so they never break a batch: rects and text of one font share a single draw call.
- **`Renderer2D`** (the batch plus the GPU):
  - one pipeline: alpha blend, no depth, no culling; nearest and linear samplers;
  - the built‑in font is uploaded once; `text(pos, …)` uses it, and `text(gpuFont, pos, …)` uses a
    `GpuFont::create(device, loadTtfFont(…))`;
  - `flush` uploads the vertices once (a cycled buffer, like `DebugDraw`) and draws each command with
    its scissor in physical pixels. `drawCalls()` and `vertexCount()` report the last flush.
- **DPI:** `begin(width, height, scale)` takes the physical size; the UI works in `size()` = physical
  / scale. Round the display scale for the pixel font to keep it crisp.

## Lights in 2D (#529)

```cpp
m_lighting.clear();                                       // mge::Lighting2D, of mge_core
m_lighting.ambient = {0.1f, 0.12f, 0.2f};
m_lighting.gather(world().registry());                    // Entities with Light2D or Occluder2D and a Transform
m_lighting.add(torch, position);                          // Or without entities
m_lighting.addTiles(first, last, tileSize, [&](const glm::ivec2& t) { return isSolid(t); });

ui.begin(frame->width, frame->height, scale);
ui.setLighting(m_lighting, camera, &jobs());              // The Camera2D of the draws below, for this frame
drawTilemap(ui, map, textures, camera, {.normalMaps = &normals}); // One per tileset, like textures
ui.sprite(&hero, {.position = …, .normalMap = &heroNormals});
ui.setLit(false);                                         // The HUD
ui.text(…);
ui.flush(cmd, target);
```

- **Normal maps** have x to the right of the texture and y to its top, and turn with the sprite. `texgen::normalMap(image,
  strength, tileSize)` (mge_procgen) makes one of a picture whose bright parts stand out. Without one a sprite is flat.
- A light is `height` over the picture: with a low one bumps are seen best. At `height` 0 the direction doesn't count.
- **Shadows** are made on the CPU, one row of directions per light (`shadowResolution`), of the `Occluder2D` shapes and of the
  outline of the solid tiles. Light gets `depth` units into what stops it, so walls are seen; `softness` blurs the edges.
- A game of tiles gives `addTiles` a few more than what is on screen: a wall out of view can stop a light that is out of view.
- **Cost:** any number of lights. The view has 16 × 9 cells, and a pixel only looks at the lights of its own. Without
  `setLighting` everything is drawn as before, with the same shaders.
- Light isn't clamped: several lamps together go over 1 and saturate in an 8-bit target; with `PostProcess` they glow.

The night of `examples/platformer2d` (**L**, or `PLATFORMER_NIGHT=1`) has all of it.

## Performance overlay – `<mge/graphics/DebugOverlay.h>` (#43)
A panel with FPS, average and worst frame time, a frame‑time graph and the game's own counters. It
knows nothing about the game.

```cpp
mge::DebugOverlay overlay;                                    // F1 → overlay.toggle()
overlay.addFrame(time().unscaledDelta() * 1000.0f, frame->acquireMs);   // every frame
overlay.setCounter("chunks", std::to_string(loaded));         // "name: value" lines, kept in order
overlay.draw(ui);                                             // between ui.begin and ui.flush
```

- **History:** the last `kHistory` = 240 frames. `fps()` covers about the last 0.5 s; `averageMs`,
  `maxMs` and `averageWaitMs` cover the whole history.
- **Graph:** one bar per frame, newest on the right; green up to 16.7 ms, yellow up to 33.3 ms,
  red above. White guides mark 60 and 30 FPS, and bars are clipped at 50 ms.
- **CPU vs GPU:** the second line shows **CPU** (frame minus wait) and **wait** (`GpuFrame::acquireMs`,
  time blocked acquiring the swapchain image: vsync or a busy GPU). With `MGE_GPU_TIMING=1` the profiler
  table also has a `gpu.` line for each pass ([GPU times](../gpu/README.md#gpu-times-530)).
- **Counters:** `setCounter(name, value)` adds or updates a line; an empty name prints only the
  value (hints). `removeCounter(name)`.
- **Cost:** everything is one draw call. `build(batch, font, texture, pos, scale)` is the
  CPU‑testable part. In the sandbox it costs about 0.09 ms per frame in Release, including the
  upload.

## TTF fonts – `<mge/graphics/TtfFont.h>` (#41)
The default font is `Font::builtin()` (`mge_procgen`), which needs no file. To use a TrueType font
instead, `loadTtfFontFile("fonts/x.ttf", 18.0f)` (a relative path goes through `mge::assetPath`) or
`loadTtfFont(bytes, 18.0f)` bakes ASCII 32..126 with stb_truetype into the smallest power‑of‑two
atlas that fits (up to 2048 px). The result is a regular `mge::Font`: white plus coverage alpha,
proportional advances, glyph offsets from the top of the line, sampled with filtering. On failure
it logs an error and returns an invalid font.

It is made for one size. For titles, zooming, or outlines and shadows use a font of `mge font`, which is sharp at any size
([`FontAtlas.h`](../procgen/README.md#sharp-at-any-size-533), #533): `Batch2D::text` draws both, and the shader part is
`mge/text.glsl`. Each command of the batch carries `TextDistances`; the shadow goes first, then the outline, then the letters, all
in one buffer. Text of other fonts takes `TextEffects`, too, as copies around it and without softness.

## SDF raymarching – `<mge/graphics/SdfRenderer.h>` (#36)

Renders signed distance field procedural shapes inside `MeshRenderer`'s render pass after opaque geometry and before transparent geometry.

```cpp
mge::SdfRenderer sdf(device, colorFormat, depthFormat, shaders::kMySdfFrag);

// Inside onRender:
m_renderer->begin(...);
m_renderer->draw(groundMesh, ...); // Opaque
m_renderer->draw(boxMesh, ...);    // Opaque

mge::SdfFrame frame;
frame.viewProjection = viewProj;
frame.inverseViewProjection = invViewProj;
frame.cameraPosition = cameraPosition;
frame.time = time;
sdf.draw(*m_renderer, frame, lighting);

// Transparent meshes (water, etc.) drawn after
m_renderer->end();
```

- **Pipeline:** Fullscreen triangle (reusing `sky.vert`), depth test `LESS`, depth write `true`, no blending.
- **Shader:** Game shaders define `map(vec3 p)` and `material(vec3 p)` and include `mge/sdf_pass.glsl`.
- **Depth & Shading:** `sdf_pass.glsl` reconstructs the camera ray from `inverseViewProjection`, raymarches, discards on miss, shades with `lighting.glsl` + `calcAO`, and outputs `gl_FragDepth` in clip space `[0, 1]` so SDF objects and rasterized geometry occlude and intersect each other seamlessly.

## Tests
`tests/render/test_graphics.cpp` (label `gpu`):
- **2D batch** (`tests/render/test_text.cpp`, CPU):
  - quads per primitive in pixels;
  - text: one quad per visible glyph, the requested colour, and upright UVs;
  - 1 000 rects + 50 text lines in one command; new commands on texture, filter and clip changes;
  - nested clip intersection.
- **2D golden `ui_batch`:** panel, outline, 1×/2× text, line, swatches and a clipped strip in 2 draw
  calls. A DPI test checks that scale 2 doubles the size in physical pixels from the same origin.
- **Old HUD bugs stay fixed (#44):** a 2× 'F' at (0, 0) matches the font bits pixel by pixel, so
  the text is in pixel space, upright and in the requested colour. A line drawn right‑to‑left (the
  opposite winding) is visible too.
- **Overlay:**
  - FPS window, average/max/wait, ring buffer, counter order and updates (CPU);
  - one quad per graph bar, all in one draw call;
  - golden `debug_overlay`, with fixed frame times and spikes in yellow and red.
- **TTF fonts** (`tests/render/test_text.cpp`, no GPU): a system TTF bakes with coherent metrics
  (skipped if none is found; `MGE_TEST_TTF=path` picks one; CI installs `fonts-dejavu-core`), and
  invalid or missing files give an invalid font.
- **Texture orientation:** a 2×2 image drawn full‑screen has its top‑left pixel at the top‑left.
- **Regions:** `updateRegion` and `copyFromOriginal` land where expected; out‑of‑bounds updates
  are rejected.
- **Missing file:** loading a file that doesn't exist gives an invalid texture.
- **Sandbox scene golden:** `SandboxTerrain` + the PNG atlas + `MeshRenderer` through the queue.
  Intel and lavapipe differ on about 0.3 % of pixels.
- **`RenderQueue` order** (CPU): passes, front‑to‑back and back‑to‑front, empty meshes skipped.
- **Lit colour‑only voxels golden:** greedy + AO hills with sun, ambient and fog. The shape is
  readable without textures; `Lighting::unlit()` keeps the older goldens identical.
- **Procedural sandbox golden:** the same sandbox scene drawn with `sandbox::buildProceduralAtlas()`,
  so no image is loaded. The test also writes `render_output/procedural_atlas.png` for review.
- **Colour detail golden:** greedy colour‑only steps with `MeshMaterial` detail and lighting.
- **Debug lines:** CPU counts per shape and frustum corners; a golden of a box, sphere and axes
  around a cube (lines hidden by depth; Intel vs lavapipe ≈ 0.5 % different).
- **Cutout scene golden:** leaves in front of water, a rose and a flower over grass, added to the
  queue in reverse order on purpose.
