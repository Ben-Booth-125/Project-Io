#include "chrome_frame.hpp"

#include "style.hpp"
#include "ui_scale.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace ui {
namespace {

namespace st = ui::style;

/// A chamfered rectangle in screen space: the octagon every frame part is built from.
struct octagon
{
    float x0, y0, x1, y1, c;

    static octagon make(float x0, float y0, float x1, float y1, float c)
    {
        const float half = 0.5f * std::min(x1 - x0, y1 - y0);
        return {x0, y0, x1, y1, std::clamp(c, 0.0f, std::max(0.0f, half))};
    }

    octagon inset(float d, float c_new) const
    {
        return make(x0 + d, y0 + d, x1 - d, y1 - d, c_new);
    }

    bool valid() const { return x1 > x0 && y1 > y0; }

    void points(ImVec2 out[8]) const
    {
        out[0] = {x0 + c, y0}; out[1] = {x1 - c, y0};
        out[2] = {x1, y0 + c}; out[3] = {x1, y1 - c};
        out[4] = {x1 - c, y1}; out[5] = {x0 + c, y1};
        out[6] = {x0, y1 - c}; out[7] = {x0, y0 + c};
    }

    /// Inside, with @p m of margin from every edge (m may be 0).
    bool contains(float x, float y, float m = 0.0f) const
    {
        if (x < x0 + m || x > x1 - m || y < y0 + m || y > y1 - m) return false;
        // A 45-degree cut is a line x + y = c; distance from it scales by sqrt(2).
        const float cm = c + m * 1.41421356f;
        return (x - x0) + (y - y0) >= cm && (x1 - x) + (y - y0) >= cm
            && (x - x0) + (y1 - y) >= cm && (x1 - x) + (y1 - y) >= cm;
    }

    /// The interior x span at height @p y (y inside [y0, y1]).
    void span(float y, float& xl, float& xr) const
    {
        const float dy = std::min(y - y0, y1 - y);
        const float cut = std::max(0.0f, c - dy);
        xl = x0 + cut;
        xr = x1 - cut;
    }

