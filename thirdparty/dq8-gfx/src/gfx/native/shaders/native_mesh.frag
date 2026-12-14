#version 450

// The native pipeline's mesh draw (Rogue Galaxy: added): the game's texture
// function, alpha test and fog, in its own units (0x80 is 1.0 for colors
// and alphas). Blending is the pipeline's: its source alpha is As / 0x80, at
// most 1. With dual-source blending (DQ8_DUAL_SOURCE) that is the second
// output and the first one's alpha is the one stored, As / 0xFF; without it
// one alpha is both, and only a target holding a mask, whose draws do not
// blend by it, stores As / 0xFF (alpha.y; m_wholeAlpha).
// DQ8_SOLID is for a draw that loses no pixel (no alpha test that can fail):
// with no discard in it, the depth test runs before the shader. DQ8_READS is
// for a draw whose mode.x is known: 0 nothing read (a clear, a shadow's
// volume), 3 a target (a copy, an effect laid over the scene).
layout(set = 2, binding = 0) uniform sampler2D image;
layout(set = 2, binding = 1) uniform sampler2D palette;
layout(set = 2, binding = 2) uniform sampler2D destination; // the target's copy, for its alpha test
layout(set = 3, binding = 0) uniform Material {
    // x: 0 untextured, 1 RGBA, 2 Index8 through the palette, 3 a target
    //    (its alpha stored as A / 0x80, the blend's factor, or whole)
    // y: the texture function (0 modulate, 1 decal, 2 highlight, 3 highlight2)
    // z: the texel's alpha is used (TCC)
    // w: the palette's entries; of an RGBA picture larger than the game's
    //    texture, its texels to each of the game's, a side (else 0)
    uvec4 mode;
    // x: the alpha test (0 always ... the Compare enum), y: its reference,
    // z: whether a failing pixel is discarded, w: fog on
    uvec4 test;
    // x, y: the size the uvs are normalized to (the game's 2^TW, 2^TH);
    // z, w: the texture's own, which an upload may leave smaller (a larger
    // picture's counts the game's texels too)
    vec4 size;
    // x: a channel shuffle (1: alpha's bits 2-7 from green's), y: filtered
    // (bilinear: by hand for what is fetched below; a texture then reads
    // where the GS samples), z: clamp u, w: clamp v
    vec4 blend;
    vec4 fogColor; // 0-1; w: the scale of a draw read on the game's own pixel grid, 0 of any other
    // x: the texel's alpha replaced by this (0-255) when not negative (a
    // CT24 read); y: then 0 where the texel is black (AEM); z: the
    // destination alpha test, 0 none, 1 drawn where the target's alpha is
    // below 0x80, 2 where at least (read from `destination`); w: 0x80 as
    // that target stores it
    vec4 texa;
    // The GS's CLAMP: x, y the u region (min, max), z, w the v region;
    // wrap.x, .y the modes (0 repeat, 1 clamp, 2 region clamp, 3 region
    // repeat). Of a target read while drawn into: x, y its size in host
    // pixels, z the scale. wrap.z: the step of a blend weighted past 1.0
    // (native_meshes.cpp's Over); .w: its weight's FIX + 1, 0 for As.
    uvec4 region;
    uvec4 wrap;
    // x: what a target's alpha is a fraction of, y: what the one written is
    // (128 or 255), z: the one written gets its top bit (FBA)
    vec4 alpha;
} material;

#ifdef DQ8_READS
#define READS uint(DQ8_READS)
#else
#define READS material.mode.x
#endif

// A 1:1 sprite lands exactly on each texel's edge, where interpolation in
// floats can fall a hair short and read the one before; far below the GS's
// 1/16 of a texel (the GS backend's POINT_SAMPLE_BIAS).
const float kPointBias = 1.0 / 256.0;

int wrapAxis(int a, int size, uint mode, uint lo, uint hi, bool clampOld) {
    if (mode == 2u)
        a = clamp(a, int(lo), int(hi));
    else if (mode == 3u)
        a = (a & int(lo)) | int(hi);
    else
        return clampOld ? clamp(a, 0, size - 1) : int(mod(float(a), float(size)));
    return clamp(a, 0, size - 1);
}

