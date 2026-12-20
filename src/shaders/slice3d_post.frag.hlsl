// slice3d_post (fragment) - THE FINISHING PASS (RENDERING.md § The 3D ground, "Smooth edges
// and soft highlights"): the anti-aliased colour, its contact shade, and highlights rolled
// off rather than clipped. The colour pass stores half its value, so light up to twice
// white reaches here.
Texture2D        u_colour         : register(t0, space2);
SamplerState     u_colour_sampler : register(s0, space2);
Texture2D<float> u_shut           : register(t1, space2);
SamplerState     u_shut_sampler   : register(s1, space2);
Texture2D<float> u_depth          : register(t2, space2);
SamplerState     u_depth_sampler  : register(s2, space2);

cbuffer post_fs : register(b0, space3)
{
    float4 u_view; // zw: the target, px
    float4 u_ao;   // x: the reach (canonical units), y: the contact shade's strength
};

struct PSIn
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

static const float k_knee = 0.78; // below it a channel is left as it is

float4 main(PSIn i) : SV_Target0
{
    const int2 px = int2(i.pos.xy), hi = int2(u_view.zw) - 1;
    float3 c = u_colour.Load(int3(px, 0)).rgb * 2.0;
    if (u_ao.y > 0.0)
    {
        // The shade over its 4x4 pattern, from neighbours at this pixel's own distance.
        const float z = u_depth.Load(int3(px, 0));
        float sum = 0.0, w = 0.0;
        [unroll] for (int y = -2; y <= 1; ++y)
            [unroll] for (int x = -2; x <= 1; ++x)
            {
                const int2 q = clamp(px + int2(x, y), int2(0, 0), hi);
                const float k = saturate(1.0 - abs(u_depth.Load(int3(q, 0)) - z) / u_ao.x) + 1e-3;
                sum += u_shut.Load(int3(q, 0)) * k;
                w += k;
            }
        const float open = sum / w;
        c *= lerp(float3(0.10, 0.12, 0.17), float3(1, 1, 1), open); // shut ground keeps a cool trace
    }
    // Highlights roll off by the brightest channel, so a hue holds.
    const float m = max(c.r, max(c.g, c.b));
    if (m > k_knee)
        c *= (k_knee + (1.0 - k_knee) * (1.0 - exp(-(m - k_knee) / (1.0 - k_knee)))) / m;
    return float4(saturate(c), 1.0);
}
