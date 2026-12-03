#include "model_kit.hpp"

#include <algorithm>
#include <cmath>

namespace ui::model3d {

namespace {

constexpr float k_two_pi = 6.28318531f;

v3 sub(v3 a, v3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
v3 cross(v3 a, v3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
float dot(v3 a, v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

/// The point at angle @p ang on a circle of radius @p r about @p c, across @p axis.
v3 ring_point(int axis, v3 c, float r, float ang)
{
    const float u = std::cos(ang) * r, w = std::sin(ang) * r;
    switch (axis)
    {
        case 0:  return { c.x, c.y + u, c.z + w };
        case 1:  return { c.x + u, c.y, c.z + w };
        default: return { c.x + u, c.y + w, c.z };
    }
}

} // namespace

void view::set(float turn, float elevation)
{
    cos_y = std::cos(turn);
    sin_y = std::sin(turn);
    cos_e = std::cos(elevation);
    sin_e = std::sin(elevation);
}

v3 view::turned(v3 a) const { return { a.x * cos_y - a.z * sin_y, a.y, a.x * sin_y + a.z * cos_y }; }

float view::depth(v3 a) const
{
    const v3 t = turned(a);
    return t.z * cos_e + t.y * sin_e;
}

ImVec2 view::screen(v3 a) const
{
    const v3    t  = turned(a);
    const float d  = t.z * cos_e + t.y * sin_e;
    const float s  = persp / std::max(0.5f, persp - d);
    const float sx = t.x;
    const float sy = -t.y * cos_e + t.z * sin_e;
    return { c.x + sx * s * px, c.y + sy * s * px };
}

ImU32 shade(ImU32 c, float k)
{
    k = std::clamp(k, 0.0f, 1.4f);
    const auto ch = [&](int s) { return std::min(255, static_cast<int>(static_cast<float>((c >> s) & 0xFF) * k)); };
    return IM_COL32(ch(0), ch(8), ch(16), (c >> 24) & 0xFF);
}

void mesh::poly(const v3* pts, int n, v3 inside, ImU32 colour)
{
    if (n < 3 || n > 10)
        return;
    // The normal, from the widest corner triple, turned away from the solid's inside.
    v3 nrm = cross(sub(pts[1], pts[0]), sub(pts[n - 1], pts[0]));
    if (dot(nrm, nrm) < 1e-12f)
        nrm = cross(sub(pts[1], pts[0]), sub(pts[2], pts[0]));
    const float len = std::sqrt(dot(nrm, nrm));
    if (len < 1e-8f)
        return;
    nrm = { nrm.x / len, nrm.y / len, nrm.z / len };
    v3 mid { 0, 0, 0 };
    for (int k = 0; k < n; ++k)
        mid = { mid.x + pts[k].x / static_cast<float>(n), mid.y + pts[k].y / static_cast<float>(n),
                mid.z + pts[k].z / static_cast<float>(n) };
    if (dot(nrm, sub(mid, inside)) < 0.0f)
        nrm = { -nrm.x, -nrm.y, -nrm.z };
    // The eye and the light, in turned-model axes.
    const v3 t   = v.turned(nrm);
    const v3 eye = { 0.0f, v.sin_e, v.cos_e };
    if (dot(t, eye) <= 1e-3f)
        return;
    const v3    light = { -0.45f, 0.80f, 0.40f };
    const float lam   = std::max(0.0f, dot(t, light));
    face f;
    f.n = n;
    float d = 0.0f;
    for (int k = 0; k < n; ++k)
    {
        f.p[k] = v.screen(pts[k]);
        d += v.depth(pts[k]);
    }
    f.depth   = d / static_cast<float>(n);
    f.colour  = shade(colour, 0.40f + 0.75f * lam);
    f.outline = outline;
    faces.push_back(f);
}

void mesh::box(v3 lo, v3 hi, ImU32 top, ImU32 side)
{
    const v3 c[8] = { { lo.x, lo.y, lo.z }, { hi.x, lo.y, lo.z }, { hi.x, lo.y, hi.z }, { lo.x, lo.y, hi.z },
                      { lo.x, hi.y, lo.z }, { hi.x, hi.y, lo.z }, { hi.x, hi.y, hi.z }, { lo.x, hi.y, hi.z } };
    const v3 in = { (lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f, (lo.z + hi.z) * 0.5f };
    const int q[6][4] = { { 4, 5, 6, 7 }, { 0, 1, 2, 3 }, { 3, 2, 6, 7 }, { 0, 1, 5, 4 }, { 1, 2, 6, 5 }, { 0, 3, 7, 4 } };
    for (int i = 0; i < 6; ++i)
    {
        const v3 p[4] = { c[q[i][0]], c[q[i][1]], c[q[i][2]], c[q[i][3]] };
        poly(p, 4, in, i == 0 ? top : side);
    }
}

void mesh::frustum(int axis, v3 a, v3 b, float ra, float rb, int sides, ImU32 side, ImU32 cap, float phase)
{
    sides = std::clamp(sides, 3, 10);
    const v3 in = { (a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f };
    v3 ca[10], cb[10];
    for (int i = 0; i < sides; ++i)
    {
        const float ang = phase + k_two_pi * static_cast<float>(i) / static_cast<float>(sides);
        ca[i] = ring_point(axis, a, ra, ang);
        cb[i] = ring_point(axis, b, rb, ang);
    }
    for (int i = 0; i < sides; ++i)
    {
        const int j = (i + 1) % sides;
        if (rb < 1e-4f)
        {
            const v3 p[3] = { ca[i], ca[j], b };
            poly(p, 3, in, side);
        }
        else if (ra < 1e-4f)
        {
            const v3 p[3] = { a, cb[j], cb[i] };
            poly(p, 3, in, side);
        }
        else
        {
            const v3 p[4] = { ca[i], ca[j], cb[j], cb[i] };
            poly(p, 4, in, side);
        }
    }
    if (ra >= 1e-4f)
        poly(ca, sides, in, cap);
    if (rb >= 1e-4f)
        poly(cb, sides, in, cap);
}

void mesh::rod(int axis, v3 a, v3 b, float r, ImU32 colour)
{
    v3 lo = { std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z) };
    v3 hi = { std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z) };
    if (axis != 0) { lo.x -= r; hi.x += r; }
    if (axis != 1) { lo.y -= r; hi.y += r; }
    if (axis != 2) { lo.z -= r; hi.z += r; }
    box(lo, hi, colour, colour);
}

int mesh::paint(ImDrawList* dl, ImU32 edge)
{
    std::stable_sort(faces.begin(), faces.end(), [](const face& a, const face& b) { return a.depth < b.depth; });
    for (const face& f : faces)
    {
        if (f.n == 4)
            dl->AddQuadFilled(f.p[0], f.p[1], f.p[2], f.p[3], f.colour);
        else if (f.n == 3)
            dl->AddTriangleFilled(f.p[0], f.p[1], f.p[2], f.colour);
        else
            dl->AddConvexPolyFilled(f.p, f.n, f.colour);
        if (f.outline)
            dl->AddPolyline(f.p, f.n, edge, ImDrawFlags_Closed, 1.0f);
    }
    return static_cast<int>(faces.size());
}

} // namespace ui::model3d
