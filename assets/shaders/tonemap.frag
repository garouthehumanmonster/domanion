#version 460 core

layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o_color;

layout(binding = TEX_HDR) uniform sampler2D u_hdr;

#ifdef RON_POSTFX
layout(binding = TEX_BLOOM_SRC) uniform sampler2D u_bloom;
layout(std140, binding = BIND_UBO_TONEMAP) uniform TonemapUbo {
    float u_exposure;
    float u_bloom_intensity;
    float u_bloom_threshold;
    float u_bloom_knee;
    float u_dither_strength;
    float u_bloom_radius;
    uint  u_flags;
    uint  u_screen_w;
    uint  u_screen_h;
    float u_inv_screen_w;
    float u_inv_screen_h;
    float u_pad0;
    vec4  u_pad1;
};

// sRGB/Rec.709 (D65) -> AP1 (D60 + RRT_SAT_MAT baked) — COLUMN-MAJOR
const mat3 ACESInputMat = mat3(
    vec3(0.59719, 0.07600, 0.02840),
    vec3(0.35458, 0.90834, 0.13383),
    vec3(0.04823, 0.01566, 0.83777)
);

// AP1 -> sRGB/Rec.709 (D65 + ODT_SAT_MAT baked) — COLUMN-MAJOR
const mat3 ACESOutputMat = mat3(
    vec3( 1.60475, -0.10208, -0.00327),
    vec3(-0.53108,  1.10813, -0.07276),
    vec3(-0.07367, -0.00605,  1.07602)
);

vec3 RRTAndODTFit(vec3 v) {
    vec3 a = v * (v + 0.0245786) - 0.000090537;
    vec3 b = v * (0.983729 * v + 0.4329510) + 0.238081;
    return a / b;
}

vec3 ACESFitted(vec3 color) {
    color = max(color, vec3(0.0));
    color = ACESInputMat * color;
    color = RRTAndODTFit(color);
    color = ACESOutputMat * color;
    return clamp(color, 0.0, 1.0); // MANDATORY: RRTAndODTFit(0) = -0.00038028 -> NaN in pow()
}

vec3 sanitize_hdr(vec3 c) {
    bvec3 bad = bvec3(isnan(c.x) || isinf(c.x), isnan(c.y) || isinf(c.y), isnan(c.z) || isinf(c.z));
    c = mix(c, vec3(0.0), bad);
    return max(c, vec3(0.0));
}

// Interleaved Gradient Noise (Jimenez 2014) -> TPDF dither in [-1/255, +1/255]
float ign(vec2 p) {
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

float fxaa_luma(vec3 c) {
    return dot(c / (vec3(1.0) + c), vec3(0.299, 0.587, 0.114));
}

vec3 sample_hdr_fxaa(vec2 uv, vec2 rcp) {
    vec3 rgbM  = sanitize_hdr(textureLod(u_hdr, uv, 0.0).rgb);
    vec3 rgbNW = sanitize_hdr(textureLod(u_hdr, uv + vec2(-1.0, -1.0) * rcp, 0.0).rgb);
    vec3 rgbNE = sanitize_hdr(textureLod(u_hdr, uv + vec2( 1.0, -1.0) * rcp, 0.0).rgb);
    vec3 rgbSW = sanitize_hdr(textureLod(u_hdr, uv + vec2(-1.0,  1.0) * rcp, 0.0).rgb);
    vec3 rgbSE = sanitize_hdr(textureLod(u_hdr, uv + vec2( 1.0,  1.0) * rcp, 0.0).rgb);

    float lumaM  = fxaa_luma(rgbM);
    float lumaNW = fxaa_luma(rgbNW);
    float lumaNE = fxaa_luma(rgbNE);
    float lumaSW = fxaa_luma(rgbSW);
    float lumaSE = fxaa_luma(rgbSE);

    float lumaMin = min(lumaM, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));
    float lumaMax = max(lumaM, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));
    float range = lumaMax - lumaMin;
    if (range < max(0.0312, lumaMax * 0.125)) {
        return rgbM;
    }

    vec2 dir;
    dir.x = -((lumaNW + lumaNE) - (lumaSW + lumaSE));
    dir.y =  ((lumaNW + lumaSW) - (lumaNE + lumaSE));
    float dirReduce = max((lumaNW + lumaNE + lumaSW + lumaSE) * (0.25 * 0.125), 1.0 / 128.0);
    float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
    dir = clamp(dir * rcpDirMin, vec2(-4.0), vec2(4.0)) * rcp;

    vec3 rgbA = 0.5 * (
        sanitize_hdr(textureLod(u_hdr, uv + dir * (1.0 / 3.0 - 0.5), 0.0).rgb) +
        sanitize_hdr(textureLod(u_hdr, uv + dir * (2.0 / 3.0 - 0.5), 0.0).rgb));
    vec3 rgbB = rgbA * 0.5 + 0.25 * (
        sanitize_hdr(textureLod(u_hdr, uv + dir * -0.5, 0.0).rgb) +
        sanitize_hdr(textureLod(u_hdr, uv + dir *  0.5, 0.0).rgb));

    float lumaB = fxaa_luma(rgbB);
    return (lumaB < lumaMin || lumaB > lumaMax) ? rgbA : rgbB;
}

