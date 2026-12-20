// slice3d (fragment) - THE 3D GROUND (RENDERING.md § The 3D ground). The bake as the
// heightmesh's colour, lit by the sun with cast shadows from a shadow map; the close-zoom
// detail layer and the far rungs' flat map at draw time (BL-1667 (3D detail layer); the
// ground shader's passes, weighted by the drawn radius each pixel actually has, from its
// screen derivatives); the land lift; distant ground fading toward the sky; and the canvas's
// ground marks draped over all of it (BL-1668 (draped ground marks)). A building (vertex
// alpha 1) or a tree (0.8) takes its own colour, lit and shadowed, and no detail.
//
// The bake already carries its own slope shading from its fixed light, so the mesh's light
// applies as a ratio against flat ground under that same light. SDL GPU's DXIL conventions:
// fragment samplers at t<n>/s<n> space2, fragment uniforms at b0 space3.

Texture2D    u_bake           : register(t0, space2);
SamplerState u_bake_sampler   : register(s0, space2);
Texture2D    u_shadow         : register(t1, space2);
SamplerState u_shadow_sampler : register(s1, space2);
Texture2D    u_tiles          : register(t2, space2);
SamplerState u_tiles_sampler  : register(s2, space2);
Texture2D    u_detail         : register(t3, space2);
SamplerState u_detail_sampler : register(s3, space2);
Texture2D    u_fine           : register(t4, space2);
SamplerState u_fine_sampler   : register(s4, space2);
Texture2D    u_rolling        : register(t5, space2);
SamplerState u_rolling_sampler : register(s5, space2);
Texture2D    u_map            : register(t6, space2);
SamplerState u_map_sampler    : register(s6, space2);
Texture2D    u_drape          : register(t7, space2);
SamplerState u_drape_sampler  : register(s7, space2);

#include "slice3d.hlsli"

static const float k_s3 = 1.7320508075688772;
static const float k_sixth = 1.0471975511965976; // pi / 3
static const float3 k_coast_ink = float3(0.22, 0.18, 0.15);
static const float3 k_river_ink = float3(0.20, 0.36, 0.52);
// The wind's direction, canonical (y south): from the west-north-west.
static const float2 k_wind_dir = float2(0.94299, 0.33282);

float2 centre_of(int2 cell)
{
    return float2(k_s3 * (cell.x + 0.5 * (cell.y & 1)), 1.5 * cell.y);
}

int2 nearest_cell(float2 p)
{
    const int r0 = (int)floor(p.y / 1.5);
    int2 best = int2(0, r0);
    float bd = 1e30;
    [unroll] for (int k = 0; k < 2; ++k)
    {
        const int r = r0 + k;
        const int2 cell = int2((int)round(p.x / k_s3 - 0.5 * (r & 1)), r);
        const float2 d = p - centre_of(cell);
        const float dd = dot(d, d);
        if (dd < bd) { bd = dd; best = cell; }
    }
    return best;
}

// The tile table's texel: (land, family, mountain, height); zero off the grid.
float4 tile_of(int2 cell, int w, int h)
{
    if (cell.y < 0 || cell.y >= h)
        return float4(0, 0, 0, 0);
    const int c = ((cell.x % w) + w) % w;
    const float4 t = u_tiles.Load(int3(c, cell.y, 0));
    return float4(t.r > 0.5 ? 1.0 : 0.0, round(t.g * 255.0), t.b > 0.9 ? 1.0 : 0.0, t.a);
}

// Whether a landform stands on a tile: a table, a mountain, a gorge.
bool formed(int2 cell, int w, int h)
{
    if (cell.y < 0 || cell.y >= h)
        return false;
    return ((int)round(u_tiles.Load(int3(((cell.x % w) + w) % w, cell.y, 0)).b * 255.0) & 8) != 0;
}

// The set a land tile draws (tile_sets.hpp's kinds), 0 none: its group paints it, across every
// side it shares.
int set_of(int2 cell, int w, int h)
{
    if (cell.y < 0 || cell.y >= h)
        return 0;
    const float land = u_tiles.Load(int3(((cell.x % w) + w) % w, cell.y, 0)).r;
    return land > 0.5 ? 255 - (int)round(land * 255.0) : 0;
}

float4 map_of(int2 cell, int w, int h) // the map table's texel; a = 0 off the grid
{
    if (cell.y < 0 || cell.y >= h)
        return float4(0, 0, 0, 0);
    const int c = ((cell.x % w) + w) % w;
    return u_map.Load(int3(c, cell.y, 0));
}

float family_pick(float4 d, float fam)
{
    return fam < 0.5 ? d.r : fam < 1.5 ? d.g : fam < 2.5 ? d.b : d.a;
}

