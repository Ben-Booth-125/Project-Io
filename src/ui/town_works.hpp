#pragma once
// town_works.hpp - THE REMAINING BUILDING LOOKS (BL-1962, Ben 2026-12-21: every one of the 29
// mocks in tools/art/town_mocks/towns.js, keys x_*, taken as drawn). Included by town_forms.hpp
// inside its namespace, after the kit and the first nine looks; each function lays one work about
// the tile's middle, one unit to a hex's radius, and raise() then fits it to its share of the tile.
// RENDERING.md § Installations owns which type takes which look.

inline opts O(col roof, col wall, float st = 0, float rim = 0, float rot = 0, float z0 = 0)
{
    opts o; o.roof = hex(roof); o.wall = hex(wall); o.st = st; o.rim = rim; o.rot = rot; o.z0 = z0;
    return o;
}
inline void pipe_run(kit& K, std::initializer_list<vec> pts, float z, float w, col c)
{
    const vec* a = pts.begin();
    for (std::size_t i = 0; i + 1 < pts.size(); ++i)
        K.beam(a[i], z, a[i + 1], z, w, hex(c));
}
inline void yard(kit& K, float x, float y, float hw, float hd, col c, col edge = 0)
{
    if (edge)
        K.edged(x, y, hw, hd, 0, c, edge);
    else
        K.rect(x, y, hw, hd, 0, hex(c), 0.95f);
}
inline void lane(kit& K, std::initializer_list<vec> pts, float w, col c) { K.road(path(pts), w, c); }
inline void ring_line(kit& K, float x, float y, float rx, float ry, float w, col c, float a = 0.95f)
{
    for (int i = 0; i < 40; ++i)
    {
        const float t0 = i / 40.0f * k_tau, t1 = (i + 1) / 40.0f * k_tau;
        K.line({ x + std::cos(t0) * rx, y + std::sin(t0) * ry }, { x + std::cos(t1) * rx, y + std::sin(t1) * ry }, w, hex(c), a);
    }
}
inline void truck(kit& K, float x, float y, float r, col c)
{
    const frame T(x, y, r);
    K.box(T(0, 0), 0.045f, 0.012f, 0.022f, O(0xd8d8d4, 0xc4c4be, 0, 0, r));
    K.box(T(0.058f, 0), 0.013f, 0.012f, 0.020f, O(c, c, 0, 0, r));
}
inline void fence(kit& K, std::initializer_list<vec> pts, int posts, float h = 0.03f)
{
    const vec* a = pts.begin();
    for (std::size_t i = 0; i + 1 < pts.size(); ++i)
    {
        K.line(a[i], a[i + 1], 0.006f, hex(0x4a4844), 0.9f);
        for (int k = 0; k < posts; ++k)
        {
            const float t = static_cast<float>(k) / posts;
            const vec v{ a[i].x + (a[i + 1].x - a[i].x) * t, a[i].y + (a[i + 1].y - a[i].y) * t };
            K.beam(v, 0, v, h, 0.002f, hex(0x4a4844));
        }
    }
}

// ---- Extraction --------------------------------------------------------------------------

inline void quarry(kit& K)
{
    K.blob(-0.05f, 0, 0.70f, 0xb3ab9a, 0.9f, 0.06f);
    K.dig(-0.2f, 0, 0.56f, 0.24f, 5, 1.0f, 0.68f);
    for (int i = 0; i < 5; ++i)
    {
        const float w = 0.56f - i * 0.09f, d = 0.38f - i * 0.06f;
        K.rect(-0.2f, 0, w, d, 0, hex(i % 2 ? 0xc2bba8 : 0xa59d8c), 0.6f);
        K.rect(-0.2f, -d + 0.01f, w, 0.012f, 0, hex(0x7d766a), 0.7f); // the cut face
    }
    lane(K, { { 0.40f, 0.05f }, { 0.7f, 0.3f }, { 0.86f, 0.42f } }, 0.055f, 0xb4ab98);
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 4; ++i)
            K.box(0.50f + i * 0.07f, -0.30f + j * 0.07f, 0.026f, 0.026f, 0.03f + 0.02f * ((i + j) % 2), O(0xd8d2c2, 0xc4bca8));
    K.box(0.62f, 0.16f, 0.08f, 0.06f, 0.12f, O(0x8a9092, 0x9a8e7a, 0.05f));
    K.beam({ 0.54f, 0.14f }, 0.12f, { 0.12f, 0.02f }, 0.03f, 0.016f, hex(0x6f7478), 0.006f);
    K.heap(0.72f, -0.02f, 0.09f, 0.07f, 0xc9c1ae);
    K.heap(-0.78f, 0.44f, 0.12f, 0.07f, 0x9a9282);
}

inline void oil_field(kit& K)
{
    const auto jack = [&](float x, float y, float r) {
        const frame T(x, y, r);
        K.blob(x, y, 0.07f, 0x7a6a52, 0.9f);
        K.box(T(0, 0), 0.04f, 0.014f, 0.012f, O(0x555a5e, 0x4a4e52, 0, 0, r));
        K.beam(T(0, 0), 0.012f, T(0.005f, 0), 0.07f, 0.006f, hex(0x3c4044));
        K.beam(T(-0.06f, 0), 0.07f, T(0.06f, 0), 0.075f, 0.007f, hex(0x2f3236));
        K.box(T(0.07f, 0), 0.012f, 0.010f, 0.018f, O(0xc98f30, 0xb07a28, 0, 0, r, 0.06f));
        K.box(T(-0.06f, 0), 0.016f, 0.012f, 0.016f, O(0x3c4044, 0x3c4044, 0, 0, r, 0.02f));
    };
    for (const auto& j : std::initializer_list<std::array<float, 3>>{ { -0.62f, -0.36f, 0.3f }, { -0.18f, -0.52f, 1.2f }, { 0.30f, -0.40f, 0.7f }, { -0.50f, 0.10f, 2.0f }, { 0.02f, -0.08f, 0.4f }, { 0.62f, -0.06f, 1.6f }, { -0.86f, -0.10f, 0.9f } })
    {
        jack(j[0], j[1], j[2]);
        K.line({ j[0], j[1] }, { j[0] * 0.5f, 0.38f }, 0.006f, hex(0x3c3a36), 0.7f);
    }
    yard(K, 0.40f, 0.22f, 0.26f, 0.12f, 0x8a7e66, 0x5c5448);
    for (int i = 0; i < 4; ++i)
        K.cyl(0.22f + i * 0.12f, 0.22f, 0.05f, 0.07f, 0, 0, hex(0xd8d4ca), hex(0xc8c2b4), -1, 0, 22);
    K.lattice(-0.30f, 0.28f, 0.04f, 0.30f, 0.012f, 0x8a4a34, 6);
    K.box(-0.62f, 0.28f, 0.06f, 0.04f, 0.04f, O(0x8f979b, 0x9a9284, 0.04f));
}

