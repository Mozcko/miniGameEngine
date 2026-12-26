#version 450
// 2D in the light of Lighting2D (#529): ui.vert plus where the vertex is in the world
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inFrame; // Batch2D: the direction of the texture's u on screen; z: lit
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec2 inUv;

layout(set = 1, binding = 0) uniform Screen {
    mat4 projection;
};
layout(set = 1, binding = 1) uniform View {
    vec4 axes; // Logical pixels to the world: what x and y become
    vec4 origin;
};

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec2 outUv;
layout(location = 2) out vec2 outWorld;
layout(location = 3) flat out vec3 outFrame;

vec2 turn(vec2 v) {
    return axes.xy * v.x + axes.zw * v.y;
}

void main() {
    gl_Position = projection * vec4(inPosition.xy, 0.0, 1.0);
    outColor = inColor;
    outUv = inUv;
    outWorld = origin.xy + turn(inPosition.xy);
    outFrame = vec3(normalize(turn(inFrame.xy)), inFrame.z);
}