// A tile's own variation: a hash of its wrapped cell - xy an offset into the textures
// (fractions of a period), z a tone.
float3 tile_hash(int2 cell, int w)
{
    const uint c = (uint)(((cell.x % w) + w) % w), r = (uint)max(cell.y, 0);
    uint hsh = (c * 73856093u) ^ (r * 19349663u) ^ 0x9E3779B9u;
    hsh ^= hsh >> 16; hsh *= 0x7FEB352Du; hsh ^= hsh >> 15; hsh *= 0x846CA68Bu; hsh ^= hsh >> 16;
    return float3((hsh & 1023u) / 1024.0, ((hsh >> 10) & 1023u) / 1024.0,
                  ((hsh >> 20) & 1023u) / 1024.0);
}

// The detail's bump height at canonical q for the two sides, blended by t; fk the fine
// layer's share.
float bump_at(float2 q, float2 s0, float2 s1, float2 o0, float2 o1, float t, float fk)
{
    const float4 c0 = u_detail.SampleLevel(u_detail_sampler, q / u_det.y + o0, 0);
    const float4 c1 = u_detail.SampleLevel(u_detail_sampler, q / u_det.y + o1, 0);
    const float a0 = family_pick(u_bump, s0.x) * lerp(1.0, u_anim.x, s0.y);
    const float a1 = family_pick(u_bump, s1.x) * lerp(1.0, u_anim.x, s1.y);
    float b0 = (family_pick(c0, s0.x) - 0.5) * a0;
    float b1 = (family_pick(c1, s1.x) - 0.5) * a1;
    if (fk > 0.0)
    {
        const float4 f0 = u_fine.SampleLevel(u_fine_sampler, q / u_det.w + o0, 0);
        const float4 f1 = u_fine.SampleLevel(u_fine_sampler, q / u_det.w + o1, 0);
        b0 += (family_pick(f0, s0.x) - 0.5) * a0 * u_misc.y * fk;
        b1 += (family_pick(f1, s1.x) - 0.5) * a1 * u_misc.y * fk;
    }
    return lerp(b0, b1, t);
}

// A gust at canonical point q: broad bands of the rolling texture drifting downwind, 0..1.
float gust_at(float2 q)
{
    const float2 g = (q - k_wind_dir * u_org.z * 0.6) / 6.0;
    return smoothstep(0.55, 0.8, u_rolling.SampleLevel(u_rolling_sampler, g, 0).r);
}

// A blade's flutter at canonical point q, -1..1: each blade-sized cell swings at its own
// phase and pace, so neighbouring blades are never in step.
float flutter_at(float2 q)
{
    const int2 c = int2(floor(q * 20.0));
    uint h = ((uint)c.x * 73856093u) ^ ((uint)c.y * 19349663u) ^ 0x68E31DA4u;
    h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16;
    const float ph = (h & 1023u) / 1024.0 * 6.2831853, pace = 4.0 + ((h >> 10) & 255u) / 255.0 * 3.0;
    return sin(u_org.z * pace + ph);
}

// 0 lit .. 1 shadowed: a 3x3 percentage-closer filter on the shadow map.
float shadow_at(float4 spos, float ndl)
{
    const float3 s = spos.xyz / spos.w;
    const float2 uv = float2(s.x * 0.5 + 0.5, 0.5 - s.y * 0.5);
    if (any(uv < 0.0) || any(uv > 1.0) || s.z > 1.0)
        return 0.0;
    const float bias = u_shade.y * (1.0 + 3.0 * (1.0 - saturate(ndl)));
    float sum = 0.0;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
        {
            const float d = u_shadow.SampleLevel(u_shadow_sampler, uv + float2(x, y) * u_shade.z, 0).r;
            sum += (s.z - bias > d) ? 1.0 : 0.0;
        }
    return sum / 9.0;
}

// The painted land at this pixel, 0..1: the bake's land mark (red's lowest bit, set where
// the bake painted land rather than water), filtered over the four texels around the
// point so the detail's edge along the painted coast is soft, not a stair of texels.
float painted_land(float2 uv)
{
    uint w, h;
    u_bake.GetDimensions(w, h);
    const float2 f = float2(frac(uv.x), saturate(uv.y)) * float2(w, h) - 0.5;
    const int2 i0 = int2(floor(f));
    const float2 fr = f - floor(f);
    const int2 hi = int2(w - 1, h - 1);
    const float a = (float)(((uint)round(u_bake.Load(int3(clamp(i0,               int2(0, 0), hi), 0)).r * 255.0)) & 1u);
    const float b = (float)(((uint)round(u_bake.Load(int3(clamp(i0 + int2(1, 0), int2(0, 0), hi), 0)).r * 255.0)) & 1u);
    const float c = (float)(((uint)round(u_bake.Load(int3(clamp(i0 + int2(0, 1), int2(0, 0), hi), 0)).r * 255.0)) & 1u);
    const float d = (float)(((uint)round(u_bake.Load(int3(clamp(i0 + int2(1, 1), int2(0, 0), hi), 0)).r * 255.0)) & 1u);
    return lerp(lerp(a, b, fr.x), lerp(c, d, fr.x), fr.y);
}