// One texel as the GS addresses it: an index goes through the palette here,
// and TEXA's alpha (CT24, AEM) is the texel's, before any filtering.
int wrapU(int a, ivec2 size) {
    return wrapAxis(a, size.x, material.wrap.x, material.region.x, material.region.y, material.blend.z != 0.0);
}

int wrapV(int a, ivec2 size) {
    return wrapAxis(a, size.y, material.wrap.y, material.region.z, material.region.w, material.blend.w != 0.0);
}

vec4 withTexa(vec4 t) {
    if (material.texa.x >= 0.0)
        t.a = (material.texa.y != 0.0 && floor(t.rgb * 255.0 + 0.5) == vec3(0.0)) ? 0.0 : material.texa.x / 255.0;
    return t;
}

vec4 ofIndex(float r) {
    return withTexa(texelFetch(palette, ivec2(min(int(r * 255.0 + 0.5), int(material.mode.w) - 1), 0), 0));
}

vec4 fetchTexel(ivec2 at) {
    return READS == 2u ? ofIndex(texelFetch(image, at, 0).r) : withTexa(texelFetch(image, at, 0));
}

// The four texels around `p` (in texels, from their middles), weighed.
vec4 fetchFiltered(vec2 p, ivec2 size) {
    vec2 base = floor(p), w = p - base;
    vec4 t00, t10, t01, t11;
    if (READS == 2u && material.wrap.x < 2u && material.wrap.y < 2u) {
        // Four indices in one read, taken at the corner the four texels
        // share, half a texel from any other choice.
        vec4 r = textureGather(image, (base + 1.0) / vec2(size));
        t00 = ofIndex(r.w);
        t10 = ofIndex(r.z);
        t01 = ofIndex(r.x);
        t11 = ofIndex(r.y);
    } else {
        ivec2 a = ivec2(base);
        int x0 = wrapU(a.x, size), x1 = wrapU(a.x + 1, size), y0 = wrapV(a.y, size), y1 = wrapV(a.y + 1, size);
        t00 = fetchTexel(ivec2(x0, y0));
        t10 = fetchTexel(ivec2(x1, y0));
        t01 = fetchTexel(ivec2(x0, y1));
        t11 = fetchTexel(ivec2(x1, y1));
    }
    return mix(mix(t00, t10, w.x), mix(t01, t11, w.x), w.y);
}

// A larger picture's texel on one axis, wrapped: wrapping is of the game's
// texels, so the one `a` lies in is wrapped and its place inside it kept; a
// clamp that moved it leaves it on the edge's outermost one.
int wrapLarger(int a, int scale, int size, uint mode, uint lo, uint hi, bool clampOld) {
    int texel = int(floor((float(a) + 0.5) / float(scale)));
    int wrapped = wrapAxis(texel, size, mode, lo, hi, clampOld);
    int within = a - texel * scale;
    if (mode == 2u || (mode != 3u && clampOld))
        within = texel < wrapped ? 0 : texel > wrapped ? scale - 1 : within;
    return wrapped * scale + within;
}

// A region of a larger picture, filtered across the picture's own texels.
vec4 fetchLarger(vec2 texel, ivec2 size) {
    int scale = int(material.mode.w);
    bool linear = material.blend.y != 0.0;
    vec2 p = linear ? texel * float(scale) - 0.5 : (texel + kPointBias) * float(scale);
    ivec2 base = ivec2(floor(p));
    vec2 w = p - floor(p);
    vec4 t[4];
    for (int i = 0; i < (linear ? 4 : 1); ++i) {
        ivec2 a = base + ivec2(i & 1, i >> 1);
        t[i] = texelFetch(image,
                          ivec2(wrapLarger(a.x, scale, size.x, material.wrap.x, material.region.x, material.region.y,
                                           material.blend.z != 0.0),
                                wrapLarger(a.y, scale, size.y, material.wrap.y, material.region.z, material.region.w,
                                           material.blend.w != 0.0)),
                          0);
    }
    return linear ? mix(mix(t[0], t[1], w.x), mix(t[2], t[3], w.x), w.y) : t[0];
}

