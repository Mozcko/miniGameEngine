// 2D pictures and text (#42), and fonts with distances (#533): Font::distanceRange() tells what the texture has.
// Before including it: MGE_TEXT_BINDING, the uniform binding
#ifndef MGE_TEXT_GLSL
#define MGE_TEXT_GLSL

layout(set = 3, binding = MGE_TEXT_BINDING) uniform Text {
    vec4 uText; // TextDistances: range, grow, soft
};

// How much of a pixel this wide (font pixels) is inside of the glyph
float textCoverage(sampler2D font, vec2 uv, float pixel) {
    vec4 t = texture(font, uv);
    // Three distances keep the corners sharp; the true one, in alpha, makes round outlines and shadows
    float value = uText.y + uText.z > 0.0 ? t.a : max(min(t.r, t.g), min(max(t.r, t.g), t.b));
    float distance = (value - 0.5) * uText.x + uText.y;
    // Not wider than what the atlas knows, or the ends of its glyphs would show
    float width = clamp(max(uText.z, 0.5 * pixel), 1e-4, uText.x * 0.5 - uText.y);
    float coverage = clamp(distance / width * 0.5 + 0.5, 0.0, 1.0);
    return uText.z > 0.0 ? smoothstep(0.0, 1.0, coverage) : coverage;
}

// uv below 0 (Batch2D::kNoTexture) = no texture (white), so rectangles don't break the batch of text
vec4 texel2D(sampler2D image, vec2 uv) {
    vec2 dx = dFdx(uv);
    vec2 dy = dFdy(uv);
    if (uv.x < -0.5) return vec4(1.0);
    if (uText.x <= 0.0) return texture(image, uv);
    vec2 size = vec2(textureSize(image, 0));
    float pixel = 0.5 * (length(dx * size) + length(dy * size));
    if (pixel <= 1.0) return vec4(1.0, 1.0, 1.0, textCoverage(image, uv, pixel));
    // Smaller than in the atlas: thin lines fall between its pixels, so look at four places
    float sum = 0.0;
    for (int i = 0; i < 4; ++i) {
        vec2 at = vec2(i & 1, i >> 1) * 0.5 - 0.25;
        sum += textCoverage(image, uv + dx * at.x + dy * at.y, pixel * 0.5);
    }
    return vec4(1.0, 1.0, 1.0, sum * 0.25);
}

#endif
