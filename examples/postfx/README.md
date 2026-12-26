# postfx

Post-processing demo (#215), zero assets. Keys: **1** off, **2** modern (bloom, ACES, grading, vignette, FXAA),
**3** PS1 (low-res render scale, 15-bit colour, ordered dithering), **4** PS1 + a custom CRT pass
(`shaders/crt.frag`, written against `mge/post.glsl`), **5** film (modern with temporal antialiasing instead of
FXAA, and motion blur, #523: look at the comet around the fire), **Esc** quit.
`POSTFX_PRESET=off|modern|ps1|crt|film` picks the starting preset (the smoke tests and the snapshot use it).

The scene renders into `PostProcess::sceneTexture()` (RGBA16F): the crystals have vertex colours above 1 and the
fire is additive, so they are over-bright and bloom. The HUD is drawn after `apply()`, straight to the swapchain.