inline void waterworks(kit& K)
{
    yard(K, -0.30f, -0.16f, 0.36f, 0.24f, 0x8f8a7a, 0x6f6a5e);
    for (const vec v : { vec{ -0.48f, -0.26f }, vec{ -0.12f, -0.26f }, vec{ -0.48f, -0.04f }, vec{ -0.12f, -0.04f } })
    {
        K.rect(v.x, v.y, 0.14f, 0.08f, 0, hex(0xb8b2a2), 1.0f);
        K.rect(v.x, v.y, 0.12f, 0.06f, 0, hex(0x34545c), 1.0f);
    }
    K.cyl(0.36f, -0.12f, 0.13f, 0.03f, 0, 0, hex(0x34545c), hex(0xb0aa9a), -1, 0, 28);
    K.lattice(0.44f, 0.20f, 0.05f, 0.30f, 0.04f, 0x7a8288, 5);
    K.cyl(0.44f, 0.20f, 0.075f, 0.09f, 2, 0.03f, hex(0x8a9294), hex(0xc6ccce), -1, 0.30f, 22);
    K.gable(0.06f, 0.22f, 0.10f, 0.05f, 0.06f, 0.04f, O(0x7a5a48, 0xb08a6a, 0.05f));
    pipe_run(K, { { 0.06f, 0.17f }, { 0.06f, 0.02f }, { 0.26f, -0.06f } }, 0.01f, 0.008f, 0x5a6266);
    K.take(0, 0, 0.5f);
    K.trees(22, 0.9f, 0.03f, 0.045f, t_round, t_round, 0.7f);
}

inline void timber_camp(kit& K)
{
    K.blob(0, 0, 0.58f, 0x7d6c4c, 0.95f, 0.2f);
    lane(K, { { 0.0f, 0.1f }, { 0.4f, 0.5f }, { 0.5f, 0.74f } }, 0.05f, 0x8f7c5a);
    for (int i = 0; i < 40; ++i)
    {
        const float t = K.rr(0, k_tau), d = K.rr(0.25f, 0.58f);
        K.cyl(std::cos(t) * d, std::sin(t) * d, 0.010f, 0.012f, 0, 0, hex(0xc4a474), hex(0x6a5238), -1, 0, 8);
    }
    K.gable(-0.12f, -0.02f, 0.16f, 0.07f, 0.07f, 0.05f, O(0x6f6d6a, 0x8a6644, 0.05f));
    K.gable(-0.12f, -0.02f, 0.05f, 0.04f, 0.03f, 0.02f, O(0x5a5856, 0x6a5238, 0, 0, 0, 0.12f));
    K.stack(-0.30f, -0.06f, 0.20f, 0.016f, 0x5a5650);
    K.logs(0.18f, -0.20f, 7, 0.08f, 0.1f); K.logs(0.22f, 0.00f, 6, 0.07f, 0.1f); K.logs(-0.36f, 0.22f, 5, 0.06f, -0.2f);
    K.box(0.36f, 0.26f, 0.05f, 0.016f, 0.022f, O(0x3f6a8a, 0x355c7a, 0, 0, 0.9f));
    K.take(0, 0, 0.6f);
    K.trees(40, 0.95f, 0.035f, 0.06f, t_fir, t_fir, 0.66f);
}

inline void plantation(kit& K)
{
    for (int j = 0; j < 6; ++j)
    {
        const float y = -0.62f + j * 0.17f;
        K.rows(-0.18f, y, 0.56f - std::fabs(j - 2.5f) * 0.04f, 0.07f, 0.04f, 0x7a6a40, 0x3e6a2a, 5);
        K.rect(-0.19f, y + 0.08f, 0.61f, 0.008f, 0, hex(0x5a4a30), 0.7f); // the terrace lip
    }
    lane(K, { { 0.55f, -0.7f }, { 0.58f, 0 }, { 0.50f, 0.74f } }, 0.045f, 0xa88a5c);
    K.gable(0.78f, -0.20f, 0.06f, 0.16f, 0.05f, 0.04f, O(0x9aa0a2, 0xa8865c));
    for (int i = 0; i < 4; ++i)
        K.rect(0.78f, 0.06f + i * 0.07f, 0.08f, 0.025f, 0, hex(0x9a6a3c), 0.9f);
    K.hip(0.80f, 0.44f, 0.08f, 0.06f, 0.05f, 0.05f, O(0xa65a3c, 0xe0d8c6, 0.05f));
    for (int i = 0; i < 8; ++i)
        K.tree(K.rr(-0.25f, 0.15f), K.rr(-0.25f, 0.2f), K.rr(0.04f, 0.06f), t_palm);
}

inline void peat_cutting(kit& K)
{
    for (int i = 0; i < 6; ++i)
    {
        const float x = -0.62f + i * 0.2f;
        K.dig(x, -0.07f, 0.43f, 0.03f, 1, 0.14f, 1.0f);
        K.rect(x, -0.07f, 0.06f, 0.43f, 0, hex(0x3a2c22), 0.95f);
        for (int k = 0; k < 6; ++k)
            K.box(x + 0.10f, -0.42f + k * 0.14f, 0.022f, 0.014f, 0.018f + 0.012f * (k % 2), O(0x4a3a2c, 0x3e3024, 0, 0, 0.1f));
    }
    K.gable(0.62f, 0.40f, 0.08f, 0.05f, 0.05f, 0.035f, O(0x7a6a52, 0x9a8a70, 0.05f));
    K.box(0.44f, 0.42f, 0.04f, 0.02f, 0.03f, O(0x6a7a4a, 0x5a6a3a));
}