    float area() const { return (x1 - x0) * (y1 - y0) - 2.0f * c * c; }
};

void fill(ImDrawList* dl, const octagon& o, ImU32 col)
{
    ImVec2 p[8];
    o.points(p);
    dl->AddConvexPolyFilled(p, 8, col);
}

/// A closed hairline of width @p w lying wholly inside @p o (stroke centred w/2 in).
void stroke_inside(ImDrawList* dl, const octagon& o, ImU32 col, float w)
{
    const octagon s = o.inset(0.5f * w, o.c - 0.5f * w * (1.41421356f - 1.0f));
    if (!s.valid()) return;
    ImVec2 p[8];
    s.points(p);
    dl->AddPolyline(p, 8, col, ImDrawFlags_Closed, w);
}

/// Scanlines across @p o: 1 px black every pitch, clipped to the octagon's span per row.
void scanlines(ImDrawList* dl, const octagon& o, float alpha)
{
    const float pitch = std::max(2.0f, std::round(px(st::scanline_pitch_px)));
    const ImU32 col = st::alpha(IM_COL32(0, 0, 0, 255), alpha);
    // Rows on whole screen pixels so the line is crisp, not a smeared AA pair.
    for (float y = std::ceil(o.y0) + 1.0f; y + 1.0f <= o.y1; y += pitch)
    {
        float xl, xr;
        o.span(y + 0.5f, xl, xr);
        if (xr > xl) dl->AddRectFilled({xl, y}, {xr, y + 1.0f}, col);
    }
}

// --- Seeded wear ---------------------------------------------------------------------------

struct speck   { float x, y, r, a; bool lit; };
struct scratch { float x0, y0, x1, y1; bool lit; };
struct wear    { std::vector<speck> specks; std::vector<scratch> scratches; };

/// xorshift32 with a splitmix-style seed scramble, so id 0 and neighbouring ids diverge.
struct rng
{
    uint32_t s;
    explicit rng(uint32_t seed)
    {
        uint32_t z = seed + 0x9E3779B9u;
        z = (z ^ (z >> 16)) * 0x85EBCA6Bu;
        z = (z ^ (z >> 13)) * 0xC2B2AE35u;
        z ^= z >> 16;
        s = z ? z : 0x6D2B79F5u;
    }
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float unit() { return static_cast<float>(next() >> 8) * (1.0f / 16777216.0f); }
    float range(float a, float b) { return a + (b - a) * unit(); }
};

struct wear_key
{
    ImGuiID id; int w, h; uint32_t scale_bits;
    bool operator==(const wear_key& o) const
    {
        return id == o.id && w == o.w && h == o.h && scale_bits == o.scale_bits;
    }
};
struct wear_key_hash
{
    size_t operator()(const wear_key& k) const
    {
        uint64_t h = k.id;
        h = h * 0x100000001B3ull ^ static_cast<uint32_t>(k.w);
        h = h * 0x100000001B3ull ^ static_cast<uint32_t>(k.h);
        h = h * 0x100000001B3ull ^ k.scale_bits;
        return static_cast<size_t>(h);
    }
};

/// Wear in frame-local px (origin at the outline's top-left), generated once per key.
/// A point is kept only if it lies in the ring: inside the outline (by its own radius) and
/// not inside the well. A speck overlapping the well's edge is covered by the well fill,
/// which is drawn after it - that is the clip on the inner side.
const wear& wear_for(ImGuiID id, int w, int h, float b, float c, float wc)
{
    static std::unordered_map<wear_key, wear, wear_key_hash> cache;
    const float scale = ui_scale();
    uint32_t bits;
    std::memcpy(&bits, &scale, sizeof bits);
    const wear_key key{id, w, h, bits};
    if (auto it = cache.find(key); it != cache.end()) return it->second;
    if (cache.size() > 512) cache.clear(); // a resize drag mints a key per frame; bound it

    const octagon outer = octagon::make(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h), c);
    const octagon in    = outer.inset(b, wc);
    const float ring = outer.area() - (in.valid() ? in.area() : 0.0f);
    // Areas are in screen px; the density is per UI px^2, so divide out the scale squared.
    const int n_specks = static_cast<int>(std::lround(ring / (st::wear_px2_per_speck * scale * scale)));
    const int n_scr = n_specks / st::wear_specks_per_scratch;

    // Sample along the outline's perimeter, then inward up to the bezel width: almost every
    // try lands in the ring, so the cost does not grow with the panel's interior.
    ImVec2 p[8];
    outer.points(p);
    float seg[8], perim = 0.0f;
    for (int i = 0; i < 8; ++i)
    {
        const ImVec2 a = p[i], q = p[(i + 1) % 8];
        seg[i] = std::sqrt((q.x - a.x) * (q.x - a.x) + (q.y - a.y) * (q.y - a.y));
        perim += seg[i];
    }
    auto in_ring = [&](float x, float y, float m) {
        return outer.contains(x, y, m) && !(in.valid() && in.contains(x, y));
    };

    rng g(id);
    auto sample = [&](float& x, float& y) {
        float t = g.unit() * perim;
        int i = 0;
        while (i < 7 && t > seg[i]) { t -= seg[i]; ++i; }
        const ImVec2 a = p[i], q = p[(i + 1) % 8];
        const float L = std::max(seg[i], 1e-4f);
        const float dx = (q.x - a.x) / L, dy = (q.y - a.y) / L;
        const float d = g.unit() * b;
        // The points wind clockwise on screen (y down): the inward normal is (-dy, dx).
        x = a.x + dx * t - dy * d;
        y = a.y + dy * t + dx * d;
    };

