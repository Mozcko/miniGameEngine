# 0013. PBR materials: per-draw MeshMaterial, derivative tangent frames, opt-in shading

- Status: Accepted
- Date: 2026-12-18
- Issues: #363 (part of #340)

## Context

glTF models carry metallic-roughness materials (factors, maps, normal, occlusion, emissive, doubleSided), but
`MeshRenderer` only drew base colour × vertex colour with a Lambert sun and a hemisphere ambient. The engine is
procedural-first (ADR 0004): the sandbox, the SDF games and the examples are tuned for the Lambert look, and every
mesh path (static, skinned, instanced, skinned + instanced) shares one vertex format (`GpuVertex`) and one fragment
shader. #363 asked to decide the material model, the vertex format and how procedural meshes set PBR parameters.

## Decision

- **The material is per draw**: `MeshMaterial` (the struct that already carried procedural detail and flash) gains
  `shading` (`Lambert` default, `Pbr`), `metallic`, `roughness`, `emissive`, `normalScale`, `occlusionStrength`,
  `doubleSided` and four optional `const Texture2D*` maps following glTF channels (metallic-roughness G/B,
  occlusion R, tangent-space normal, emissive). A null map means "factor alone": MeshRenderer binds a 1×1 white
  texture. Procedural meshes use `MeshMaterial::pbr(metallic, roughness, emissive)`, no textures needed.
- **Shading is opt-in per draw.** `Shading::Lambert` is the default so existing procedural content renders exactly
  as before; `uploadModel` gives every glTF material `Shading::Pbr`. The normal map, occlusion, emissive and
  doubleSided work in both models.
- **PBR = Cook-Torrance**: GGX distribution, height-correlated Smith visibility, Schlick Fresnel, dielectric F0 0.04,
  for the sun (shadowed) and the local lights. Light colours keep the Lambert convention (a white dielectric lit by
  colour c reflects about c), so one `Lighting` drives both models. Until IBL (#364), ambient is the hemisphere
  (diffuse along the normal, specular along the roughness-bent reflection) weighted by an analytic split-sum
  environment BRDF (Karis), times occlusion.
- **No tangent stream.** Normal maps use a per-pixel cotangent frame built from screen-space derivatives of the world
  position and UV (Schüler). `GpuVertex` and the four vertex shaders stay unchanged, no extra vertex bandwidth, and
  mirrored UVs work. glTF `TANGENT` data stays parsed (`GltfPrimitive::tangents`) for a later MikkTSpace path.
- **doubleSided** selects cull-none pipelines, created lazily per (vertex kind, pass); back faces flip their normal
  (`gl_FrontFacing`).
- Fragment bindings grow to six samplers (albedo, shadow map, 4 maps) and four uniform blocks (adds `Material` at
  set 3 binding 3). The maps use a linear, repeating sampler; the albedo keeps the nearest, clamped sampler.
- Textures are sampled as stored (UNORM), like the albedo today: the engine does not convert sRGB yet.

## Alternatives considered

- **Tangents in `GpuVertex`** (or a second vertex stream like skinning): exact MikkTSpace frames, but a bigger vertex
  for every voxel chunk and four vertex-shader/pipeline variants to change; derivative frames are what many
  forward renderers ship and look correct for typical assets.
- **PBR for everything, metallic 0 / roughness 1 by default**: one code path, but a small specular term would shift
  every procedural golden and snapshot; the opt-in keeps them stable and costs one uniform branch.
- **A material object owned by the renderer** (handles, bind groups): more machinery than a draw-call struct for an
  engine whose draws already carry their texture by pointer.

## Consequences

- glTF models look like other engines' (highlights, metals, normal maps, emissive, double-sided foliage).
- Materials are compared by value when instancing (`batchQueue`), so PBR draws batch like Lambert ones.
- sRGB-correct sampling, IBL (#364) and clear-coat/transmission extensions are follow-ups; the PBR functions in
  `lighting.glsl` (`calculatePbrLighting`, `pbrAmbient`) are where they plug in.
