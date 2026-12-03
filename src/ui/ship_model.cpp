#include "ship_model.hpp"

#include "model_kit.hpp"
#include "presentation.hpp"

#include <algorithm>
#include <cmath>

namespace ui {

using model3d::mesh;
using model3d::shade;
using model3d::v3;

namespace {

/// The model's half length, model units: every hull fits a circle of about this radius.
constexpr float k_extent = 1.2f;

/// Hull @p hull, nose to +x, centred on @p o.
void add_hull(mesh& m, int hull, v3 o, ImU32 nation)
{
    const ImU32 metal = palette::model_metal;
    const ImU32 dark  = palette::model_dark;
    const ImU32 glow  = palette::model_glow;
    const auto  p     = [&](float x, float y, float z) { return v3{ o.x + x, o.y + y, o.z + z }; };
    switch (hull)
    {
        case 0: // Hauler: a spine of containers, a cab forward, one drive aft
            m.rod(0, p(-0.90f, 0, 0), p(0.75f, 0, 0), 0.05f, dark);
            m.box(p(0.66f, -0.13f, -0.16f), p(1.00f, 0.13f, 0.16f), metal, metal);
            for (int i = 0; i < 3; ++i)
            {
                const float x0 = -0.68f + 0.42f * static_cast<float>(i);
                const ImU32 col = (i % 2) == 0 ? nation : shade(nation, 0.75f);
                m.box(p(x0, -0.15f, 0.03f), p(x0 + 0.36f, 0.15f, 0.32f), col, col);
                m.box(p(x0, -0.15f, -0.32f), p(x0 + 0.36f, 0.15f, -0.03f), col, col);
            }
            m.frustum(0, p(-0.88f, 0, 0), p(-1.12f, 0, 0), 0.12f, 0.19f, 8, dark, glow);
            break;
        case 1: // Lander: a squat legged body, a cab dome, four splayed feet
            m.frustum(1, p(0, -0.22f, 0), p(0, 0.20f, 0), 0.50f, 0.36f, 8, metal, nation, 0.39f);
            m.frustum(1, p(0, 0.20f, 0), p(0, 0.38f, 0), 0.24f, 0.0f, 8, shade(metal, 1.1f), metal, 0.39f);
            for (int i = 0; i < 4; ++i)
            {
                const float sx = (i & 1) ? 0.55f : -0.55f, sz = (i & 2) ? 0.55f : -0.55f;
                m.rod(1, p(sx, -0.55f, sz), p(sx, -0.12f, sz), 0.03f, dark);
                m.rod(0, p(sx * 0.55f, -0.14f, sz), p(sx, -0.14f, sz), 0.025f, dark);
                m.box(p(sx - 0.08f, -0.58f, sz - 0.08f), p(sx + 0.08f, -0.54f, sz + 0.08f), dark, dark);
            }
            m.frustum(1, p(0, -0.22f, 0), p(0, -0.34f, 0), 0.16f, 0.22f, 8, dark, glow);
            break;
        case 2: // Tug: a stubby body on a big drive, a claw forward
            m.box(p(-0.40f, -0.20f, -0.26f), p(0.35f, 0.20f, 0.26f), nation, metal);
            m.frustum(0, p(-0.40f, 0, 0), p(-0.86f, 0, 0), 0.18f, 0.28f, 8, dark, glow);
            m.rod(0, p(0.35f, 0, -0.20f), p(0.86f, 0, -0.20f), 0.04f, metal);
            m.rod(0, p(0.35f, 0, 0.20f), p(0.86f, 0, 0.20f), 0.04f, metal);
            m.rod(2, p(0.86f, 0, -0.20f), p(0.86f, 0, -0.07f), 0.045f, nation);
            m.rod(2, p(0.86f, 0, 0.07f), p(0.86f, 0, 0.20f), 0.045f, nation);
            break;
        case 3: // Frigate: a slim dart, swept fins, one turret
            m.frustum(0, p(-0.80f, 0, 0), p(0.55f, 0, 0), 0.22f, 0.18f, 6, metal, metal, 0.52f);
            m.frustum(0, p(0.55f, 0, 0), p(1.10f, 0, 0), 0.18f, 0.0f, 6, metal, metal, 0.52f);
            m.box(p(-0.80f, -0.02f, 0.18f), p(-0.30f, 0.02f, 0.58f), nation, nation);
            m.box(p(-0.80f, -0.02f, -0.58f), p(-0.30f, 0.02f, -0.18f), nation, nation);
            m.frustum(1, p(0.15f, 0.16f, 0), p(0.15f, 0.28f, 0), 0.11f, 0.09f, 6, dark, dark);
            m.rod(0, p(0.15f, 0.23f, 0), p(0.55f, 0.23f, 0), 0.025f, dark);
            m.frustum(0, p(-0.80f, 0, 0), p(-0.98f, 0, 0), 0.14f, 0.18f, 8, dark, glow);
            break;
        case 4: // Cruiser: a broad hull, a prow, a superstructure, two turrets, twin drives
            m.box(p(-1.00f, -0.20f, -0.32f), p(0.70f, 0.20f, 0.32f), metal, metal);
            m.frustum(0, p(0.70f, 0, 0), p(1.15f, 0, 0), 0.40f, 0.10f, 4, metal, metal, 0.785f);
            m.box(p(-0.62f, 0.20f, -0.17f), p(0.00f, 0.42f, 0.17f), nation, shade(metal, 0.9f));
            m.box(p(-0.48f, 0.42f, -0.10f), p(-0.20f, 0.56f, 0.10f), metal, metal);
            for (int i = 0; i < 2; ++i)
            {
                const float x = 0.22f + 0.30f * static_cast<float>(i);
                m.frustum(1, p(x, 0.20f, 0), p(x, 0.31f, 0), 0.11f, 0.09f, 6, dark, dark);
                m.rod(0, p(x, 0.26f, 0), p(x + 0.32f, 0.26f, 0), 0.025f, dark);
            }
            m.frustum(0, p(-1.00f, 0, -0.17f), p(-1.20f, 0, -0.17f), 0.12f, 0.16f, 8, dark, glow);
            m.frustum(0, p(-1.00f, 0, 0.17f), p(-1.20f, 0, 0.17f), 0.12f, 0.16f, 8, dark, glow);
            break;
        default:
            m.box(p(-0.6f, -0.2f, -0.2f), p(0.6f, 0.2f, 0.2f), metal, metal);
            break;
    }
}

/// Formation offsets (model units, before the formation's scale): the head, then two behind.
constexpr float k_slot[3][2] = { { 0.55f, 0.0f }, { -0.55f, -0.75f }, { -0.55f, 0.75f } };

} // namespace

int draw_ship_formation(ImDrawList* dl, const int* hulls, int n, ImVec2 c, float r, float turn,
                        float elevation_rad, ImU32 nation)
{
    if (n <= 0 || r < 2.0f)
        return 0;
    n = std::min(n, 3);
    model3d::view v;
    v.set(turn, elevation_rad);
    // One ship fills the circle; a formation's extent is about twice a ship's.
    const float span = n == 1 ? k_extent : k_extent * 1.95f;
    v.px    = r / span;
    v.persp = span * 6.0f;
    v.c     = c;
    mesh m(v);
    for (int i = 0; i < n; ++i)
    {
        const v3 o = n == 1 ? v3{ 0, 0, 0 } : v3{ k_slot[i][0] * k_extent, 0.0f, k_slot[i][1] * k_extent };
        add_hull(m, hulls[i], o, nation);
    }
    return m.paint(dl, palette::station_edge);
}

float ship_heading_for(float dx, float dy, float elevation_rad)
{
    const float se = std::max(0.2f, std::sin(elevation_rad));
    if (std::fabs(dx) + std::fabs(dy) < 1e-4f)
        return 0.0f;
    return std::atan2(dy / se, dx);
}

std::vector<int> space_unit_group_hulls(const world& w, entity_id unit, int cap)
{
    std::vector<int> out;
    const auto it = w.space_units.find(unit);
    if (it == w.space_units.end())
        return out;
    const space_unit& u = it->second;
    const bool moving = u.state == space_unit_state::in_transit;
    out.push_back(static_cast<int>(u.hull));
    for (const auto& [id, o] : w.space_units)
    {
        if (static_cast<int>(out.size()) >= cap)
            break;
        if (id == unit || o.owner != u.owner)
            continue;
        const bool o_moving = o.state == space_unit_state::in_transit;
        if (moving != o_moving)
            continue;
        if (moving ? (o.node == u.node && o.dest == u.dest && o.days_remaining == u.days_remaining)
                   : o.node == u.node)
            out.push_back(static_cast<int>(o.hull));
    }
    return out;
}

ship_model_drawn& ship_model_last()
{
    static ship_model_drawn last;
    return last;
}

ship_model_drawn draw_ship_locator_model(ImDrawList* dl, const world& w, entity_id unit, ImVec2 p, ImVec2 size,
                                         float turn, bool group)
{
    ship_model_drawn out;
    const auto it = w.space_units.find(unit);
    if (it == w.space_units.end() || size.x < 8.0f || size.y < 8.0f)
        return out;
    const std::vector<int> hulls = space_unit_group_hulls(w, unit, group ? 3 : 1);
    const float r = std::min(size.x, size.y) * 0.44f;
    const ImVec2 c{ p.x + size.x * 0.5f, p.y + size.y * 0.52f };
    out.unit  = unit;
    out.hull  = hulls.empty() ? -1 : hulls.front();
    out.ships = static_cast<int>(hulls.size());
    out.turn  = turn;
    out.faces = draw_ship_formation(dl, hulls.data(), static_cast<int>(hulls.size()), c, r, turn,
                                    30.0f * 3.14159265f / 180.0f, palette::nation_colour(it->second.owner));
    return out;
}

float ship_hull_signature(int hull)
{
    model3d::view v;
    v.set(0.6f, 0.5f);
    v.px    = 40.0f;
    v.persp = 12.0f;
    mesh m(v);
    add_hull(m, hull, { 0, 0, 0 }, IM_COL32(200, 80, 80, 255));
    float sig = static_cast<float>(m.faces.size()) * 1000.0f;
    for (const model3d::face& f : m.faces)
        for (int k = 0; k < f.n; ++k)
            sig += f.p[k].x * 0.37f + f.p[k].y * 0.61f;
    return sig;
}

} // namespace ui