float3 lift(float3 c, float gamma, float land)
{
    const float y = dot(c, float3(0.2126, 0.7152, 0.0722));
    float sc = pow(clamp(y, 1.0 / 255.0, 1.0), gamma - 1.0);
    const float mx = max(c.r, max(c.g, c.b));
    if (mx * sc > 1.0)
        sc = max(1.0, 1.0 / max(mx, 1.0 / 255.0));
    sc = 1.0 + (sc - 1.0) * land;
    return c * sc;
}

// The sky over the side away from the sun: cool from above, warm off the ground below.
float3 sky_light(float3 n)
{
    return lerp(float3(0.31, 0.28, 0.24), float3(0.40, 0.43, 0.48), 0.5 + 0.5 * n.y) * u_fwd.w;
}

// A weak light from the camera's side (the south, a little east), so the faces a player sees
// part from each other where the sun reaches none of them.
static const float3 k_fill = float3(0.3511, 0.4214, 0.8361);

// 0 clear .. 1 under a cloud: two sheets of the rolling texture drifting downwind.
float cloud_at(float2 p)
{
    const float2 q = p - k_wind_dir * u_org.z * 0.25;
    const float a = u_rolling.SampleLevel(u_rolling_sampler, q / 46.0, 0).r;
    const float b = u_rolling.SampleLevel(u_rolling_sampler, q.yx / 29.0 + 0.37, 0).r;
    return smoothstep(0.52, 0.74, 0.6 * a + 0.4 * b);
}

// The bake, averaged along the longer side of the pixel's footprint: the tilted view squeezes
// far ground in one direction, where one sample a pixel breaks roads into steps.
float3 bake_at(float2 uv)
{
    uint w, h;
    u_bake.GetDimensions(w, h);
    const float2 dx = ddx(uv), dy = ddy(uv);
    const float lx = length(dx * float2(w, h)), ly = length(dy * float2(w, h));
    const float2 major = lx > ly ? dx : dy;
    if (max(lx, ly) < 1.1)
        return u_bake.Sample(u_bake_sampler, uv).rgb;
    float3 sum = 0.0;
    [unroll] for (int k = 0; k < 4; ++k)
        sum += u_bake.SampleLevel(u_bake_sampler, uv + major * ((k + 0.5) / 4.0 - 0.5), 0).rgb;
    return sum * 0.25;
}

// The share of one pixel's width @p w at @p x that lies inside the repeating band [a, b] of
// each whole unit: an exact box filter, so windows thin to an even tone with distance and
// never shimmer.
float band(float x, float w, float a, float b)
{
    const float2 e = float2(x - 0.5 * w, x + 0.5 * w);
    const float2 s = floor(e) * (b - a) + clamp(frac(e) - a, 0.0, b - a);
    return saturate((s.y - s.x) / max(w, 1e-4));
}

float roll_tex(float2 q) { return u_rolling.SampleLevel(u_rolling_sampler, q, 0).r; }

float froth(float2 q) { return 0.5 * roll_tex(q / 1.1) + 0.5 * roll_tex(q.yx / 0.43 + 0.2); }

// The slope of a river's broken surface at canonical point q, carried along by @p drift.
float2 stream_at(float2 q, float2 drift)
{
    const float e = 0.006;
    const float2 a = (q + drift) / 0.9;
    const float a0 = roll_tex(a);
    return float2(roll_tex(a + float2(e, 0)) - a0, roll_tex(a + float2(0, e)) - a0) / e * 0.075;
}

// One sheet of chop: the slope of the rolling texture at scale @p len, turned by @p turn,
// its crests half as long again across the wind, carried downwind.
float2 chop_at(float2 q, float turn, float len, float t)
{
    const float sn = sin(turn), cs = cos(turn);
    const float2 d = float2(k_wind_dir.x * cs - k_wind_dir.y * sn, k_wind_dir.x * sn + k_wind_dir.y * cs);
    const float2 u = float2(dot(q, d) - t * 0.05 * sqrt(len), dot(q, float2(-d.y, d.x)) / 1.5) / len + turn;
    const float e = 0.012, h = roll_tex(u);
    const float gx = roll_tex(u + float2(e, 0.0)) - h, gy = roll_tex(u + float2(0.0, e)) - h;
    return (d * gx + float2(-d.y, d.x) * gy / 1.5) / e;
}

