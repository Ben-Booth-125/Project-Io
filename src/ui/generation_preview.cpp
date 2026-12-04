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

    // ORBIT POSITIONS: OUTWARD ORDER ON A LOG SCALE, NEVER TOUCHING (BL-1827,
    // BL-1834; Ben, 2026-12-04: "space out the planets more, currently they
    // overlap somewhat"). Each planet (and the belt, as one slot) keeps its
    // outward order; neighbours stand at least far enough apart that neither
    // their discs nor their two-line labels touch, and the width left over is
    // shared out by the log scale, so each step outward still takes a share of
    // the width in proportion to its ratio. Where one row of labels cannot fit,
    // the labels stagger onto two rows and only every other neighbour's label
    // spaces against its own.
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
    const auto log_t = [&](float au) {
        return std::clamp(std::log(std::max(au, min_au) / min_au) / span, 0.0f, 1.0f);
    };

    const auto drawable = [&](const preview_body& b) { return b.state || b.kind_label; };
    const auto kind_of  = [&](const preview_body& b) {
        return b.state ? archetype_name(b.state->archetype) : b.kind_label;
    };
    const auto disc_r = [&](const preview_body& b) {
        float r = std::clamp(6.0f + 10.0f * std::cbrt(b.mass_earths), 4.0f, 20.0f);
        if (b.giant)
            r = 18.0f + 2.5f * std::cbrt(b.mass_earths / 15.0f);
        if (b.parent_orbit_au > 0.0f)
            r *= 0.7f;
        return r;
    };
    const auto has_rim = [&](const preview_body& b) {
        return b.state && b.state->profile.atmosphere >= atmosphere_class::moderate;
    };

    // The belt's dots, outward, and its caption.
    std::vector<std::size_t> belt_order;
    for (std::size_t i = 0; i < count; ++i)
        if (bodies[i].belt && drawable(bodies[i]))
            belt_order.push_back(i);
    std::stable_sort(belt_order.begin(), belt_order.end(),
                     [&](std::size_t a, std::size_t b) { return bodies[a].orbit_au < bodies[b].orbit_au; });
    char belt_cap[64] = "";
    if (has_belt && !belt_order.empty())
        std::snprintf(belt_cap, sizeof belt_cap, "Belt: %d notable asteroid%s",
                      static_cast<int>(belt_order.size()), belt_order.size() == 1 ? "" : "s");
    const float belt_cap_w = belt_cap[0] ? ImGui::CalcTextSize(belt_cap).x : 0.0f;

    // The row along the ecliptic: each planet, and the belt as one slot.
    constexpr std::size_t k_belt_slot = static_cast<std::size_t>(-1);
    struct slot
    {
        std::size_t body;       ///< Index into bodies, or k_belt_slot.
        float       t;          ///< Log position, 0..1.
        float       disc_half;  ///< Half its extent on the ecliptic (disc and rings).
        float       label_half; ///< Half its label's width.
    };
    std::vector<slot> row;
    float r_max = 0.0f;
    for (std::size_t i = 0; i < count; ++i)
    {
        const preview_body& b = bodies[i];
        if (!drawable(b) || b.belt || b.parent_orbit_au > 0.0f) continue;
        const float r    = disc_r(b);
        const float ring = b.is_home ? 6.0f + 1.0f : has_rim(b) ? 2.5f + 1.0f : 0.0f;
        const float lw   = std::max(ImGui::CalcTextSize(b.name).x, ImGui::CalcTextSize(kind_of(b)).x);
        row.push_back({i, log_t(b.orbit_au), r + ring, lw * 0.5f});
        r_max = std::max(r_max, r);
    }
    if (has_belt)
    {
        // Wide enough for its dots to stand clear of each other and its caption.
        const float w = std::max({80.0f, belt_cap_w,
                                  16.0f * static_cast<float>(belt_order.size())});
        const float t = 0.5f * (log_t(belt_inner_au) + log_t(belt_outer_au));
        row.push_back({k_belt_slot, t, w * 0.5f, 0.0f});
    }
    std::stable_sort(row.begin(), row.end(), [](const slot& a, const slot& b) { return a.t < b.t; });

    constexpr float k_disc_gap  = 10.0f; // px between neighbouring discs
    constexpr float k_label_gap = 14.0f; // px between labels on one row
    // The tightest packing, first centre at 0: one row of labels, or two.
    const auto pack = [&](bool stagger, std::vector<float>& at) {
        at.assign(row.size(), 0.0f);
        for (std::size_t k = 1; k < row.size(); ++k)
        {
            float x = at[k - 1] + row[k - 1].disc_half + row[k].disc_half + k_disc_gap;
            if (!stagger)
                x = std::max(x, at[k - 1] + row[k - 1].label_half + row[k].label_half + k_label_gap);
            else if (k >= 2)
                x = std::max(x, at[k - 2] + row[k - 2].label_half + row[k].label_half + k_label_gap);
            at[k] = x;
        }
        return at.empty() ? 0.0f : at.back();
    };

    const float right    = p0.x + sz.x;
    const float x_lo     = p0.x + star_r * 1.4f + 24.0f + (row.empty() ? 0.0f : row.front().disc_half);
    const float last_lab = row.empty() ? 0.0f : row.back().label_half + 8.0f;
    const float x_hi     = right - std::max(110.0f, last_lab);
    const float width    = std::max(0.0f, x_hi - x_lo);

    std::vector<float> packed;
    bool stagger = false;
    float need = pack(false, packed);
    if (need > width)
    {
        stagger = true;
        need = pack(true, packed);
    }
    // Squeezed past even two rows (a pane too narrow for the preset): scale down.
    const float squeeze = need > width && need > 0.0f ? width / need : 1.0f;
    const float slack   = std::max(0.0f, width - need);
    const float t0 = row.empty() ? 0.0f : row.front().t;
    const float t1 = row.empty() ? 1.0f : row.back().t;
    const float dt = std::max(t1 - t0, 1.0e-4f);
    std::vector<float> body_x(count, x_lo);
    std::vector<int>   body_row(count, 0);
    float belt_x0 = 0.0f, belt_x1 = 0.0f;
    for (std::size_t k = 0; k < row.size(); ++k)
    {
        const float x = x_lo + packed[k] * squeeze + slack * (row[k].t - t0) / dt;
        if (row[k].body == k_belt_slot)
        {
            belt_x0 = x - row[k].disc_half;
            belt_x1 = x + row[k].disc_half;
            continue;
        }
        body_x[row[k].body] = x;
        // Two rows: alternate along the row (the belt slot takes no label row).
        body_row[row[k].body] = stagger ? (static_cast<int>(k) & 1) : 0;
    }
    // A moon draws at its primary (which shares its orbit_au).
    for (std::size_t i = 0; i < count; ++i)
    {
        const preview_body& b = bodies[i];
        if (!drawable(b) || b.parent_orbit_au <= 0.0f) continue;
        float best = 1.0e9f;
        for (const slot& s : row)
        {
            if (s.body == k_belt_slot) continue;
            const float d = std::fabs(bodies[s.body].orbit_au - b.orbit_au);
            if (d < best) { best = d; body_x[i] = body_x[s.body]; }
        }
    }

    // Label rows: one baseline under the largest disc; the second one label
    // block lower.
    const float label_y0 = cy + r_max + 10.0f;
    const float label_y1 = label_y0 + 2.0f * line + 4.0f;

    // The belt: a faint band across its slot, its notable asteroids as dots
    // spread evenly inside it in outward order, and one caption under it. A
    // label per asteroid would stack five catalogue names into the band.
    if (has_belt)
        dl->AddRectFilled({belt_x0, cy - 26.0f}, {belt_x1, cy + 26.0f}, IM_COL32(150, 140, 120, 18), 6.0f);
    for (std::size_t k = 0; k < belt_order.size(); ++k)
    {
        const float f = (static_cast<float>(k) + 0.5f) / static_cast<float>(belt_order.size());
        body_x[belt_order[k]] = has_belt ? belt_x0 + (belt_x1 - belt_x0) * f : x_lo;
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
        if (!drawable(b)) continue;
        const bool  moon = b.parent_orbit_au > 0.0f;
        const float x    = body_x[i];
        const ImU32 bc   = b.state ? archetype_colour(*b.state) : static_cast<ImU32>(b.colour);
        const char* kind = kind_of(b);
        ++drawn.bodies;

        if (b.belt)
        {
            // Spread vertically by order so neighbours never sit on one point.
            static constexpr float k_jitter[5] = { -14.0f, 10.0f, -4.0f, 18.0f, -20.0f };
            const float y = cy + k_jitter[belt_seen % 5];
            dl->AddCircleFilled({x, y}, 3.5f, bc);
            drawn.discs.push_back({x, y, 3.5f});
            ++belt_seen;
            ++drawn.belt_dots;
            continue;
        }

        const float r = disc_r(b);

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
            if (has_rim(b))
                dl->AddCircle({x, y}, r + 2.5f, (bc & 0x00FFFFFF) | (90u << 24), 0, 1.5f);
            const float lx = x + r + 6.0f;
            dl->AddText({lx, y - line}, col_dim, b.name); // fit-exempt: free-floating canvas label, sized to its own text, no bounding box to overflow
            dl->AddText({lx, y}, col_dim, kind);          // fit-exempt: free-floating canvas label, sized to its own text, no bounding box to overflow
            drawn.discs.push_back({x, y, r});
            drawn.label_boxes.push_back({lx, y - line, lx + text_w, y + line});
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
        if (has_rim(b))
            dl->AddCircle({x, cy}, r + 2.5f, (bc & 0x00FFFFFF) | (90u << 24), 0, 1.5f);
        if (b.is_home)
            dl->AddCircle({x, cy}, r + 6.0f, IM_COL32(225, 230, 240, 200), 0, 2.0f);
        drawn.discs.push_back({x, cy, r});

        const float ly = body_row[i] == 0 ? label_y0 : label_y1;
        if (body_row[i] != 0)
            // A faint leader down to a second-row label.
            dl->AddLine({x, cy + r + 4.0f}, {x, ly - 2.0f}, IM_COL32(120, 128, 145, 50), 1.0f);
        label_centred(dl, {x, ly}, b.name,
                      b.is_home ? IM_COL32(225, 230, 240, 255) : col_dim);
        label_centred(dl, {x, ly + line}, kind, col_dim);
        const float lw = std::max(ImGui::CalcTextSize(b.name).x, ImGui::CalcTextSize(kind).x);
        drawn.label_boxes.push_back({x - lw * 0.5f, ly, x + lw * 0.5f, ly + 2.0f * line});
        add_label(b.name);
    }

    if (belt_cap[0] && drawn.belt_dots > 0)
    {
        // Under the band, and under both label rows when they stagger.
        const float cap_y = stagger ? label_y1 + 2.0f * line + 4.0f
                                    : std::max(cy + 34.0f + 2.0f * line, label_y0 + 2.0f * line + 4.0f);
        const float cap_x = (belt_x0 + belt_x1) * 0.5f;
        label_centred(dl, {cap_x, cap_y}, belt_cap, col_dim);
        drawn.label_boxes.push_back({cap_x - belt_cap_w * 0.5f, cap_y, cap_x + belt_cap_w * 0.5f, cap_y + line});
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

system_preview_drawn& system_preview_last()
{
    static system_preview_drawn last;
    return last;
}

system_preview_drawn draw_system_preview(const preview_body* bodies, std::size_t count,
                                         const planetology_params& params,
                                         float belt_inner_au, float belt_outer_au)
{
    system_preview_drawn drawn;
    system_preview_last() = drawn;
    if (!bodies || count == 0) return drawn;

    ImDrawList*  dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 sz = ImGui::GetContentRegionAvail();
    if (sz.x < 50.0f || sz.y < 50.0f) return drawn;

    dl->PushClipRect(p0, {p0.x + sz.x, p0.y + sz.y}, true);
    paint_system(dl, p0, sz, bodies, count, params, belt_inner_au, belt_outer_au, drawn);
    dl->PopClipRect();
    ImGui::Dummy(sz);
    system_preview_last() = drawn;
    return drawn;
}

} // namespace ui