    wear out;
    out.specks.reserve(n_specks);
    for (int tries = 0; static_cast<int>(out.specks.size()) < n_specks && tries < n_specks * 20; ++tries)
    {
        float x, y;
        sample(x, y);
        const float r = px(g.range(st::wear_speck_r_min, st::wear_speck_r_max));
        const float a = g.range(st::wear_speck_a_min, st::wear_speck_a_max);
        if (!in_ring(x, y, r)) continue;
        out.specks.push_back({x, y, r, a, (out.specks.size() & 1u) == 0});
    }
    for (int tries = 0; static_cast<int>(out.scratches.size()) < n_scr && tries < n_scr * 40; ++tries)
    {
        float x, y;
        sample(x, y);
        const float len = px(g.range(st::wear_scratch_len_min, st::wear_scratch_len_max));
        const float ang = g.range(0.0f, 6.2831853f);
        const float ex = x + std::cos(ang) * len, ey = y + std::sin(ang) * len;
        const float mx = 0.5f * (x + ex), my = 0.5f * (y + ey);
        if (!in_ring(x, y, 0.5f) || !in_ring(ex, ey, 0.5f) || !in_ring(mx, my, 0.5f)) continue;
        out.scratches.push_back({x, y, ex, ey, (out.scratches.size() & 1u) == 0});
    }
    return cache.emplace(key, std::move(out)).first->second;
}

/// One recessed slot of length @p len along an edge, centred in the bezel ring. The
/// slot is filled bezel_lo; its hairline sits on the long side facing the well - the lip
/// light catches - because a full outline on a 2 px slot would bury the fill.
void notch(ImDrawList* dl, ImVec2 centre, bool horizontal, bool inner_is_plus, float len, float depth)
{
    const float hl = 0.5f * len, hd = 0.5f * depth;
    const ImVec2 a = horizontal ? ImVec2{centre.x - hl, centre.y - hd} : ImVec2{centre.x - hd, centre.y - hl};
    const ImVec2 z = horizontal ? ImVec2{centre.x + hl, centre.y + hd} : ImVec2{centre.x + hd, centre.y + hl};
    dl->AddRectFilled(a, z, st::bezel_lo);
    const ImU32 lip = st::alpha(st::bezel_hi, st::notch_edge_alpha);
    if (horizontal)
    {
        const float y = inner_is_plus ? z.y : a.y;
        dl->AddRectFilled({a.x, inner_is_plus ? y : y - 1.0f}, {z.x, inner_is_plus ? y + 1.0f : y}, lip);
    }
    else
    {
        const float x = inner_is_plus ? z.x : a.x;
        dl->AddRectFilled({inner_is_plus ? x : x - 1.0f, a.y}, {inner_is_plus ? x + 1.0f : x, z.y}, lip);
    }
}

} // namespace

