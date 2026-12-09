# particles

Particles demo (#213), zero assets: a bonfire (additive `particles::fire()`) with smoke (alpha
`particles::smoke()`), sword-hit sparks every second (`particles::sparks()`), and a 2D
explosion in the HUD every two seconds (`drawParticles2D`). 3D particles go through `ParticleRenderer`
(`add` each emitter, then `flush` inside the `MeshRenderer` pass).

Run: `cmake --build --preset dev --target run-particles`. Smoke test: 120 frames offscreen. **Esc** quits.