// The slope of the sea's surface at canonical point q: sheets of chop crossing at all angles,
// with no train of waves in them to line up into stripes. A sheet fades as its grain nears
// the pixel's, and the whole quietens toward the 48 px rung and is gone by the 24.
float2 sea_at(float2 q, float t, float r_px)
{
    const float close = 0.30 * smoothstep(26.0, 46.0, r_px) + 0.70 * smoothstep(50.0, 88.0, r_px);
    if (close <= 0.0)
        return 0.0;
    float2 s = chop_at(q, 0.30, 1.05, t) * 0.40 + chop_at(q, -1.05, 0.69, t) * 0.34;
    s += chop_at(q, 2.20, 0.41, t) * 0.30 * smoothstep(44.0, 80.0, r_px);
    return s * close * 0.105;
}

// Water at canonical p (RENDERING.md § The 3D ground, "Water lies level"): the bake's colour
// paling into the shallows, ripples holding the sky and the sun, surf along the shore; a
// river's ripples run down its slope and break where it is steep. @p off the distance from
// the coast out to sea, @p n the surface's normal.
// @p still 1 where the water is a pool or a lake inland, not a river.
// @p out_ the way out from land and @p fetch the open water upwind, 0..1 each.
float3 water_at(float3 c, float2 p, float3 wpos, float3 n, float off, float out_, float fetch, float r_px, float sun, float still)
{
    const float3 V = normalize(u_eye.xyz - wpos);
    const float river = off < -0.08 ? 1.0 : 0.0, t = u_org.z; // water inside the coast
    off = max(off, 0.0);
    const float fall = length(n.xz);
    float2 s;
    if (river > 0.5)
    {
        // Two phases of one flow, each fading out before it has stretched.
        const float2 dir = n.xz / max(fall, 0.02) * saturate(fall * 12.0) * -0.5;
        const float k0 = frac(t * 0.4), k1 = frac(t * 0.4 + 0.5);
        s = lerp(stream_at(p, dir * k0), stream_at(p + 1.7, dir * k1), abs(k0 * 2.0 - 1.0)) * (1.0 - 0.8 * still);
    }
    else
    {
        // Broad ground to the sea's colour: greener over the shelf, deeper far out, and faint
        // currents that follow the land's shape out from it.
        const float wide = roll_tex(p / 31.0 + 0.17) * 0.6 + roll_tex(p.yx / 19.0) * 0.4 - 0.5;
        const float far_out = smoothstep(0.10, 0.85, out_ + 0.35 * wide);
        c *= lerp(float3(1.10, 1.22, 1.17), float3(0.82, 0.93, 1.02), far_out);
        const float along = roll_tex(float2(out_ * 2.6 + 0.5 * wide, dot(p, float2(0.021, 0.013)) + 0.9 * wide - t * 0.0006));
        c *= 1.04 + 0.36 * (along - 0.5);
        // A lee is smooth; the open sea is roughened in broad, slow patches.
        const float gust = smoothstep(0.30, 0.70, roll_tex(p / 9.7 - k_wind_dir * t * 0.003));
        s = sea_at(p, t, r_px) * lerp(0.20, 1.0, fetch) * lerp(0.55, 1.0, gust);
    }
    // A river's surface lies flatter than the ground it runs down; the sea's is level, and
    // where the mesh has begun to climb a cliff no surf climbs with it.
    const float level = river > 0.5 ? 1.0 : saturate((n.y - 0.75) * 5.0);
    n = normalize(lerp(n, float3(0, 1, 0), river > 0.5 ? 0.75 : 1.0));
    const float3 wn = normalize(n + float3(-s.x, 0.0, -s.y) * u_water.x);
    // The shallows, over a bed seen through them.
    const float shoal = river > 0.5 ? 0.0 : pow(saturate(1.0 - off / 0.85), 2.0);
    c = lerp(c, c * float3(1.15, 1.42, 1.34) + float3(0.004, 0.018, 0.016), shoal * saturate(u_water.x));
    // The sky in the ripples, and the sun on them.
    const float ndv = saturate(dot(wn, V));
    const float fres = 0.03 + 0.97 * pow(1.0 - ndv, 5.0);
    const float3 R = reflect(-V, wn);
    const float3 sky = lerp(float3(0.46, 0.53, 0.58), float3(0.20, 0.29, 0.38), saturate(R.y));
    c = lerp(c, sky * u_fwd.w, saturate(fres * 1.6) * saturate(u_water.x));
    c *= 1.0 + clamp(dot(wn - n, u_light.xyz) * 1.1, -0.14, 0.20);
    const float spec = pow(saturate(dot(wn, normalize(u_light.xyz + V))), 90.0);
    c += float3(1.0, 0.92, 0.78) * spec * 0.10 * sun * saturate(u_water.x);
    // Surf: a ragged line on the shore, and swells that roll in and break along it.
    const float grain = roll_tex(p / 0.50 + float2(t * 0.012, 0.0)), patchy = roll_tex(p / 4.3 + t * 0.004);
    float foam = 0.0;
    if (river < 0.5)
    {
        const float edge = saturate(1.0 - off / (0.035 + 0.05 * patchy));
        const float roll = frac(off * 5.5 + t * 0.10 + patchy * 1.6);
        const float crest = smoothstep(0.78, 0.97, roll) * smoothstep(1.0, 0.98, roll) * saturate(1.0 - off / 0.42) * smoothstep(0.40, 0.62, patchy);
        foam = edge * smoothstep(0.30, 0.62, grain + 0.45 * edge) + crest * smoothstep(0.38, 0.60, grain) * 0.7;
    }
    else
    {
        const float2 down = n.xz / max(fall, 0.02) * -0.35;
        const float k0 = frac(t * 0.5), k1 = frac(t * 0.5 + 0.5);
        const float white = lerp(froth(p + down * k0), froth(p + 2.3 + down * k1), abs(k0 * 2.0 - 1.0));
        foam = (1.0 - still) * smoothstep(0.22, 0.65, fall) * (0.15 + 0.85 * smoothstep(0.46, 0.60, white));
    }
    return lerp(c, float3(0.66, 0.70, 0.69), saturate(foam * level * u_water.y) * 0.75);
}

