// slice3d_pre (fragment) - the 3D ground's geometry pass, one sample a pixel, drawn before
// the anti-aliased colour pass: what may not be averaged across an edge. Each pixel's place
// in the drape (drape.frag.hlsl reads it), and its distance along the view for the contact
// shade (slice3d_ao.frag.hlsl).
#include "slice3d.hlsli"

struct PSOut
{
    float4 coord : SV_Target0; // where this pixel lies in the drape: 16 bits an axis, 0 = none
    float  depth : SV_Target1; // distance along the view, canonical units
};

PSOut main(PSIn i)
{
    PSOut o;
    o.coord = float4(0, 0, 0, 0);
    o.depth = dot(i.wpos - u_eye.xyz, u_fwd.xyz);
    if (u_misc.x > 0.5)
    {
        const float2 duv = (i.wpos.xz + u_org.xy) * u_dmap.xy + u_dmap.zw;
        if (all(duv >= 0.0) && all(duv <= 1.0))
        {
            const uint2 q = (uint2)round(duv * 65534.0) + 1u;
            o.coord = float4(q.x >> 8, q.x & 255u, q.y >> 8, q.y & 255u) / 255.0;
        }
    }
    return o;
}
