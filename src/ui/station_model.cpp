#include "station_model.hpp"

#include "model_kit.hpp"
#include "presentation.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <vector>

namespace ui {

using model3d::mesh;
using model3d::shade;
using model3d::v3;

namespace {

constexpr float k_pi        = 3.14159265f;
constexpr float k_elevation = 34.0f * k_pi / 180.0f; ///< the eye above the station's plane
constexpr float k_foot      = 0.78f;                  ///< a block's footprint, of a slot
constexpr ImU32 k_strut     = IM_COL32(120, 128, 142, 255);
constexpr ImU32 k_plate     = IM_COL32(48, 52, 64, 255);

v3 at(v3 c, float dx, float y, float dz) { return { c.x + dx, y, c.z + dz }; }

} // namespace

// BL-1826 (station module models; Ben, 2026-12-03): each fittable kind's own shape, standing
// on its slot centre @p c (its floor at y 0), half a footprint @p h across. @p out is the
// outward axis for the kinds that face space (a dock's port, a shipyard's open bay): 0 x, 2 z,
// with @p sign its direction. The accent part names the kind at a glance.
static void add_station_module(mesh& m, int kind, v3 c, float h, int out, float sign)
{
    const ImU32 metal  = palette::model_metal;
    const ImU32 dark   = palette::model_dark;
    const ImU32 accent = kind >= 0 && kind < 13 ? palette::station_module_accent[kind] : metal;
    const auto  along  = [&](float d, float y) { return out == 0 ? at(c, d * sign, y, 0.0f) : at(c, 0.0f, y, d * sign); };
    switch (kind)
    {
        case 0: // research: a lab block under a stepped dome
            m.box(at(c, -h, 0.0f, -h), at(c, h, 0.30f, h), metal, metal);
            m.frustum(1, at(c, 0, 0.30f, 0), at(c, 0, 0.46f, 0), h * 0.85f, h * 0.62f, 8, accent, accent);
            m.frustum(1, at(c, 0, 0.46f, 0), at(c, 0, 0.58f, 0), h * 0.62f, 0.0f, 8, accent, accent);
            break;
        case 1: // defence: an armoured plinth, a turret and its barrel
            m.box(at(c, -h, 0.0f, -h), at(c, h, 0.22f, h), dark, dark);
            m.frustum(1, at(c, 0, 0.22f, 0), at(c, 0, 0.38f, 0), h * 0.62f, h * 0.48f, 8, accent, shade(accent, 1.1f));
            m.rod(0, at(c, 0.0f, 0.31f, 0), at(c, h * 1.25f, 0.31f, 0), 0.035f, dark);
            break;
        case 2: // power: a reactor stack between two radiator fins
            m.box(at(c, -h, 0.0f, -h), at(c, h, 0.12f, h), dark, dark);
            m.frustum(1, at(c, 0, 0.12f, 0), at(c, 0, 0.72f, 0), h * 0.50f, h * 0.42f, 8, metal, accent);
            m.box(at(c, -h * 0.95f, 0.14f, -h * 0.75f), at(c, -h * 0.85f, 0.62f, h * 0.75f), palette::model_panel, palette::model_panel);
            m.box(at(c, h * 0.85f, 0.14f, -h * 0.75f), at(c, h * 0.95f, 0.62f, h * 0.75f), palette::model_panel, palette::model_panel);
            break;
        case 3: // dock: a berth tube out to space, a port ring at its mouth
            m.box(at(c, -h * 0.8f, 0.0f, -h * 0.8f), at(c, h * 0.8f, 0.22f, h * 0.8f), metal, metal);
            m.frustum(out, along(0.0f, 0.32f), along(h * 1.35f, 0.32f), 0.13f, 0.13f, 8, metal, metal);
            m.frustum(out, along(h * 1.35f, 0.32f), along(h * 1.50f, 0.32f), 0.25f, 0.25f, 10, accent, shade(accent, 0.8f));
            break;
        case 4: // habitation: a drum on its side, a lit window band round its middle
            m.frustum(0, at(c, -h, 0.30f, 0), at(c, -h * 0.15f, 0.30f, 0), 0.28f, 0.28f, 10, metal, metal);
            m.frustum(0, at(c, -h * 0.15f, 0.30f, 0), at(c, h * 0.15f, 0.30f, 0), 0.29f, 0.29f, 10, accent, accent);
            m.frustum(0, at(c, h * 0.15f, 0.30f, 0), at(c, h, 0.30f, 0), 0.28f, 0.28f, 10, metal, metal);
            break;
        case 5: // life support: a low plant deck with two green tanks
            m.box(at(c, -h, 0.0f, -h), at(c, h, 0.14f, h), metal, metal);
            m.frustum(1, at(c, -h * 0.45f, 0.14f, 0), at(c, -h * 0.45f, 0.52f, 0), h * 0.38f, h * 0.38f, 8, accent, shade(accent, 1.15f));
            m.frustum(1, at(c, h * 0.45f, 0.14f, 0), at(c, h * 0.45f, 0.52f, 0), h * 0.38f, h * 0.38f, 8, accent, shade(accent, 1.15f));
            break;
        case 6: // fuel depot: three tall tanks, each with a band
            for (int i = 0; i < 3; ++i)
            {
                const float a  = 2.0944f * static_cast<float>(i) + 0.5f;
                const v3    tc = at(c, std::cos(a) * h * 0.52f, 0.0f, std::sin(a) * h * 0.52f);
                m.frustum(1, tc, at(tc, 0, 0.66f, 0), h * 0.36f, h * 0.36f, 8, metal, metal);
                m.frustum(1, at(tc, 0, 0.40f, 0), at(tc, 0, 0.50f, 0), h * 0.385f, h * 0.385f, 8, accent, accent);
            }
            break;
        case 7: // shipyard: an open gantry - four posts and a top frame, a keel inside
            for (int i = 0; i < 4; ++i)
            {
                const float sx = (i & 1) ? h : -h, sz = (i & 2) ? h : -h;
                m.rod(1, at(c, sx, 0.0f, sz), at(c, sx, 0.70f, sz), 0.035f, accent);
            }
            m.rod(0, at(c, -h, 0.70f, -h), at(c, h, 0.70f, -h), 0.03f, accent);
            m.rod(0, at(c, -h, 0.70f, h), at(c, h, 0.70f, h), 0.03f, accent);
            m.rod(2, at(c, -h, 0.70f, -h), at(c, -h, 0.70f, h), 0.03f, accent);
            m.rod(2, at(c, h, 0.70f, -h), at(c, h, 0.70f, h), 0.03f, accent);
            m.frustum(out, along(-h * 0.6f, 0.26f), along(h * 0.6f, 0.26f), 0.10f, 0.0f, 4, dark, dark, 0.785f);
            break;
        case 8: // microgravity factory: stepped works and a stack
            m.box(at(c, -h, 0.0f, -h), at(c, h, 0.26f, h), metal, metal);
            m.box(at(c, -h * 0.75f, 0.26f, -h * 0.6f), at(c, h * 0.35f, 0.46f, h * 0.6f), accent, accent);
            m.frustum(1, at(c, h * 0.62f, 0.26f, h * 0.5f), at(c, h * 0.62f, 0.74f, h * 0.5f), 0.06f, 0.05f, 6, dark, dark);
            break;
        case 9: // observatory: a pier under a flared telescope tube
            m.box(at(c, -h * 0.8f, 0.0f, -h * 0.8f), at(c, h * 0.8f, 0.16f, h * 0.8f), metal, metal);
            m.frustum(1, at(c, 0, 0.16f, 0), at(c, 0, 0.40f, 0), 0.06f, 0.06f, 6, dark, dark);
            m.frustum(1, at(c, 0, 0.40f, 0), at(c, 0, 0.84f, 0), 0.10f, 0.17f, 8, accent, dark);
            break;
        case 10: // comms relay: a mast topped by a wide dish
            m.box(at(c, -h * 0.55f, 0.0f, -h * 0.55f), at(c, h * 0.55f, 0.12f, h * 0.55f), dark, dark);
            m.rod(1, at(c, 0, 0.12f, 0), at(c, 0, 0.58f, 0), 0.03f, metal);
            m.frustum(1, at(c, 0, 0.56f, 0), at(c, 0, 0.70f, 0), 0.05f, h * 0.95f, 10, accent, shade(accent, 0.8f));
            break;
        case 11: // cargo hold: stacked containers
        {
            const float s = h * 0.46f;
            for (int i = 0; i < 4; ++i)
            {
                const float ox = (i & 1) ? h * 0.5f : -h * 0.5f, oz = (i & 2) ? h * 0.5f : -h * 0.5f;
                const ImU32 col = (i == 1 || i == 2) ? accent : shade(accent, 0.75f);
                m.box(at(c, ox - s, 0.0f, oz - s), at(c, ox + s, 0.22f, oz + s), col, col);
            }
            m.box(at(c, -h * 0.5f - s, 0.22f, -h * 0.5f - s), at(c, -h * 0.5f + s, 0.44f, h * 0.5f + s), shade(accent, 0.9f), shade(accent, 0.9f));
            break;
        }
        case 12: // market: a square hall under a pyramid canopy
            m.frustum(1, at(c, 0, 0.0f, 0), at(c, 0, 0.28f, 0), h * 1.30f, h * 1.10f, 4, metal, metal, 0.785f);
            m.frustum(1, at(c, 0, 0.28f, 0), at(c, 0, 0.60f, 0), h * 1.30f, 0.0f, 4, accent, accent, 0.785f);
            break;
        default:
            m.box(at(c, -h, 0.0f, -h), at(c, h, 0.50f, h), metal, metal);
            break;
    }
}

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