// Bare rock on a face too steep for soil, textured across the face rather than down through
// it: the rock family's grain on the two upright planes, in beds that follow the height.
// tile_sets.hpp's numbering. How much of the detail texture a set's own paint leaves room for.
float detail_share(int k)
{
    return k == 1 ? 0.22 : k == 3 ? 0.14 : k == 9 ? 0.12 : k == 8 ? 0.5 : k >= 10 ? 0.25 : 1.0;
}
// How much of the rock the steep slopes turn to: forms the bake painted keep their own
// colour, and sand, salt and ice never bare rock. x the share, y how far it takes the ground's tint.
float2 rock_share(int k)
{
    return k == 8 || k == 9 || k == 10 || k == 16 ? float2(0.0, 0.9) : k == 15 ? float2(0.25, 0.5) : k == 3 || (k >= 11 && k <= 14) ? float2(0.4, 0.9) : float2(1.0, 0.30);
}

float3 rock_at(float3 base, float3 wp, float3 n, float own)
{
    float2 w = pow(abs(n.xz), 2.0);
    w /= max(w.x + w.y, 1e-4);
    const float2 h = float2(wp.y, wp.y) * 1.35;
    const float gx = u_detail.SampleLevel(u_detail_sampler, float2(wp.z, h.x) / u_det.y, 0).a;
    const float gz = u_detail.SampleLevel(u_detail_sampler, float2(wp.x, h.y) / u_det.y, 0).a;
    const float f = u_fine.SampleLevel(u_fine_sampler, float2(wp.z, h.x) / u_det.w, 0).a * w.x
                  + u_fine.SampleLevel(u_fine_sampler, float2(wp.x, h.y) / u_det.w, 0).a * w.y;
    const float g = gx * w.x + gz * w.y;
    const float lean = roll_tex(wp.xz / 9.0);
    // Beds: a ledge's lit lip over the dark of the one it overhangs.
    const float q = (wp.y + 0.5 * lean + 0.06 * (g - 0.5)) * 7.0;
    const float bed = frac(q) * frac(q) * (0.55 + 0.45 * sin(floor(q) * 2.4));
    const float y = dot(base, float3(0.2126, 0.7152, 0.0722));
    const float3 tint = lerp(float3(0.305, 0.280, 0.245), base * 0.28 / max(y, 0.05), own);
    return tint * (0.95 + 1.5 * (g - 0.5) + 0.9 * (f - 0.5) + 0.55 * (bed - 0.3));
}