inline void trapping_lodge(kit& K)
{
    K.pond(0.50f, 0.42f, 0.26f, 1.0f);
    K.blob(-0.05f, 0, 0.30f, 0x7d7058, 0.9f);
    K.gable(-0.10f, -0.06f, 0.09f, 0.06f, 0.05f, 0.05f, O(0x4f5548, 0x765538, 0.05f));
    K.gable(0.12f, 0.10f, 0.05f, 0.04f, 0.04f, 0.035f, O(0x5f5a4c, 0x8a6644, 0, 0, 0.4f));
    K.stack(-0.16f, -0.10f, 0.13f, 0.010f, 0x6a625a);
    for (int r = 0; r < 3; ++r)
    {
        const float x = -0.30f + r * 0.10f, y = 0.14f;
        K.beam({ x, y - 0.06f }, 0, { x, y - 0.06f }, 0.06f, 0.004f, hex(0x6a5238));
        K.beam({ x, y + 0.06f }, 0, { x, y + 0.06f }, 0.06f, 0.004f, hex(0x6a5238));
        K.beam({ x, y - 0.06f }, 0.06f, { x, y + 0.06f }, 0.06f, 0.004f, hex(0x6a5238));
        for (int k = 0; k < 3; ++k)
            K.box(x, y - 0.04f + k * 0.04f, 0.004f, 0.014f, 0.02f, O(0x9a7a54, 0x8a6a44, 0, 0, 0, 0.035f));
    }
    K.boat(0.36f, 0.30f, 0.5f);
    K.beam({ 0.28f, 0.24f }, 0.03f, { 0.40f, 0.34f }, 0.03f, 0.012f, hex(0x8a6a48));
    K.take(0, 0, 0.36f);
    K.trees(40, 0.95f, 0.035f, 0.06f, t_fir, t_fir, 0.4f);
}

// ---- Processing --------------------------------------------------------------------------

inline void fuel_works(kit& K)
{
    K.blob(0, 0, 0.62f, 0x6e665a, 0.95f, 0.08f);
    K.box(-0.20f, -0.22f, 0.42f, 0.06f, 0.10f, O(0x3f3a36, 0x7a4a3a, 0.05f));
    for (int i = 0; i < 12; ++i)
        K.cyl(-0.58f + i * 0.07f, -0.22f, 0.010f, 0.03f, 3, 0, hex(0x1c1a19), hex(0x3a3634), -1, 0.10f, 8);
    K.stack(0.30f, -0.26f, 0.44f, 0.03f, 0x7a4a3a);
    for (const auto& g : std::initializer_list<std::array<float, 3>>{ { -0.36f, 0.12f, 0.15f }, { 0.04f, 0.14f, 0.12f } })
    {
        K.lattice(g[0], g[1], g[2], 0.16f, g[2], 0x7a8288, 6);
        K.cyl(g[0], g[1], g[2] * 0.94f, 0.14f, 0, 0, hex(0x6f7a6a), hex(0x7d8a76), -1, 0, 30);
    }
    K.box(0.42f, 0.08f, 0.10f, 0.08f, 0.08f, O(0x8f979b, 0x9a8a74, 0.04f));
    K.heap(0.62f, -0.12f, 0.12f, 0.07f, 0x2a2826);
    pipe_run(K, { { -0.20f, -0.14f }, { -0.20f, 0.02f }, { 0.30f, 0.02f } }, 0.06f, 0.010f, 0x5a5e62);
}

inline void construction_yard(kit& K)
{
    yard(K, 0, 0, 0.62f, 0.40f, 0xa49a84, 0x7a705e);
    const auto crane = [&](float x, float y, float a, float h) {
        K.lattice(x, y, 0.018f, h, 0.018f, 0xd9a03c, 8);
        K.beam({ x - std::cos(a) * 0.10f, y - std::sin(a) * 0.10f }, h, { x + std::cos(a) * 0.42f, y + std::sin(a) * 0.42f }, h, 0.010f, hex(0xd9a03c));
        K.box(x - std::cos(a) * 0.10f, y - std::sin(a) * 0.10f, 0.025f, 0.025f, 0.03f, O(0x6f6d6a, 0x5f5d5c, 0, 0, 0, h - 0.03f));
        K.beam({ x + std::cos(a) * 0.32f, y + std::sin(a) * 0.32f }, h, { x + std::cos(a) * 0.32f, y + std::sin(a) * 0.32f }, h * 0.4f, 0.002f, hex(0x2a2a2a));
    };
    crane(-0.30f, -0.10f, 0.3f, 0.40f);
    crane(0.30f, 0.10f, 2.6f, 0.34f);
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 6; ++i)
        {
            const float z = 0.008f + (i % 2) * 0.008f;
            K.beam({ -0.52f + i * 0.02f, 0.12f + j * 0.05f }, z, { -0.10f + i * 0.02f, 0.12f + j * 0.05f }, z, 0.006f, hex(j == 1 ? 0x8a5a44 : 0x7a7e82));
        }
    for (int i = 0; i < 2; ++i)
    {
        K.lattice(0.40f + i * 0.10f, -0.24f, 0.03f, 0.08f, 0.03f, 0x8a8f92, 2);
        K.cyl(0.40f + i * 0.10f, -0.24f, 0.04f, 0.14f, 2, 0.03f, hex(0xc8cac6), hex(0xd4d6d2), -1, 0.08f);
    }
    K.box(0.02f, -0.26f, 0.10f, 0.05f, 0.04f, O(0xd6d2c8, 0xc9c1b0, 0.04f));
    for (int i = 0; i < 3; ++i)
        K.box(-0.06f + i * 0.10f, 0.30f, 0.03f, 0.016f, 0.022f, O(0xc98f30, 0xb07a28));
}