    model3d::view v;
    v.set(turn, k_elevation);
    const float wing_len = 1.6f;
    const float extent   = std::sqrt(static_cast<float>(gw * gw + gh * gh)) * 0.5f + wing_len + 0.4f;
    v.px    = std::min(size.x, size.y) * 0.46f / extent;
    v.persp = extent * 4.0f;
    v.c     = { p.x + size.x * 0.5f, p.y + size.y * 0.55f };

    const float cx = (static_cast<float>(gw) - 1.0f) * 0.5f, cz = (static_cast<float>(gh) - 1.0f) * 0.5f;
    auto slot_at = [&](int col, int row) -> v3 { return { static_cast<float>(col) - cx, 0.0f, static_cast<float>(row) - cz }; };
    auto filled = [&](int col, int row) {
        const int idx = row * gw + col;
        return idx == st.centre() || st.slots[static_cast<std::size_t>(idx)] != null_entity;
    };

    const ImU32 nation = palette::nation_colour(st.owner);
    // The floor: empty slots as faint plates (drawn first, under everything).
    for (int row = 0; row < gh; ++row)
        for (int col = 0; col < gw; ++col)
            if (!filled(col, row))
            {
                const v3 c = slot_at(col, row);
                const float h = k_foot * 0.5f;
                dl->AddQuad(v.screen({ c.x - h, 0.0f, c.z - h }), v.screen({ c.x + h, 0.0f, c.z - h }),
                            v.screen({ c.x + h, 0.0f, c.z + h }), v.screen({ c.x - h, 0.0f, c.z + h }), k_plate, 1.0f);
            }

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

