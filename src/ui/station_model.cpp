#include "station_model.hpp"

#include "presentation.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ui {

namespace {

constexpr float k_pi        = 3.14159265f;
constexpr float k_elevation = 34.0f * k_pi / 180.0f; ///< the eye above the station's plane
constexpr float k_foot      = 0.78f;                  ///< a block's footprint, of a slot
constexpr ImU32 k_wing      = IM_COL32(52, 74, 132, 255);
constexpr ImU32 k_strut     = IM_COL32(120, 128, 142, 255);
constexpr ImU32 k_plate     = IM_COL32(48, 52, 64, 255);

struct v3 { float x, y, z; };

struct face
{
    ImVec2 p[4];
    float  depth = 0.0f;
    ImU32  colour = 0;
    bool   outline = false;
};

ImU32 shade(ImU32 c, float k)
{
    k = std::clamp(k, 0.0f, 1.2f);
    const auto ch = [&](int s) { return std::min(255, static_cast<int>(static_cast<float>((c >> s) & 0xFF) * k)); };
    return IM_COL32(ch(0), ch(8), ch(16), (c >> 24) & 0xFF);
}

struct view
{
    float  cos_y = 1, sin_y = 0, cos_e = 1, sin_e = 0;
    float  px = 1;          ///< screen px per model unit
    float  persp = 12.0f;   ///< eye distance, model units
    ImVec2 c {0, 0};

    v3 turned(v3 a) const { return { a.x * cos_y - a.z * sin_y, a.y, a.x * sin_y + a.z * cos_y }; }
    float depth(v3 a) const { const v3 t = turned(a); return t.z * cos_e + t.y * sin_e; }
    ImVec2 screen(v3 a) const
    {
        const v3    t = turned(a);
        const float d = t.z * cos_e + t.y * sin_e;
        const float s = persp / std::max(0.5f, persp - d);
        const float sx = t.x;
        const float sy = -t.y * cos_e + t.z * sin_e;
        return { c.x + sx * s * px, c.y + sy * s * px };
    }
};

/// The box's visible faces (top and the sides facing the eye), flat-shaded.
void add_box(std::vector<face>& out, const view& v, v3 lo, v3 hi, ImU32 top, ImU32 side, bool outline = false)
{
    const v3 c[8] = { { lo.x, lo.y, lo.z }, { hi.x, lo.y, lo.z }, { hi.x, lo.y, hi.z }, { lo.x, lo.y, hi.z },
                      { lo.x, hi.y, lo.z }, { hi.x, hi.y, lo.z }, { hi.x, hi.y, hi.z }, { lo.x, hi.y, hi.z } };
    struct quad { int i[4]; v3 n; bool is_top; };
    const quad qs[5] = {
        { { 4, 5, 6, 7 }, { 0, 1, 0 }, true },
        { { 3, 2, 6, 7 }, { 0, 0, 1 }, false },
        { { 0, 1, 5, 4 }, { 0, 0, -1 }, false },
        { { 1, 2, 6, 5 }, { 1, 0, 0 }, false },
        { { 0, 3, 7, 4 }, { -1, 0, 0 }, false },
    };
    // The eye and the light, in turned-model axes.
    const v3 eye   = { 0.0f, v.sin_e, v.cos_e };
    const v3 light = { -0.45f, 0.80f, 0.40f };
    for (const quad& q : qs)
    {
        const v3 n = v.turned(q.n);
        if (n.x * eye.x + n.y * eye.y + n.z * eye.z <= 1e-3f)
            continue;
        const float lam = std::max(0.0f, n.x * light.x + n.y * light.y + n.z * light.z);
        face f;
        float d = 0.0f;
        for (int k = 0; k < 4; ++k)
        {
            f.p[k] = v.screen(c[q.i[k]]);
            d += v.depth(c[q.i[k]]);
        }
        f.depth   = d * 0.25f;
        f.colour  = shade(q.is_top ? top : side, 0.40f + 0.75f * lam);
        f.outline = outline;
        out.push_back(f);
    }
}

} // namespace

station_model_drawn& station_model_last()
{
    static station_model_drawn last;
    return last;
}

float station_model_turn(double seconds)
{
    const double t = std::fmod(seconds / 60.0, 1.0);
    return static_cast<float>(t * 2.0 * 3.141592653589793);
}

