// slice3d_tree (vertex) - THE 3D GROUND's trees (RENDERING.md § The 3D ground, "Forests are
// massed trees"): one small crown mesh drawn once per tree. A tree stands only on land the
// bake painted (red's lowest bit, the land mark) and off every road and works it painted
// (blue's lowest bit, the structure mark), read at its root, so it follows the painted coast,
// river and road rather than the hex. Outputs slice3d.vert.hlsl's, so every pass draws trees
// with its own fragment shader. SDL GPU's DXIL conventions: vertex textures at t<n>/s<n>
// space0, vertex uniforms at b0 space1.

Texture2D    u_bake         : register(t0, space0);
SamplerState u_bake_sampler : register(s0, space0);

cbuffer slice_vs : register(b0, space1)
{
    float4x4 u_mvp;
    float4x4 u_sun;
    float4   u_off;
    float4   u_rect;  // the chunk: xy its corner, zw one over its size (canonical)
    float4   u_stand; // x: the share of the trees this zoom stands, y: how much wider they grow for it
};

struct VSIn
{
    float3 pos  : TEXCOORD0; // the crown mesh: one unit tall, one unit in radius, root at 0
    float2 uv   : TEXCOORD1; // x: the shade at this height of the crown
    float3 nrm  : TEXCOORD2;
    float4 col  : TEXCOORD3; // unused
    float4 root : TEXCOORD4; // the tree: its root, and its height
    float4 tint : TEXCOORD5; // its crown colour; a: its radius as a share of its height
    float4 kind : TEXCOORD6; // x: its rank (the last to stand as the view nears); y: 1 in a town
};

struct VSOut
{
    float4 pos  : SV_Position;
    float2 uv   : TEXCOORD0;
    float3 nrm  : TEXCOORD1;
    float3 wpos : TEXCOORD2;
    float4 spos : TEXCOORD3;
    float4 col  : TEXCOORD4;
};

// 1 where the bake painted standing room at canonical point q.
float room_at(float2 q, float town, int2 dim)
{
    const float2 uv = (q - u_rect.xy) * u_rect.zw;
    const int2 t = clamp(int2(uv * float2(dim)), int2(0, 0), dim - 1);
    const float4 c = u_bake.Load(int3(t, 0));
    const bool land = (((uint)round(c.r * 255.0)) & 1u) != 0u;
    const bool works = (((uint)round(c.b * 255.0)) & 1u) != 0u;
    return land && (!works || town > 0.5) ? 1.0 : 0.0;
}

VSOut main(VSIn i)
{
    uint w, h;
    u_bake.GetDimensions(w, h);
    const int2 dim = int2(w, h);
    const float town = i.kind.y;
    const float m = 0.035; // a crown's reach over a verge
    const float room = room_at(i.root.xz + float2(-m, -m), town, dim) * room_at(i.root.xz + float2(m, -m), town, dim)
                     * room_at(i.root.xz + float2(-m, m), town, dim) * room_at(i.root.xz + float2(m, m), town, dim);
    // A tree grows in as the view nears its rank, so a zoom never pops a wood into place.
    const float grown = saturate((u_stand.x * 1.1 - i.kind.x) / 0.1);
    const float tall = i.root.w * room * grown;
    const float wide = tall * i.tint.a * u_stand.y;
    const float yaw = frac(i.root.x * 37.31 + i.root.z * 17.77) * 6.2831853;
    const float cs = cos(yaw), sn = sin(yaw);
    const float2 xz = float2(i.pos.x * cs - i.pos.z * sn, i.pos.x * sn + i.pos.z * cs);

    VSOut o;
    const float4 p = float4(i.root.xyz + float3(xz.x * wide, i.pos.y * tall, xz.y * wide) + u_off.xyz, 1.0);
    o.pos  = mul(u_mvp, p);
    o.uv   = float2(0, 0);
    o.nrm  = float3(i.nrm.x * cs - i.nrm.z * sn, i.nrm.y, i.nrm.x * sn + i.nrm.z * cs);
    o.wpos = p.xyz;
    o.spos = mul(u_sun, p);
    o.col  = float4(i.tint.rgb * i.uv.x, 0.8);
    return o;
}
