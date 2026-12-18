#version 300 es
// SPDX-License-Identifier: GPL-3.0-or-later
// Adapted from intel-dv-linux mpv_dvbridge_dv.h transport packing.
precision highp float;
precision highp int;
uniform highp sampler2D pq_input;
uniform uvec4 metadata_words[128];
uniform uint packet_count;
uniform uint flip_y;
// pq_input is Kodi's GUI framebuffer (sRGB BT.709, bottom-up rows), drawn over black with its
// white at graphics_peak (fraction of 10000 cd/m2), as the GUI composite does over video.
uniform float graphics_peak;
// Menu look: saturation (1 = as authored), gamma (0 sRGB, 1 2.2, 2 2.4), wide colour (the GUI's
// BT.709 values shown on BT.2020 primaries, like a TV's vivid colour mode).
uniform float graphics_saturation;
uniform uint graphics_gamma;
uniform uint graphics_wide;
out vec4 color;

// IPT-PQ-c2, as Dolby Vision hardware sends in TV-led mode. The matrices are the exact inverses of
// the ones signalled in the DM metadata (dvbridge_metadata.h), so the TV decodes what we encode.
const mat3 DV_LMS_FROM_RGB = mat3(0.426426931, 0.164319977, 0.012036295, 0.529623456, 0.739572962, 0.050566765, 0.043891015, 0.096105842, 0.937395721);
const mat3 DV_IPT_FROM_LMS = mat3(0.400030779, 4.455344041, 0.805668000, 0.399792671, -4.851464142, 0.357179480, 0.199932469, 0.396120100, -1.162847480);
vec3 dv_pq_eotf(vec3 e) {
    vec3 p = pow(clamp(e, 0.0, 1.0), vec3(1.0 / 78.84375));
    return pow(max(p - 0.8359375, 0.0) / (18.8515625 - 18.6875 * p), vec3(1.0 / 0.1593017578125));
}
vec3 dv_pq_oetf(vec3 y) {
    vec3 p = pow(max(y, 0.0), vec3(0.1593017578125));
    return pow((0.8359375 + 18.8515625 * p) / (1.0 + 18.6875 * p), vec3(78.84375));
}
// 12-bit I, P, T code values (full range).
vec3 dv_ipt_codes(vec3 rgb) {
    vec3 ipt = DV_IPT_FROM_LMS * dv_pq_oetf(DV_LMS_FROM_RGB * dv_pq_eotf(rgb)) + vec3(0.0, 0.5, 0.5);
    return clamp(floor(ipt * 4096.0 + 0.5), 0.0, 4095.0);
}

const mat3 BT2020_FROM_BT709 = mat3(0.6274, 0.0691, 0.0164, 0.3293, 0.9195, 0.0880, 0.0433, 0.0114, 0.8956);
vec3 graphics_pq(vec4 gui) {
    vec3 c = clamp(gui.rgb, 0.0, 1.0);
    vec3 linear = graphics_gamma == 0u
        ? mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c))
        : pow(c, vec3(graphics_gamma == 1u ? 2.2 : 2.4));
    float luma = dot(linear, vec3(0.2126, 0.7152, 0.0722));
    linear = max(mix(vec3(luma), linear, graphics_saturation), 0.0);
    vec3 rgb = graphics_wide != 0u ? linear : BT2020_FROM_BT709 * linear;
    // Never above the white level the metadata signals.
    return dv_pq_oetf(min(rgb, vec3(1.0)) * graphics_peak) * gui.a;
}
vec3 fetch_pq(ivec2 p) {
    return graphics_pq(texelFetch(pq_input, ivec2(p.x, 2159 - p.y), 0));
}

uint parity(uint value)
{
    value ^= value >> 16u;
    value ^= value >> 8u;
    value ^= value >> 4u;
    value ^= value >> 2u;
    value ^= value >> 1u;
    return value & 1u;
}

void main()
{
    ivec2 p = ivec2(gl_FragCoord.xy);
    if (flip_y != 0u) p.y = 2159 - p.y;
    ivec2 q = ivec2(p.x & ~1, p.y);
    // Co-sited 4:2:2 in IPT: P and T come from the even pixel of each pair (I from every pixel).
    // Measured against Dolby hardware (Amlogic S928X and S7D TV-led output).
    vec3 self_k = dv_ipt_codes(fetch_pq(p));
    vec3 even_k = (p.x & 1) == 0 ? self_k : dv_ipt_codes(fetch_pq(q));
    uint y = uint(self_k.x);
    uint c = uint((p.x & 1) == 0 ? even_k.y : even_k.z);
    uint index = uint(p.y * 3840 + p.x);
    uint packet = index / 3072u;
    if (packet < packet_count)
    {
        uint bit = index % 1024u;
        uint byte_index = packet * 128u + bit / 8u;
        uint value = (metadata_words[byte_index / 4u][int(byte_index % 4u)] >> (7u - bit % 8u)) & 1u;
        c = (c & 4094u) | (value ^ parity(c >> 1u) ^ parity(y));
    }
    color = vec4(float(c >> 4u), float(y >> 4u), float((y & 15u) | ((c & 15u) << 4u)), 255.0) / 255.0;
}