inline void chemical_works(kit& K)
{
    yard(K, 0, 0, 0.64f, 0.42f, 0x9a9486, 0x6f6a5e);
    static constexpr float X4[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
    for (const vec v : { vec{ -0.46f, -0.22f }, vec{ -0.24f, -0.22f }, vec{ -0.46f, 0.02f } })
    {
        for (int i = 0; i < 4; ++i)
        {
            const vec l{ v.x + X4[i][0] * 0.05f, v.y + X4[i][1] * 0.05f };
            K.beam(l, 0, l, 0.07f, 0.005f, hex(0x8a8f92));
        }
        K.cyl(v.x, v.y, 0.085f, 0.02f, 1, 0.085f, hex(0xe4e6e2), hex(0xd0d2ce), 0.085f, 0.06f, 22);
    }
    for (int i = 0; i < 4; ++i)
        K.cyl(0.06f + i * 0.09f, -0.20f, 0.028f - i * 0.003f, 0.30f - i * 0.04f, 1, 0.02f, hex(0xb4b8b8), hex(0xc4c8c6));
    const col runs[3] = { 0xb0523a, 0x8a9a8a, 0xd9a03c };
    for (int k = 0; k < 3; ++k)
        pipe_run(K, { { -0.60f, 0.20f + k * 0.015f }, { 0.56f, 0.20f + k * 0.015f } }, 0.05f, 0.006f, runs[k]);
    for (int i = 0; i < 6; ++i)
        K.beam({ -0.56f + i * 0.22f, 0.215f }, 0, { -0.56f + i * 0.22f, 0.215f }, 0.05f, 0.006f, hex(0x6f7478));
    K.box(0.40f, 0.04f, 0.14f, 0.08f, 0.08f, O(0xc4c8c6, 0xa8aeb0, 0.04f));
    K.stack(0.58f, -0.30f, 0.40f, 0.012f, 0xc2b8aa);
    K.cyl(0.58f, -0.30f, 0.016f, 0.012f, 3, 0, hex(0x1c1a19), hex(0xd98a3c), -1, 0.40f);
}

inline void refinery(kit& K)
{
    yard(K, -0.05f, 0, 0.66f, 0.44f, 0xa8a294);
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 4; ++i)
        {
            const float x = 0.14f + i * 0.13f, y = 0.06f + j * 0.18f;
            K.blob(x, y, 0.07f, 0x8a8478, 0.8f);
            K.cyl(x, y, 0.055f, 0.05f, 0, 0, hex(0xe9e6dc), hex(0xd8d4ca), -1, 0, 24);
        }
    for (const auto& t : std::initializer_list<std::array<float, 4>>{ { -0.44f, -0.24f, 0.46f, 0.030f }, { -0.34f, -0.26f, 0.38f, 0.024f }, { -0.24f, -0.22f, 0.52f, 0.034f }, { -0.14f, -0.26f, 0.30f, 0.022f } })
    {
        K.cyl(t[0], t[1], t[3], t[2], 1, t[3] * 0.7f, hex(0xb4b8b8), hex(0xc4c8c6));
        K.beam({ t[0] + t[3], t[1] }, t[2] * 0.3f, { t[0] + t[3] + 0.01f, t[1] }, t[2] * 0.9f, 0.003f, hex(0x6f7478));
    }
    K.lattice(-0.36f, 0.12f, 0.10f, 0.14f, 0.10f, 0x7a8288, 4);
    for (int k = 0; k < 4; ++k)
        pipe_run(K, { { -0.56f, 0.02f + k * 0.016f }, { 0.0f, 0.02f + k * 0.016f }, { 0.06f, 0.14f } }, 0.07f, 0.006f, 0x8f979b);
    K.stack(-0.58f, 0.32f, 0.46f, 0.012f, 0xb0b4b4);
    K.cyl(-0.58f, 0.32f, 0.018f, 0.02f, 3, 0, hex(0x1c1a19), hex(0xe0a145), -1, 0.46f);
}

inline void electronics_campus(kit& K)
{
    lane(K, { { 0.0f, 0.74f }, { 0.0f, 0.46f }, { 0.02f, 0.1f } }, 0.045f, 0x9a9890);
    K.rect(-0.40f, 0.22f, 0.22f, 0.12f, 0, hex(0x7a7a78), 0.95f);
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 9; ++i)
            if (K.R() < 0.7f)
                K.box(-0.58f + i * 0.045f, 0.14f + j * 0.08f, 0.014f, 0.022f, 0.014f, O(K.pick({ 0xd8dcde, 0x3f6a8a, 0xb0523a, 0x2f2f2f }), 0x5a5e62));
    K.box(-0.22f, -0.22f, 0.30f, 0.14f, 0.07f, O(0xe4e6e6, 0xd4d8d8, 0.07f, 0.006f));
    K.box(0.32f, -0.18f, 0.18f, 0.12f, 0.07f, O(0xe4e6e6, 0xd4d8d8, 0.07f, 0.006f));
    K.box(0.26f, 0.16f, 0.10f, 0.08f, 0.18f, O(0xc4c8c6, 0x7aa4b8, 0.036f, 0.006f));
    for (int i = 0; i < 6; ++i)
        K.box(-0.44f + i * 0.08f, -0.22f, 0.018f, 0.018f, 0.016f, O(0xb4b8b8, 0x9aa0a2, 0, 0, 0, 0.07f));
    K.take(0, 0, 0.45f);
    K.trees(26, 0.9f, 0.03f, 0.045f, t_round, t_round, 0.72f);
}

inline void fabrication_hall(kit& K)
{
    yard(K, 0, 0, 0.66f, 0.44f, 0xaaa69c, 0x7a766c);
    K.box(-0.16f, -0.12f, 0.40f, 0.20f, 0.13f, O(0xeceeee, 0xdadede, 0, 0.008f));
    for (int i = 0; i < 8; ++i)
        K.box(-0.50f + i * 0.097f, -0.12f, 0.012f, 0.20f, 0.006f, O(0x9cc4d4, 0x9cc4d4, 0, 0, 0, 0.13f));
    K.box(-0.16f, 0.085f, 0.22f, 0.008f, 0.10f, O(0x3a4048, 0x2a3038));
    K.box(0.42f, -0.18f, 0.08f, 0.10f, 0.26f, O(0xd8dcde, 0xc4c8cc, 0.05f));
    K.lattice(0.42f, 0.20f, 0.08f, 0.16f, 0.06f, 0xd0d4d6, 4);
    K.rect(0.42f, 0.20f, 0.12f, 0.12f, 0, hex(0x8a8a86), 1.0f);
    K.cyl(0.42f, 0.20f, 0.03f, 0.10f, 2, 0.04f, hex(0xe4e6e6), hex(0xe4e6e6));
    for (int i = 0; i < 3; ++i)
        K.box(0.04f + i * 0.12f, 0.30f, 0.04f, 0.018f, 0.026f, O(0xe4e6e6, 0xc4c8c6));
}

inline void fusion_station(kit& K)
{
    K.blob(0, 0, 0.60f, 0x8f8a78, 0.95f, 0.06f, 0.04f, 1, 0.8f);
    K.cyl(-0.20f, -0.08f, 0.24f, 0.10f, 1, 0.12f, hex(0xe4e6e2), hex(0xc4c6c2), -1, 0, 40);
    K.box(0.18f, -0.16f, 0.14f, 0.07f, 0.12f, O(0x8f979b, 0xa8aeb0, 0.05f, 0.008f));
    K.box(0.18f, 0.02f, 0.08f, 0.05f, 0.07f, O(0xa4a8a8, 0x8f979b, 0.04f));
    yard(K, 0.46f, 0.14f, 0.16f, 0.12f, 0x8a8a7e, 0x5a5a52);
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 4; ++i)
            K.box(0.36f + i * 0.07f, 0.06f + j * 0.07f, 0.012f, 0.012f, 0.04f, O(0x6f7478, 0x8a8f92));
    K.lattice(0.70f, 0.40f, 0.03f, 0.24f, 0.006f, 0x8a8f92, 4);
    K.take(0, 0, 0.62f);
    K.trees(18, 0.92f, 0.03f, 0.045f, t_round, t_round, 0.78f);
}

// ---- Logistics, trade and space ------------------------------------------------------------

