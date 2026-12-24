#version 450

// The native pipeline's mesh draw (Rogue Galaxy: added; the game's
// docs/NATIVE-PIPELINE.md step 4b). Object space through model x view x
// projection to clip space (the game's projection: GL's -w..w in z), then
// the camera's viewport to the target's pixels. Depth is written reversed,
// 1 at the near plane and 0 at the far, as a float.
//
// Matrices are the game's row vectors, sent as they are: GLSL's column-major
// reading makes `m * v` the game's `v * m`.
// DQ8_BONES: each vertex is moved by its bones first. DQ8_SPHERE: its uvs come
// from its normal (a shine). Either: the color is the draw's.
#if defined(DQ8_BONES) || defined(DQ8_SPHERE)
#define DQ8_MOVED 1
#endif
#ifdef DQ8_BONES
layout(std430, set = 0, binding = 0) readonly buffer Bones { vec4 row[]; } bones;
#endif
layout(set = 1, binding = 0) uniform Draw {
    mat4 clip;     // model x view x projection
    mat4 viewport; // clip to the target's pixels (w kept)
    // The target's width and height in game pixels; z: fog per vertex (a
    // window-space draw); w: how far right and down the draw moves, in game
    // pixels (half a host pixel: native_mesh.frag).
    vec4 target;
    vec4 fog;      // F = clamp(fog.x + fog.w * w, at most fog.y, at least fog.z)
    vec4 depthRow; // reversed depth (w - z) / 2 from the position, made in double, with the program's depthScale
    vec4 depthLimit; // x: the program's depthMax as this depth; y: 1 when it applies
    vec4 bones;      // x: the first row of the draw's palette
    vec4 color;      // of every vertex, with DQ8_MOVED
    vec4 sphere[2];  // u and v from the normal, with DQ8_SPHERE
} draw;

// One surface drawn by several meshes in several pipelines (terrain layers,
// a light laid on a wall) must get bit-identical positions and depth.
invariant gl_Position;

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec4 inColor;
layout(location = 3) in float inFog;
#ifdef DQ8_BONES
layout(location = 4) in uvec4 inBone;
layout(location = 5) in vec4 inWeight;
#endif
#ifdef DQ8_SPHERE
layout(location = 6) in vec3 inNormal;
#endif

layout(location = 0) out vec2 outUv;
// The GS steps colors and fog along the screen; only the uvs (its STQ) follow
// the perspective. On a wide triangle near the camera the difference moves a
// shaded edge of the ground.
layout(location = 1) noperspective out vec4 outColor;
layout(location = 2) noperspective out float outFog;

void main() {
#ifdef DQ8_SPHERE
    vec3 normal = inNormal;
#endif
#ifdef DQ8_BONES
    vec3 position = vec3(0.0);
#ifdef DQ8_SPHERE
    normal = vec3(0.0);
#endif
    for (int b = 0; b < 4; ++b) {
        if (inWeight[b] == 0.0)
            continue;
        uint at = uint(draw.bones.x) + inBone[b];
        vec4 p = vec4(inPosition, 1.0) * inWeight[b];
        position += bones.row[at].xyz * p.x + bones.row[at + 1u].xyz * p.y + bones.row[at + 2u].xyz * p.z +
                    bones.row[at + 3u].xyz * p.w;
#ifdef DQ8_SPHERE
        vec3 n = inNormal * inWeight[b];
        normal += bones.row[at].xyz * n.x + bones.row[at + 1u].xyz * n.y + bones.row[at + 2u].xyz * n.z;
#endif
    }
#else
    vec3 position = inPosition;
#endif
    vec4 clip = draw.clip * vec4(position, 1.0);
    vec4 window = draw.viewport * clip;
#ifdef DQ8_SPHERE
    outUv = vec2(dot(draw.sphere[0].xyz, normal) + 1.0, dot(draw.sphere[1].xyz, normal) + 1.0) * 0.5;
#else
    outUv = inUv;
#endif
#ifdef DQ8_MOVED
    outColor = draw.color;
#else
    outColor = inColor;
#endif
    outFog = draw.target.z != 0.0 ? inFog : clamp(draw.fog.x + draw.fog.w * clip.w, draw.fog.z, draw.fog.y);
    // Window pixels to SDL's normalized coordinates (y up), times w so the
    // GPU's divide gives them back. The program caps its depth per vertex
    // (depthMax); only in front of the eye, where the cap means a depth
    // (behind it the GPU clips).
    float depth = dot(draw.depthRow, vec4(position, 1.0));
    if (draw.depthLimit.y != 0.0 && clip.w > 0.0)
        depth = min(depth, draw.depthLimit.x * clip.w);
    window.xy += draw.target.w * window.w;
    gl_Position = vec4(window.x * 2.0 / draw.target.x - window.w,
                       window.w - window.y * 2.0 / draw.target.y,
                       depth,
                       clip.w);
}
