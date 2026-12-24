// Rykers Map Draw: the shader that writes a map into the game's own G-buffer, so the game lights it.
// GPL-3.0-or-later. The encodings, the vertex shader and look() are those of our changed Vodka (r10\vodka-all,
// meshlight/gpass.rs and meshdraw/pass.rs MATERIAL_HLSL), kept word for word. New: the constants come from two buffers
// (one a thing drawn, one a part), and the pictures from one long table, so the card can be told what to draw late.
//   CUT 1: holes by alpha. LAID 1: a decal, blended on the colour alone. LAID 2: a stain, multiplies the colour.
cbuffer Item : register(b0) {
    row_major float4x4 clip_now;
    row_major float4x4 clip_before;
    row_major float3x4 normal_m;
    float3 cam_obj;
    uint iflags;
    float2 jitter_now;
    float2 jitter_before;
    float2 mv_mul;
    float lod_bias;
    float albedo_scale;
    float time;
    uint words;
    uint frame;
    uint joints;
    float4 tint;
};
Texture2D<float4> tex[] : register(t0);
SamplerState wrap : register(s0);

// The submesh's material record (hl2mat VODKA-MATERIALS.md 3; all zero = the base colour alone, as before).
cbuffer Material : register(b1) {
    uint mflags;
    float normal_scale;
    float detail_scale;
    float detail_factor;
    float3 glow;
    float rough;
    float4 base1_rel;
    float4 base2_rel;
    float rough2;
    float metal;
    float2 material_pad;
    // Each layer's UV transform, rows (a, b, c): u' = a u + b v + c (M_UV).
    float4 uv1_u;
    float4 uv1_v;
    float4 uv2_u;
    float4 uv2_v;
    // UV a second: layer 1 (and its maps), water's second ripple.
    float4 scroll;
    // An animation's pictures in one texture: columns, rows, pictures, pictures a second.
    float4 frames;
    // Where in the table: albedo, then the maps t1..t9 of the record this comes from.
    uint4 at_a;
    uint4 at_b;
    uint4 at_c;
    float4 part_base;
    float alpha_cutoff;
    float gloss;
    float f0enc;
    uint sflags;
};
#define flags (iflags | sflags)
#define normal_map tex[at_a.y]
#define rough_map tex[at_a.z]
#define glow_map tex[at_a.w]
#define detail_map tex[at_b.x]
#define albedo2 tex[at_b.y]
#define normal_map2 tex[at_b.z]
#define rough_map2 tex[at_b.w]
#define blend_mask tex[at_c.x]
#define shade_map tex[at_c.y]
#define albedo tex[at_a.x]
struct V {
    float4 at : SV_Position;
    float4 now : TEXCOORD1;
    float4 before : TEXCOORD2;
    float3 n : NORMAL;
    float3 to_cam : TEXCOORD3;
    float2 uv : TEXCOORD0;
    float4 t : TANGENT;
    float w : TEXCOORD4;
    float3 l : TEXCOORD5;
};
#ifdef SKIN
// A person: every joint's matrix (three rows, from the pose it was made in to how it stands now), then every joint's as it
// stood last frame. At most 2 x 256 joints.
cbuffer Bones : register(b2) {
    float4 bones[1536];
};
float3x4 joint_of(uint4 j, float4 w, uint from) {
    j = (j + from) * 3u;
    float3x4 m = 0.0;
    [unroll] for (uint i = 0u; i < 4u; i++) {
        m += w[i] * float3x4(bones[j[i]], bones[j[i] + 1u], bones[j[i] + 2u]);
    }
    return m;
}
V vs(float3 p : POSITION, float3 n : NORMAL, float2 uv : TEXCOORD0, float4 t : TANGENT, float4 k : COLOR, float2 uv_shade : TEXCOORD1, uint4 j : BLENDINDICES, float4 w : BLENDWEIGHT) {
    float3x4 bent = joint_of(j, w, 0u);
    float3 p0 = mul(joint_of(j, w, joints), float4(p, 1.0));
    p = mul(bent, float4(p, 1.0));
    n = mul((float3x3)bent, n);
    t.xyz = mul((float3x3)bent, t.xyz);
#else
V vs(float3 p : POSITION, float3 n : NORMAL, float2 uv : TEXCOORD0, float4 t : TANGENT, float4 k : COLOR, float2 uv_shade : TEXCOORD1) {
#endif
    V v;
    float4 q = float4(p, 1.0);
    precise float4 c = mul(q, clip_now);
    precise float4 at = c;
    // The jitter as a shift in clip space (`meshdraw::maths::jitter`): our pixels move with the title's.
    at.xy += jitter_now * c.w;
    v.at = at;
    v.now = c;
#ifdef SKIN
    v.before = mul(float4(p0, 1.0), clip_before);
#else
    v.before = mul(q, clip_before);
#endif
    if ((flags & 4u) != 0u) {
        v.now.xy += jitter_now * c.w;
        v.before.xy += jitter_before * v.before.w;
    }
    v.n = n;
    v.to_cam = cam_obj - p;
    v.uv = uv;
    v.t = t;
    v.w = k.x;
    v.l = float3(uv_shade, k.y);
    return v;
}
float4 unpack(uint c) {
    return float4(c & 255u, (c >> 8) & 255u, (c >> 16) & 255u, c >> 24) / 255.0;
}
// PS_DeferredTextured's encode (43e24028d4a1faef.pixel.hlsl:426-433).
uint oct24(float3 N) {
    float inv = rcp(abs(N.x) + abs(N.y) + abs(N.z));
    float2 o = N.xy * inv;
    float nz = saturate(-N.z * inv);
    o.x += o.x >= 0.0 ? nz : -nz;
    o.y += o.y >= 0.0 ? nz : -nz;
    uint ox = (uint)mad(2047.5, o.x, 2047.5);
    uint oy = (uint)mad(2047.5, o.y, 2047.5);
    return ox | (oy << 12);
}
struct G {
    float4 rt0 : SV_Target0;
    float4 rt1 : SV_Target1;
    float4 rt2 : SV_Target2;
    float4 rt3 : SV_Target3;
    float2 rt4 : SV_Target4;
};
// The record's bits (pass.rs `M_*`).
#define M_NORMAL 1u
#define M_ROUGH 2u
#define M_GLOW 4u
#define M_DETAIL 8u
#define M_BLEND 16u
#define M_UNLIT 32u
#define M_GLOW_MAP 64u
#define M_BASE2 128u
#define M_NORMAL2 256u
#define M_ROUGH2 512u
#define M_MASK 1024u
#define M_UV 2048u
#define M_SCROLL 4096u
#define M_FRAMES 8192u
#define M_SHADE 16384u
#define M_WATER 32768u
// A map of layer 1: plain, or the picture of an animation the time says (the gradients are the whole surface's, so
// the seams between tiles keep the right mip).
float4 map1(Texture2D<float4> t, float2 uv, float bias) {
    if ((mflags & M_FRAMES) == 0u) {
        return t.SampleBias(wrap, uv, bias);
    }
    float k = floor(fmod(time * frames.w, frames.z));
    float2 cell = float2(fmod(k, frames.x), floor(k / frames.x));
    float2 size = 1.0 / frames.xy;
    float2 pic;
    t.GetDimensions(pic.x, pic.y);
    float2 edge = 0.5 / max(pic * size, 1.0);
    float zoom = exp2(bias);
    return t.SampleGrad(wrap, (cell + clamp(frac(uv), edge, 1.0 - edge)) * size, ddx(uv) * size * zoom, ddy(uv) * size * zoom);
}
// A glTF normal-map texel (+Y up the image, linear) to a unit tangent-space normal.
float3 tangent_normal(float4 texel) {
    float2 xy = (texel.xy * 2.0 - 1.0) * normal_scale;
    return float3(xy, sqrt(saturate(1.0 - dot(xy, xy))));
}
// A pixel's material: base colour (with alpha), normal (object space), roughness, glow (linear).
struct Look {
    float4 base;
    float3 n;
    float rough;
    float3 glow;
    // The map's baked light as a shade for light from all round (1 = open sky, or no bake).
    float shade;
};
Look look(V v, float bias) {
    Look o;
    bool blend = (mflags & M_BLEND) != 0u;
    float w = blend ? saturate(v.w) : 0.0;
    // Source's $blendmodulatetexture sharpens the weight: smoothstep(g - r, g + r, w); equal ends: a hard step.
    if (blend && (mflags & M_MASK) != 0u) {
        float2 m = blend_mask.SampleBias(wrap, v.uv, bias).rg;
        float lo = saturate(m.g - m.r);
        float hi = saturate(m.g + m.r);
        w = hi > lo ? smoothstep(lo, hi, w) : step(lo, w);
    }
    float2 uv1 = v.uv;
    float2 uv2 = v.uv;
    if ((mflags & M_UV) != 0u) {
        float3 q = float3(v.uv, 1.0);
        uv1 = float2(dot(uv1_u.xyz, q), dot(uv1_v.xyz, q));
        uv2 = float2(dot(uv2_u.xyz, q), dot(uv2_v.xyz, q));
    }
    if ((mflags & M_SCROLL) != 0u) {
        uv1 += frac(scroll.xy * time);
    }
    float4 base = saturate(part_base * tint);
    if (blend) {
        base *= base1_rel;
    }
    if ((flags & 1u) != 0u) {
        base *= map1(albedo, uv1, bias);
    }
    float3 ts = float3(0.0, 0.0, 1.0);
    if ((mflags & M_NORMAL) != 0u) {
        ts = tangent_normal(map1(normal_map, uv1, bias));
        if ((mflags & M_WATER) != 0u) {
            // A second, larger ripple across the first.
            float2 uvw = uv1.yx * 0.37 + frac(scroll.zw * time);
            float3 two = tangent_normal(normal_map.SampleBias(wrap, uvw, bias));
            ts = normalize(float3(ts.xy + two.yx, ts.z * two.z));
        }
    }
    float r = rough;
    if ((mflags & M_ROUGH) != 0u) {
        r *= map1(rough_map, uv1, bias).g;
    }
    if (blend) {
        float4 b2 = saturate(part_base * tint) * base2_rel;
        if ((mflags & M_BASE2) != 0u) {
            b2 *= albedo2.SampleBias(wrap, uv2, bias);
        }
        base = lerp(base, b2, w);
        float3 ts2 = float3(0.0, 0.0, 1.0);
        if ((mflags & M_NORMAL2) != 0u) {
            ts2 = tangent_normal(normal_map2.SampleBias(wrap, uv2, bias));
        }
        ts = normalize(lerp(ts, ts2, w));
        float r2 = rough2;
        if ((mflags & M_ROUGH2) != 0u) {
            r2 *= rough_map2.SampleBias(wrap, uv2, bias).g;
        }
        r = lerp(r, r2, w);
    }
    if ((mflags & M_DETAIL) != 0u) {
        base.rgb *= lerp(float3(1.0, 1.0, 1.0), 2.0 * detail_map.SampleBias(wrap, v.uv * detail_scale, bias).rgb, detail_factor);
    }
    float3 n = normalize(v.n);
    float3 t = v.t.xyz;
    // No tangent at this vertex (xyz 0): the normal map is left out.
    if ((mflags & (M_NORMAL | M_NORMAL2)) != 0u && dot(t, t) > 0.25) {
        t = normalize(t - n * dot(n, t));
        float3 b = cross(n, t) * (v.t.w < 0.0 ? -1.0 : 1.0);
        n = normalize(t * ts.x + b * ts.y + n * ts.z);
    }
    o.base = base;
    o.n = n;
    o.rough = saturate(r);
    o.shade = 1.0 - saturate(v.l.z);
    if ((mflags & M_SHADE) != 0u) {
        o.shade *= shade_map.SampleLevel(wrap, v.l.xy, 0.0).r;
    }
    o.glow = float3(0.0, 0.0, 0.0);
    if ((mflags & M_GLOW) != 0u) {
        o.glow = glow;
        if ((mflags & M_GLOW_MAP) != 0u) {
            o.glow *= map1(glow_map, uv1, bias).rgb;
        }
    }
    return o;
}

G ps(V v) {
    Look m = look(v, lod_bias);
#if CUT
    if (alpha_cutoff > 0.0 && m.base.a < alpha_cutoff) {
        discard;
    }
    // Glass: as many of its pixels as it is dense, other ones each frame; the upscaler makes one surface of them.
    if ((flags & 512u) != 0u && saturate(m.base.a) <= frac(52.9829189 * frac(dot(floor(v.at.xy) + 5.588238 * float(frame & 63u), float2(0.06711056, 0.00583715))))) {
        discard;
    }
#endif
    float3 no = m.n;
    // The side we see faces us: one-sided walls are lit from the side the camera is on (decided on the vertex
    // normal; the bumped one turns with it).
    if ((flags & 8u) != 0u && dot(v.n, v.to_cam) < 0.0) {
        // A body is round: at its edge the smooth normal looks away a little although we see that side. Turned round, the
        // edge would be lit from behind; so it is only laid back to the edge.
        float3 see = normalize(v.to_cam);
        float away = dot(normalize(v.n), see);
        no = (flags & 64u) != 0u && away > -0.4 ? no - see * min(dot(no, see), 0.0) : -no;
    }
    float3 N = normalize(mul(no, (float3x3)normal_m));
    float3 a = saturate(m.base.rgb * albedo_scale);
    if ((flags & 16u) != 0u) {
        a = float3(0.5, 0.5, 0.5);
    }
    if ((flags & 32u) != 0u) {
        a = N * 0.5 + 0.5;
    }
    a = min(a, float3(0.9, 0.9, 0.9));
    uint p = oct24(N);
    G o;
#if LAID == 1
    // A decal is blended into the albedo by its alpha; the pipeline writes nothing else of it.
    o.rt0 = float4(a, saturate(m.base.a));
#elif LAID == 2
    // A stain: twice its own colour times what is there (the pipeline multiplies).
    o.rt0 = float4(lerp(float3(0.5, 0.5, 0.5), m.base.rgb, saturate(m.base.a)), 1.0);
#else
    o.rt0 = float4(a, float(words & 255u) / 255.0);
#endif
    // Per-pixel roughness from the material (flags & 128u), else the submesh's or the ini's value.
    float g = (flags & 128u) != 0u ? 1.0 - m.rough : gloss;
    o.rt1 = float4(g, float(p & 255u) / 255.0, float((p >> 8) & 255u) / 255.0, float((p >> 16) & 255u) / 255.0);
    float param = float((words >> 8) & 255u);
    if ((flags & 256u) != 0u) {
        // The baked shade for the game's indirect light (`SHADE_FULL`): the byte is its strength here.
        param = floor(lerp(1.0, m.shade, param / 255.0) * 120.0 + 0.5);
    }
    o.rt2 = float4(f0enc, f0enc, f0enc, param / 255.0);
    o.rt3 = float4(0.5, 0.0, float((words >> 16) & 255u) / 255.0, float(words >> 24) / 255.0);
    // Pixels, last frame minus this one (43e24028d4a1faef.pixel.hlsl:445).
    o.rt4 = (flags & 2u) != 0u ? float2(0.0, 0.0) : (v.before.xy / v.before.w - v.now.xy / v.now.w) * mv_mul;
    return o;
}