/// A port is drawn with its water to the south (+y); raise() turns it to face its sea.
inline void harbour(kit& K)
{
    for (const float x : { -0.40f, 0.30f })
        K.rect(x, 0.30f, 0.10f, 0.24f, 0, hex(0x8f8a80), 1.0f);
    K.rect(0, -0.02f, 0.66f, 0.14f, 0, hex(0x9a958a), 1.0f);
    for (int i = 0; i < 3; ++i)
        K.gable(-0.44f + i * 0.30f, -0.04f, 0.12f, 0.06f, 0.06f, 0.03f, O(i == 1 ? 0x9c5d42 : 0xb4bcc0, 0x8a8478));
    const auto crane = [&](float x, float y) {
        for (const float dx : { -0.03f, 0.03f })
            for (const float dy : { -0.04f, 0.04f })
                K.beam({ x + dx, y + dy }, 0, { x + dx, y + dy }, 0.14f, 0.005f, hex(0xd98a3c));
        K.beam({ x, y - 0.12f }, 0.15f, { x, y + 0.22f }, 0.15f, 0.008f, hex(0xd98a3c));
    };
    crane(-0.30f, 0.24f); crane(-0.50f, 0.40f); crane(0.40f, 0.26f);
    K.box(-0.18f, 0.40f, 0.05f, 0.22f, 0.03f, O(0x5a6a7a, 0x3a4a5a));
    for (int i = 0; i < 5; ++i)
        K.box(-0.18f, 0.26f + i * 0.06f, 0.03f, 0.02f, 0.02f, O(K.pick({ 0xb0523a, 0x3f6a8a, 0xc98f30 }), 0x555555, 0, 0, 0, 0.03f));
    K.box(0.16f, 0.44f, 0.04f, 0.16f, 0.025f, O(0x8a3a30, 0x2f3a44));
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 2; ++i)
            K.box(0.36f + i * 0.06f, 0.48f + j * 0.05f, 0.02f, 0.02f, 0.02f, O(K.pick({ 0xb0523a, 0x3f6a8a, 0x8a9a8a }), 0x555555));
}

inline void launch_site(kit& K)
{
    K.blob(-0.10f, -0.10f, 0.30f, 0x9a968c, 1.0f, 0.02f);
    K.cyl(-0.10f, -0.10f, 0.22f, 0.02f, 0, 0, hex(0xb4b2aa), hex(0x8a887e), -1, 0, 36);
    K.dig(-0.10f, 0.17f, 0.17f, 0.05f, 1, 0.25f, 1.0f); // the flame trench
    K.rect(-0.10f, 0.17f, 0.04f, 0.17f, 0, hex(0x3a3634), 0.9f);
    K.blob(-0.10f, 0.30f, 0.08f, 0x3a3634, 0.8f);
    K.cyl(-0.10f, -0.10f, 0.035f, 0.50f, 2, 0.10f, hex(0xe4e6e6), hex(0xe9ecee), -1, 0.02f, 18);
    K.cyl(-0.10f, -0.10f, 0.036f, 0.03f, 0, 0, hex(0x2a2a2a), hex(0x2a2a2a), -1, 0.30f, 18);
    K.lattice(0.00f, -0.10f, 0.03f, 0.58f, 0.03f, 0xb0523a, 10);
    K.beam({ 0.0f, -0.10f }, 0.40f, { -0.07f, -0.10f }, 0.40f, 0.006f, hex(0xb0523a));
    K.box(0.44f, -0.10f, 0.14f, 0.12f, 0.44f, O(0xd8dcde, 0xc4c8cc, 0.07f));
    K.box(0.44f, 0.03f, 0.07f, 0.004f, 0.38f, O(0x6f7478, 0x6f7478));
    for (int i = 0; i < 3; ++i)
        K.cyl(0.24f + i * 0.08f, 0.30f, 0.03f, 0.05f, 1, 0.02f, hex(0xe4e6e6), hex(0xd4d6d6));
}

inline void truck_depot(kit& K)
{
    yard(K, 0, 0, 0.64f, 0.40f, 0x8a8880, 0x5f5e58);
    K.box(-0.10f, -0.12f, 0.38f, 0.08f, 0.07f, O(0xc4c8c6, 0x6f8a96, 0, 0.004f));
    for (int i = 0; i < 12; ++i)
    {
        const float x = -0.44f + i * 0.062f;
        K.box(x, -0.205f, 0.018f, 0.004f, 0.045f, O(0x3a3a3a, 0x3a3a3a));
        K.box(x, -0.035f, 0.018f, 0.004f, 0.045f, O(0x3a3a3a, 0x3a3a3a));
    }
    for (int i = 0; i < 9; ++i)
        if (K.R() < 0.8f) truck(K, -0.44f + i * 0.062f, -0.29f, -k_quarter, K.pick({ 0xb0523a, 0x3f6a8a, 0xc98f30 }));
    for (int i = 0; i < 7; ++i)
        if (K.R() < 0.7f) truck(K, -0.40f + i * 0.062f, 0.03f, k_quarter, K.pick({ 0xb0523a, 0x3f6a8a, 0x2f2f2f }));
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 6; ++i)
            if (K.R() < 0.75f) truck(K, 0.10f + i * 0.05f, 0.20f + j * 0.12f, k_quarter, K.pick({ 0xb0523a, 0x3f6a8a, 0xe4e6e6 }));
    K.box(-0.44f, 0.24f, 0.10f, 0.06f, 0.004f, O(0xe9e6dc, 0xd04a3a, 0, 0, 0, 0.05f));
    for (const float x : { -0.52f, -0.36f })
        K.beam({ x, 0.24f }, 0, { x, 0.24f }, 0.05f, 0.006f, hex(0xc4c4be));
    K.box(0.48f, -0.14f, 0.06f, 0.05f, 0.05f, O(0xd6d2c8, 0xc9c1b0, 0.04f));
}

inline void marketplace(kit& K)
{
    lane(K, { { 0.0f, 0.36f }, { 0.0f, -0.74f } }, 0.05f, 0xa79c86);
    K.rect(-0.30f, 0.02f, 0.24f, 0.18f, 0, hex(0xc8bea8), 1.0f);
    K.box(-0.30f, -0.04f, 0.18f, 0.10f, 0.14f, O(0x8a9294, 0xd8d0bc, 0.07f, 0.008f));
    K.dome(-0.30f, -0.04f, 0.07f, 0.06f, hex(0x6f8a7a), 0.14f);
    for (int i = 0; i < 6; ++i)
        K.cyl(-0.44f + i * 0.056f, 0.085f, 0.008f, 0.10f, 0, 0, hex(0xe4dccc), hex(0xe4dccc), -1, 0, 8);
    K.box(-0.30f, 0.085f, 0.17f, 0.016f, 0.012f, O(0xd8d0bc, 0xd8d0bc, 0, 0, 0, 0.10f));
    K.gable(0.26f, -0.10f, 0.18f, 0.10f, 0.05f, 0.07f, O(0x9cb0b4, 0xb0a99c, 0.05f));
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 6; ++i)
            K.box(0.12f + i * 0.055f, 0.12f + j * 0.06f, 0.020f, 0.018f, 0.025f, O(K.pick({ 0xb0523a, 0xc98f30, 0x3f6a8a, 0x6f8a3c }), 0xd8d0bc));
    for (int i = 0; i < 3; ++i)
        K.box(-0.30f + i * 0.26f, -0.42f, 0.11f, 0.07f, 0.08f, O(0x8d877e, 0x8c6a58, 0.04f));
    K.take(0, 0, 0.5f);
    K.trees(16, 0.92f, 0.03f, 0.045f, t_round, t_round, 0.8f);
}