station_model_drawn draw_station_model(ImDrawList* dl, const world& w, entity_id station, ImVec2 p, ImVec2 size,
                                       float turn, bool own)
{
    station_model_drawn out;
    const auto sit = w.stations.find(station);
    if (sit == w.stations.end() || size.x < 8.0f || size.y < 8.0f)
        return out;
    const space_station& st = sit->second;
    const int gw = st.width(), gh = st.height();
    if (gw <= 0 || gh <= 0 || static_cast<int>(st.slots.size()) < gw * gh)
        return out;
    out.station = station;
    out.turn    = turn;

    view v;
    v.cos_y = std::cos(turn);
    v.sin_y = std::sin(turn);
    v.cos_e = std::cos(k_elevation);
    v.sin_e = std::sin(k_elevation);
    const float wing_len = 1.6f;
    const float extent   = std::sqrt(static_cast<float>(gw * gw + gh * gh)) * 0.5f + wing_len + 0.4f;
    v.px = std::min(size.x, size.y) * 0.46f / extent;
    v.persp = extent * 4.0f;
    v.c  = { p.x + size.x * 0.5f, p.y + size.y * 0.55f };

    const float cx = (static_cast<float>(gw) - 1.0f) * 0.5f, cz = (static_cast<float>(gh) - 1.0f) * 0.5f;
    auto slot_at = [&](int col, int row) -> v3 { return { static_cast<float>(col) - cx, 0.0f, static_cast<float>(row) - cz }; };
    auto filled = [&](int col, int row) {
        const int idx = row * gw + col;
        return idx == st.centre() || st.slots[static_cast<std::size_t>(idx)] != null_entity;
    };

    const ImU32 nation = palette::nation_colour(st.owner);
    std::vector<face> faces;
    // The floor: empty slots as faint plates (drawn first, under everything).
    std::vector<face> floor;
    for (int row = 0; row < gh; ++row)
        for (int col = 0; col < gw; ++col)
            if (!filled(col, row))
            {
                const v3 c = slot_at(col, row);
                const float h = k_foot * 0.5f;
                face f;
                f.p[0] = v.screen({ c.x - h, 0.0f, c.z - h });
                f.p[1] = v.screen({ c.x + h, 0.0f, c.z - h });
                f.p[2] = v.screen({ c.x + h, 0.0f, c.z + h });
                f.p[3] = v.screen({ c.x - h, 0.0f, c.z + h });
                f.colour = k_plate;
                floor.push_back(f);
            }
    for (const face& f : floor)
        dl->AddQuad(f.p[0], f.p[1], f.p[2], f.p[3], f.colour, 1.0f);

    // Struts between neighbouring blocks, at mid height, under the blocks.
    for (int row = 0; row < gh; ++row)
        for (int col = 0; col < gw; ++col)
        {
            if (!filled(col, row))
                continue;
            const v3 a = slot_at(col, row);
            if (col + 1 < gw && filled(col + 1, row))
                dl->AddLine(v.screen({ a.x, 0.22f, a.z }), v.screen({ a.x + 1.0f, 0.22f, a.z }), k_strut, 2.0f);
            if (row + 1 < gh && filled(col, row + 1))
                dl->AddLine(v.screen({ a.x, 0.22f, a.z }), v.screen({ a.x, 0.22f, a.z + 1.0f }), k_strut, 2.0f);
        }

    // The blocks: the core tall, in its owner's colour on top; each module lower (a little
    // taller per kind on the player's own station, one height on a rival's).
    for (int row = 0; row < gh; ++row)
        for (int col = 0; col < gw; ++col)
        {
            const int idx = row * gw + col;
            const v3  c   = slot_at(col, row);
            const float h = k_foot * 0.5f;
            if (idx == st.centre())
            {
                add_box(faces, v, { c.x - h, 0.0f, c.z - h }, { c.x + h, 1.05f, c.z + h }, nation, palette::station_core);
                ++out.blocks;
                continue;
            }
            const entity_id a = st.slots[static_cast<std::size_t>(idx)];
            if (a == null_entity)
                continue;
            float height = 0.55f;
            if (own)
                if (const auto ait = w.space_assets.find(a); ait != w.space_assets.end()
                    && ait->second.module != k_no_station_module)
                    height = 0.42f + 0.06f * static_cast<float>(ait->second.module % 5);
            add_box(faces, v, { c.x - h * 0.92f, 0.0f, c.z - h * 0.92f }, { c.x + h * 0.92f, height, c.z + h * 0.92f },
                    own ? shade(palette::station_module, 1.35f) : palette::station_module,
                    palette::station_module, !own);
            ++out.blocks;
        }

    // The solar wings, off either end of the core's row.
    {
        const v3 core = slot_at(gw / 2, gh / 2);
        const float x_in = static_cast<float>(gw) * 0.5f + 0.15f;
        for (int side = -1; side <= 1; side += 2)
        {
            const float x0 = core.x + static_cast<float>(side) * x_in;
            const float x1 = x0 + static_cast<float>(side) * wing_len;
            add_box(faces, v, { std::min(x0, x1), 0.48f, core.z - 0.32f }, { std::max(x0, x1), 0.54f, core.z + 0.32f },
                    k_wing, shade(k_wing, 0.7f));
            dl->AddLine(v.screen({ core.x + static_cast<float>(side) * (static_cast<float>(gw) * 0.5f - 0.5f), 0.5f, core.z }),
                        v.screen({ x0, 0.5f, core.z }), k_strut, 2.0f);
        }
    }

    std::stable_sort(faces.begin(), faces.end(), [](const face& a, const face& b) { return a.depth < b.depth; });
    for (const face& f : faces)
    {
        dl->AddQuadFilled(f.p[0], f.p[1], f.p[2], f.p[3], f.colour);
        if (f.outline)
            dl->AddQuad(f.p[0], f.p[1], f.p[2], f.p[3], palette::station_edge, 1.0f);
    }
    out.faces = static_cast<int>(faces.size());
    return out;
}

} // namespace ui
