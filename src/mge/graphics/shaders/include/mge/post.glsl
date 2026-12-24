// Custom post-processing pass (#215): include it from a fragment shader and write outColor from uInput.
//
//     #version 450
//     #extension GL_GOOGLE_include_directive : require
//     #include "mge/post.glsl"
//     void main() { outColor = vec4(1.0 - texture(uInput, inUv).rgb, 1.0); }
//
// Register with PostProcess::addPass(mge::shaders::kMyPassFrag); set params with setPassParams.
//
// HDR passes (#408): addPass(fragment, {PostStage::Hdr, depth}) runs the pass on the linear HDR scene before
// tonemapping (uInput is then linear, scene-sized). With `depth`, define MGE_POST_DEPTH before the include: the
// scene depth is bound as uDepth and mgeLinearDepth(uv) gives the view distance (perspective projections).
layout(location = 0) in vec2 inUv; // (0, 0) = top-left
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D uInput; // Output of the previous pass (display-encoded)
layout(set = 3, binding = 0) uniform PostPassUniforms {
    vec4 resolution; // xy: size in pixels, zw: 1 / size
    vec4 time;       // x: seconds (PostProcess::apply's time), y: near, z: far (from setDepth's projection)
    vec4 params[4];  // Free for the game
} uPost;

#ifdef MGE_POST_DEPTH
layout(set = 2, binding = 1) uniform sampler2D uDepth; // Scene depth (Z in [0, 1])
float mgeLinearDepth(vec2 uv) {
    float d = textureLod(uDepth, uv, 0.0).r;
    float n = uPost.time.y, f = uPost.time.z;
    return n * f / max(f - d * (f - n), 1e-6);
}
#endif