inline void railway_station(kit& K)
{
    K.rect(0, -0.02f, 0.80f, 0.20f, 0, hex(0x8a8478), 0.95f);
    for (const float y : { -0.16f, -0.08f, 0.04f, 0.12f })
    {
        K.rect(0, y, 0.80f, 0.025f, 0, hex(0x6a625a), 0.9f);
        for (const float d : { -0.012f, 0.012f })
            K.beam({ -0.80f, y + d }, 0.006f, { 0.80f, y + d }, 0.006f, 0.003f, hex(0x8f979b));
    }
    for (const float y : { -0.02f, 0.19f })
    {
        K.box(0, y, 0.50f, 0.025f, 0.012f, O(0xb8b0a0, 0x9a9284));
        K.box(0, y, 0.44f, 0.03f, 0.004f, O(0x7a8288, 0x6a7278, 0, 0, 0, 0.06f));
        for (int i = 0; i < 6; ++i)
            K.beam({ -0.40f + i * 0.16f, y }, 0, { -0.40f + i * 0.16f, y }, 0.06f, 0.004f, hex(0x6a7278));
    }
    K.hip(0, 0.30f, 0.16f, 0.06f, 0.08f, 0.05f, O(0x6f6d6a, 0xb46a4a, 0.05f));
    K.box(0, 0.30f, 0.025f, 0.025f, 0.14f, O(0x5a5856, 0xb46a4a));
    K.gable(0.56f, -0.30f, 0.12f, 0.05f, 0.06f, 0.04f, O(0x8d877e, 0x8c6a58));
    for (int i = 0; i < 5; ++i)
        K.box(-0.30f + i * 0.07f, -0.16f, 0.03f, 0.014f, 0.02f, O(0x7a4a3a, 0x5a3a2c));
}

inline void astronaut_centre(kit& K)
{
    K.cyl(-0.32f, -0.12f, 0.16f, 0.05f, 0, 0, hex(0xd8dcde), hex(0xb4b8bc), -1, 0, 36);
    K.cyl(-0.32f, -0.12f, 0.04f, 0.09f, 0, 0, hex(0xe4e6e6), hex(0xc4c8cc), -1, 0.05f);
    K.box(0.14f, -0.20f, 0.18f, 0.10f, 0.08f, O(0x9cc4d4, 0xd4d8d8, 0.08f));
    K.box(0.22f, 0.14f, 0.12f, 0.08f, 0.20f, O(0xc4c8c6, 0x7aa4b8, 0.04f, 0.006f));
    K.rect(-0.30f, 0.24f, 0.14f, 0.08f, 0, hex(0x7a7a78), 1.0f);
    K.cyl(-0.30f, 0.24f, 0.03f, 0.05f, 2, 0.03f, hex(0xe4e6e6), hex(0xd4d6d6));
    for (int i = 0; i < 3; ++i)
        K.cyl(0.48f, -0.30f + i * 0.1f, 0.016f, 0.14f, 0, 0, hex(0xd8d4ca), hex(0xe4e6e6));
    K.take(0, 0, 0.5f);
    K.trees(20, 0.9f, 0.03f, 0.045f, t_round, t_round, 0.74f);
}

// ---- Civic -------------------------------------------------------------------------------

inline void research_institute(kit& K)
{
    K.box(-0.20f, -0.10f, 0.22f, 0.08f, 0.12f, O(0xc4c8c6, 0xd8d4c8, 0.06f, 0.006f));
    K.box(0.12f, -0.18f, 0.08f, 0.14f, 0.09f, O(0xc4c8c6, 0xd8d4c8, 0.06f, 0.006f));
    for (int i = 0; i < 5; ++i)
        K.box(-0.36f + i * 0.08f, -0.10f, 0.012f, 0.012f, 0.02f, O(0x9aa0a2, 0x8a9092, 0, 0, 0, 0.12f));
    K.cyl(-0.40f, 0.20f, 0.07f, 0.06f, 1, 0.06f, hex(0xe4e6e2), hex(0xd8d4c8));
    K.box(-0.40f, 0.20f, 0.012f, 0.07f, 0.002f, O(0x3a3a3a, 0x3a3a3a, 0, 0, 0, 0.125f));
    K.lattice(0.40f, 0.16f, 0.03f, 0.10f, 0.02f, 0x9aa0a2, 3);
    K.cyl(0.40f, 0.16f, 0.14f, 0.01f, 3, 0, hex(0xdfe2e2), hex(0xe4e6e6), 0.02f, 0.10f, 28);
    K.beam({ 0.40f, 0.16f }, 0.11f, { 0.40f, 0.16f }, 0.20f, 0.004f, hex(0xc4c8cc));
    K.take(0, 0, 0.5f);
    K.trees(26, 0.92f, 0.03f, 0.045f, t_round, t_round, 0.72f);
}

inline void school(kit& K)
{
    K.rect(-0.30f, -0.12f, 0.22f, 0.16f, 0, hex(0xb8ae98), 1.0f);
    K.box(-0.30f, -0.24f, 0.22f, 0.04f, 0.07f, O(0xa65a3c, 0xd9cdb2, 0.035f));
    K.box(-0.48f, -0.08f, 0.04f, 0.14f, 0.07f, O(0xa65a3c, 0xd9cdb2, 0.035f));
    K.box(-0.12f, -0.08f, 0.04f, 0.14f, 0.07f, O(0xa65a3c, 0xd9cdb2, 0.035f));
    K.gable(-0.30f, 0.08f, 0.10f, 0.05f, 0.06f, 0.04f, O(0x8a5644, 0xcbb995, 0.06f));
    K.blob(0.32f, 0.06f, 0.30f, 0x6f8a3c, 1.0f, 0.0f, 0.01f, 1.2f, 0.8f);
    ring_line(K, 0.32f, 0.06f, 0.26f, 0.16f, 0.03f, 0xb05a40);
    K.line({ 0.18f, 0.06f }, { 0.46f, 0.06f }, 0.004f, hex(0xe4e6e6), 0.8f);
    K.take(0, 0, 0.62f);
    K.trees(18, 0.92f, 0.03f, 0.045f, t_round, t_round, 0.8f);
}