void main() {
    ivec2 px = ivec2(gl_FragCoord.xy);
    vec2 rcp = vec2(u_inv_screen_w, u_inv_screen_h);
    vec2 uv = (vec2(px) + 0.5) * rcp;
    vec3 c = ((u_flags & 8u) != 0u)
        ? sample_hdr_fxaa(uv, rcp)
        : sanitize_hdr(texelFetch(u_hdr, px, 0).rgb);

    if ((u_flags & 1u) != 0u) {
        vec3 bloom = sanitize_hdr(textureLod(u_bloom, uv, 0.0).rgb);
        c += bloom * u_bloom_intensity;
    }

    c *= u_exposure;

    if ((u_flags & 2u) != 0u) {
        c = ACESFitted(c);
    } else {
        c = clamp(c, 0.0, 1.0);
    }

    if ((u_flags & 16u) != 0u) {
        c = vec3(dot(c, vec3(0.2126, 0.7152, 0.0722)));
    }

    // Exact IEC 61966-2-1 sRGB encode (GL_FRAMEBUFFER_SRGB OFF)
    vec3 srgb;
    srgb.r = (c.r <= 0.0031308) ? (12.92 * c.r) : (1.055 * pow(c.r, 1.0 / 2.4) - 0.055);
    srgb.g = (c.g <= 0.0031308) ? (12.92 * c.g) : (1.055 * pow(c.g, 1.0 / 2.4) - 0.055);
    srgb.b = (c.b <= 0.0031308) ? (12.92 * c.b) : (1.055 * pow(c.b, 1.0 / 2.4) - 0.055);

    if ((u_flags & 4u) != 0u) {
        float n1 = ign(gl_FragCoord.xy);
        float n2 = ign(gl_FragCoord.xy + vec2(17.0, 31.0));
        float tpdf = ((n1 + n2 - 1.0) / 255.0) * u_dither_strength;
        srgb = clamp(srgb + vec3(tpdf), 0.0, 1.0);
    }

    o_color = vec4(srgb, 1.0);
}
#else
layout(location = 0) uniform float u_exposure;

void main() {
    vec3 c = texelFetch(u_hdr, ivec2(gl_FragCoord.xy), 0).rgb;
    c *= u_exposure;

#ifdef TONEMAP_PASSTHROUGH
    c = clamp(c, 0.0, 1.0);
#else
    c = max(c, vec3(0.0));
    c = c / (vec3(1.0) + c);
#endif

    // Exact sRGB encode
    vec3 srgb;
    srgb.r = (c.r <= 0.0031308) ? (12.92 * c.r) : (1.055 * pow(c.r, 1.0 / 2.4) - 0.055);
    srgb.g = (c.g <= 0.0031308) ? (12.92 * c.g) : (1.055 * pow(c.g, 1.0 / 2.4) - 0.055);
    srgb.b = (c.b <= 0.0031308) ? (12.92 * c.b) : (1.055 * pow(c.b, 1.0 / 2.4) - 0.055);

    o_color = vec4(srgb, 1.0);
}
#endif
