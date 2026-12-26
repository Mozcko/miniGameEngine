// The lists of local lights per cluster (#520): written by light_clusters.comp, read by lighting.glsl. The
// math of the cells is LightGrid's (<mge/core/LightGrid.h>).
#ifndef MGE_LIGHT_CLUSTERS_GLSL
#define MGE_LIGHT_CLUSTERS_GLSL

#define MGE_LIGHT_GRID uvec3(16u, 9u, 24u) // = kLightGridSize
// Per cluster: how many lights, then their indices, two in each uint
#define MGE_LIGHT_CLUSTER_WORDS 64u
#define MGE_MAX_CLUSTER_LIGHTS 126u // = kMaxLightsPerCluster (LightClusters.h)

struct ClusteredLight {
    vec4 positionRange; // xyz: position, w: range
    vec4 color;         // rgb: color × intensity, w: cos(inner angle)
    vec4 direction;     // xyz: spot direction, w: cos(outer angle), ≤ -1 = point light
    vec4 shadow;        // x: first shadow atlas slot (< 0: unshadowed), y: slots (1 or 6), z: index for the lists
    vec4 viewPosition;  // xyz: in the space of the camera, for the compute shader
    vec4 viewDirection; // xyz: likewise, w: sin(outer angle)
};

#endif // MGE_LIGHT_CLUSTERS_GLSL