ImRect draw_panel_frame(ImDrawList* dl, const ImRect& r, ImGuiID stable_id)
{
    // Whole pixels so a frame of the same size rasterises the same wherever it sits.
    float x0 = std::floor(r.Min.x), y0 = std::floor(r.Min.y);
    float x1 = std::floor(r.Max.x), y1 = std::floor(r.Max.y);
    const float b = st::frame_bezel;

    // § 2.7 The screen edge: a side on the edge of the screen has no bezel, chamfer or
    // notch - the frame is pushed past the edge by the ring and the cut, so the well
    // runs to the last pixel and only the panel's inner sides show the frame.
    {
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        const float sx0 = vp->Pos.x, sy0 = vp->Pos.y;
        const float sx1 = vp->Pos.x + vp->Size.x, sy1 = vp->Pos.y + vp->Size.y;
        const float out = b + st::frame_chamfer, tol = 1.0f;
        if (x0 <= sx0 + tol) x0 -= out;
        if (y0 <= sy0 + tol) y0 -= out;
        if (x1 >= sx1 - tol) x1 += out;
        if (y1 >= sy1 - tol) y1 += out;
    }
    const octagon outer = octagon::make(x0, y0, x1, y1, st::frame_chamfer);
    if (!outer.valid()) return r;
    const octagon in = outer.inset(b, outer.c - st::well_chamfer_cut * b);

    // 1. The bezel ring (the whole outline; the well covers its middle).
    fill(dl, outer, st::bezel);

    // 2. Wear on the ring, under the well fill so the fill clips its inner side.
    const wear& w = wear_for(stable_id, static_cast<int>(x1 - x0), static_cast<int>(y1 - y0),
                             b, outer.c, outer.c - st::well_chamfer_cut * b);
    for (const speck& s : w.specks)
        dl->AddCircleFilled({x0 + s.x, y0 + s.y}, s.r,
                            st::alpha(s.lit ? st::bezel_hi : st::bezel_lo, s.a), 8);
    for (const scratch& s : w.scratches)
        dl->AddLine({x0 + s.x0, y0 + s.y0}, {x0 + s.x1, y0 + s.y1},
                    st::alpha(s.lit ? st::bezel_hi : st::bezel_lo, st::wear_scratch_a),
                    px(st::wear_scratch_w));

    // 3. Notches: on edges longer than the threshold, centred in the ring.
    const float len = st::notch_len, depth = std::max(px(2.0f), st::notch_depth_k * b);
    const float W = x1 - x0, H = y1 - y0, mid = 0.5f * b;
    if (W > st::notch_min_edge)
        for (float at : st::notch_h_at)
        {
            const float cx = std::round(x0 + at * W);
            notch(dl, {cx, y0 + mid}, true, true, len, depth);
            notch(dl, {cx, y1 - mid}, true, false, len, depth);
        }
    if (H > st::notch_min_edge)
        for (float at : st::notch_v_at)
        {
            const float cy = std::round(y0 + at * H);
            notch(dl, {x0 + mid, cy}, false, true, len, depth);
            notch(dl, {x1 - mid, cy}, false, false, len, depth);
        }

    if (!in.valid()) return {ImVec2{x0, y0}, ImVec2{x0, y0}};

    // 4. The well, its scanlines (under content, over the fill), and its rim.
    fill(dl, in, st::well);
    scanlines(dl, in, st::scanline_alpha);
    const float rim = px(st::well_rim_inset);
    stroke_inside(dl, in.inset(rim, in.c - rim * (1.41421356f - 1.0f)), st::rule, px(1.0f));

    // 5. The two edge hairlines, last so nothing paints over them.
    stroke_inside(dl, in, st::bezel_lo, px(st::edge_lo_px));
    stroke_inside(dl, outer, st::bezel_hi, px(st::edge_hi_px));

    // A flush side's well runs off screen; content lays out in the part on it.
    return {ImVec2{std::max(in.x0, r.Min.x), std::max(in.y0, r.Min.y)},
            ImVec2{std::min(in.x1, r.Max.x), std::min(in.y1, r.Max.y)}};
}

ImRect draw_card_frame(ImDrawList* dl, const ImRect& r)
{
    const float x0 = std::floor(r.Min.x), y0 = std::floor(r.Min.y);
    const float x1 = std::floor(r.Max.x), y1 = std::floor(r.Max.y);
    const octagon o = octagon::make(x0, y0, x1, y1, st::card_chamfer_k * st::frame_chamfer);
    if (!o.valid()) return r;

    fill(dl, o, st::alpha(st::well, st::card_well_alpha));
    scanlines(dl, o, st::scanline_alpha * st::card_scan_k);
    stroke_inside(dl, o, st::amber, px(st::card_edge_px));

    // The top tick: from the first chamfer, min(cap, share of the width), on the top edge.
    const float t = px(st::card_tick_px);
    const float tick = std::min(static_cast<float>(st::card_tick_max), st::card_tick_frac * (x1 - x0));
    const float tx1 = std::min(x0 + o.c + tick, x1 - o.c);
    if (tx1 > x0 + o.c) dl->AddRectFilled({x0 + o.c, y0}, {tx1, y0 + t}, st::amber);

    const float pad = px(6.0f);
    return {ImVec2{x0 + pad, y0 + pad}, ImVec2{x1 - pad, y1 - pad}};
}

ImRect frame_current_window(ImGuiID stable_id)
{
    // Drawn into the window's OWN draw list, right after Begin() and before any widget:
    // ImGui appends draw commands in call order, so these sit under the window's content
    // and still above every window beneath it. The background draw list would put the
    // frame behind ALL windows; a channel split buys nothing when the caller draws first.
    // The window's clip rect is its inner rect less half the padding, which would cut the
    // bezel; the frame owns the whole window rect, so it clips to that instead.
    ImGuiWindow* win = ImGui::GetCurrentWindow();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImRect r = win->Rect();
    dl->PushClipRect(r.Min, r.Max, false);
    const ImRect well = draw_panel_frame(dl, r, stable_id);
    dl->PopClipRect();
    return well;
}

} // namespace ui