// A filtered read of a target whose black texels are transparent (CT24 with
// AEM: a character's layer, laid over the frame): the GS decides that texel
// by texel, before the filter, so an edge fades out. Decided after it, the
// edge is the color mixed with black, drawn solid: a dark outline.
vec4 filterLayer(vec2 texel) {
    ivec2 size = textureSize(image, 0);
    // Most of a layer is empty. (Read inside its edges, as below: past them
    // the sampler may repeat.)
    vec2 edge = 0.5 / vec2(size);
    if (texture(image, clamp(texel / material.size.zw, edge, 1.0 - edge)).rgb == vec3(0.0))
        return vec4(0.0);
    vec2 p = texel * vec2(size) / material.size.zw - 0.5;
    ivec2 base = ivec2(floor(p));
    vec2 w = p - floor(p);
    vec4 t[4];
    for (int i = 0; i < 4; ++i) {
        t[i] = texelFetch(image, clamp(base + ivec2(i & 1, i >> 1), ivec2(0), size - 1), 0);
        t[i].a = floor(t[i].rgb * 255.0 + 0.5) == vec3(0.0) ? 0.0 : material.texa.x / 255.0;
    }
    return mix(mix(t[0], t[1], w.x), mix(t[2], t[3], w.x), w.y);
}

layout(location = 0) in vec2 inUv;
layout(location = 1) noperspective in vec4 inColor;
layout(location = 2) noperspective in float inFog;
#ifdef DQ8_DUAL_SOURCE
layout(location = 0, index = 0) out vec4 outColor;
layout(location = 0, index = 1) out vec4 outFactor;
#else
layout(location = 0) out vec4 outColor;
#endif

bool passes(uint compare, float a, float ref) {
    switch (compare) {
    case 0u: return true;
    case 1u: return false;
    case 2u: return a < ref;
    case 3u: return a <= ref;
    case 4u: return a == ref;
    case 5u: return a >= ref;
    case 6u: return a > ref;
    default: return a != ref;
    }
}