inline void university(kit& K)
{
    const auto quad = [&](float x, float y, float s) {
        K.rect(x, y, s, s, 0, hex(0x6f8a3c), 1.0f);
        K.line({ x - s, y - s }, { x + s, y + s }, 0.01f, hex(0xc8bea8), 0.9f);
        K.line({ x - s, y + s }, { x + s, y - s }, 0.01f, hex(0xc8bea8), 0.9f);
        for (const auto& w : std::initializer_list<std::array<float, 3>>{ { 0, -s, 0 }, { 0, s, 0 }, { -s, 0, k_quarter }, { s, 0, k_quarter } })
            K.gable(x + w[0], y + w[1], s + 0.03f, 0.03f, 0.06f, 0.035f, O(0x5c626c, 0xcfc4ac, 0.03f, 0, w[2]));
    };
    quad(-0.32f, -0.10f, 0.14f);
    quad(0.04f, -0.16f, 0.12f);
    K.box(-0.10f, 0.12f, 0.025f, 0.025f, 0.22f, O(0x5c626c, 0xcfc4ac, 0.05f));
    K.cyl(-0.10f, 0.12f, 0.022f, 0.001f, 2, 0.07f, hex(0x5c626c), hex(0x5c626c), -1, 0.22f, 4);
    K.cyl(0.34f, 0.14f, 0.09f, 0.08f, 1, 0.07f, hex(0x6f8a7a), hex(0xcfc4ac));
    K.take(0, 0, 0.52f);
    K.trees(28, 0.95f, 0.03f, 0.05f, t_round, t_round, 0.66f);
}

/// Centre works: a site only - a village going up (POPULATION.md § Promotion is a build).
inline void centre_site(kit& K)
{
    const path r1 = K.road({ { -0.74f, 0.2f }, { 0, 0.10f }, { 0.74f, -0.1f } }, 0.05f, 0xa79c86);
    const path r2 = K.road({ { 0, 0.10f }, { -0.1f, -0.74f } }, 0.04f, 0xb8a88c);
    for (int i = 0; i < 8; ++i) // the next street, pegged out
    {
        const float t = i / 8.0f;
        K.line({ 0.3f * t, 0.10f + 0.8f * t }, { 0.3f * (t + 0.06f), 0.10f + 0.8f * (t + 0.06f) }, 0.04f, hex(0xb8a88c), 0.5f);
    }
    K.along(r1, 0.05f, 0.13f, 0.08f, 0.05f, [&](float x, float y, float r, float) {
        if (std::hypot(x, y) > 0.7f)
            return false;
        if (K.R() < 0.4f)
        { K.house(x, y, r, red(), 1.0f, 0, 0.036f, 0); return true; }
        const frame T(x, y, r);
        for (const vec c : { vec{ -0.04f, -0.025f }, vec{ 0.04f, -0.025f }, vec{ 0.04f, 0.025f }, vec{ -0.04f, 0.025f } })
            K.beam(T(c.x, c.y), 0, T(c.x, c.y), 0.04f, 0.003f, hex(0xc4a474));
        K.box(x, y, 0.045f, 0.03f, 0.003f, O(0xc4a474, 0xc4a474, 0, 0, r, 0.04f));
        if (K.R() < 0.5f)
            K.box(x, y, 0.045f, 0.03f, 0.02f, O(0xd9cdb2, 0xcbb995, 0, 0, r));
        return true;
    });
    K.along(r2, 0.04f, 0.13f, 0.08f, 0.05f, [&](float x, float y, float r, float) {
        if (std::hypot(x, y) > 0.7f)
            return false;
        K.rect(x, y, 0.045f, 0.03f, r, hex(0x9a8a68), 0.8f);
        return true;
    });
    K.rect(0.40f, -0.30f, 0.14f, 0.10f, 0, hex(0xa49a84), 0.95f);
    for (int i = 0; i < 4; ++i)
        K.box(0.32f + i * 0.05f, -0.34f, 0.02f, 0.02f, 0.02f, O(0xb46a4a, 0xa05a3a));
    K.logs(0.44f, -0.22f, 4, 0.05f, 0);
    K.lattice(0.30f, 0.30f, 0.015f, 0.30f, 0.015f, 0xd9a03c, 6);
    K.beam({ 0.30f, 0.30f }, 0.30f, { 0.02f, 0.26f }, 0.30f, 0.007f, hex(0xd9a03c));
    K.take(0, 0, 0.6f);
    K.trees(20, 0.95f, 0.03f, 0.045f, t_round, t_round, 0.8f);
}

// ---- Military ----------------------------------------------------------------------------

inline void military_base(kit& K)
{
    fence(K, { { -0.64f, -0.42f }, { 0.64f, -0.42f }, { 0.64f, 0.42f }, { -0.64f, 0.42f }, { -0.64f, -0.42f } }, 12);
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 4; ++i)
            K.gable(-0.48f + i * 0.13f, -0.28f + j * 0.16f, 0.045f, 0.10f, 0.04f, 0.03f, O(0x5a6250, 0xb4ab96, 0.04f));
    K.rect(0.22f, -0.18f, 0.16f, 0.14f, 0, hex(0x8a8478), 1.0f);
    K.beam({ 0.22f, -0.32f }, 0, { 0.22f, -0.32f }, 0.10f, 0.003f, hex(0xc4c4be));
    for (int i = 0; i < 3; ++i)
        K.gable(0.30f + i * 0.1f, 0.20f, 0.045f, 0.08f, 0.05f, 0.03f, O(0x6a7058, 0x7a7e6a));
    for (int i = 0; i < 5; ++i)
        K.box(-0.40f + i * 0.08f, 0.24f, 0.026f, 0.014f, 0.014f, O(0x56603e, 0x46502e));
    for (const vec v : { vec{ -0.62f, -0.40f }, vec{ 0.62f, 0.40f } })
    {
        K.lattice(v.x, v.y, 0.02f, 0.12f, 0.02f, 0x6a625a, 3);
        K.box(v.x, v.y, 0.03f, 0.03f, 0.03f, O(0x4a4844, 0x7a6a52, 0, 0, 0, 0.12f));
    }
}

