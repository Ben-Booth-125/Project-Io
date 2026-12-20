// The 3D ground's shared fragment inputs (slice3d.frag.hlsl and slice3d_pre.frag.hlsl): the
// uniform block, laid out as ground_slice_3d.cpp's `fsu`, and the interpolants the vertex
// stage (slice3d.vert.hlsl) writes.
cbuffer slice_fs : register(b0, space3)
{
    float4 u_light;  // xyz: toward the sun (world, normalised); w: the lift gamma (1 = off)
    float4 u_sky;    // rgb: the haze colour; w: where the haze starts (canonical units)
    float4 u_eye;    // xyz: the camera (camera-relative world); w: the bake's light's height
    float4 u_shade;  // x: shadow depth (0 off), y: depth bias, z: one shadow texel, w: 1 on the backdrop
    float4 u_org;    // xy: the canonical point at the world's origin; z: the clock (s); w: 1 / framebuffer scale
    float4 u_det;    // x: detail strength (0 off), y: coarse period, z: fine strength, w: fine period
    float4 u_detr;   // x, y: drawn radii (px) the detail fades in over; z, w: the flat map's (z 0 = off)
    float4 u_ink;    // x: coast ink half-width (px), y: river ink half-width (px), z: tile edge band, w: tile tone swing
    float4 u_bump;   // each family's coarse bump height: vegetation, forest, arid, rock
    float4 u_famk;   // each family's detail strength multiplier
    float4 u_wind;   // each family's share of the wind
    float4 u_anim;   // x: a mountain tile's bump multiplier, y: a gust's brightening, z: a blade's flutter, w: sand's creep
    float4 u_dmap;   // the drape's uv = canonical * xy + zw
    float4 u_misc;   // x: 1 with a drape, y: the fine layer's bump share, z: the detail's relief on the light, w: 1 with the tile table
    float4 u_fwd;    // xyz: the camera's forward; w: the sky light's strength
    float4 u_atm;    // x: the haze's most, y: a cloud's shade, z: one unit of height in world units
    float4 u_water;  // x: the ripples, y: the surf, z: bare rock on steep ground (0 off, each)
};

struct PSIn
{
    float4 pos  : SV_Position;
    float2 uv   : TEXCOORD0;
    float3 nrm  : TEXCOORD1;
    float3 wpos : TEXCOORD2;
    float4 spos : TEXCOORD3;
    float4 col  : TEXCOORD4;
};