void main() {
    // In the game's texels, where the GS samples this pixel: the host
    // samples at n + 0.5, the GS at its integer coordinates, so the vertex
    // shader moves every draw half a host pixel right and down (the GS
    // backend's kSampleOffset). A filtered copy of a target too: its texels
    // are given half a texel in, so at 1x it reads each one at its middle,
    // where between two it blurred (the shadows, the characters' edges).
    vec2 texel = inUv * material.size.xy;
    // An unfiltered sprite with its texels given in integers (the text, the
    // icons) reads, on every host pixel of a game pixel, the texel the GS
    // reads for that one. Between them lies what the console never shows: a
    // sprite squeezed to one row showed the middle of its digit (a light
    // dash by each item). Taken before any discard, where the derivatives
    // are defined.
    if (READS != 0u && material.fogColor.w > 0.0) {
        // Divided at the pixel's middle, never near a whole number: rounded
        // down at its edge, plane 0 at 3x was a whole pixel off.
        float s = material.fogColor.w;
        vec2 plane = floor(gl_FragCoord.xy) - s * floor(gl_FragCoord.xy / s);
        texel -= dFdx(texel) * plane.x + dFdy(texel) * plane.y;
        // A target near its own size (the map, laid over the screen with a
        // texel and a half to spare): the game pixel whole, each host pixel
        // of it in its place, or a line lost or gained a row of its two.
        if (READS == 3u)
            texel = floor(texel + kPointBias) + (plane + 0.5) / s;
    }
#ifndef DQ8_SOLID
    if (material.texa.z > 0.0) {
        bool high = texelFetch(destination, ivec2(gl_FragCoord.xy), 0).a >= material.texa.w;
        if (high != (material.texa.z > 1.5))
            discard;
    }
#endif
    // The vertex color as the GS takes it: truncated to integers 0-255. The
    // same value at the three corners can come back a hair short of it, and
    // an alpha of 1 (a transporter's beam, which hides what is drawn later
    // behind it) would be 0.
    vec4 f = clamp(floor(inColor + 1.0 / 256.0), 0.0, 255.0);
    vec4 c = f;
    if (READS != 0u) {
        vec4 t;
        // A region (a tile of a sheet) is fetched as the GS addresses it.
        bool region = READS != 3u && (material.wrap.x >= 2u || material.wrap.y >= 2u);
        bool fetched = READS == 2u || region;
        if (fetched) {
            // Fetched by hand: an index is not a color, so filtering comes
            // after the palette, as on the GS.
            ivec2 size = ivec2(material.size.zw);
            if (READS == 1u && material.mode.w > 1u) {
                t = fetchLarger(texel, size);
            } else if (material.blend.y != 0.0) {
                t = fetchFiltered(texel - 0.5, size);
            } else {
                ivec2 a = ivec2(floor(texel + kPointBias));
                t = fetchTexel(ivec2(wrapU(a.x, size), wrapV(a.y, size)));
            }
        } else {
            // The copy of a target read while drawn into can be larger than
            // it, with another's pixels past its edge.
            if (READS == 3u && material.region.z != 0u)
                texel = min(texel, (vec2(material.region.xy) - 0.5) / float(material.region.z));
            bool point = material.blend.y == 0.0;
            fetched = READS == 3u && !point && material.texa.x >= 0.0 && material.texa.y != 0.0;
            t = fetched ? filterLayer(texel)
                        : texture(image, (point ? texel + kPointBias : texel) / material.size.zw);
        }
        bool target = READS == 3u && !fetched;
        t = vec4(floor(t.rgb * 255.0 + 0.5), floor(t.a * (target ? material.alpha.x : 255.0) + 0.5));
        if (material.texa.x >= 0.0 && !fetched)
            t.a = (material.texa.y != 0.0 && t.rgb == vec3(0.0)) ? 0.0 : material.texa.x;
        if (material.blend.x == 1.0)
            t.a = float((uint(t.g) & 0xFCu) | (uint(t.a) & 3u));
        bool tcc = material.mode.z != 0u;
        uint fn = material.mode.y;
        if (fn == 1u) {
            c.rgb = t.rgb;
            c.a = tcc ? t.a : f.a;
        } else {
            c.rgb = floor(f.rgb * t.rgb / 128.0);
            if (fn >= 2u)
                c.rgb += f.a;
            if (fn == 0u)
                c.a = tcc ? floor(f.a * t.a / 128.0) : f.a;
            else if (fn == 2u)
                c.a = tcc ? t.a + f.a : f.a;
            else
                c.a = tcc ? t.a : f.a;
        }
        c = min(c, 255.0);
    }
#ifndef DQ8_SOLID
    if (!passes(material.test.x, c.a, float(material.test.y)) && material.test.z != 0u)
        discard;
#endif
    if (material.test.w != 0u) {
        float k = clamp(floor(inFog), 0.0, 255.0) / 255.0;
        c.rgb = mix(material.fogColor.rgb * 255.0, c.rgb, k);
    }
    // FBA: only what is stored. A weapon is drawn into its layer with alpha
    // 0 and FBA, and the layer is laid over the frame where alpha is set.
    float stored = material.alpha.z != 0.0 && c.a < 128.0 ? c.a + 128.0 : c.a;
    outColor = vec4(c.rgb / 255.0, stored / material.alpha.y);
#ifdef DQ8_DUAL_SOURCE
    outFactor = vec4(min(c.a / 128.0, 1.0));
#endif
    uint step = material.wrap.z;
    if (step != 0u) {
        float weight = (material.wrap.w != 0u ? float(material.wrap.w - 1u) : c.a) / 128.0;
#ifndef DQ8_SOLID
        if (step >= 2u && step <= 4u && (weight > 1.0) != (step > 2u))
            discard;
#endif
        vec3 weighted = outColor.rgb * weight;
        // Cs * As >> 7, as the GS: the game's glow starts here, and what is
        // added to itself twenty times after makes seven of every step.
        if (step == 1u)
            weighted = floor(floor(c.rgb + 1.0 / 512.0) * weight + 1.0 / 512.0) / 255.0;
        if (step == 3u)
            outColor = vec4(max(weighted - 1.0, 0.0), weight - 1.0);
        else if (step != 2u)
            outColor.rgb = min(weighted, 1.0);
    }
}