inline void airbase(kit& K)
{
    K.rect(0, -0.06f, 0.95f, 0.07f, -0.12f, hex(0x4f4e4a), 1.0f);
    for (int i = 0; i < 9; ++i) // the centre line
    {
        const float u = -0.85f + i * 0.2f, c = std::cos(-0.12f), s = std::sin(-0.12f);
        K.line({ u * c, -0.06f + u * s }, { (u + 0.08f) * c, -0.06f + (u + 0.08f) * s }, 0.004f, hex(0xe4e6e6), 0.8f);
    }
    K.line({ -0.7f, 0.20f }, { 0.7f, 0.04f }, 0.03f, hex(0x5a5954), 1.0f);
    for (int i = 0; i < 3; ++i)
    {
        const float x = -0.36f + i * 0.26f, y = 0.38f - i * 0.03f;
        for (int k = 0; k < 8; ++k)
        {
            const float a = (k + 0.5f) / 8 * k_pi;
            K.box(x + std::cos(a) * 0.07f, y, 0.01f, 0.08f, std::sin(a) * 0.07f, O(0x7a8268, 0x6a7058));
        }
    }
    K.box(0.48f, 0.30f, 0.04f, 0.04f, 0.16f, O(0x5a5e62, 0xc9c1b0, 0.04f));
    K.box(0.48f, 0.30f, 0.055f, 0.055f, 0.03f, O(0x5a5e62, 0x3a5a6a, 0, 0, 0, 0.16f));
    for (const vec v : { vec{ -0.10f, 0.24f }, vec{ 0.08f, 0.21f } })
    {
        const frame T(v.x, v.y, 0.1f);
        K.box(T(0, 0), 0.05f, 0.006f, 0.008f, O(0x8a9298, 0x7a8288, 0, 0, 0.1f));
        K.box(T(0.005f, 0), 0.014f, 0.04f, 0.003f, O(0x8a9298, 0x7a8288, 0, 0, 0.1f));
    }
}

inline void bunker_line(kit& K)
{
    const vec z[8] = { { -0.80f, 0.16f }, { -0.56f, 0.04f }, { -0.40f, 0.20f }, { -0.16f, 0.06f }, { 0.02f, 0.22f }, { 0.26f, 0.08f }, { 0.44f, 0.24f }, { 0.70f, 0.10f } };
    for (int i = 0; i + 1 < 8; ++i)
    {
        K.line(z[i], z[i + 1], 0.045f, hex(0x6a5a46), 0.6f);
        K.line(z[i], z[i + 1], 0.030f, hex(0x4a3a2c), 0.95f);
    }
    for (const vec v : { vec{ -0.50f, -0.12f }, vec{ -0.06f, -0.14f }, vec{ 0.40f, -0.10f } })
    {
        K.blob(v.x, v.y, 0.13f, 0x6a7240, 0.9f, 0.1f);
        K.dome(v.x, v.y, 0.11f, 0.06f, hex(0x9a9890));
        K.box(v.x, v.y + 0.09f, 0.04f, 0.006f, 0.016f, O(0x2a2a2a, 0x2a2a2a, 0, 0, 0, 0.02f));
    }
    K.line({ -0.80f, 0.40f }, { 0.80f, 0.44f }, 0.004f, hex(0x4a4844), 0.8f);
    for (int i = 0; i < 20; ++i)
    {
        const float x = -0.78f + i * 0.08f;
        K.beam({ x - 0.01f, 0.41f }, 0, { x + 0.01f, 0.41f }, 0.02f, 0.002f, hex(0x4a4844));
        K.beam({ x + 0.01f, 0.41f }, 0, { x - 0.01f, 0.41f }, 0.02f, 0.002f, hex(0x4a4844));
    }
    K.box(0.10f, -0.40f, 0.08f, 0.05f, 0.03f, O(0x9a9890, 0x8a8880));
}

inline void missile_silos(kit& K)
{
    K.rect(0, -0.06f, 0.52f, 0.34f, 0, hex(0x8f8a78), 0.9f);
    fence(K, { { -0.56f, -0.42f }, { 0.56f, -0.42f }, { 0.56f, 0.30f }, { -0.56f, 0.30f }, { -0.56f, -0.42f } }, 10);
    for (const vec v : { vec{ -0.30f, -0.20f }, vec{ 0.0f, -0.22f }, vec{ 0.30f, -0.20f }, vec{ -0.15f, 0.08f }, vec{ 0.15f, 0.08f } })
    {
        K.cyl(v.x, v.y, 0.06f, 0.008f, 0, 0, hex(0x8a8880), hex(0x7a7870), -1, 0, 28);
        K.box(v.x, v.y, 0.045f, 0.012f, 0.004f, O(0x5a5a56, 0x5a5a56, 0, 0, 0, 0.008f));
        K.line(v, { 0, 0.20f }, 0.008f, hex(0x7a7466), 0.6f);
    }
    K.blob(0, 0.22f, 0.08f, 0x6a7240, 0.9f);
    K.box(0, 0.22f, 0.06f, 0.04f, 0.02f, O(0x9a9890, 0x8a8880));
    for (const float x : { -0.5f, 0.5f })
    {
        K.lattice(x, -0.40f, 0.015f, 0.10f, 0.015f, 0x6a625a, 3);
        K.cyl(x, -0.40f, 0.02f, 0.015f, 0, 0, hex(0xe4e6e6), hex(0xd8d8d4), -1, 0.10f);
    }
}

inline void orbital_battery(kit& K)
{
    K.blob(0, 0, 0.60f, 0x8a8478, 0.95f, 0.06f);
    for (const auto& g : std::initializer_list<std::array<float, 3>>{ { -0.30f, -0.16f, 0.6f }, { 0.10f, -0.24f, 0.9f } })
    {
        const float x = g[0], y = g[1], a = g[2];
        K.cyl(x, y, 0.11f, 0.04f, 0, 0, hex(0x6f7478), hex(0x5a5e62), -1, 0, 30);
        K.box(x, y, 0.06f, 0.05f, 0.05f, O(0x7a8086, 0x6a7076, 0, 0, 0, 0.04f));
        K.beam({ x, y }, 0.08f, { x + std::cos(a) * 0.10f, y - 0.02f }, 0.46f, 0.016f, hex(0x4a5056));
        K.beam({ x + 0.03f, y }, 0.08f, { x + 0.03f + std::cos(a) * 0.10f, y - 0.02f }, 0.46f, 0.016f, hex(0x4a5056));
    }
    for (const vec v : { vec{ 0.40f, 0.06f }, vec{ -0.40f, 0.26f } })
        K.cyl(v.x, v.y, 0.06f, 0.05f, 1, 0.06f, hex(0xeceeee), hex(0xc4c4be));
    K.box(0.10f, 0.20f, 0.12f, 0.07f, 0.08f, O(0x8f979b, 0x9a9284, 0.04f));
    K.stack(0.26f, 0.22f, 0.20f, 0.016f, 0xb0b4b4);
}