float4 main(PSIn i) : SV_Target0
{
    const float2 p = i.wpos.xz + u_org.xy; // canonical (x east, y south)
    const float2 fwp = max(fwidth(p), float2(1e-6, 1e-6)); // canonical units per framebuffer px
    const float r_px = 1.0 / max(fwp.x, fwp.y) * u_org.w;  // the drawn hex radius here, px
    float3 n = normalize(i.nrm);
    const float3 L = u_light.xyz;
    float3 c;
    const float cloud = u_atm.y > 0.0 ? cloud_at(p) : 0.0;
    if (i.col.a > 0.5)
    {
        // A building: its own colour, lit directly.
        c = i.col.rgb;
        // A wall with storeys: window rows, dark glass a little cooler than the wall, over a
        // street floor that stays plain.
        const float2 fw = clamp(fwidth(i.uv), 1e-4, 4.0);
        if (i.uv.x >= 0.999 && i.uv.y >= 0.999 && i.col.a > 0.95)
        {
            const float glass = band(i.uv.x, fw.x, 0.24, 0.76) * band(i.uv.y, fw.y, 0.30, 0.74);
            c = lerp(c, c * float3(0.34, 0.38, 0.44), glass);
        }
        // A shadow takes the sun and leaves the sky and the fill.
        const float ndl = dot(n, L);
        float sun = 1.0;
        if (u_shade.x > 0.0 && u_shade.w < 0.5)
            sun -= saturate(2.0 * u_shade.x) * shadow_at(i.spos, ndl);
        sun *= 1.0 - u_atm.y * cloud;
        c *= max(ndl, 0.0) * float3(0.76, 0.68, 0.56) * sun + sky_light(n)
           + max(dot(n, k_fill), 0.0) * 0.22 * u_fwd.w;
        // A tree is the land's own cover, so it takes the land's lift: unlifted it read near
        // black on the lifted canopy. A building does not: its roof must stay darker than the
        // town's pale ground, or the town reads as a blank disc from the middle zoom out.
        if (i.col.a > 0.95)
            c *= 1.0 - 0.14 * saturate(n.y);
        else if (u_light.w < 1.0)
            c = lift(c, u_light.w, 1.0);
    }
    else
    {
        c = bake_at(i.uv);
        float land_w = 1.0, wet = 0.0;
        float3 bn = n;
        if (u_misc.w > 0.5)
        {
            uint w, h;
            u_tiles.GetDimensions(w, h);
            const int wi = (int)w, hi = (int)h;
            const int2 cell = nearest_cell(p);
            const float4 own = tile_of(cell, wi, hi);
            const float2 v = p - centre_of(cell);
            const float ka = atan2(v.y, v.x) / k_sixth;
            const float k = round(ka);
            const float2 dir = float2(cos(k * k_sixth), sin(k * k_sixth));
            const float d = 0.5 * k_s3 - dot(v, dir);
            const int2 nb_cell = nearest_cell(centre_of(cell) + k_s3 * dir);
            const float4 nb = tile_of(nb_cell, wi, hi);
            float t = 0.0; // the neighbour's share
            if (u_ink.z > 0.0)
                t = 0.5 - 0.5 * smoothstep(0.0, u_ink.z, d);
            // Detail stays off a pixel the bake marked (a road or an installation).
            uint cw_, ch_;
            u_bake.GetDimensions(cw_, ch_);
            const float2 tuv = float2(frac(i.uv.x), saturate(i.uv.y));
            const int2 texel = clamp(int2(tuv * float2(cw_, ch_)), int2(0, 0), int2(cw_ - 1, ch_ - 1));
            const bool marked = (((uint)round(u_bake.Load(int3(texel, 0)).b * 255.0)) & 1u) != 0u;
            // THE DETAIL ENDS AT THE PAINTED COAST (BL-1721 (coast texture follows land)):
            // the bake's land mark, not the hex, says where land is. The family comes from
            // the hex's own tile; where the painted land runs past the hex side into a water
            // tile, from the nearest land tile beside it; and a land tile does not fade
            // toward a water neighbour at the hex side, since the coast is the mask's.
            const float painted = painted_land(i.uv);
            // The land lift's weight is the same mark (Ben, 2026-11-22, BL-1738 (land lift
            // follows coast)): the lifted shore is the painted one, and a river's water
            // keeps its colour, as the baked lift's land weight has it.
            land_w = painted;
            // Water the shader may move: a river's is marked as paint, as a road is, but is not
            // land; a sea lane's wake or a bridge over the sea stays as baked.
            wet = (marked && own.x < 0.5) || own.x + own.y < 0.5 ? 0.0 : 1.0 - painted;
            // Soil does not hold on a steep face: bare rock, where the texture seen from
            // above would only smear down it.
            const float soil = own.x > 0.5 && (own.z > 0.5 || own.y > 2.5) ? 1.0 : 1.7; // rock shows sooner in a range
            const float bare = marked ? 0.0 : smoothstep(0.045 * soil, 0.135 * soil, 1.0 - n.y) * u_water.z
                             * (abs(i.col.r - 0.5) < 0.09 ? 1.0 : painted); // a cliff's foot, whatever is painted there
            wet *= 1.0 - bare;
            if (bare > 0.0)
            {
                const float2 rs = formed(cell, wi, hi) ? float2(0.45, 0.9) : rock_share(set_of(cell, wi, hi)); // a landform's rock is painted
                c = lerp(c, rock_at(c, float3(p.x, i.wpos.y, p.y), n, rs.y), rs.x * bare);
            }
            int2 d_cell = cell, d_nb_cell = nb_cell;
            float4 d_own = own, d_nb = nb;
            float dt = t;
            if (own.x < 0.5)
            {
                float best = 1e30;
                d_own = float4(0, 0, 0, 0);
                [unroll] for (int a = 0; a < 6; ++a)
                {
                    const float2 e = float2(cos(a * k_sixth), sin(a * k_sixth));
                    const int2 c2 = nearest_cell(centre_of(cell) + k_s3 * e);
                    const float4 t2 = tile_of(c2, wi, hi);
                    const float2 dv2 = p - centre_of(c2);
                    const float dd = dot(dv2, dv2);
                    if (t2.x > 0.5 && dd < best) { best = dd; d_own = t2; d_cell = c2; }
                }
                d_nb = d_own; d_nb_cell = d_cell; dt = 0.0;
            }
            else if (nb.x < 0.5)
            {
                d_nb = own; d_nb_cell = cell;
            }
            const float wown = marked ? 0.0 : d_own.x * detail_share(set_of(d_cell, wi, hi));
            const float wnb = marked ? 0.0 : d_nb.x * detail_share(set_of(d_nb_cell, wi, hi));
            const float dw = lerp(wown, wnb, dt) * painted * (1.0 - 0.75 * bare);
            // The detail's weight at this pixel's drawn radius (a glide or a tilt brings it in
            // smoothly), and each layer's share by its texels per pixel - full to 1.5, gone by 3.
            const float kr = saturate((r_px - u_detr.x) / max(u_detr.y - u_detr.x, 1e-3));
            const float strength = u_det.x * kr * kr * (3.0 - 2.0 * kr);
            uint dwid, dhei, fwid, fhei;
            u_detail.GetDimensions(dwid, dhei);
            u_fine.GetDimensions(fwid, fhei);
            const float fpx = max(fwp.x, fwp.y);
            const float coarse_share = saturate((3.0 - fpx / u_det.y * (float)dwid) / 1.5);
            const float fine_share = saturate((3.0 - fpx / u_det.w * (float)fwid) / 1.5);
            if (dw > 0.0 && strength > 0.0)
            {
                const float2 s_own = float2(d_own.y, d_own.z), s_nb = float2(d_nb.y, d_nb.z);
                const float3 v_own = tile_hash(d_cell, wi), v_nb = tile_hash(d_nb_cell, wi);
                // A set's ground runs unbroken over its tiles' sides; other ground starts anew.
                const float2 o_own = set_of(d_cell, wi, hi) > 0 ? float2(0, 0) : v_own.xy;
                const float2 o_nb = set_of(d_nb_cell, wi, hi) > 0 ? float2(0, 0) : v_nb.xy;
                // Sand creeps downwind; nothing else moves the lookup.
                const float2 q_own = p + (d_own.y > 1.5 && d_own.y < 2.5 ? k_wind_dir * u_org.z * u_anim.w : float2(0, 0));
                const float2 q_nb  = p + (d_nb.y > 1.5 && d_nb.y < 2.5 ? k_wind_dir * u_org.z * u_anim.w : float2(0, 0));
                const float k_own = family_pick(u_famk, d_own.y), k_nb = family_pick(u_famk, d_nb.y);
                const float4 dt0 = u_detail.SampleLevel(u_detail_sampler, q_own / u_det.y + o_own, 0);
                const float4 dt1 = u_detail.SampleLevel(u_detail_sampler, q_nb / u_det.y + o_nb, 0);
                float dv = lerp(wown * k_own * (family_pick(dt0, d_own.y) - 0.5),
                                wnb * k_nb * (family_pick(dt1, d_nb.y) - 0.5), dt) * coarse_share;
                const float fk = (u_det.z / max(u_det.x, 1e-4)) * fine_share;
                if (fk > 0.0)
                {
                    const float4 ft0 = u_fine.SampleLevel(u_fine_sampler, q_own / u_det.w + o_own, 0);
                    const float4 ft1 = u_fine.SampleLevel(u_fine_sampler, q_nb / u_det.w + o_nb, 0);
                    dv += lerp(wown * k_own * (family_pick(ft0, d_own.y) - 0.5),
                               wnb * k_nb * (family_pick(ft1, d_nb.y) - 0.5), dt) * fk;
                }
                dv *= strength;
                dv += lerp(wown * (v_own.z - 0.5), wnb * (v_nb.z - 0.5), dt) * u_ink.w * (strength / max(u_det.x, 1e-4));
                // A gust lightens what it bends, and each blade flutters on its own inside it.
                if (u_anim.y > 0.0 || u_anim.z > 0.0)
                {
                    const float gust = gust_at(p);
                    const float tip0 = saturate((family_pick(dt0, d_own.y) - 0.5) * 4.0);
                    const float tip1 = saturate((family_pick(dt1, d_nb.y) - 0.5) * 4.0);
                    const float fl = flutter_at(p);
                    dv += lerp(wown * family_pick(u_wind, d_own.y) * (u_anim.y + u_anim.z * tip0 * fl),
                               wnb * family_pick(u_wind, d_nb.y) * (u_anim.y + u_anim.z * tip1 * fl), dt)
                        * gust * (strength / max(u_det.x, 1e-4));
                }
                dv *= painted * (1.0 - bare);
                c = saturate(c * (1.0 + 2.0 * dv));
                // The detail's relief on the mesh's light: the bumps' slope, one coarse texel apart.
                if (u_misc.z > 0.0)
                {
                    const float eps = u_det.y / (float)dwid;
                    const float b0 = bump_at(q_own, s_own, s_nb, o_own, o_nb, dt, fine_share);
                    const float bx = bump_at(q_own + float2(eps, 0), s_own, s_nb, o_own, o_nb, dt, fine_share);
                    const float by = bump_at(q_own + float2(0, eps), s_own, s_nb, o_own, o_nb, dt, fine_share);
                    const float2 bg = float2(bx - b0, by - b0) / eps * u_misc.z * dw * (strength / max(u_det.x, 1e-4));
                    bn = normalize(n + float3(-bg.x, 0.0, -bg.y));
                }
            }
            // The flat map, at the far rungs.
            if (u_detr.z > 0.0)
            {
                const float m = saturate((u_detr.z - r_px) / max(u_detr.z - u_detr.w, 1e-3));
                const float map_w = m * m * (3.0 - 2.0 * m);
                const float4 mo = map_of(cell, wi, hi);
                if (map_w > 0.0 && mo.a > 0.25)
                {
                    const float px_per_unit = 1.0 / max(fwp.x, fwp.y);
                    float3 col = mo.rgb;
                    const float4 mn = map_of(nb_cell, wi, hi);
                    if (mn.a > 0.25 && nb.x != own.x)
                        col = lerp(col, k_coast_ink, saturate(u_ink.x + 0.5 - d * px_per_unit));
                    // Rivers, on land: centre to the midpoint of each river side. Angle index
                    // a (0 E, 1 SE, 2 SW, 3 W, 4 NW, 5 NE, y south) is side (6 - a) % 6.
                    const uint bits = ((uint)round(mo.a * 255.0)) & 63u;
                    if (own.x > 0.5 && bits != 0u)
                    {
                        float best = 1e30;
                        [unroll] for (int a = 0; a < 6; ++a)
                        {
                            const uint side = (uint)((6 - a) % 6);
                            if ((bits & (1u << side)) == 0u)
                                continue;
                            const float2 e = 0.5 * k_s3 * float2(cos(a * k_sixth), sin(a * k_sixth));
                            const float h01 = saturate(dot(v, e) / dot(e, e));
                            best = min(best, length(v - e * h01));
                        }
                        col = lerp(col, k_river_ink, saturate(u_ink.y + 0.5 - best * px_per_unit));
                    }
                    c = lerp(c, col, map_w);
                    land_w *= 1.0 - map_w;
                    wet *= 1.0 - map_w;
                }
            }
        }
        // The mesh's light, against flat ground under the bake's own light. The sky's share on both sides, so flat ground stays as baked and a slope away from
        // the sun falls to the sky's cool light, not to black.
        const float3 lit_ = max(dot(bn, L), 0.0) * 0.90 + 0.90 * sky_light(bn);
        const float3 flat_ = max(u_eye.w, 0.0) * 0.90 + 0.90 * sky_light(float3(0, 1, 0));
        c *= clamp(lit_ / flat_, 0.25, 2.0);
        float shade = u_atm.y * 0.6 * cloud; // cast shadow or cloud, whichever is darker
        if (u_shade.x > 0.0 && u_shade.w < 0.5)
            shade = max(shade, u_shade.x * shadow_at(i.spos, dot(n, L)));
        c *= (1.0 - shade) * lerp(float3(1, 1, 1), float3(0.84, 0.98, 1.22), shade);
        if (u_light.w < 1.0)
            c = lift(c, u_light.w, u_misc.w > 0.5 ? land_w : 1.0);
        if (wet > 0.0 && u_water.x + u_water.y > 0.0)
        {
            float tw, th;
            u_tiles.GetDimensions(tw, th);
            const int wk = set_of(nearest_cell(p), (int)tw, (int)th);
            const float still = wk == 6 || wk == 8 || wk == 10 || wk == 16 ? 1.0 : 0.0;
            c = lerp(c, water_at(c, p, i.wpos, n, (0.501961 - i.col.r) * 2.007874, i.col.g, i.col.b, r_px,
                                    1.0 - saturate(1.6 * shade), still), wet);
        }
    }
    // Haze, from the camera's own distance out, thicker over low ground.
    const float dist = length(i.wpos - u_eye.xyz);
    const float far_ = smoothstep(0.0, 1.0, (dist - u_sky.w) / u_sky.w);
    const float low_ = 1.0 - 0.45 * saturate(i.wpos.y / max(u_atm.z, 1e-3));
    c = lerp(c, u_sky.rgb, u_atm.x * far_ * low_);
    // Half its value, so a highlight past white reaches the finishing pass.
    return float4(saturate(c * 0.5), 1.0);
}