    // The core: an octagonal tower, its top in its owner's colour, a mast above. Each fitted
    // module: on the player's own station its kind's own model (BL-1826); on a rival's, the
    // incognito element's plain outlined block of one kind - nothing of what it is.
    mesh m(v);
    std::set<int> kinds;
    for (int row = 0; row < gh; ++row)
        for (int col = 0; col < gw; ++col)
        {
            const int idx = row * gw + col;
            const v3  c   = slot_at(col, row);
            const float h = k_foot * 0.5f;
            if (idx == st.centre())
            {
                m.frustum(1, c, { c.x, 0.95f, c.z }, h * 1.02f, h * 0.92f, 8, palette::station_core, nation, 0.39f);
                m.rod(1, { c.x, 0.95f, c.z }, { c.x, 1.30f, c.z }, 0.025f, palette::model_metal);
                ++out.blocks;
                continue;
            }
            const entity_id a = st.slots[static_cast<std::size_t>(idx)];
            if (a == null_entity)
                continue;
            int kind = -1;
            if (own)
                if (const auto ait = w.space_assets.find(a); ait != w.space_assets.end()
                    && ait->second.module != k_no_station_module)
                    kind = ait->second.module;
            if (kind < 0)
            {
                m.outline = !own;
                m.box({ c.x - h * 0.92f, 0.0f, c.z - h * 0.92f }, { c.x + h * 0.92f, 0.55f, c.z + h * 0.92f },
                      palette::station_module, palette::station_module);
                m.outline = false;
            }
            else
            {
                // Outward: toward the grid's nearer long edge, for a dock's port or a yard's bay.
                const float dx = c.x / std::max(0.5f, cx), dz = c.z / std::max(0.5f, cz);
                const int   ax = std::fabs(dx) >= std::fabs(dz) ? 0 : 2;
                const float sg = (ax == 0 ? c.x : c.z) >= 0.0f ? 1.0f : -1.0f;
                add_station_module(m, kind, c, h * 0.92f, ax, sg);
                kinds.insert(kind);
            }
            ++out.blocks;
        }

    // The solar wings, off either end of the core's row: a lattice of panel cells on a boom.
    {
        const v3 core = slot_at(gw / 2, gh / 2);
        const float x_in = static_cast<float>(gw) * 0.5f + 0.15f;
        for (int side = -1; side <= 1; side += 2)
        {
            const float sd = static_cast<float>(side);
            const float x0 = core.x + sd * x_in;
            for (int k = 0; k < 3; ++k)
            {
                const float a0 = x0 + sd * (static_cast<float>(k) * wing_len / 3.0f + 0.03f);
                const float a1 = x0 + sd * (static_cast<float>(k + 1) * wing_len / 3.0f - 0.03f);
                m.box({ std::min(a0, a1), 0.48f, core.z - 0.34f }, { std::max(a0, a1), 0.52f, core.z + 0.34f },
                      palette::model_panel, shade(palette::model_panel, 0.7f));
            }
            dl->AddLine(v.screen({ core.x + sd * (static_cast<float>(gw) * 0.5f - 0.5f), 0.5f, core.z }),
                        v.screen({ x0 + sd * wing_len, 0.5f, core.z }), k_strut, 2.0f);
        }
    }

    out.faces = m.paint(dl, palette::station_edge);
    out.kinds = static_cast<int>(kinds.size());
    return out;
}

float station_module_signature(int kind)
{
    model3d::view v;
    v.set(0.6f, k_elevation);
    v.px = 40.0f;
    v.persp = 12.0f;
    mesh m(v);
    add_station_module(m, kind, { 0.0f, 0.0f, 0.0f }, k_foot * 0.5f * 0.92f, 0, 1.0f);
    float sig = static_cast<float>(m.faces.size()) * 1000.0f;
    for (const model3d::face& f : m.faces)
        for (int k = 0; k < f.n; ++k)
            sig += f.p[k].x * 0.37f + f.p[k].y * 0.61f;
    return sig;
}

} // namespace ui
