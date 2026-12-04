#include "generation_preview.hpp"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>

namespace ui {

namespace {

// Deterministic hash for the drawing's one texture decision (the metallicity
// speckle), seeded from the params' own numbers.
uint32_t fnv1a(const void* data, std::size_t n, uint32_t h = 2166136261u)
{
    const auto* p = static_cast<const unsigned char*>(data);
    for (std::size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 16777619u; }
    return h;
}

// xorshift step — cheap, deterministic, good enough for speckle placement.
uint32_t next(uint32_t& s)
{
    s ^= s << 13; s ^= s >> 17; s ^= s << 5;
    return s;
}
float frand(uint32_t& s) { return static_cast<float>(next(s) & 0xFFFFFF) / 16777215.0f; }

ImU32 lerp_col(ImU32 a, ImU32 b, float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    const auto ch = [&](int sh) {
        const float av = static_cast<float>((a >> sh) & 0xFF);
        const float bv = static_cast<float>((b >> sh) & 0xFF);
        return static_cast<ImU32>(av + (bv - av) * t) << sh;
    };
    return ch(0) | ch(8) | ch(16) | ch(24);
}

// Star colour from mass: M-dwarf red through sun-warm white to A-type blue.
ImU32 star_colour(float mass)
{
    constexpr ImU32 red   = IM_COL32(255, 140,  90, 255);
    constexpr ImU32 warm  = IM_COL32(255, 244, 214, 255);
    constexpr ImU32 blue  = IM_COL32(190, 210, 255, 255);
    if (mass < 1.0f) return lerp_col(red, warm, (mass - 0.6f) / 0.4f);
    return lerp_col(warm, blue, (mass - 1.0f) / 0.5f);
}

// Small archetype disc colour for the system view.
ImU32 archetype_colour(const planetology_state& st)
{
    switch (st.archetype)
    {
        case body_archetype::cradle:        return IM_COL32(110, 150, 190, 255);
        case body_archetype::mat_world:     return IM_COL32( 96, 130, 110, 255);
        case body_archetype::boring_billion:return IM_COL32(120, 130, 120, 255);
        case body_archetype::graveyard:     return IM_COL32(140, 128, 104, 255);
        case body_archetype::waterworld:    return IM_COL32( 70, 110, 170, 255);
        case body_archetype::oven:          return IM_COL32(210, 160,  90, 255);
        case body_archetype::snowball_lock: return IM_COL32(205, 215, 225, 255);
        case body_archetype::relict_wet:    return IM_COL32(180, 120,  90, 255);
        case body_archetype::ocean_vault:   return IM_COL32(150, 180, 205, 255);
        case body_archetype::cryo_organic:  return IM_COL32(190, 170, 110, 255);
        case body_archetype::bake_out:      return IM_COL32(200, 180, 120, 255);
        default:                            return IM_COL32(120, 120, 120, 255);
    }
}

constexpr ImU32 col_dim = IM_COL32(120, 128, 145, 255);

void label_centred(ImDrawList* dl, ImVec2 at, const char* text, ImU32 col)
{
    const ImVec2 ts = ImGui::CalcTextSize(text);
    dl->AddText({at.x - ts.x * 0.5f, at.y}, col, text); // fit-exempt: free-floating canvas label, sized to its own text, no bounding box to overflow
}

// ---------------------------------------------------------------------------
// Round 0 — the system: star, orbits, bodies.
// ---------------------------------------------------------------------------
void paint_system(ImDrawList* dl, ImVec2 p0, ImVec2 sz,
                  const preview_body* bodies, std::size_t count,
                  const planetology_params& params,
                  float belt_inner_au, float belt_outer_au,
                  system_preview_drawn& drawn)
{
    const float cy   = p0.y + sz.y * 0.45f;
    const float line = ImGui::GetTextLineHeight();

    // The star at the left edge; size and colour from its mass.
    const ImU32 sc     = star_colour(params.star_mass);
    // Capped by the pane's width (BL-1827): a tall pane drew a star that ate
    // the room an Expansive system's inner bodies need.
    const float star_r = std::min(sz.y * (0.085f + 0.05f * (params.star_mass - 0.6f)),
                                  sz.x * (0.075f + 0.04f * (params.star_mass - 0.6f)));
    const ImVec2 star_c{p0.x + star_r * 0.4f, cy};
    dl->AddCircleFilled(star_c, star_r * 1.35f, (sc & 0x00FFFFFF) | (22u << 24));
    dl->AddCircleFilled(star_c, star_r, sc);
    drawn.bodies = 1; // the star

    // ORBIT POSITIONS ON A LOG SCALE (BL-1827). An Expansive system runs from
    // the inner rock at ~0.4 AU to an ice giant past 15 AU; on the old sqrt
    // scale the homeworld and the outer rock beyond it drew ~40 px apart. The
    // log scale gives each step outward the same share of the width.
    const bool has_belt = belt_outer_au > belt_inner_au && belt_inner_au > 0.0f;
    float min_au = 1.0e9f, max_au = 0.0f;
    for (std::size_t i = 0; i < count; ++i)
    {
        if (bodies[i].orbit_au <= 0.0f) continue;
        min_au = std::min(min_au, bodies[i].orbit_au);
        max_au = std::max(max_au, bodies[i].orbit_au);
    }
    if (has_belt)
        max_au = std::max(max_au, belt_outer_au);
    if (max_au <= 0.0f) { min_au = 1.0f; max_au = 1.0f; }
    const float span = std::log(std::max(max_au / min_au, 1.0001f));
    const float x_lo = p0.x + star_r * 1.4f + 24.0f;
    const float x_hi = p0.x + sz.x - 110.0f;
    const auto orbit_x = [&](float au) {
        const float t = std::log(std::max(au, min_au) / min_au) / span;
        return x_lo + (x_hi - x_lo) * std::clamp(t, 0.0f, 1.0f);
    };

    // The belt: a faint band across its bounds, its notable asteroids as dots
    // inside it, and one caption under it. A label per asteroid would stack
    // five catalogue names into the band's width.
    if (has_belt)
    {
        const float bx0 = orbit_x(belt_inner_au), bx1 = orbit_x(belt_outer_au);
        dl->AddRectFilled({bx0, cy - 26.0f}, {bx1, cy + 26.0f}, IM_COL32(150, 140, 120, 18), 6.0f);
    }

    auto add_label = [&](const char* name) {
        if (name == nullptr || name[0] == '\0') return;
        if (!drawn.labels.empty()) drawn.labels += ", ";
        drawn.labels += name;
    };

    int belt_seen = 0;
    // Each moon's disc-and-label box, so a moon whose primary sits close to
    // another's (the homeworld and the outer rock) rises clear of it.
    std::vector<ImVec4> moon_boxes;
    for (std::size_t i = 0; i < count; ++i)
    {
        const preview_body& b = bodies[i];
        if (!b.state && !b.kind_label) continue;
        const bool  moon = b.parent_orbit_au > 0.0f;
        const float x    = orbit_x(b.orbit_au);
        const ImU32 bc   = b.state ? archetype_colour(*b.state) : static_cast<ImU32>(b.colour);
        const char* kind = b.state ? archetype_name(b.state->archetype) : b.kind_label;
        ++drawn.bodies;

        if (b.belt)
        {
            // Spread vertically by order so neighbours never sit on one point.
            static constexpr float k_jitter[5] = { -14.0f, 10.0f, -4.0f, 18.0f, -20.0f };
            const float y = cy + k_jitter[belt_seen % 5];
            dl->AddCircleFilled({x, y}, 3.5f, bc);
            ++belt_seen;
            ++drawn.belt_dots;
            continue;
        }

        float r = std::clamp(6.0f + 10.0f * std::cbrt(b.mass_earths), 4.0f, 20.0f);
        if (b.giant)
            r = 18.0f + 2.5f * std::cbrt(b.mass_earths / 15.0f);
        if (moon)
            r *= 0.7f;

        if (moon)
        {
            // A moon rides above its primary (which shares its orbit_au), one
            // step further up per moon, tethered to it by a faint line; its
            // name and kind read to its right so a giant's moons stack cleanly.
            const float pitch = std::max(36.0f, 2.0f * line + 6.0f);
            const float text_w = std::max(ImGui::CalcTextSize(b.name).x,
                                          ImGui::CalcTextSize(kind).x);
            const float x0 = x - r - 2.0f, x1 = x + r + 6.0f + text_w;
            float y = cy - 46.0f - pitch * static_cast<float>(b.moon_index);
            for (int lift = 0; lift < 8; ++lift)
            {
                const float y0 = y - std::max(r, line) - 2.0f, y1 = y + std::max(r, line) + 2.0f;
                bool clear = true;
                for (const ImVec4& q : moon_boxes)
                    if (x0 < q.z && q.x < x1 && y0 < q.w && q.y < y1) { clear = false; break; }
                if (clear) break;
                y -= pitch;
            }
            moon_boxes.push_back({x0, y - std::max(r, line) - 2.0f, x1, y + std::max(r, line) + 2.0f});
            dl->AddLine({x, cy - 12.0f}, {x, y + r}, IM_COL32(120, 128, 145, 55), 1.0f);
            dl->AddCircleFilled({x, y}, r, bc);
            if (b.state && b.state->profile.atmosphere >= atmosphere_class::moderate)
                dl->AddCircle({x, y}, r + 2.5f, (bc & 0x00FFFFFF) | (90u << 24), 0, 1.5f);
            const float lx = x + r + 6.0f;
            dl->AddText({lx, y - line}, col_dim, b.name); // fit-exempt: free-floating canvas label, sized to its own text, no bounding box to overflow
            dl->AddText({lx, y}, col_dim, kind);          // fit-exempt: free-floating canvas label, sized to its own text, no bounding box to overflow
            add_label(b.name);
            continue;
        }

        // A planet sits on the ecliptic line with a faint arc of its solar track.
        dl->PathArcTo({star_c.x, cy}, x - star_c.x, -0.35f, 0.35f, 24);
        dl->PathStroke(IM_COL32(120, 128, 145, 40), 0, 1.0f);
        dl->AddCircleFilled({x, cy}, r, bc);
        if (b.giant)
        {
            // Two darker bands, so a giant reads as gas rather than a big rock.
            const ImU32 band = lerp_col(bc, IM_COL32(40, 40, 50, 255), 0.35f);
            dl->AddLine({x - r * 0.85f, cy - r * 0.3f}, {x + r * 0.85f, cy - r * 0.3f}, band, 2.0f);
            dl->AddLine({x - r * 0.9f, cy + r * 0.25f}, {x + r * 0.9f, cy + r * 0.25f}, band, 2.0f);
        }
        // Thin atmosphere rim where there is one to see.
        if (b.state && b.state->profile.atmosphere >= atmosphere_class::moderate)
            dl->AddCircle({x, cy}, r + 2.5f, (bc & 0x00FFFFFF) | (90u << 24), 0, 1.5f);
        if (b.is_home)
            dl->AddCircle({x, cy}, r + 6.0f, IM_COL32(225, 230, 240, 200), 0, 2.0f);

        const float ly = cy + r + 10.0f;
        label_centred(dl, {x, ly}, b.name,
                      b.is_home ? IM_COL32(225, 230, 240, 255) : col_dim);
        label_centred(dl, {x, ly + line}, kind, col_dim);
        add_label(b.name);
    }

    if (has_belt && drawn.belt_dots > 0)
    {
        char cap[64];
        std::snprintf(cap, sizeof cap, "Belt: %d notable asteroid%s", drawn.belt_dots,
                      drawn.belt_dots == 1 ? "" : "s");
        label_centred(dl, {(orbit_x(belt_inner_au) + orbit_x(belt_outer_au)) * 0.5f,
                           cy + 34.0f + 2.0f * line},
                      cap, col_dim);
    }

    // Metallicity as the nebula's dust: a faint speckle field, denser when rich.
    uint32_t s = fnv1a(&params.metallicity, sizeof params.metallicity, 77u);
    const int specks = static_cast<int>(60.0f * params.metallicity);
    for (int i = 0; i < specks; ++i)
    {
        const ImVec2 q{p0.x + frand(s) * sz.x, p0.y + frand(s) * sz.y};
        dl->AddCircleFilled(q, 1.0f, IM_COL32(200, 205, 220, 45));
    }
}

} // namespace

system_preview_drawn draw_system_preview(const preview_body* bodies, std::size_t count,
                                         const planetology_params& params,
                                         float belt_inner_au, float belt_outer_au)
{
    system_preview_drawn drawn;
    if (!bodies || count == 0) return drawn;

    ImDrawList*  dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 sz = ImGui::GetContentRegionAvail();
    if (sz.x < 50.0f || sz.y < 50.0f) return drawn;

    dl->PushClipRect(p0, {p0.x + sz.x, p0.y + sz.y}, true);
    paint_system(dl, p0, sz, bodies, count, params, belt_inner_au, belt_outer_au, drawn);
    dl->PopClipRect();
    ImGui::Dummy(sz);
    return drawn;
}

} // namespace ui
