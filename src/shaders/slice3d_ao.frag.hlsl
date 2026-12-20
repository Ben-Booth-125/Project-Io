// slice3d_ao (fragment) - THE CONTACT SHADE (RENDERING.md § The 3D ground, "Sky light and
// contact shade"): how much of the sky the ground and the solids near each pixel hide, from
// the geometry pass's depth. Sixteen taps on a spiral turned by a 4x4 pixel pattern; the
// finishing pass averages that pattern away. 1 = open, 0 = closed in.
Texture2D<float> u_depth         : register(t0, space2);
SamplerState     u_depth_sampler : register(s0, space2);

cbuffer post_fs : register(b0, space3)
{
    float4 u_view; // xy: half the view's width and height at distance 1; zw: the target, px
    float4 u_ao;   // x: the reach (canonical units), y: strength (0 off), z: depth of open sky
};

struct PSIn
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

float3 view_pos(int2 px)
{
    const int2 q = clamp(px, int2(0, 0), int2(u_view.zw) - 1);
    const float z = u_depth.Load(int3(q, 0));
    const float2 ndc = (float2(q) + 0.5) / u_view.zw * float2(2.0, -2.0) + float2(-1.0, 1.0);
    return float3(ndc * u_view.xy * z, z);
}

float main(PSIn i) : SV_Target0
{
    const int2 px = int2(i.pos.xy);
    const float3 p = view_pos(px);
    if (u_ao.y <= 0.0 || p.z >= u_ao.z)
        return 1.0;
    // The surface's normal, from the nearer neighbour each way so an edge does not bend it.
    const float3 l = view_pos(px - int2(1, 0)), r = view_pos(px + int2(1, 0));
    const float3 u = view_pos(px - int2(0, 1)), d = view_pos(px + int2(0, 1));
    const float3 dx = abs(l.z - p.z) < abs(r.z - p.z) ? p - l : r - p;
    const float3 dy = abs(u.z - p.z) < abs(d.z - p.z) ? p - u : d - p;
    float3 n = normalize(cross(dx, dy));
    if (dot(n, p) > 0.0)
        n = -n;
    const float reach_px = u_ao.x / (u_view.y * p.z) * 0.5 * u_view.w;
    if (reach_px < 1.5)
        return 1.0;
    const float turn = ((px.x & 3) * 4 + (px.y & 3)) / 16.0 * 6.2831853;
    float shut = 0.0;
    [loop] for (int k = 0; k < 16; ++k)
    {
        const float f = (k + 0.5) / 16.0, a = turn + k * 2.3999632;
        const int2 q = px + int2(round(float2(cos(a), sin(a)) * reach_px * f));
        const float3 v = view_pos(q) - p;
        const float len = length(v);
        // What stands above the surface hides sky; past the reach it is too far to count.
        shut += saturate(dot(v, n) / max(len, 1e-5) - 0.12) * saturate(1.0 - len / (u_ao.x * 1.5));
    }
    return saturate(1.0 - u_ao.y * shut / 16.0 * 2.2);
}
