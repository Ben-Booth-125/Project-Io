#include "icons.hpp"

#include "presentation.hpp"

#include <algorithm>
#include <array>
#include <cfloat> // FLT_MAX — unit_counter's text measure
#include <cmath>
#include <cstdio> // std::snprintf — unit_counter's count

namespace ui::icons {

namespace {

// Dark outline drawn around filled glyphs so they read on light terrain.
constexpr ImU32 outline = IM_COL32(20, 22, 28, 255);

void diamond(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    const ImVec2 v[4] = { {c.x, c.y - r}, {c.x + r, c.y}, {c.x, c.y + r}, {c.x - r, c.y} };
    dl->AddConvexPolyFilled(v, 4, fill);
}

// Faceted ore/mineral silhouette for extraction-site — an angular eight-sided
// crystal chunk, wider than tall, with cuts at all four corners. Distinct from
// the gem-diamond pip (a regular 4-point diamond) and the port triangle.
void ore_chunk(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    const float rx = r;           // horizontal half-extent
    const float ry = r * 0.72f;  // vertical half-extent (flatter than a diamond)
    const float cx = rx * 0.45f; // corner cut size (horizontal)
    const float cy = ry * 0.45f; // corner cut size (vertical)
    const ImVec2 v[8] = {
        { c.x - rx + cx, c.y - ry },   // top-left
        { c.x + rx - cx, c.y - ry },   // top-right
        { c.x + rx,      c.y - ry + cy }, // right-top facet
        { c.x + rx,      c.y + ry - cy }, // right-bottom facet
        { c.x + rx - cx, c.y + ry },   // bottom-right
        { c.x - rx + cx, c.y + ry },   // bottom-left
        { c.x - rx,      c.y + ry - cy }, // left-bottom facet
        { c.x - rx,      c.y - ry + cy }, // left-top facet
    };
    dl->AddConvexPolyFilled(v, 8, fill);
    dl->AddPolyline(v, 8, outline, ImDrawFlags_Closed, 1.0f);
}

void square(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    dl->AddRectFilled({c.x - r, c.y - r}, {c.x + r, c.y + r}, fill);
    dl->AddRect({c.x - r, c.y - r}, {c.x + r, c.y + r}, outline, 0.0f, 0, 1.0f);
}

void triangle(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    const ImVec2 v[3] = { {c.x, c.y - r}, {c.x + r, c.y + r}, {c.x - r, c.y + r} };
    dl->AddConvexPolyFilled(v, 3, fill);
    dl->AddPolyline(v, 3, outline, ImDrawFlags_Closed, 1.0f);
}

// Flat-top hexagon with a small hub dot — the Inland Logistics Hub marker (BL-149). A
// six-sided network-node silhouette, distinct from the launchpad circle and the port
// triangle, evoking a routing waypoint the land network converges on.
void hub_node(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    ImVec2 v[6];
    for (int i = 0; i < 6; ++i)
    {
        const float a = 3.14159265f / 3.0f * static_cast<float>(i); // 0°,60°,… flat-top
        v[i] = { c.x + r * std::cos(a), c.y + r * std::sin(a) };
    }
    dl->AddConvexPolyFilled(v, 6, fill);
    dl->AddPolyline(v, 6, outline, ImDrawFlags_Closed, 1.0f);
    dl->AddCircleFilled(c, r * 0.28f, outline); // hub node at the centre
}

// Shield silhouette — the Military Base marker (BL-325 S1). A flat top with
// shoulders tapering to a bottom point: the martial building, FILLED like every
// other building glyph — so it never reads as the port's upward triangle or the
// hub's hexagon. (The stroke-only unit chevron was deleted uncalled, BL-294; a
// unit marker returns with BL-157.)
void shield(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    const ImVec2 v[5] = {
        { c.x - r,        c.y - r },         // top-left
        { c.x + r,        c.y - r },         // top-right
        { c.x + r,        c.y + r * 0.25f }, // right shoulder
        { c.x,            c.y + r },         // bottom point
        { c.x - r,        c.y + r * 0.25f }, // left shoulder
    };
    dl->AddConvexPolyFilled(v, 5, fill);
    dl->AddPolyline(v, 5, outline, ImDrawFlags_Closed, 1.0f);
}

// Aircraft silhouette (BL-1450; MILITARY.md § Air) — top-down, nose up: a narrow
// fuselage, a pair of swept main wings and a small tailplane. Several convex parts,
// so each is outlined first and every fill is laid over every outline: the union
// then carries an outline on its outside edge only. The airbase marker and the wing
// marker both draw it; nothing else on the canvas has wings, so it never reads as
// the shield, the port's triangle or the hub's hexagon.
void aircraft(ImDrawList* dl, ImVec2 c, float r, ImU32 fill, bool outlined)
{
    const ImVec2 fus[6] = {
        { c.x,             c.y - r },          // nose
        { c.x + r * 0.16f, c.y - r * 0.62f },
        { c.x + r * 0.14f, c.y + r * 0.78f },
        { c.x,             c.y + r * 0.92f },  // tail
        { c.x - r * 0.14f, c.y + r * 0.78f },
        { c.x - r * 0.16f, c.y - r * 0.62f },
    };
    const ImVec2 wing_r[4] = {
        { c.x + r * 0.12f, c.y - r * 0.30f },
        { c.x + r * 1.00f, c.y + r * 0.22f },
        { c.x + r * 1.00f, c.y + r * 0.40f },
        { c.x + r * 0.12f, c.y + r * 0.18f },
    };
    const ImVec2 wing_l[4] = {
        { c.x - r * 0.12f, c.y - r * 0.30f },
        { c.x - r * 0.12f, c.y + r * 0.18f },
        { c.x - r * 1.00f, c.y + r * 0.40f },
        { c.x - r * 1.00f, c.y + r * 0.22f },
    };
    const ImVec2 tail[4] = {
        { c.x - r * 0.42f, c.y + r * 0.86f },
        { c.x - r * 0.10f, c.y + r * 0.58f },
        { c.x + r * 0.10f, c.y + r * 0.58f },
        { c.x + r * 0.42f, c.y + r * 0.86f },
    };
    if (outlined)
    {
        const float t = std::max(1.5f, r * 0.14f);
        dl->AddPolyline(fus, 6, outline, ImDrawFlags_Closed, t);
        dl->AddPolyline(wing_r, 4, outline, ImDrawFlags_Closed, t);
        dl->AddPolyline(wing_l, 4, outline, ImDrawFlags_Closed, t);
        dl->AddPolyline(tail, 4, outline, ImDrawFlags_Closed, t);
    }
    dl->AddConvexPolyFilled(fus, 6, fill);
    dl->AddConvexPolyFilled(wing_r, 4, fill);
    dl->AddConvexPolyFilled(wing_l, 4, fill);
    dl->AddConvexPolyFilled(tail, 4, fill);
}

// Market-stall silhouette — the Planetary Marketplace marker (BL-1266/BL-1269;
// TRADE.md § The Planetary Marketplace). An awning — a trapezoid flaring out over
// its counter — on a narrower stall block, both FILLED and outlined like every
// building glyph, with a dark counter line across the block. The flared awning is
// what no other marker has: it never reads as the port's triangle, the hub's
// hexagon, the shield's point or the processing square.
void market_stall(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    const float split = c.y - r * 0.10f; // awning bottom == stall top
    const ImVec2 awning[4] = {
        { c.x - r * 0.55f, c.y - r },  // top-left
        { c.x + r * 0.55f, c.y - r },  // top-right
        { c.x + r,         split },    // bottom-right, flared
        { c.x - r,         split },    // bottom-left, flared
    };
    const ImVec2 stall[4] = {
        { c.x - r * 0.70f, split },
        { c.x + r * 0.70f, split },
        { c.x + r * 0.70f, c.y + r },
        { c.x - r * 0.70f, c.y + r },
    };
    dl->AddConvexPolyFilled(stall, 4, fill);
    dl->AddPolyline(stall, 4, outline, ImDrawFlags_Closed, 1.0f);
    dl->AddConvexPolyFilled(awning, 4, fill);
    dl->AddPolyline(awning, 4, outline, ImDrawFlags_Closed, 1.0f);
    // The counter: one dark line across the stall, a third of the way down.
    const float counter_y = split + (c.y + r - split) * 0.38f;
    dl->AddLine({c.x - r * 0.70f, counter_y}, {c.x + r * 0.70f, counter_y}, outline, 1.0f);
}

// --- BL-429: named-building glyphs -------------------------------------------
// One shape per (extraction target / processing primary-output) resource that
// the ancient roster gave a building name to (BL-429 slice 2). Two or more
// named buildings that reach the same resource share one glyph by design —
// the glyph identifies WHAT a site makes or works, not which specific recipe
// — so e.g. the Charcoal Burner and the Peat Kiln (both -> charcoal) read the
// same, exactly as two Iron Mines already share one glyph regardless of tile.
// Anything without a bespoke shape here falls through to the generic
// ore_chunk / square in `building()` below.

void quarry_stone(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // An irregular five-sided boulder — taller and more asymmetric than the
    // flat eight-sided ore_chunk crystal, so raw stone reads apart from a
    // mineral deposit at a glance.
    const ImVec2 v[5] = {
        { c.x - r * 0.55f, c.y - r },         // top-left peak
        { c.x + r * 0.30f, c.y - r * 0.80f }, // top-right shoulder
        { c.x + r,         c.y + r * 0.20f }, // right bulge
        { c.x + r * 0.15f, c.y + r },         // bottom point
        { c.x - r,         c.y + r * 0.35f }, // left bulge
    };
    dl->AddConvexPolyFilled(v, 5, fill);
    dl->AddPolyline(v, 5, outline, ImDrawFlags_Closed, 1.0f);
}

void woodcutter_timber(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // Two crossed logs with round end-caps — a stronger "raw wood" read at
    // icon size than a tree silhouette, and the only X silhouette in the
    // building family.
    const float k = r * 0.75f;
    dl->AddLine({c.x - k, c.y - k}, {c.x + k, c.y + k}, fill, 3.0f);
    dl->AddLine({c.x - k, c.y + k}, {c.x + k, c.y - k}, fill, 3.0f);
    const float capr = r * 0.20f;
    dl->AddCircleFilled({c.x - k, c.y - k}, capr, fill);
    dl->AddCircleFilled({c.x + k, c.y + k}, capr, fill);
    dl->AddCircleFilled({c.x - k, c.y + k}, capr, fill);
    dl->AddCircleFilled({c.x + k, c.y - k}, capr, fill);
}

void sand_pit(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A low, wide dune — much flatter than the port/production triangles, so
    // it reads as a heap rather than a peak — with wind-blown grain dots
    // above the crest.
    const ImVec2 v[3] = {
        { c.x - r, c.y + r * 0.60f },
        { c.x + r, c.y + r * 0.60f },
        { c.x,     c.y - r * 0.10f },
    };
    dl->AddConvexPolyFilled(v, 3, fill);
    dl->AddPolyline(v, 3, outline, ImDrawFlags_Closed, 1.0f);
    dl->AddCircleFilled({c.x - r * 0.35f, c.y - r * 0.55f}, r * 0.08f, fill);
    dl->AddCircleFilled({c.x,             c.y - r * 0.75f}, r * 0.08f, fill);
    dl->AddCircleFilled({c.x + r * 0.35f, c.y - r * 0.55f}, r * 0.08f, fill);
}

void clay_pit(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A narrow-necked raw-clay vessel — the unfired counterpart of the
    // Potter & Weaver's tied goods bundle, with a plain rim rather than a
    // cinched neck.
    const ImVec2 v[6] = {
        { c.x - r * 0.28f, c.y - r },         // neck top-left
        { c.x + r * 0.28f, c.y - r },         // neck top-right
        { c.x + r * 0.55f, c.y - r * 0.15f }, // shoulder right
        { c.x + r * 0.40f, c.y + r },         // base right
        { c.x - r * 0.40f, c.y + r },         // base left
        { c.x - r * 0.55f, c.y - r * 0.15f }, // shoulder left
    };
    dl->AddConvexPolyFilled(v, 6, fill);
    dl->AddPolyline(v, 6, outline, ImDrawFlags_Closed, 1.0f);
}

void peat_cutting(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // Three stacked, alternately-offset turf bricks — cut peat, distinct from
    // both the stone boulder and the ore/mineral chunk.
    const float bw   = r * 0.85f;
    const float bh   = r * 0.40f;
    const float gap  = r * 0.14f;
    const float offs = r * 0.20f;
    const float step = bh + gap;
    const float y0   = c.y - step * 1.5f + bh * 0.5f;
    for (int i = 0; i < 3; ++i)
    {
        const float  yy   = y0 + static_cast<float>(i) * step;
        const float  xoff = (i % 2 == 0) ? -offs : offs;
        const ImVec2 lo   = {c.x - bw * 0.5f + xoff, yy};
        const ImVec2 hi   = {c.x + bw * 0.5f + xoff, yy + bh};
        dl->AddRectFilled(lo, hi, fill);
        dl->AddRect(lo, hi, outline, 0.0f, 0, 1.0f);
    }
}

void iron_mine(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // Crossed pick handles with small wedge heads — the universal "mine"
    // mark, distinct from the raw ore_chunk crystal it sits beside in the
    // Build door.
    const float  k  = r * 0.80f;
    const ImVec2 a1 = {c.x - k, c.y - k}, a2 = {c.x + k, c.y + k};
    const ImVec2 b1 = {c.x - k, c.y + k}, b2 = {c.x + k, c.y - k};
    dl->AddLine(a1, a2, fill, 2.5f);
    dl->AddLine(b1, b2, fill, 2.5f);
    const float  hw = r * 0.22f;
    const ImVec2 h1[3] = { {a1.x - hw, a1.y}, {a1.x + hw, a1.y}, {a1.x, a1.y - hw} };
    const ImVec2 h2[3] = { {b2.x - hw, b2.y}, {b2.x + hw, b2.y}, {b2.x, b2.y - hw} };
    dl->AddConvexPolyFilled(h1, 3, fill);
    dl->AddConvexPolyFilled(h2, 3, fill);
}

void copper_mine(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A pointy-top hexagon nugget — hub_node's hexagon rotated 30 degrees and
    // stripped of its centre dot, so a copper claim never reads as a
    // logistics hub.
    ImVec2 v[6];
    for (int i = 0; i < 6; ++i)
    {
        const float a = 3.14159265f / 3.0f * static_cast<float>(i) + 3.14159265f / 6.0f;
        v[i] = { c.x + r * 0.85f * std::cos(a), c.y + r * 0.85f * std::sin(a) };
    }
    dl->AddConvexPolyFilled(v, 6, fill);
    dl->AddPolyline(v, 6, outline, ImDrawFlags_Closed, 1.0f);
}

void water_extractor(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A teardrop — a pointed cap over a rounded base — the only rounded,
    // pointed silhouette in the set, reading as "water" against every
    // angular glyph beside it.
    const float  br = r * 0.62f;
    const ImVec2 bc = {c.x, c.y + r * 0.25f};
    dl->AddCircleFilled(bc, br, fill);
    const ImVec2 v[3] = {
        { c.x,               c.y - r },
        { bc.x + br * 0.85f, bc.y - br * 0.15f },
        { bc.x - br * 0.85f, bc.y - br * 0.15f },
    };
    dl->AddConvexPolyFilled(v, 3, fill);
    dl->AddCircle(bc, br, outline, 0, 1.0f);
}

void farm(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // Three stalks fanning from a base point, each capped with a grain head —
    // "cultivated ground", distinct from the tied goods bundle the harvest
    // eventually becomes. Shared by the Farm and the Fishing Wharf (BL-168):
    // both work the same target resource, distinguished by placement rather
    // than by what they visibly produce.
    const ImVec2 base  = {c.x, c.y + r};
    const float  headr = r * 0.16f;
    for (int i = -1; i <= 1; ++i)
    {
        const ImVec2 tip = {c.x + static_cast<float>(i) * r * 0.55f, c.y - r * 0.85f};
        dl->AddLine(base, tip, fill, 2.0f);
        dl->AddCircleFilled(tip, headr, fill);
    }
}

void charcoal_kiln(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A squat earthen mound with a smoke vent — the only dome silhouette in
    // the set. Shared by the Charcoal Burner and the Peat Kiln (both -> charcoal).
    const ImVec2 v[5] = {
        { c.x - r,         c.y + r },
        { c.x - r * 0.75f, c.y - r * 0.30f },
        { c.x,             c.y - r * 0.90f },
        { c.x + r * 0.75f, c.y - r * 0.30f },
        { c.x + r,         c.y + r },
    };
    dl->AddConvexPolyFilled(v, 5, fill);
    dl->AddPolyline(v, 5, outline, ImDrawFlags_Closed, 1.0f);
    dl->AddLine({c.x, c.y - r * 0.90f}, {c.x, c.y - r * 1.15f}, outline, 1.5f);
}

void bloomery(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A cluster of rough lumps — the raw bloom, distinct from the smooth
    // teardrop and the angular ore_chunk crystal.
    dl->AddCircleFilled({c.x,             c.y - r * 0.15f}, r * 0.55f, fill);
    dl->AddCircleFilled({c.x - r * 0.55f, c.y + r * 0.30f}, r * 0.38f, fill);
    dl->AddCircleFilled({c.x + r * 0.55f, c.y + r * 0.25f}, r * 0.38f, fill);
    dl->AddCircle({c.x, c.y - r * 0.15f}, r * 0.55f, outline, 0, 1.0f);
}

void smithy_ingot(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A flat trapezoid ingot bar — the worked-metal silhouette, distinct from
    // the copper hexagon nugget and the iron ore-chunk crystal it is smelted
    // from. Shared with the industrial Smelter's steel — it IS the same good.
    const ImVec2 v[4] = {
        { c.x - r,         c.y + r * 0.35f },
        { c.x - r * 0.62f, c.y - r * 0.35f },
        { c.x + r * 0.62f, c.y - r * 0.35f },
        { c.x + r,         c.y + r * 0.35f },
    };
    dl->AddConvexPolyFilled(v, 4, fill);
    dl->AddPolyline(v, 4, outline, ImDrawFlags_Closed, 1.0f);
}

void goods_bundle(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A cinched sack — round body, tied neck — the finished-goods bundle.
    // Distinct from the water teardrop (no point at the top; a flat tie-line
    // instead) and the plain processing square. Shared by the Potter & Weaver
    // and the Glassworks (both -> trade_goods_misc).
    const ImVec2 bc = {c.x, c.y + r * 0.15f};
    dl->AddCircleFilled(bc, r * 0.80f, fill);
    dl->AddCircle(bc, r * 0.80f, outline, 0, 1.0f);
    dl->AddLine({c.x - r * 0.45f, c.y - r * 0.55f}, {c.x + r * 0.45f, c.y - r * 0.55f}, outline, 2.0f);
}

void ration_pack(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A rounded, strapped ration pack — two binding lines across a loaf
    // shape. Distinct from the goods sack (no cinched neck; a flat
    // rectangular block instead). Shared with the industrial Food
    // Processor's rations — it IS the same good.
    const ImVec2 lo = {c.x - r * 0.80f, c.y - r * 0.55f};
    const ImVec2 hi = {c.x + r * 0.80f, c.y + r * 0.55f};
    dl->AddRectFilled(lo, hi, fill, r * 0.25f);
    dl->AddRect(lo, hi, outline, r * 0.25f, 0, 1.0f);
    dl->AddLine({c.x - r * 0.30f, lo.y}, {c.x - r * 0.30f, hi.y}, outline, 1.5f);
    dl->AddLine({c.x + r * 0.30f, lo.y}, {c.x + r * 0.30f, hi.y}, outline, 1.5f);
}

// --- BL-586 slice 2: five more named-good glyphs -----------------------------
// Hides and fibre are extraction targets (`k_extractable`, placement_rules.hpp);
// leather, cloth and rigging are processing outputs. One shape per resource,
// per the BL-429 rule this file's own comment above states.

void hide_stretch(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A raw hide stretched on a frame — a squat, irregular quadrilateral (the
    // pelt) with four short peg lines at its corners (the stretching frame).
    // Distinct from the smooth clay-pit vessel and the angular boulder.
    const ImVec2 v[4] = {
        { c.x - r * 0.85f, c.y - r * 0.55f },
        { c.x + r * 0.70f, c.y - r * 0.70f },
        { c.x + r * 0.85f, c.y + r * 0.60f },
        { c.x - r * 0.65f, c.y + r * 0.75f },
    };
    dl->AddConvexPolyFilled(v, 4, fill);
    dl->AddPolyline(v, 4, outline, ImDrawFlags_Closed, 1.0f);
    for (const ImVec2& p : v)
        dl->AddLine(p, { p.x + (p.x > c.x ? 1.0f : -1.0f) * r * 0.20f,
                          p.y + (p.y > c.y ? 1.0f : -1.0f) * r * 0.20f }, outline, 1.0f);
}

void fibre_sheaf(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A bundle of reed/flax stalks gathered and tied at the base — converging
    // lines with a cinch band, distinct from the Farm's fanning grain-headed
    // stalks (no tie band, round grain heads instead).
    const ImVec2 base = {c.x, c.y + r * 0.80f};
    for (int i = -2; i <= 2; ++i)
    {
        const ImVec2 tip = {c.x + static_cast<float>(i) * r * 0.28f, c.y - r};
        dl->AddLine(base, tip, fill, 1.8f);
    }
    dl->AddLine({c.x - r * 0.45f, c.y + r * 0.30f}, {c.x + r * 0.45f, c.y + r * 0.30f}, outline, 2.0f);
}

void tanned_hide(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // The cured counterpart of hide_stretch — a smoother, rounder silhouette
    // (no peg lines: the frame is gone) with a single fold crease, reading as
    // "finished" against the raw hide's rough peg-marked outline.
    const ImVec2 v[5] = {
        { c.x - r * 0.75f, c.y - r * 0.40f },
        { c.x + r * 0.55f, c.y - r * 0.60f },
        { c.x + r * 0.80f, c.y + r * 0.35f },
        { c.x + r * 0.05f, c.y + r * 0.80f },
        { c.x - r * 0.70f, c.y + r * 0.45f },
    };
    dl->AddConvexPolyFilled(v, 5, fill);
    dl->AddPolyline(v, 5, outline, ImDrawFlags_Closed, 1.0f);
    dl->AddLine({c.x - r * 0.35f, c.y - r * 0.10f}, {c.x + r * 0.30f, c.y + r * 0.25f}, outline, 1.0f);
}

void folded_cloth(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // Three stacked fabric folds — a zigzag ribbon read as draped cloth,
    // distinct from the peat cutting's flat rectangular bricks (no zigzag)
    // and the goods sack's cinched-neck bundle.
    const float w  = r * 0.85f;
    const float h  = r * 0.42f;
    const float y0 = c.y - h * 1.5f;
    ImVec2 pts[4];
    for (int i = 0; i < 4; ++i)
    {
        const float yy = y0 + static_cast<float>(i) * h;
        const float xo = (i % 2 == 0) ? -w * 0.5f : w * 0.5f;
        pts[i] = { c.x + xo, yy };
        dl->AddCircleFilled(pts[i], r * 0.10f, fill);
    }
    for (int i = 0; i < 3; ++i)
        dl->AddLine(pts[i], pts[i + 1], fill, 3.0f);
}

void coiled_rope(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A coiled rope — two concentric rings sharing a gap, a free end trailing
    // out from the outer ring — the only spiral-read silhouette in the
    // vocabulary, so rigging never collides with the smithy ingot bar or any
    // other trapezoid/hexagon shape.
    dl->AddCircle(c, r * 0.80f, fill, 0, 2.2f);
    dl->AddCircle(c, r * 0.48f, fill, 0, 2.2f);
    dl->AddLine({c.x + r * 0.80f, c.y}, {c.x + r * 1.05f, c.y - r * 0.30f}, fill, 2.2f);
}

// --- BL-1518: the item glyphs — one shape per good --------------------------
// ICONS.md § 2b (Ben, 2026-11-05). Nineteen goods already had a shape as a
// building's identity (above) and `item` reuses it; the rest are drawn here. A
// Goods row is about one em tall, so each is built to hold at a radius of 5 px:
// one bold silhouette, at most a little dark interior detail, strokes that scale
// with r and never fall under a pixel.

/// Under this radius a 1 px dark edge eats more of a silhouette than it separates:
/// four pixels of shard is two of colour. So a small item glyph drops its edge and
/// lets the silhouette carry it, on chrome that is dark anyway. The rows sit below
/// it at 16 px type and the larger UI scales clear it.
constexpr float k_item_edge_min_r = 8.5f;

/// A stroke width that scales with the glyph and survives the smallest row.
float item_stroke(float r, float share = 0.24f)
{
    return std::max(1.0f, r * share);
}

/// One point of a glyph, in units of r from its centre.
ImVec2 at(ImVec2 c, float r, float x, float y)
{
    return {c.x + r * x, c.y + r * y};
}

/// A convex outline in r units, filled and given the family's dark edge.
void item_poly(ImDrawList* dl, ImVec2 c, float r, const ImVec2* unit, int n, ImU32 fill)
{
    ImVec2 v[16];
    n = std::min(n, 16);
    for (int i = 0; i < n; ++i)
        v[i] = at(c, r, unit[i].x, unit[i].y);
    dl->AddConvexPolyFilled(v, n, fill);
    if (r >= k_item_edge_min_r)
        dl->AddPolyline(v, n, outline, ImDrawFlags_Closed, 1.0f);
}

void item_iron_ore(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // One upright pick, its curved head wide across the top. The building's crossed
    // picks and the timber's crossed logs are one X at a row's size.
    constexpr float pi = 3.14159265f;
    dl->AddLine(at(c, r, 0.0f, -0.6f), at(c, r, 0.0f, 1.0f), fill, item_stroke(r, 0.3f));
    dl->PathClear();
    dl->PathArcTo(at(c, r, 0.0f, 0.55f), r * 1.3f, pi * 1.2f, pi * 1.8f, 10);
    dl->PathStroke(fill, 0, item_stroke(r, 0.34f));
}

void item_steel(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // The building's ingot, taller: at its own proportions a row's size draws a dash.
    const ImVec2 u[4] = {{-1.0f, 0.62f}, {-0.62f, -0.62f}, {0.62f, -0.62f}, {1.0f, 0.62f}};
    item_poly(dl, c, r, u, 4, fill);
}

void item_coal(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A heaped mine cart: the only glyph on wheels but the truck, so coal never
    // joins the family of bare rocks.
    const ImVec2 heap[5] = {{-0.72f, -0.15f}, {-0.38f, -0.72f}, {0.08f, -0.95f}, {0.56f, -0.62f}, {0.76f, -0.15f}};
    item_poly(dl, c, r, heap, 5, fill);
    const ImVec2 bed[4] = {{-1.0f, -0.15f}, {1.0f, -0.15f}, {0.7f, 0.55f}, {-0.7f, 0.55f}};
    item_poly(dl, c, r, bed, 4, fill);
    dl->AddCircleFilled(at(c, r, -0.42f, 0.78f), r * 0.22f, fill);
    dl->AddCircleFilled(at(c, r, 0.42f, 0.78f), r * 0.22f, fill);
}

void item_petroleum(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A derrick: an open lattice, the one tower in the set you can see through.
    const float t = item_stroke(r);
    dl->AddLine(at(c, r, -0.62f, 1.0f), at(c, r, -0.14f, -1.0f), fill, t);
    dl->AddLine(at(c, r, 0.62f, 1.0f), at(c, r, 0.14f, -1.0f), fill, t);
    dl->AddLine(at(c, r, -0.26f, -1.0f), at(c, r, 0.26f, -1.0f), fill, t);
    dl->AddLine(at(c, r, -0.38f, -0.05f), at(c, r, 0.38f, -0.05f), fill, t);
    dl->AddLine(at(c, r, -0.92f, 1.0f), at(c, r, 0.92f, 1.0f), fill, t);
}

void item_silica(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // Quartz points: three pointed shards standing together.
    const ImVec2 left[5]  = {{-0.92f, 1.0f}, {-0.92f, 0.1f}, {-0.64f, -0.3f}, {-0.36f, 0.1f}, {-0.36f, 1.0f}};
    const ImVec2 right[5] = {{0.36f, 1.0f}, {0.36f, 0.35f}, {0.64f, -0.05f}, {0.92f, 0.35f}, {0.92f, 1.0f}};
    const ImVec2 mid[5]   = {{-0.32f, 1.0f}, {-0.32f, -0.5f}, {0.0f, -1.0f}, {0.32f, -0.5f}, {0.32f, 1.0f}};
    item_poly(dl, c, r, left, 5, fill);
    item_poly(dl, c, r, right, 5, fill);
    item_poly(dl, c, r, mid, 5, fill);
}

void item_rare_earth(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A rock shot through with specks: the deposit is the flecks, not the stone.
    const ImVec2 rock[7] = {{-0.5f, -0.88f}, {0.42f, -0.92f}, {0.95f, -0.25f}, {0.82f, 0.55f},
                            {0.1f, 0.95f}, {-0.72f, 0.72f}, {-0.98f, -0.1f}};
    item_poly(dl, c, r, rock, 7, fill);
    const float speck = std::max(1.0f, r * 0.17f);
    dl->AddCircleFilled(at(c, r, -0.35f, -0.28f), speck, outline);
    dl->AddCircleFilled(at(c, r, 0.38f, -0.1f), speck, outline);
    dl->AddCircleFilled(at(c, r, -0.08f, 0.48f), speck, outline);
}

void item_iron_nickel(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A falling meteorite: a round body low on the left, streaks trailing up to
    // the right. The only glyph with a direction of travel and no arrow.
    const float t = item_stroke(r);
    dl->AddLine(at(c, r, -0.05f, -0.28f), at(c, r, 0.35f, -1.0f), fill, t);
    dl->AddLine(at(c, r, 0.15f, 0.0f), at(c, r, 1.0f, -0.92f), fill, t);
    dl->AddLine(at(c, r, 0.28f, 0.32f), at(c, r, 1.0f, -0.25f), fill, t);
    dl->AddCircleFilled(at(c, r, -0.32f, 0.36f), r * 0.64f, fill);
    if (r >= k_item_edge_min_r)
        dl->AddCircle(at(c, r, -0.32f, 0.36f), r * 0.64f, outline, 0, 1.0f);
}

void item_platinum(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A cut stone, table up: the flat top is what keeps it off the resource pip's
    // diamond (ICONS.md § Settled collisions, 1).
    const ImVec2 gem[5] = {{-0.6f, -0.76f}, {0.6f, -0.76f}, {1.0f, -0.2f}, {0.0f, 1.0f}, {-1.0f, -0.2f}};
    item_poly(dl, c, r, gem, 5, fill);
    dl->AddLine(at(c, r, -1.0f, -0.2f), at(c, r, 1.0f, -0.2f), outline, 1.0f);
    dl->AddLine(at(c, r, -0.32f, -0.2f), at(c, r, 0.0f, 1.0f), outline, 1.0f);
    dl->AddLine(at(c, r, 0.32f, -0.2f), at(c, r, 0.0f, 1.0f), outline, 1.0f);
}

void item_regolith(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // Loose rubble, three-two-one: separate grains with nothing binding them.
    const float g = r * 0.3f;
    const ImVec2 grains[6] = {{-0.68f, 0.68f}, {0.0f, 0.68f}, {0.68f, 0.68f},
                              {-0.34f, 0.05f}, {0.34f, 0.05f}, {0.0f, -0.58f}};
    for (const ImVec2& p : grains)
        dl->AddCircleFilled(at(c, r, p.x, p.y), g, fill);
}

void item_tobacco(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A broad pointed leaf on the diagonal, with a dark midrib and a stem.
    const ImVec2 leaf[8] = {{-0.78f, 0.78f}, {-0.72f, 0.05f}, {-0.35f, -0.42f}, {0.28f, -0.72f},
                            {0.96f, -0.96f}, {0.72f, -0.28f}, {0.42f, 0.35f}, {-0.05f, 0.72f}};
    dl->AddLine(at(c, r, -0.78f, 0.78f), at(c, r, -1.0f, 1.0f), fill, item_stroke(r));
    item_poly(dl, c, r, leaf, 8, fill);
    dl->AddLine(at(c, r, -0.72f, 0.72f), at(c, r, 0.62f, -0.62f), outline, 1.0f);
}

void item_spices(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A mortar with its pestle standing in it.
    dl->AddLine(at(c, r, 0.08f, 0.1f), at(c, r, 0.72f, -0.95f), fill, item_stroke(r, 0.34f));
    const ImVec2 bowl[6] = {{-0.9f, -0.08f}, {0.9f, -0.08f}, {0.76f, 0.38f}, {0.36f, 0.72f}, {-0.36f, 0.72f}, {-0.76f, 0.38f}};
    item_poly(dl, c, r, bowl, 6, fill);
    const ImVec2 foot[4] = {{-0.42f, 0.72f}, {0.42f, 0.72f}, {0.52f, 1.0f}, {-0.52f, 1.0f}};
    item_poly(dl, c, r, foot, 4, fill);
}

void item_coffee(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A bean: a fat tilted oval split by an S-curve.
    constexpr int  n     = 14;
    constexpr float tilt = -0.65f;
    const float ct = std::cos(tilt), st = std::sin(tilt);
    ImVec2 v[n];
    for (int i = 0; i < n; ++i)
    {
        const float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(n);
        const float x = 0.98f * std::cos(a), y = 0.68f * std::sin(a);
        v[i] = {x * ct - y * st, x * st + y * ct};
    }
    item_poly(dl, c, r, v, n, fill);
    const float t = item_stroke(r, 0.17f);
    const auto  p = [&](float x, float y) { return at(c, r, x * ct - y * st, x * st + y * ct); };
    dl->AddLine(p(-0.9f, 0.0f), p(-0.3f, -0.2f), outline, t);
    dl->AddLine(p(-0.3f, -0.2f), p(0.3f, 0.2f), outline, t);
    dl->AddLine(p(0.3f, 0.2f), p(0.9f, 0.0f), outline, t);
}

void item_furs(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A paw print: four toes over a pad. Reads as the animal, where a pelt shape
    // would read as the raw hide beside it.
    dl->AddCircleFilled(at(c, r, 0.0f, 0.42f), r * 0.54f, fill);
    dl->AddCircleFilled(at(c, r, -0.76f, -0.06f), r * 0.24f, fill);
    dl->AddCircleFilled(at(c, r, -0.3f, -0.66f), r * 0.26f, fill);
    dl->AddCircleFilled(at(c, r, 0.3f, -0.66f), r * 0.26f, fill);
    dl->AddCircleFilled(at(c, r, 0.76f, -0.06f), r * 0.24f, fill);
}

void item_refined_fuel(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A jerrycan: a slab with a chamfered shoulder and a spout.
    const ImVec2 spout[4] = {{0.18f, -1.0f}, {0.58f, -1.0f}, {0.58f, -0.55f}, {0.18f, -0.55f}};
    item_poly(dl, c, r, spout, 4, fill);
    const ImVec2 can[5] = {{-0.72f, -0.2f}, {-0.3f, -0.6f}, {0.72f, -0.6f}, {0.72f, 1.0f}, {-0.72f, 1.0f}};
    item_poly(dl, c, r, can, 5, fill);
    dl->AddLine(at(c, r, -0.42f, 0.05f), at(c, r, 0.42f, 0.72f), outline, 1.0f);
    dl->AddLine(at(c, r, 0.42f, 0.05f), at(c, r, -0.42f, 0.72f), outline, 1.0f);
}

void item_propellant(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A tank on a nozzle, burning: the good is what comes out of the bell.
    const ImVec2 flame[3] = {{-0.3f, 0.66f}, {0.3f, 0.66f}, {0.0f, 1.0f}};
    item_poly(dl, c, r, flame, 3, fill);
    const ImVec2 bell[4] = {{-0.2f, 0.2f}, {0.2f, 0.2f}, {0.52f, 0.66f}, {-0.52f, 0.66f}};
    item_poly(dl, c, r, bell, 4, fill);
    const ImVec2 lo = at(c, r, -0.52f, -1.0f), hi = at(c, r, 0.52f, 0.2f);
    dl->AddRectFilled(lo, hi, fill, r * 0.34f);
    if (r >= k_item_edge_min_r)
        dl->AddRect(lo, hi, outline, r * 0.34f, 0, 1.0f);
}

void item_silicon(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A wafer: a disc with its flat cut, ruled into dies.
    constexpr int n = 16;
    ImVec2 v[n];
    for (int i = 0; i < n; ++i)
    {
        const float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(n);
        v[i] = {0.96f * std::cos(a), std::min(0.74f, 0.96f * std::sin(a))};
    }
    item_poly(dl, c, r, v, n, fill);
    // The ruling thins with the radius: a single cross still says "dies" in a row.
    if (r < k_item_edge_min_r)
    {
        dl->AddLine(at(c, r, 0.0f, -0.9f), at(c, r, 0.0f, 0.74f), outline, 1.0f);
        dl->AddLine(at(c, r, -0.9f, 0.0f), at(c, r, 0.9f, 0.0f), outline, 1.0f);
        return;
    }
    const float k = 0.3f;
    dl->AddLine(at(c, r, -k, -0.85f), at(c, r, -k, 0.74f), outline, 1.0f);
    dl->AddLine(at(c, r, k, -0.85f), at(c, r, k, 0.74f), outline, 1.0f);
    dl->AddLine(at(c, r, -0.9f, -k), at(c, r, 0.9f, -k), outline, 1.0f);
    dl->AddLine(at(c, r, -0.9f, k), at(c, r, 0.9f, k), outline, 1.0f);
}

void item_refined_copper(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A spool of wire: two flanges and a wound core.
    const ImVec2 core[4] = {{-0.66f, -0.58f}, {0.66f, -0.58f}, {0.66f, 0.58f}, {-0.66f, 0.58f}};
    item_poly(dl, c, r, core, 4, fill);
    if (r >= k_item_edge_min_r)
    {
        dl->AddLine(at(c, r, -0.22f, -0.58f), at(c, r, -0.22f, 0.58f), outline, 1.0f);
        dl->AddLine(at(c, r, 0.22f, -0.58f), at(c, r, 0.22f, 0.58f), outline, 1.0f);
    }
    const ImVec2 lf[4] = {{-1.0f, -1.0f}, {-0.66f, -1.0f}, {-0.66f, 1.0f}, {-1.0f, 1.0f}};
    const ImVec2 rf[4] = {{0.66f, -1.0f}, {1.0f, -1.0f}, {1.0f, 1.0f}, {0.66f, 1.0f}};
    item_poly(dl, c, r, lf, 4, fill);
    item_poly(dl, c, r, rf, 4, fill);
}

void item_ree_alloy(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A horseshoe magnet, which is what the alloy is for; dark bands mark the poles.
    constexpr float pi = 3.14159265f;
    const float t = item_stroke(r, 0.44f);
    dl->PathClear();
    dl->PathLineTo(at(c, r, -0.68f, -1.0f));
    dl->PathArcTo(at(c, r, 0.0f, 0.25f), r * 0.68f, pi, 0.0f, 12);
    dl->PathLineTo(at(c, r, 0.68f, -1.0f));
    dl->PathStroke(fill, 0, t);
    dl->AddLine(at(c, r, -0.92f, -0.52f), at(c, r, -0.44f, -0.52f), outline, 1.0f);
    dl->AddLine(at(c, r, 0.44f, -0.52f), at(c, r, 0.92f, -0.52f), outline, 1.0f);
}

void item_machinery(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A gear: eight teeth around a dark bore.
    constexpr int teeth = 8;
    for (int i = 0; i < teeth; ++i)
    {
        const float a  = 6.2831853f * static_cast<float>(i) / static_cast<float>(teeth);
        const float ca = std::cos(a), sa = std::sin(a);
        dl->AddLine(at(c, r, 0.55f * ca, 0.55f * sa), at(c, r, ca, sa), fill, item_stroke(r, 0.34f));
    }
    dl->AddCircleFilled(c, r * 0.68f, fill);
    dl->AddCircleFilled(c, r * 0.27f, outline);
}

void item_alloys(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // Stacked ingots, two under one: several metals in one good, against steel's
    // single bar.
    const auto ingot = [&](float cx, float cy) {
        const ImVec2 u[4] = {{cx - 0.5f, cy + 0.36f}, {cx - 0.32f, cy - 0.36f}, {cx + 0.32f, cy - 0.36f}, {cx + 0.5f, cy + 0.36f}};
        item_poly(dl, c, r, u, 4, fill);
    };
    ingot(-0.5f, 0.56f);
    ingot(0.5f, 0.56f);
    ingot(0.0f, -0.2f);
}

void item_computers(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A chip: a square body with pins on all four sides and a dark die.
    const float t = item_stroke(r, 0.14f);
    for (const float k : {-0.4f, 0.4f})
    {
        dl->AddLine(at(c, r, k, -1.0f), at(c, r, k, 1.0f), fill, t);
        dl->AddLine(at(c, r, -1.0f, k), at(c, r, 1.0f, k), fill, t);
    }
    const ImVec2 body[4] = {{-0.68f, -0.68f}, {0.68f, -0.68f}, {0.68f, 0.68f}, {-0.68f, 0.68f}};
    item_poly(dl, c, r, body, 4, fill);
    dl->AddRectFilled(at(c, r, -0.28f, -0.28f), at(c, r, 0.28f, 0.28f), outline);
}

void item_spacecraft(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A satellite: a small bus between two solar wings, an antenna on top.
    const float t = item_stroke(r, 0.17f);
    dl->AddLine(at(c, r, -0.5f, 0.15f), at(c, r, 0.5f, 0.15f), fill, t);
    dl->AddLine(at(c, r, 0.0f, -0.2f), at(c, r, 0.0f, -0.78f), fill, t);
    dl->AddCircleFilled(at(c, r, 0.0f, -0.82f), r * 0.18f, fill);
    const ImVec2 bus[4] = {{-0.3f, -0.2f}, {0.3f, -0.2f}, {0.3f, 0.5f}, {-0.3f, 0.5f}};
    item_poly(dl, c, r, bus, 4, fill);
    const ImVec2 lw[4] = {{-1.0f, -0.25f}, {-0.48f, -0.25f}, {-0.48f, 0.55f}, {-1.0f, 0.55f}};
    const ImVec2 rw[4] = {{0.48f, -0.25f}, {1.0f, -0.25f}, {1.0f, 0.55f}, {0.48f, 0.55f}};
    item_poly(dl, c, r, lw, 4, fill);
    item_poly(dl, c, r, rw, 4, fill);
}

void item_clean_water(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A tap with a drop falling from it: the water that has been through a plant,
    // against the raw good's bare teardrop.
    const float t = item_stroke(r, 0.3f);
    dl->AddLine(at(c, r, -1.0f, -0.32f), at(c, r, 0.42f, -0.32f), fill, t);
    dl->AddLine(at(c, r, 0.42f, -0.46f), at(c, r, 0.42f, 0.02f), fill, t);
    dl->AddLine(at(c, r, -0.28f, -0.32f), at(c, r, -0.28f, -0.82f), fill, item_stroke(r, 0.2f));
    dl->AddLine(at(c, r, -0.68f, -0.88f), at(c, r, 0.12f, -0.88f), fill, item_stroke(r, 0.24f));
    dl->AddCircleFilled(at(c, r, 0.42f, 0.72f), r * 0.28f, fill);
    const ImVec2 cap[3] = {at(c, r, 0.42f, 0.2f), at(c, r, 0.67f, 0.64f), at(c, r, 0.17f, 0.64f)};
    dl->AddConvexPolyFilled(cap, 3, fill);
}

void item_consumer_goods(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A carrier bag: a flaring body under a looped handle.
    constexpr float pi = 3.14159265f;
    dl->PathClear();
    dl->PathArcTo(at(c, r, 0.0f, -0.42f), r * 0.42f, pi, 2.0f * pi, 10);
    dl->PathStroke(fill, 0, item_stroke(r, 0.2f));
    const ImVec2 bag[4] = {{-0.66f, -0.42f}, {0.66f, -0.42f}, {0.86f, 1.0f}, {-0.86f, 1.0f}};
    item_poly(dl, c, r, bag, 4, fill);
}

void item_medical(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A filled Greek cross. The stat grid's HP is the same cross as an outline,
    // and a stroke glyph and a filled one do not meet on one surface.
    const float k = 0.34f;
    const ImVec2 u[12] = {{-k, -1.0f}, {k, -1.0f}, {k, -k}, {1.0f, -k}, {1.0f, k}, {k, k},
                          {k, 1.0f}, {-k, 1.0f}, {-k, k}, {-1.0f, k}, {-1.0f, -k}, {-k, -k}};
    ImVec2 v[12];
    for (int i = 0; i < 12; ++i)
        v[i] = at(c, r, u[i].x, u[i].y);
    dl->AddRectFilled(at(c, r, -k, -1.0f), at(c, r, k, 1.0f), fill);
    dl->AddRectFilled(at(c, r, -1.0f, -k), at(c, r, 1.0f, k), fill);
    if (r >= k_item_edge_min_r)
        dl->AddPolyline(v, 12, outline, ImDrawFlags_Closed, 1.0f);
}

void item_ordnance(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A shell standing on its base: an ogive nose on a straight case, one driving
    // band. A filled solid, where the stat grid's ammunition is a pair of outlines.
    const ImVec2 shell[7] = {{-0.46f, 1.0f}, {-0.46f, -0.15f}, {-0.32f, -0.6f}, {0.0f, -1.0f},
                             {0.32f, -0.6f}, {0.46f, -0.15f}, {0.46f, 1.0f}};
    item_poly(dl, c, r, shell, 7, fill);
    dl->AddLine(at(c, r, -0.46f, 0.18f), at(c, r, 0.46f, 0.18f), outline, item_stroke(r, 0.16f));
}

void item_ceramics(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A two-handled amphora: the fired counterpart of raw clay's plain vessel, and
    // the handles are the difference.
    const float t = item_stroke(r, 0.18f);
    dl->AddLine(at(c, r, 0.2f, -0.78f), at(c, r, 0.82f, -0.62f), fill, t);
    dl->AddLine(at(c, r, 0.82f, -0.62f), at(c, r, 0.52f, -0.1f), fill, t);
    dl->AddLine(at(c, r, -0.2f, -0.78f), at(c, r, -0.82f, -0.62f), fill, t);
    dl->AddLine(at(c, r, -0.82f, -0.62f), at(c, r, -0.52f, -0.1f), fill, t);
    const ImVec2 neck[4] = {{-0.3f, -1.0f}, {0.3f, -1.0f}, {0.22f, -0.5f}, {-0.22f, -0.5f}};
    item_poly(dl, c, r, neck, 4, fill);
    const ImVec2 body[7] = {{-0.26f, -0.5f}, {0.26f, -0.5f}, {0.62f, -0.12f}, {0.42f, 0.55f},
                            {0.16f, 1.0f}, {-0.16f, 1.0f}, {-0.42f, 0.55f}};
    ImVec2 full[8];
    for (int i = 0; i < 7; ++i)
        full[i] = body[i];
    full[7] = {-0.62f, -0.12f};
    item_poly(dl, c, r, full, 8, fill);
}

void item_dressed_stone(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A squared block seen from above a corner, shaded by face: the one glyph drawn
    // in three tones, because being CUT is what the good is.
    const auto shade = [&](float k) {
        const ImU32 rc = (fill >> IM_COL32_R_SHIFT) & 0xFF;
        const ImU32 gc = (fill >> IM_COL32_G_SHIFT) & 0xFF;
        const ImU32 bc = (fill >> IM_COL32_B_SHIFT) & 0xFF;
        return IM_COL32(static_cast<int>(static_cast<float>(rc) * k),
                        static_cast<int>(static_cast<float>(gc) * k),
                        static_cast<int>(static_cast<float>(bc) * k),
                        (fill >> IM_COL32_A_SHIFT) & 0xFF);
    };
    const ImVec2 top[4]   = {{0.0f, -1.0f}, {0.9f, -0.5f}, {0.0f, 0.0f}, {-0.9f, -0.5f}};
    const ImVec2 left[4]  = {{-0.9f, -0.5f}, {0.0f, 0.0f}, {0.0f, 1.0f}, {-0.9f, 0.5f}};
    const ImVec2 right[4] = {{0.9f, -0.5f}, {0.9f, 0.5f}, {0.0f, 1.0f}, {0.0f, 0.0f}};
    item_poly(dl, c, r, left, 4, shade(0.72f));
    item_poly(dl, c, r, right, 4, shade(0.5f));
    item_poly(dl, c, r, top, 4, fill);
}

void item_planks(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // Three sawn boards leaning together: long, straight and parallel, against the
    // peat cutting's short level bricks.
    for (const float x : {-0.58f, 0.0f, 0.58f})
    {
        const ImVec2 u[4] = {{x + 0.04f, -1.0f}, {x + 0.42f, -1.0f}, {x - 0.04f, 1.0f}, {x - 0.42f, 1.0f}};
        item_poly(dl, c, r, u, 4, fill);
    }
}

void item_tools(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A hammer: one handle, one square head, so it never joins the crossed-pick X.
    dl->AddLine(at(c, r, -0.88f, 0.88f), at(c, r, 0.3f, -0.3f), fill, item_stroke(r, 0.28f));
    const ImVec2 head[4] = {{-0.28f, -0.66f}, {0.2f, -1.0f}, {0.98f, -0.2f}, {0.62f, 0.26f}};
    item_poly(dl, c, r, head, 4, fill);
}

void item_power(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A lightning bolt.
    const ImVec2 upper[3] = {at(c, r, 0.38f, -1.0f), at(c, r, -0.62f, 0.18f), at(c, r, 0.12f, 0.18f)};
    const ImVec2 lower[3] = {at(c, r, -0.38f, 1.0f), at(c, r, 0.62f, -0.18f), at(c, r, -0.12f, -0.18f)};
    dl->AddConvexPolyFilled(upper, 3, fill);
    dl->AddConvexPolyFilled(lower, 3, fill);
    if (r >= k_item_edge_min_r)
    {
        const ImVec2 edge[6] = {upper[0], upper[1], upper[2], lower[0], lower[1], lower[2]};
        dl->AddPolyline(edge, 6, outline, ImDrawFlags_Closed, 1.0f);
    }
}

void item_batteries(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A cell standing upright: a tall body, a small terminal nub on top.
    const ImVec2 body[4] = {{-0.5f, -0.72f}, {0.5f, -0.72f}, {0.5f, 1.0f}, {-0.5f, 1.0f}};
    item_poly(dl, c, r, body, 4, fill);
    const ImVec2 nub[4] = {{-0.2f, -1.0f}, {0.2f, -1.0f}, {0.2f, -0.72f}, {-0.2f, -0.72f}};
    item_poly(dl, c, r, nub, 4, fill);
    if (r >= k_item_edge_min_r) // the charge line, so it reads as a cell rather than a box
        dl->AddLine(at(c, r, -0.5f, 0.1f), at(c, r, 0.5f, 0.1f), outline, 1.0f);
}

void item_solar_panels(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A panel tilted toward the sky: a parallelogram, cell lines across it.
    const ImVec2 panel[4] = {{-0.7f, -0.6f}, {1.0f, -0.6f}, {0.7f, 0.7f}, {-1.0f, 0.7f}};
    item_poly(dl, c, r, panel, 4, fill);
    dl->AddLine(at(c, r, 0.0f, 0.7f), at(c, r, 0.0f, 1.0f), fill, item_stroke(r, 0.18f)); // the stand
    if (r >= k_item_edge_min_r)
    {
        dl->AddLine(at(c, r, -0.85f, 0.05f), at(c, r, 0.85f, 0.05f), outline, 1.0f);
        dl->AddLine(at(c, r, 0.15f, -0.6f), at(c, r, -0.15f, 0.7f), outline, 1.0f);
    }
}

void item_intelligence(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A network of four nodes around a centre, each joined to it: thought on the grid.
    const ImVec2 hub = c;
    const ImVec2 n[4] = {at(c, r, -0.75f, -0.55f), at(c, r, 0.75f, -0.55f), at(c, r, 0.75f, 0.55f), at(c, r, -0.75f, 0.55f)};
    for (const ImVec2& p : n)
        dl->AddLine(hub, p, fill, item_stroke(r, 0.14f));
    dl->AddLine(n[0], n[1], fill, item_stroke(r, 0.1f));
    dl->AddLine(n[2], n[3], fill, item_stroke(r, 0.1f));
    for (const ImVec2& p : n)
        dl->AddCircleFilled(p, r * 0.24f, fill);
    dl->AddCircleFilled(hub, r * 0.34f, fill);
    if (r >= k_item_edge_min_r)
        dl->AddCircle(hub, r * 0.34f, outline, 0, 1.0f);
}

void item_orbital_crystals(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // Two long hexagonal prisms leaning together: a crystal grown in orbit.
    const ImVec2 a[6] = {at(c, r, -0.55f, 0.8f), at(c, r, -0.85f, 0.2f), at(c, r, -0.45f, -0.85f),
                         at(c, r, -0.1f, -0.75f), at(c, r, 0.05f, 0.2f), at(c, r, -0.2f, 0.8f)};
    const ImVec2 b[6] = {at(c, r, 0.15f, 0.8f), at(c, r, 0.2f, -0.1f), at(c, r, 0.55f, -0.7f),
                         at(c, r, 0.85f, -0.45f), at(c, r, 0.75f, 0.35f), at(c, r, 0.5f, 0.8f)};
    dl->AddConvexPolyFilled(a, 6, fill);
    dl->AddConvexPolyFilled(b, 6, fill);
    if (r >= k_item_edge_min_r)
    {
        dl->AddPolyline(a, 6, outline, ImDrawFlags_Closed, 1.0f);
        dl->AddPolyline(b, 6, outline, ImDrawFlags_Closed, 1.0f);
    }
}

void item_superconductors(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A ring with a bar floating above it: a magnet levitating over a cold conductor.
    dl->AddCircle(at(c, r, 0.0f, 0.3f), r * 0.55f, fill, 0, item_stroke(r, 0.22f));
    dl->AddRectFilled(at(c, r, -0.6f, -0.85f), at(c, r, 0.6f, -0.5f), fill);
    if (r >= k_item_edge_min_r)
        dl->AddRect(at(c, r, -0.6f, -0.85f), at(c, r, 0.6f, -0.5f), outline, 0.0f, 0, 1.0f);
}

void item_helium_3(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A nucleus of three, two above one, inside one orbit: an isotope.
    dl->AddCircle(c, r * 0.85f, fill, 0, item_stroke(r, 0.12f));
    const ImVec2 n[3] = {at(c, r, -0.25f, -0.18f), at(c, r, 0.25f, -0.18f), at(c, r, 0.0f, 0.25f)};
    for (const ImVec2& p : n)
    {
        dl->AddCircleFilled(p, r * 0.27f, fill);
        if (r >= k_item_edge_min_r)
            dl->AddCircle(p, r * 0.27f, outline, 0, 1.0f);
    }
}

void item_nanomaterials(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A tube of hexagon rings seen side on: a carbon nanotube.
    for (int i = -1; i <= 1; ++i)
    {
        const float x = 0.5f * static_cast<float>(i);
        dl->AddLine(at(c, r, x - 0.2f, -0.7f), at(c, r, x + 0.2f, -0.7f), fill, item_stroke(r, 0.12f));
        dl->AddLine(at(c, r, x - 0.2f, 0.7f), at(c, r, x + 0.2f, 0.7f), fill, item_stroke(r, 0.12f));
        dl->AddLine(at(c, r, x - 0.2f, -0.7f), at(c, r, x - 0.35f, 0.0f), fill, item_stroke(r, 0.12f));
        dl->AddLine(at(c, r, x - 0.35f, 0.0f), at(c, r, x - 0.2f, 0.7f), fill, item_stroke(r, 0.12f));
    }
    dl->AddLine(at(c, r, 0.7f, -0.7f), at(c, r, 0.85f, 0.0f), fill, item_stroke(r, 0.12f));
    dl->AddLine(at(c, r, 0.85f, 0.0f), at(c, r, 0.7f, 0.7f), fill, item_stroke(r, 0.12f));
}

void item_quantum_processors(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A square die with a ring and a dot at its heart: a chip holding a qubit.
    dl->AddRectFilled(at(c, r, -0.7f, -0.7f), at(c, r, 0.7f, 0.7f), fill, r * 0.1f);
    for (int i = -1; i <= 1; ++i)
    {
        const float t = 0.4f * static_cast<float>(i);
        dl->AddLine(at(c, r, t, -0.95f), at(c, r, t, -0.7f), fill, item_stroke(r, 0.1f));
        dl->AddLine(at(c, r, t, 0.7f), at(c, r, t, 0.95f), fill, item_stroke(r, 0.1f));
    }
    dl->AddCircle(c, r * 0.38f, outline, 0, item_stroke(r, 0.1f));
    dl->AddCircleFilled(c, r * 0.13f, outline);
}

void item_fusion_cells(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A squat canister with a star on its face: stored fusion fuel.
    dl->AddRectFilled(at(c, r, -0.55f, -0.75f), at(c, r, 0.55f, 0.85f), fill, r * 0.2f);
    dl->AddRectFilled(at(c, r, -0.25f, -0.95f), at(c, r, 0.25f, -0.75f), fill);
    ImVec2 s[8];
    for (int i = 0; i < 8; ++i)
    {
        const float a = 3.14159265f * 0.25f * static_cast<float>(i);
        const float k = (i % 2 == 0) ? 0.42f : 0.17f;
        s[i] = at(c, r, k * std::cos(a), 0.05f + k * std::sin(a));
    }
    for (int i = 0; i < 8; ++i)
        dl->AddLine(s[i], s[(i + 1) % 8], outline, item_stroke(r, 0.08f));
}

void item_antimatter(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A ring holding a dot at its centre, two short bars outside it: a particle held in a trap.
    dl->AddCircle(c, r * 0.6f, fill, 0, item_stroke(r, 0.16f));
    dl->AddCircleFilled(c, r * 0.2f, fill);
    dl->AddLine(at(c, r, -0.95f, -0.6f), at(c, r, -0.95f, 0.6f), fill, item_stroke(r, 0.14f));
    dl->AddLine(at(c, r, 0.95f, -0.6f), at(c, r, 0.95f, 0.6f), fill, item_stroke(r, 0.14f));
    if (r >= k_item_edge_min_r)
        dl->AddCircle(c, r * 0.2f, outline, 0, 1.0f);
}

void item_rockets(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A rocket standing upright: nose, body, two fins, and a flame bar beneath.
    const ImVec2 nose[3] = {{0.0f, -1.0f}, {0.3f, -0.45f}, {-0.3f, -0.45f}};
    item_poly(dl, c, r, nose, 3, fill);
    const ImVec2 body[4] = {{-0.3f, -0.45f}, {0.3f, -0.45f}, {0.3f, 0.55f}, {-0.3f, 0.55f}};
    item_poly(dl, c, r, body, 4, fill);
    const ImVec2 fin_l[3] = {{-0.3f, 0.1f}, {-0.3f, 0.65f}, {-0.7f, 0.75f}};
    item_poly(dl, c, r, fin_l, 3, fill);
    const ImVec2 fin_r[3] = {{0.3f, 0.1f}, {0.7f, 0.75f}, {0.3f, 0.65f}};
    item_poly(dl, c, r, fin_r, 3, fill);
    dl->AddLine(at(c, r, -0.16f, 0.88f), at(c, r, 0.16f, 0.88f), fill, item_stroke(r, 0.16f));
}

void item_engines(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // An engine block in profile: a wide crankcase under three cylinder heads, a flywheel at
    // the right end.
    dl->AddRectFilled(at(c, r, -0.85f, -0.05f), at(c, r, 0.55f, 0.7f), fill);
    for (const float x : {-0.8f, -0.32f, 0.16f})
        dl->AddRectFilled(at(c, r, x, -0.7f), at(c, r, x + 0.32f, 0.0f), fill);
    dl->AddCircle(at(c, r, 0.62f, 0.32f), r * 0.32f, fill, 0, item_stroke(r, 0.16f));
    if (r >= k_item_edge_min_r)
        dl->AddRect(at(c, r, -0.85f, -0.05f), at(c, r, 0.55f, 0.7f), outline, 0.0f, 0, 1.0f);
}

void item_automobiles(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A car in profile: a low body, a raked cabin, two wheels.
    dl->AddRectFilled(at(c, r, -0.95f, -0.05f), at(c, r, 0.95f, 0.4f), fill, r * 0.12f);
    dl->AddQuadFilled(at(c, r, -0.3f, -0.55f), at(c, r, 0.3f, -0.55f), at(c, r, 0.6f, 0.0f),
                      at(c, r, -0.6f, 0.0f), fill);
    for (const float x : {-0.5f, 0.5f})
    {
        dl->AddCircleFilled(at(c, r, x, 0.42f), r * 0.26f, fill);
        if (r >= k_item_edge_min_r)
            dl->AddCircle(at(c, r, x, 0.42f), r * 0.26f, outline, 0, 1.0f);
    }
}

void item_small_arms(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A rifle in profile, muzzle right: long barrel, a body, a stock dropping behind.
    dl->AddLine(at(c, r, -0.1f, -0.22f), at(c, r, 1.0f, -0.22f), fill, item_stroke(r, 0.2f));
    const ImVec2 body[4] = {{-0.5f, -0.4f}, {0.28f, -0.4f}, {0.28f, 0.02f}, {-0.5f, 0.02f}};
    item_poly(dl, c, r, body, 4, fill);
    const ImVec2 stock[4] = {{-0.5f, -0.3f}, {-0.5f, 0.02f}, {-1.0f, 0.5f}, {-1.0f, 0.1f}};
    item_poly(dl, c, r, stock, 4, fill);
    dl->AddLine(at(c, r, 0.02f, 0.02f), at(c, r, -0.1f, 0.58f), fill, item_stroke(r, 0.22f));
}

void item_armoured_vehicles(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A tank in profile: a gun, a turret, a hull, and a track with rounded ends.
    dl->AddLine(at(c, r, 0.1f, -0.42f), at(c, r, 1.0f, -0.42f), fill, item_stroke(r, 0.18f));
    const ImVec2 turret[4] = {{-0.45f, -0.72f}, {0.22f, -0.72f}, {0.36f, -0.12f}, {-0.55f, -0.12f}};
    item_poly(dl, c, r, turret, 4, fill);
    const ImVec2 lo = at(c, r, -1.0f, 0.3f), hi = at(c, r, 1.0f, 0.86f);
    const ImVec2 hull[4] = {{-0.82f, -0.12f}, {0.82f, -0.12f}, {0.96f, 0.3f}, {-0.96f, 0.3f}};
    item_poly(dl, c, r, hull, 4, fill);
    dl->AddRectFilled(lo, hi, fill, r * 0.28f);
    if (r >= k_item_edge_min_r)
        dl->AddRect(lo, hi, outline, r * 0.28f, 0, 1.0f);
}

void item_artillery(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A field gun: a long barrel raised to the right, one spoked wheel, a trail
    // running back to the ground.
    dl->AddLine(at(c, r, -0.28f, 0.28f), at(c, r, 1.0f, -0.9f), fill, item_stroke(r, 0.3f));
    dl->AddLine(at(c, r, -0.1f, 0.42f), at(c, r, -1.0f, 0.92f), fill, item_stroke(r, 0.24f));
    dl->AddCircleFilled(at(c, r, 0.0f, 0.5f), r * 0.5f, fill);
    if (r >= k_item_edge_min_r)
        dl->AddCircle(at(c, r, 0.0f, 0.5f), r * 0.5f, outline, 0, 1.0f);
    dl->AddCircleFilled(at(c, r, 0.0f, 0.5f), std::max(1.0f, r * 0.16f), outline);
}

void item_guided_weapons(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A missile in flight: a slim body on the diagonal, swept fins at the tail and
    // a smaller pair at the waist. Ordnance's shell stands upright and has no fins.
    const ImVec2 finA[3] = {{-0.82f, 0.82f}, {-0.98f, 0.2f}, {-0.42f, 0.42f}};
    const ImVec2 finB[3] = {{-0.82f, 0.82f}, {-0.2f, 0.98f}, {-0.42f, 0.42f}};
    item_poly(dl, c, r, finA, 3, fill);
    item_poly(dl, c, r, finB, 3, fill);
    dl->AddLine(at(c, r, -0.08f, -0.08f), at(c, r, -0.32f, -0.42f), fill, item_stroke(r, 0.18f));
    dl->AddLine(at(c, r, 0.08f, 0.08f), at(c, r, 0.42f, 0.32f), fill, item_stroke(r, 0.18f));
    const ImVec2 body[5] = {{-0.82f, 0.56f}, {0.42f, -0.68f}, {1.0f, -1.0f}, {0.68f, -0.42f}, {-0.56f, 0.82f}};
    item_poly(dl, c, r, body, 5, fill);
}

void item_drones(ImDrawList* dl, ImVec2 c, float r, ImU32 fill)
{
    // A quadcopter from above: four rotor rings on a crossed frame. The rings are
    // what no other X in the set has.
    const float t = item_stroke(r, 0.18f);
    const float k = 0.62f;
    dl->AddLine(at(c, r, -k, -k), at(c, r, k, k), fill, t);
    dl->AddLine(at(c, r, -k, k), at(c, r, k, -k), fill, t);
    dl->AddCircleFilled(c, r * 0.24f, fill);
    for (const float x : {-k, k})
        for (const float y : {-k, k})
            dl->AddCircle(at(c, r, x, y), r * 0.36f, fill, 0, t);
}

} // namespace

// Defined beside item(): a good's item shape in a caller's colour (ICONS.md § 1c).
void item_shape(ImDrawList* dl, ImVec2 centre, float r, resource_type res, ImU32 fill);

void building(ImDrawList* dl, ImVec2 centre, float r, building_type type,
             resource_type identity, ImU32 fill)
{
    switch (type)
    {
        case building_type::extraction_site:
            switch (identity)
            {
                case resource_type::stone:                quarry_stone(dl, centre, r, fill);      break;
                case resource_type::timber:                woodcutter_timber(dl, centre, r, fill); break;
                case resource_type::sand:                  sand_pit(dl, centre, r, fill);           break;
                case resource_type::clay:                  clay_pit(dl, centre, r, fill);           break;
                case resource_type::peat:                  peat_cutting(dl, centre, r, fill);       break;
                case resource_type::iron_ore:               iron_mine(dl, centre, r, fill);          break;
                case resource_type::copper_ore:             copper_mine(dl, centre, r, fill);        break;
                case resource_type::water:                  water_extractor(dl, centre, r, fill);    break;
                case resource_type::agricultural_produce:   farm(dl, centre, r, fill);               break;
                case resource_type::hides:                  hide_stretch(dl, centre, r, fill);       break;
                case resource_type::fibre:                  fibre_sheaf(dl, centre, r, fill);        break;
                default:                                     ore_chunk(dl, centre, r, fill);          break;
            }
            break;
        case building_type::processing_facility:
            switch (identity)
            {
                case resource_type::charcoal:         charcoal_kiln(dl, centre, r, fill); break;
                case resource_type::iron_blooms:      bloomery(dl, centre, r, fill);      break;
                case resource_type::steel:            smithy_ingot(dl, centre, r, fill);  break;
                case resource_type::trade_goods_misc: goods_bundle(dl, centre, r, fill);  break;
                case resource_type::food_rations:     ration_pack(dl, centre, r, fill);   break;
                case resource_type::leather:           tanned_hide(dl, centre, r, fill);   break;
                case resource_type::cloth:              folded_cloth(dl, centre, r, fill);  break;
                case resource_type::rigging:            coiled_rope(dl, centre, r, fill);   break;
                // Ben, 2026-12-03: no blank block. A works with no bespoke shape draws
                // its product's item glyph - the same shape on both surfaces, as the
                // named buildings above already are.
                default:
                    if (identity < resource_type::count) item_shape(dl, centre, r, identity, fill);
                    else                                  square(dl, centre, r, fill); // no product named
                    break;
            }
            break;
        case building_type::port:                 triangle(dl, centre, r, fill);  break;
        case building_type::planetary_marketplace: market_stall(dl, centre, r, fill); break; // BL-1269
        case building_type::railway_station:      hub_node(dl, centre, r, fill);  break; // BL-1255: the hub glyph until one is drawn
        case building_type::inland_logistics_hub: hub_node(dl, centre, r, fill);  break; // BL-149
        case building_type::military_base:        shield(dl, centre, r, fill);    break; // BL-325
        case building_type::missile_silo:         shield(dl, centre, r, fill); break; // BL-1643: the shield until a glyph is drawn; told apart by its olive colour
        case building_type::orbital_defence_battery: shield(dl, centre, r, fill); break; // BL-1599: the shield until a glyph is drawn; told apart by its gunmetal colour
        case building_type::bunker:               shield(dl, centre, r, fill);    break; // BL-1426: the shield until a glyph is drawn; told apart by its concrete colour
        case building_type::airbase:              aircraft(dl, centre, r, fill, true); break; // BL-1450: its own glyph, the aircraft
        case building_type::research_institute:   research(dl, centre, r, fill);  break; // BL-332
        // BL-615: education pair reuses the research glyph family until the
        // icon vocabulary gives them their own (ICONS.md owns that call).
        case building_type::schooling:            research(dl, centre, r, fill);  break; // BL-615
        case building_type::university:           research(dl, centre, r, fill);  break; // BL-615
        case building_type::centre_works: // BL-1776: the settlement it raises, a chevron over it
        {
            settlement(dl, {centre.x, centre.y + r * 0.18f}, r * 0.78f, 2, fill);
            const float w = r * 0.42f, y = centre.y - r * 0.62f;
            dl->AddPolyline(std::array<ImVec2, 3>{ImVec2{centre.x - w, y + w * 0.7f}, ImVec2{centre.x, y},
                                                  ImVec2{centre.x + w, y + w * 0.7f}}.data(),
                            3, fill, ImDrawFlags_None, std::max(1.5f, r * 0.16f));
            break;
        }
        default:
            dl->AddCircleFilled(centre, r, fill);
            dl->AddCircle(centre, r, outline, 0, 1.0f);
            break;
    }
}

void stack_ring(ImDrawList* dl, ImVec2 centre, float r, const ImU32* kind_colours, int kinds)
{
    // Under two kinds there is nothing a ring can say that the centre glyph does
    // not already say. See the header contract.
    if (dl == nullptr || kind_colours == nullptr || kinds < 2)
        return;

    // The annulus the ring lives in is bounded on BOTH sides. Inside it must clear
    // the building silhouette, drawn at 0.48 of the hex circumradius; outside it
    // must clear the rim, where the player-footprint outline (a hexagon at the full
    // circumradius) and the Country lens's nation-border segments (at the EDGE
    // MIDPOINTS, 0.866) already draw. 0.76 sits between the two with margin at each
    // end, and a circle at 0.76 never touches a hex edge, whose nearest point is
    // 0.866 away.
    constexpr float k_inset    = 0.76f;
    // Fraction of each segment's angular slot given up to the gap that separates it
    // from its neighbour. The gap is the property no border pass has, so it has to
    // survive at the smallest size the caller's LOD gate admits.
    constexpr float k_gap_frac = 0.20f;
    constexpr float k_pi       = 3.14159265358979f;

    const float ring_r = r * k_inset;
    const float thick  = std::max(2.0f, r * 0.14f);
    const float slot   = 2.0f * k_pi / static_cast<float>(kinds);
    const float gap    = slot * k_gap_frac;
    // Start half a gap past 12 o'clock so the FIRST segment is centred on the top
    // and the ring reads clockwise from there — the convention the header states,
    // and the only thing tying the centre glyph to its own arc.
    const float start  = -k_pi * 0.5f + gap * 0.5f;

    for (int i = 0; i < kinds; ++i)
    {
        const float a0 = start + slot * static_cast<float>(i);
        const float a1 = a0 + slot - gap;

        // Shadow-then-colour, the same two-pass idiom convoy() and
        // under_construction() use: the terrain palette runs from near-white ice to
        // near-black forest and any lens may composite over it, so a single-pass
        // stroke is legible over one half of that range and invisible over the
        // other. The dark pass is the ring's own outline — the filled family's
        // contrast rule (ICONS.md § Shared conventions) applied to a stroke.
        dl->PathClear();
        dl->PathArcTo(centre, ring_r, a0, a1, 0);
        dl->PathStroke(outline, 0, thick + 2.0f);

        dl->PathClear();
        dl->PathArcTo(centre, ring_r, a0, a1, 0);
        dl->PathStroke(kind_colours[i], 0, thick);
    }
}

void resource(ImDrawList* dl, ImVec2 centre, float r, resource_type res)
{
    diamond(dl, centre, r, presentation_of(res).colour);
}

/// BL-1518 (ICONS.md § 2b): the item glyph. One shape per good; the identity colour
/// is the resource's own, as for the pip.
void item(ImDrawList* dl, ImVec2 centre, float r, resource_type res)
{
    item_shape(dl, centre, r, res, palette::readable_on_chrome(presentation_of(res).colour));
}

void item_shape(ImDrawList* dl, ImVec2 centre, float r, resource_type res, ImU32 fill)
{
    const ImVec2 c = centre;

    // A shape borrowed from a building carries that family's dark edge, drawn into
    // the function it shares with the canvas. Under the radius above, recolour what
    // it just drew: the edge becomes the fill, which fattens the silhouette where it
    // would have eaten it, and the building glyph itself is untouched.
    const int  v0   = dl->VtxBuffer.Size;
    const auto seed = [&](auto draw) {
        draw(dl, c, r, fill);
        if (r >= k_item_edge_min_r)
            return;
        const ImU32 edge_rgb = outline & ~IM_COL32_A_MASK;
        const ImU32 fill_rgb = fill & ~IM_COL32_A_MASK;
        for (int k = v0; k < dl->VtxBuffer.Size; ++k)
        {
            ImU32& col = dl->VtxBuffer[k].col;
            if ((col & ~IM_COL32_A_MASK) == edge_rgb)
                col = fill_rgb | (col & IM_COL32_A_MASK);
        }
    };
    // NO DEFAULT: a good appended to the roster warns here until it has a shape.
    switch (res)
    {
        // The goods with a building identity, the same shape on both surfaces.
        case resource_type::stone:                 seed(quarry_stone);      return;
        case resource_type::timber:                seed(woodcutter_timber); return;
        case resource_type::sand:                  seed(sand_pit);          return;
        case resource_type::clay:                  seed(clay_pit);          return;
        case resource_type::peat:                  seed(peat_cutting);      return;
        case resource_type::iron_ore:              item_iron_ore(dl, c, r, fill);     return;
        case resource_type::copper_ore:            seed(copper_mine);       return;
        case resource_type::water:                 seed(water_extractor);   return;
        case resource_type::agricultural_produce:  seed(farm);              return;
        case resource_type::hides:                 seed(hide_stretch);      return;
        case resource_type::fibre:                 seed(fibre_sheaf);       return;
        case resource_type::charcoal:              seed(charcoal_kiln);     return;
        case resource_type::iron_blooms:           seed(bloomery);          return;
        case resource_type::steel:                 item_steel(dl, c, r, fill);        return;
        case resource_type::trade_goods_misc:      seed(goods_bundle);      return;
        case resource_type::food_rations:          seed(ration_pack);       return;
        case resource_type::leather:               seed(tanned_hide);       return;
        case resource_type::cloth:                 seed(folded_cloth);      return;
        case resource_type::rigging:               seed(coiled_rope);       return;
        // The rest, drawn for the item glyph.
        case resource_type::coal:                  item_coal(dl, c, r, fill);           return;
        case resource_type::petroleum:             item_petroleum(dl, c, r, fill);      return;
        case resource_type::silica:                item_silica(dl, c, r, fill);         return;
        case resource_type::rare_earth_ore:        item_rare_earth(dl, c, r, fill);     return;
        case resource_type::iron_nickel_ore:       item_iron_nickel(dl, c, r, fill);    return;
        case resource_type::platinum_group_metals: item_platinum(dl, c, r, fill);       return;
        case resource_type::regolith:              item_regolith(dl, c, r, fill);       return;
        case resource_type::tobacco:               item_tobacco(dl, c, r, fill);        return;
        case resource_type::spices:                item_spices(dl, c, r, fill);         return;
        case resource_type::coffee:                item_coffee(dl, c, r, fill);         return;
        case resource_type::furs:                  item_furs(dl, c, r, fill);           return;
        case resource_type::refined_fuel:          item_refined_fuel(dl, c, r, fill);   return;
        case resource_type::propellant:            item_propellant(dl, c, r, fill);     return;
        case resource_type::silicon:               item_silicon(dl, c, r, fill);        return;
        case resource_type::refined_copper:        item_refined_copper(dl, c, r, fill); return;
        case resource_type::ree_alloy:             item_ree_alloy(dl, c, r, fill);      return;
        case resource_type::machinery:             item_machinery(dl, c, r, fill);      return;
        case resource_type::alloys:                item_alloys(dl, c, r, fill);         return;
        case resource_type::computers:           item_computers(dl, c, r, fill);    return;
        case resource_type::spacecraft_components: item_spacecraft(dl, c, r, fill);     return;
        case resource_type::clean_water:           item_clean_water(dl, c, r, fill);    return;
        case resource_type::consumer_goods:        item_consumer_goods(dl, c, r, fill); return;
        case resource_type::medical_supplies:      item_medical(dl, c, r, fill);        return;
        case resource_type::ordnance:              item_ordnance(dl, c, r, fill);       return;
        case resource_type::ceramics:              item_ceramics(dl, c, r, fill);       return;
        case resource_type::dressed_stone:         item_dressed_stone(dl, c, r, fill);  return;
        case resource_type::planks:                item_planks(dl, c, r, fill);         return;
        case resource_type::tools:                 item_tools(dl, c, r, fill);          return;
        case resource_type::power:                 item_power(dl, c, r, fill);          return;
        case resource_type::small_arms:            item_small_arms(dl, c, r, fill);     return;
        case resource_type::armoured_vehicles:     item_armoured_vehicles(dl, c, r, fill); return;
        case resource_type::artillery_pieces:      item_artillery(dl, c, r, fill);      return;
        case resource_type::guided_weapons:        item_guided_weapons(dl, c, r, fill); return;
        case resource_type::drones:                item_drones(dl, c, r, fill);         return;
        case resource_type::airframes:             aircraft(dl, c, r, fill, true);      return; // the airbase's own shape
        case resource_type::ship_hulls:            anchor(dl, c, r, fill);              return; // BL-1527: the port's own shape
        case resource_type::batteries:             item_batteries(dl, c, r, fill);      return; // BL-1891
        case resource_type::solar_panels:          item_solar_panels(dl, c, r, fill);   return; // BL-1891
        case resource_type::intelligence:          item_intelligence(dl, c, r, fill);   return; // BL-1892
        case resource_type::orbital_crystals      : item_orbital_crystals(dl, c, r, fill); return; // BL-1893
        case resource_type::superconductors       : item_superconductors(dl, c, r, fill); return; // BL-1893
        case resource_type::helium_3              : item_helium_3(dl, c, r, fill); return; // BL-1893
        case resource_type::nanomaterials         : item_nanomaterials(dl, c, r, fill); return; // BL-1893
        case resource_type::quantum_processors    : item_quantum_processors(dl, c, r, fill); return; // BL-1893
        case resource_type::fusion_cells          : item_fusion_cells(dl, c, r, fill); return; // BL-1893
        case resource_type::antimatter            : item_antimatter(dl, c, r, fill); return; // BL-1894
        case resource_type::rockets               : item_rockets(dl, c, r, fill); return; // BL-1920
        case resource_type::engines               : item_engines(dl, c, r, fill); return; // BL-1867
        case resource_type::automobiles           : item_automobiles(dl, c, r, fill); return; // BL-1867
        // RETIRED SLOT: nothing produces it and no market prices it, so no row
        // draws this. The crane is honest if an old save's shelf ever surfaces it.
        case resource_type::construction_capacity: under_construction(dl, c, r, fill); return;
        case resource_type::count:                 break;
    }
}

void construct(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
{
    dl->AddRectFilled({c.x - r * 0.55f, c.y - r * 0.7f}, {c.x + r * 0.7f, c.y - r * 0.28f}, col, 1.5f);
    dl->AddLine({c.x - r * 0.05f, c.y - r * 0.35f}, {c.x - r * 0.45f, c.y + r * 0.75f}, col, 2.2f);
}

void under_construction(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Crane silhouette: a mast, an angled boom reaching toward the load, a
    // back-stay bracing it, and a short hook line hanging from the boom tip.
    // Four strokes, stroke-only (see the header contract) — distinct from the
    // convoy chevron (points right) and every filled building glyph. Same
    // shadow-then-colour pass as convoy() so it reads against any terrain or
    // lens fill.
    const ImVec2 base    { centre.x - r * 0.15f, centre.y + r         };
    const ImVec2 top     { centre.x - r * 0.15f, centre.y - r         };
    const ImVec2 boom_tip{ centre.x + r,         centre.y - r * 0.60f };
    const ImVec2 stay    { centre.x - r * 0.85f, centre.y - r * 0.15f };
    const ImVec2 hook    { boom_tip.x,            boom_tip.y + r * 0.35f };

    const auto stroke = [&](ImVec2 a, ImVec2 b) {
        dl->AddLine(a, b, outline, 2.5f);
        dl->AddLine(a, b, colour,  1.5f);
    };
    stroke(base, top);       // mast
    stroke(top, boom_tip);   // boom
    stroke(top, stay);       // back-stay
    stroke(boom_tip, hook);  // hook line
}

void ledger(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    const ImVec2 a = { centre.x - r, centre.y - r };
    const ImVec2 b = { centre.x + r, centre.y + r };
    dl->AddRect(a, b, colour, 2.0f, 0, 1.5f);
    // Two ruled rows so it reads as a table rather than a plain box.
    dl->AddLine({ a.x, centre.y - r * 0.33f }, { b.x, centre.y - r * 0.33f }, colour, 1.0f);
    dl->AddLine({ a.x, centre.y + r * 0.33f }, { b.x, centre.y + r * 0.33f }, colour, 1.0f);
}

void placeholder(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    dl->AddRect({ centre.x - r, centre.y - r }, { centre.x + r, centre.y + r }, colour, 2.0f, 0, 1.5f);
}

void supply(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Two parallel horizontal lines — a route / convoy shorthand.
    const float off = r * 0.45f;
    dl->AddLine({ centre.x - r, centre.y - off }, { centre.x + r, centre.y - off }, colour, 1.5f);
    dl->AddLine({ centre.x - r, centre.y + off }, { centre.x + r, centre.y + off }, colour, 1.5f);
}

void convoy(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    const float hw = r * 0.55f;
    const float hh = r * 0.70f;
    dl->AddLine({centre.x - hw, centre.y - hh}, {centre.x + hw, centre.y}, colour, 2.0f);
    dl->AddLine({centre.x + hw, centre.y},       {centre.x - hw, centre.y + hh}, colour, 2.0f);
}

void battle(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Two crossed blades. Each is a line with a short cross-guard near the hilt,
    // so at marker size it still reads as a weapon rather than as an X — an X is
    // the "closed" affordance elsewhere in this vocabulary and must not collide
    // with it.
    const float a = r * 0.80f;
    const float g = r * 0.30f;   // cross-guard half-length
    const float t = 2.0f;

    // Blade one: top-left to bottom-right.
    dl->AddLine({centre.x - a, centre.y - a}, {centre.x + a, centre.y + a}, colour, t);
    dl->AddLine({centre.x + a - g, centre.y + a - g * 1.6f},
                {centre.x + a - g * 1.6f, centre.y + a - g}, colour, t);
    // Blade two: top-right to bottom-left.
    dl->AddLine({centre.x + a, centre.y - a}, {centre.x - a, centre.y + a}, colour, t);
    dl->AddLine({centre.x - a + g, centre.y + a - g * 1.6f},
                {centre.x - a + g * 1.6f, centre.y + a - g}, colour, t);
}

void market(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Three ascending bars, outlined, sharing a common baseline — a price chart.
    const float base = centre.y + r;
    const float bw   = r * 0.5f;          // bar width
    const float gap  = r * 0.15f;         // gap between bars
    const float x0   = centre.x - r;
    const float heights[3] = { r * 0.7f, r * 1.2f, r * 1.7f };
    for (int i = 0; i < 3; ++i)
    {
        const float x = x0 + static_cast<float>(i) * (bw + gap);
        dl->AddRect({ x, base - heights[i] }, { x + bw, base }, colour, 0.0f, 0, 1.5f);
    }
}

void country(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Downward-pointing shield silhouette: flat top, square shoulders, point at
    // the bottom. Filled with a thin dark outline for contrast on any background.
    const ImVec2 v[5] = {
        { centre.x - r, centre.y - r },          // top-left
        { centre.x + r, centre.y - r },          // top-right
        { centre.x + r, centre.y + r * 0.2f },   // right shoulder
        { centre.x,     centre.y + r },          // bottom point
        { centre.x - r, centre.y + r * 0.2f },   // left shoulder
    };
    dl->AddConvexPolyFilled(v, 5, colour);
    dl->AddPolyline(v, 5, outline, ImDrawFlags_Closed, 1.0f);
}

void corporation(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Filled square (reuses the building/processing square + outline), with a
    // centred dark inner dot punched into it so it reads as a "seal" — distinct
    // from the plain processing-facility square that has no dot.
    square(dl, centre, r, colour);
    dl->AddCircleFilled(centre, std::max(1.0f, r * 0.35f), outline);
}

void resource(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Three stacked horizontal strata, widening top-to-bottom and deepening in
    // opacity — a gradient / deposit-density motif. Distinct from the supply
    // pair of thin full-width rules, the market vertical bars, and the resource
    // pip diamond. The fill alpha is scaled per stratum to read as a gradient.
    const float gap = r * 0.18f;          // vertical gap between strata
    const float th  = r * 0.42f;          // stratum thickness
    const float widths[3]  = { r * 0.45f, r * 0.72f, r };          // top → bottom
    const float alphas[3]  = { 0.40f, 0.70f, 1.00f };              // top → bottom
    const float top = centre.y - r;
    for (int i = 0; i < 3; ++i)
    {
        const float y0 = top + static_cast<float>(i) * (th + gap);
        const float w  = widths[i];
        const ImU32 c  = (colour & 0x00FFFFFFu)
                       | (static_cast<ImU32>(((colour >> 24) & 0xFFu) * alphas[i]) << 24);
        dl->AddRectFilled({ centre.x - w, y0 }, { centre.x + w, y0 + th }, c, th * 0.4f);
    }
}

void population(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // A small figure: round head over a tapered torso (shoulders wider than the
    // head, narrowing toward a flat base) — a "people / habitability" motif.
    const float head_r = r * 0.42f;
    const ImVec2 head_c = { centre.x, centre.y - r * 0.45f };
    dl->AddCircleFilled(head_c, head_r, colour);
    const ImVec2 torso[4] = {
        { centre.x - r * 0.30f, centre.y - r * 0.05f }, // left shoulder
        { centre.x + r * 0.30f, centre.y - r * 0.05f }, // right shoulder
        { centre.x + r * 0.55f, centre.y + r },         // right base
        { centre.x - r * 0.55f, centre.y + r },         // left base
    };
    dl->AddConvexPolyFilled(torso, 4, colour);
}

void scarcity(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // A hollow downward-pointing triangle — an "empty / depleted" motif, the
    // inverse of the filled resource pip. Stroke only so it reads as absence.
    const ImVec2 v[3] = {
        { centre.x - r, centre.y - r },   // top-left
        { centre.x + r, centre.y - r },   // top-right
        { centre.x,     centre.y + r },   // bottom point
    };
    dl->AddPolyline(v, 3, colour, ImDrawFlags_Closed, 1.5f);
}

void opportunity(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // An open circle with an inner "+" — a "potential gain / margin" motif: where
    // value *could* be made. Stroke only, distinct from the filled corporation
    // seal-square and the resource strata.
    dl->AddCircle(centre, r, colour, 0, 1.5f);
    const float a = r * 0.5f;
    dl->AddLine({ centre.x - a, centre.y }, { centre.x + a, centre.y }, colour, 1.5f);
    dl->AddLine({ centre.x, centre.y - a }, { centre.x, centre.y + a }, colour, 1.5f);
}

void gear(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // A ring with eight short teeth: the session control, stroke only, so it does
    // not read as any filled building or resource glyph.
    constexpr int   teeth = 8;
    constexpr float tau   = 6.2831853f;
    dl->AddCircle(centre, r * 0.62f, colour, 0, 1.5f);
    for (int i = 0; i < teeth; ++i)
    {
        const float a  = tau * static_cast<float>(i) / static_cast<float>(teeth);
        const float cx = std::cos(a);
        const float sy = std::sin(a);
        dl->AddLine({ centre.x + cx * r * 0.62f, centre.y + sy * r * 0.62f },
                    { centre.x + cx * r, centre.y + sy * r }, colour, 2.0f);
    }
}

void production(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // A filled upward-pointing triangle over a short baseline — an "output /
    // throughput rising" motif. Distinct from the market vertical bars and the
    // scarcity hollow down-triangle (this one is filled and points up).
    const ImVec2 v[3] = {
        { centre.x,         centre.y - r },        // apex
        { centre.x + r,     centre.y + r * 0.5f }, // bottom-right
        { centre.x - r,     centre.y + r * 0.5f }, // bottom-left
    };
    dl->AddConvexPolyFilled(v, 3, colour);
    dl->AddLine({ centre.x - r, centre.y + r }, { centre.x + r, centre.y + r }, colour, 1.5f);
}

void industry(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Factory: a body block with a two-tooth sawtooth roof and a chimney on the
    // left. Reads as "industry", distinct from the production up-triangle.
    const float bw = r;               // body half-width
    const float top = centre.y - r * 0.15f;
    const float bot = centre.y + r * 0.75f;
    // Main body.
    dl->AddRectFilled({ centre.x - bw, top }, { centre.x + bw, bot }, colour);
    dl->AddRect({ centre.x - bw, top }, { centre.x + bw, bot }, outline, 0.0f, 0, 1.0f);
    // Two sawtooth roof teeth over the right two-thirds.
    const float rt = r * 0.55f;       // tooth height
    const ImVec2 t1[3] = { { centre.x - bw * 0.2f, top }, { centre.x + bw * 0.3f, top }, { centre.x - bw * 0.2f, top - rt } };
    const ImVec2 t2[3] = { { centre.x + bw * 0.3f, top }, { centre.x + bw * 0.8f, top }, { centre.x + bw * 0.3f, top - rt } };
    dl->AddTriangleFilled(t1[0], t1[1], t1[2], colour);
    dl->AddTriangleFilled(t2[0], t2[1], t2[2], colour);
    // Chimney on the left, rising above the roofline.
    dl->AddRectFilled({ centre.x - bw * 0.85f, centre.y - r }, { centre.x - bw * 0.5f, top }, colour);
}

void continent(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Two plates split by a diagonal seam. Each plate is its own convex quad —
    // the seam is the GAP between them, not a drawn line, so the "crust in
    // pieces" reading survives at strip size where a hairline would vanish. The
    // quads are deliberately not mirror images: an irregular pair reads as
    // tectonic, a symmetric one reads as a button.
    const ImVec2 left[4] = {
        { centre.x - r,         centre.y - r * 0.90f },
        { centre.x + r * 0.05f, centre.y - r * 0.70f },
        { centre.x - r * 0.15f, centre.y + r * 0.90f },
        { centre.x - r,         centre.y + r * 0.70f },
    };
    const ImVec2 right[4] = {
        { centre.x + r * 0.30f, centre.y - r * 0.70f },
        { centre.x + r,         centre.y - r * 0.90f },
        { centre.x + r,         centre.y + r * 0.70f },
        { centre.x + r * 0.10f, centre.y + r * 0.90f },
    };
    dl->AddConvexPolyFilled(left, 4, colour);
    dl->AddPolyline(left, 4, outline, ImDrawFlags_Closed, 1.0f);
    dl->AddConvexPolyFilled(right, 4, colour);
    dl->AddPolyline(right, 4, outline, ImDrawFlags_Closed, 1.0f);
}

void throughput(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // A truck, in profile, facing right (Ben, 2026-08-25: "just use a truck as the
    // glyph"). Filled silhouette with the family's dark outline, same idiom as
    // `industry`.
    //
    // Two abstract cuts were tried first and both failed at ~21px: a funnel
    // narrowing to a node read as a bowtie (an X, which is already the "closed"
    // affordance here — see `battle`'s note on the same hazard), and a ringed node
    // with flow stubs read as a lone ring. A truck needs no decoding, which at
    // strip size beats any amount of metaphorical fidelity.
    //
    // Distinct from `convoy` (a bare chevron) and `supply` (two parallels) by
    // being a THING rather than a mark — and the lens is about how much can move,
    // so the vehicle is the honest picture.
    // Proportions matched to `industry`'s vertical extent (~1.45r) so the truck
    // does not read as a smaller mark than its strip neighbours, and the cargo box
    // is given roughly two thirds of the length — a long box with a short cab is
    // what makes the silhouette a lorry rather than two stacked blocks.
    const float bw   = r * 0.98f;            // half-width, nose to tail
    const float bed  = centre.y + r * 0.48f; // underside of body / axle line
    const float boxt = centre.y - r * 0.70f; // cargo box roof
    const float cabt = centre.y - r * 0.20f; // cab roof, stepped down from the box
    const float split = centre.x + r * 0.30f; // where box ends and cab begins

    // Cargo box (tail, left) — the taller volume, so the load reads first.
    dl->AddRectFilled({ centre.x - bw, boxt }, { split, bed }, colour);
    dl->AddRect({ centre.x - bw, boxt }, { split, bed }, outline, 0.0f, 0, 1.0f);

    // Cab (nose, right): a stepped-down block with the windscreen raked back, so
    // the front is unmistakable and the truck has a direction.
    const ImVec2 cab[5] = {
        { split,                 cabt },
        { centre.x + bw * 0.70f, cabt },
        { centre.x + bw,         centre.y + r * 0.06f },
        { centre.x + bw,         bed },
        { split,                 bed },
    };
    dl->AddConvexPolyFilled(cab, 5, colour);
    dl->AddPolyline(cab, 5, outline, ImDrawFlags_Closed, 1.0f);

    // Two wheels on the axle line. Drawn in the OUTLINE colour, not the fill: at
    // strip size a same-colour wheel merges into the body and the truck loses its
    // undercarriage, reading as a plain box.
    const float wr = r * 0.24f;
    dl->AddCircleFilled({ centre.x - bw * 0.52f, bed }, wr, colour);
    dl->AddCircleFilled({ centre.x + bw * 0.62f, bed }, wr, colour);
    dl->AddCircleFilled({ centre.x - bw * 0.52f, bed }, wr * 0.42f, outline);
    dl->AddCircleFilled({ centre.x + bw * 0.62f, bed }, wr * 0.42f, outline);
}

void no_logistics(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // The Logistics lens's own truck, so the flag reads as "logistics" with no
    // decoding, struck once. Smaller than the box so the strike has room to show
    // past both ends of the vehicle.
    throughput(dl, centre, r * 0.80f, colour);
    const ImVec2 a{ centre.x - r * 0.95f, centre.y + r * 0.85f };
    const ImVec2 b{ centre.x + r * 0.95f, centre.y - r * 0.85f };
    const float  t = std::max(1.0f, r * 0.20f);
    dl->AddLine(a, b, outline, t + 2.0f); // the dark under-stroke carries it on any ground
    dl->AddLine(a, b, colour, t);
}

void company(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // A briefcase. Landscape case + handle, so it cannot be read as a variant of
    // the corporation seal-square standing next to it on the Planetary strip.
    const float hw   = r;                    // case half-width
    const float top  = centre.y - r * 0.38f; // case lid line
    const float bot  = centre.y + r * 0.82f; // case base
    dl->AddRectFilled({ centre.x - hw, top }, { centre.x + hw, bot }, colour, r * 0.18f);
    dl->AddRect({ centre.x - hw, top }, { centre.x + hw, bot }, outline, r * 0.18f, 0, 1.0f);

    // Handle: a stroked loop standing on the lid, in the fill colour so it reads
    // as part of the case rather than as a second mark.
    const float hh = r * 0.42f;
    dl->AddRect({ centre.x - hh, centre.y - r * 0.85f }, { centre.x + hh, top + 0.5f },
                colour, r * 0.12f, 0, std::max(1.5f, r * 0.20f));

    // Clasp band across the case, with the clasp itself a small dark block.
    const float band = top + (bot - top) * 0.38f;
    dl->AddLine({ centre.x - hw + 1.0f, band }, { centre.x + hw - 1.0f, band }, outline, 1.0f);
    const float cw = r * 0.18f;
    dl->AddRectFilled({ centre.x - cw, band - cw }, { centre.x + cw, band + cw }, outline);
}

void survey_lens(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // A part-known body: the rim, and three quarters of the disc filled from
    // 12 o'clock clockwise (two convex quarter-turn pieces plus one), the lens's
    // own mapped-share wash. The open quarter is the load-bearing part.
    constexpr float k_pi = 3.14159265359f;
    const float rr = r * 0.92f;
    // Each piece runs a little past the next one's start, so the anti-aliased
    // edges overlap rather than leaving a hairline seam at strip size.
    constexpr float k_overlap = 0.08f;
    for (int q = 0; q < 3; ++q)
    {
        const float a0 = -k_pi * 0.5f + static_cast<float>(q) * k_pi * 0.5f;
        const float a1 = a0 + k_pi * 0.5f + (q < 2 ? k_overlap : 0.0f);
        dl->PathLineTo(centre);
        dl->PathArcTo(centre, rr, a0, a1, 8);
        dl->PathFillConvex(colour);
    }
    dl->AddCircle(centre, rr, colour, 0, std::max(1.5f, r * 0.16f));
}

void trade_flow(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // ⇄ — upper arrow right, lower arrow left, solid heads. The heads are the
    // load-bearing part: without them this is the Supply glyph's two parallels.
    const float t   = std::max(1.5f, r * 0.22f);
    const float hl  = r * 0.62f; // head length along the shaft
    const float hh  = r * 0.40f; // head half-height
    const float yu  = centre.y - r * 0.45f;
    const float yd  = centre.y + r * 0.45f;
    const float x0  = centre.x - r;
    const float x1  = centre.x + r;

    dl->AddLine({ x0, yu }, { x1 - hl + 0.5f, yu }, colour, t);
    dl->AddTriangleFilled({ x1 - hl, yu - hh }, { x1, yu }, { x1 - hl, yu + hh }, colour);

    dl->AddLine({ x1, yd }, { x0 + hl - 0.5f, yd }, colour, t);
    dl->AddTriangleFilled({ x0 + hl, yd - hh }, { x0 + hl, yd + hh }, { x0, yd }, colour);
}

void landform(ImDrawList* dl, ImVec2 centre, float r, terrain_landform lf, ImU32 colour)
{
    // Terrain shape, not an entity — so every glyph here is STROKE-ONLY and none
    // carries the filled family's dark `outline`. A filled silhouette would read as
    // "something is installed on this tile", which is the one thing landform is not.
    //
    // The stroke scales with r but never below ~1px, so a glyph stays visible when
    // the canvas is zoomed out far enough that hexes are small.
    const float t = std::max(1.0f, r * 0.16f);

    switch (lf)
    {
        case terrain_landform::mountain:
        {
            // Twin peaks sharing a saddle, open at the bottom. No baseline: the
            // open feet are what separate this from the filled port triangle and
            // the production up-triangle, both of which sit ON a line.
            const ImVec2 range[5] = {
                { centre.x - r,         centre.y + r * 0.62f },
                { centre.x - r * 0.34f, centre.y - r * 0.72f },
                { centre.x + r * 0.04f, centre.y + r * 0.06f },
                { centre.x + r * 0.46f, centre.y - r * 0.46f },
                { centre.x + r,         centre.y + r * 0.62f },
            };
            dl->AddPolyline(range, 5, colour, ImDrawFlags_None, t);
            break;
        }
        case terrain_landform::canyon:
        {
            // Two rim shoulders split by a narrow incision that cuts BELOW them —
            // the gorge is the gap, and the rims are level, so it reads as a cleft
            // in flat ground rather than as the continent glyph's diagonal seam.
            const ImVec2 left[3] = {
                { centre.x - r,         centre.y - r * 0.42f },
                { centre.x - r * 0.30f, centre.y - r * 0.42f },
                { centre.x - r * 0.10f, centre.y + r * 0.78f },
            };
            const ImVec2 right[3] = {
                { centre.x + r,         centre.y - r * 0.42f },
                { centre.x + r * 0.30f, centre.y - r * 0.42f },
                { centre.x + r * 0.10f, centre.y + r * 0.78f },
            };
            dl->AddPolyline(left,  3, colour, ImDrawFlags_None, t);
            dl->AddPolyline(right, 3, colour, ImDrawFlags_None, t);
            break;
        }
        case terrain_landform::crater:
        {
            // A flattened bowl: a wide, low ellipse with a raised near rim drawn as
            // a second arc inside its lower half. Deliberately NOT concentric circles
            // (the activity pulse) and not a circle-plus-cross (the market centre) —
            // the squashed aspect ratio is what says "impact basin seen from above".
            const int   kSeg = 20;
            ImVec2      rim[kSeg];
            for (int i = 0; i < kSeg; ++i)
            {
                const float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(kSeg);
                rim[i] = { centre.x + r * 0.98f * std::cos(a),
                           centre.y + r * 0.56f * std::sin(a) };
            }
            dl->AddPolyline(rim, kSeg, colour, ImDrawFlags_Closed, t);

            const int kInner = 9; // lower half only — the near rim of the bowl
            ImVec2    floor_arc[kInner];
            for (int i = 0; i < kInner; ++i)
            {
                const float a = 3.1415927f * static_cast<float>(i) / static_cast<float>(kInner - 1);
                floor_arc[i] = { centre.x + r * 0.52f * std::cos(a),
                                 centre.y + r * 0.30f * std::sin(a) };
            }
            dl->AddPolyline(floor_arc, kInner, colour, ImDrawFlags_None, t * 0.8f);
            break;
        }
        case terrain_landform::rift:
        {
            // A single jagged fissure running top to bottom — the only zigzag in the
            // vocabulary, so it cannot be confused with any chevron (which meet at one
            // point) or with the canyon's paired rims.
            const ImVec2 fissure[6] = {
                { centre.x + r * 0.30f, centre.y - r },
                { centre.x - r * 0.16f, centre.y - r * 0.44f },
                { centre.x + r * 0.24f, centre.y - r * 0.06f },
                { centre.x - r * 0.26f, centre.y + r * 0.34f },
                { centre.x + r * 0.14f, centre.y + r * 0.66f },
                { centre.x - r * 0.20f, centre.y + r },
            };
            dl->AddPolyline(fissure, 6, colour, ImDrawFlags_None, t);
            break;
        }
        case terrain_landform::plains:
        case terrain_landform::highland:
        case terrain_landform::valley:
            break; // common ground — carried by the relief tint, not a glyph
    }
}

bool landform_spans(terrain_landform lf)
{
    return lf == terrain_landform::mountain
        || lf == terrain_landform::rift
        || lf == terrain_landform::canyon;
}

void landform_span(ImDrawList* dl, ImVec2 from, ImVec2 mid, float amp, float thick,
                   terrain_landform lf, ImU32 colour)
{
    if (!landform_spans(lf))
        return;

    const float dx  = mid.x - from.x;
    const float dy  = mid.y - from.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < 0.5f)
        return;

    // Canonical perpendicular. Deriving it from the direction of travel alone would
    // point it opposite ways for the two halves of one span — they would deflect to
    // opposite sides and meet in a kink instead of forming a continuous wave. Forcing
    // a deterministic side (up on screen; leftward for a vertical run) makes both
    // halves agree without either tile knowing about the other.
    float px = -dy / len;
    float py =  dx / len;
    if (py > 0.0f || (py == 0.0f && px > 0.0f)) { px = -px; py = -py; }

    // Sample the half-span at fixed parameters, offset perpendicular by the profile.
    // Both ends sit at zero offset so the halves join flush at `mid` and at the centre.
    auto stroke = [&](const float* offs, int n, float t_thick) {
        ImVec2 pts[6];
        for (int i = 0; i < n; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(n - 1);
            const float o = offs[i] * amp;
            pts[i] = { from.x + dx * t + px * o, from.y + dy * t + py * o };
        }
        dl->AddPolyline(pts, n, colour, ImDrawFlags_None, t_thick);
    };

    switch (lf)
    {
        case terrain_landform::mountain:
        {
            // ONE peak per half-edge, so a tile-to-tile span reads as two summits and a
            // three-tile run as four — a row of peaks, which is how a range is drawn on
            // a map. An earlier profile put two spikes in each half; at four per span the
            // teeth were fine enough that a cluster read as a jagged OUTLINE rather than
            // a ridge, which is the one thing bridging was meant to fix.
            static const float teeth[3] = { 0.0f, 1.0f, 0.0f };
            stroke(teeth, 3, thick);
            break;
        }
        case terrain_landform::rift:
        {
            // A jagged crack: alternating deflection at higher frequency and a thinner
            // stroke, echoing the lone tile's fissure. The only span that crosses its
            // own axis, so it never reads as a ridge.
            static const float crack[4] = { 0.0f, 0.85f, -0.85f, 0.0f };
            stroke(crack, 4, thick * 0.8f);
            break;
        }
        case terrain_landform::canyon:
        {
            // Two straight parallel rims with the gorge between them — the lone tile's
            // paired-rim glyph, extended along the run.
            static const float rim_hi[2] = {  1.0f,  1.0f };
            static const float rim_lo[2] = { -1.0f, -1.0f };
            stroke(rim_hi, 2, thick * 0.8f);
            stroke(rim_lo, 2, thick * 0.8f);
            break;
        }
        default:
            break;
    }
}

void history(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Hourglass: a down-triangle over an up-triangle meeting at a centre waist,
    // with capped ends. Read as "time"; the meeting point is what distinguishes
    // it from the scarcity and production single triangles.
    const float hw = r * 0.72f;   // half-width at the capped ends
    dl->AddLine({ centre.x - hw, centre.y - r }, { centre.x + hw, centre.y - r }, colour, 1.5f);
    dl->AddLine({ centre.x - hw, centre.y + r }, { centre.x + hw, centre.y + r }, colour, 1.5f);
    // The two tapers crossing at the waist.
    dl->AddLine({ centre.x - hw, centre.y - r }, { centre.x, centre.y }, colour, 1.5f);
    dl->AddLine({ centre.x + hw, centre.y - r }, { centre.x, centre.y }, colour, 1.5f);
    dl->AddLine({ centre.x - hw, centre.y + r }, { centre.x, centre.y }, colour, 1.5f);
    dl->AddLine({ centre.x + hw, centre.y + r }, { centre.x, centre.y }, colour, 1.5f);
}

void tree_production(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // A hex nut: a flat-sided hexagon with a square bore, the machined part. Stroke-only,
    // which keeps it clear of industry's filled sawtooth factory.
    ImVec2 hex[6];
    for (int k = 0; k < 6; ++k)
    {
        const float a = (60.0f * static_cast<float>(k)) * 3.14159265f / 180.0f; // flat top and bottom
        hex[k] = {centre.x + r * std::cos(a), centre.y + r * 0.92f * std::sin(a)};
    }
    dl->AddPolyline(hex, 6, colour, ImDrawFlags_Closed, 1.5f);
    const float b = r * 0.34f;
    dl->AddRect({centre.x - b, centre.y - b}, {centre.x + b, centre.y + b}, colour, 0.0f, 0, 1.5f);
}

void tree_network(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Three square nodes at a triangle's corners, joined edge to edge: the network.
    const float s = std::max(1.5f, r * 0.24f);
    const ImVec2 a = {centre.x, centre.y - r * 0.70f};
    const ImVec2 b = {centre.x - r * 0.78f, centre.y + r * 0.62f};
    const ImVec2 c = {centre.x + r * 0.78f, centre.y + r * 0.62f};
    dl->AddLine(a, b, colour, 1.5f);
    dl->AddLine(b, c, colour, 1.5f);
    dl->AddLine(c, a, colour, 1.5f);
    for (const ImVec2& q : {a, b, c})
        dl->AddRectFilled({q.x - s, q.y - s}, {q.x + s, q.y + s}, colour);
}

void tree_state(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // A pediment over three columns on a stepped base: the institution, the state.
    const float x0 = centre.x - r, x1 = centre.x + r;
    const float top = centre.y - r * 0.90f, lintel = centre.y - r * 0.40f;
    const float foot = centre.y + r * 0.62f, base = centre.y + r * 0.90f;
    const ImVec2 ped[] = {{x0, lintel}, {centre.x, top}, {x1, lintel}};
    dl->AddPolyline(ped, 3, colour, ImDrawFlags_Closed, 1.5f);
    for (const float k : {-0.62f, 0.0f, 0.62f})
        dl->AddLine({centre.x + r * k, lintel}, {centre.x + r * k, foot}, colour, 1.5f);
    dl->AddLine({x0 + r * 0.15f, foot}, {x1 - r * 0.15f, foot}, colour, 1.5f);
    dl->AddLine({x0, base}, {x1, base}, colour, 1.5f);
}

void research(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Branching tree: a stem rising from the bottom to a fork, then two
    // diagonals out to capped terminal nodes. The only branching glyph in the
    // vocabulary, so it reads as "tech tree" rather than an arrow or triangle.
    const float fork_y = centre.y - r * 0.15f;
    const float node_r = std::max(1.0f, r * 0.22f);
    // Stem.
    dl->AddLine({ centre.x, centre.y + r }, { centre.x, fork_y }, colour, 1.5f);
    // Two branches out to their nodes.
    const ImVec2 left  = { centre.x - r * 0.70f, centre.y - r * 0.75f };
    const ImVec2 right = { centre.x + r * 0.70f, centre.y - r * 0.75f };
    dl->AddLine({ centre.x, fork_y }, left,  colour, 1.5f);
    dl->AddLine({ centre.x, fork_y }, right, colour, 1.5f);
    dl->AddCircleFilled(left,  node_r, colour);
    dl->AddCircleFilled(right, node_r, colour);
}

void strategy(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Pennant on a pole: a vertical staff with a filled right-triangle flag at
    // its head, flying to the right. The flag hangs off the staff top rather
    // than resting on a baseline, keeping it clear of the production triangle.
    const float x = centre.x - r * 0.55f;
    dl->AddLine({ x, centre.y - r }, { x, centre.y + r }, colour, 1.5f);
    const ImVec2 v[3] = {
        { x,                 centre.y - r },          // staff head
        { centre.x + r,      centre.y - r * 0.45f },  // flag point
        { x,                 centre.y + r * 0.10f },  // flag foot on the staff
    };
    dl->AddConvexPolyFilled(v, 3, colour);
}

void readout(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Tally chart: a left axis with three left-anchored horizontal bars of
    // descending length — "counts compared", the readout motif. The axis is
    // what keeps it distinct from the supply route pair and the resource
    // strata; the horizontal bars keep it clear of the market lens's vertical
    // ones.
    const float x0 = centre.x - r * 0.8f;
    dl->AddLine({ x0, centre.y - r }, { x0, centre.y + r }, colour, 1.5f);

    const float bar_h   = r * 0.36f;
    const float ys[3]   = { centre.y - r * 0.60f, centre.y, centre.y + r * 0.60f };
    const float lens[3] = { 1.60f, 1.05f, 0.55f }; // descending, in units of r
    for (int i = 0; i < 3; ++i)
        dl->AddRectFilled({ x0 + 2.0f, ys[i] - bar_h * 0.5f },
                          { x0 + 2.0f + r * lens[i], ys[i] + bar_h * 0.5f }, colour);
}

void coin(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // A struck coin: the rim, and one bar through it that overruns top and bottom.
    // The overrun is the read - a plain ring is the activity pulse's, and a circle
    // with a contained cross is the market's.
    const float w = std::max(1.0f, r * 0.18f);
    dl->AddCircle(centre, r * 0.78f, colour, 0, w);
    dl->AddLine({ centre.x, centre.y - r }, { centre.x, centre.y + r }, colour, w);
}

void clock(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // A clock face: the rim and two hands from the centre, long to twelve, short to
    // three. Hands, not ticks, keep it clear of the soft-attack reticle.
    const float w = std::max(1.0f, r * 0.18f);
    dl->AddCircle(centre, r * 0.9f, colour, 0, w);
    dl->AddLine(centre, { centre.x, centre.y - r * 0.62f }, colour, w);
    dl->AddLine(centre, { centre.x + r * 0.45f, centre.y }, colour, w);
}

void diplomacy(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Two overlapping circle outlines — two parties meeting. The overlap is the
    // motif, so it never reads as the single market-centre circle.
    const float cr  = r * 0.62f;
    const float off = r * 0.38f;
    dl->AddCircle({ centre.x - off, centre.y }, cr, colour, 0, 1.5f);
    dl->AddCircle({ centre.x + off, centre.y }, cr, colour, 0, 1.5f);
}

void satellite(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // A filled body between two outlined panel wings on one boom, the whole
    // figure rotated -30 degrees. Points are laid out on the boom's axis (u) and
    // across it (v), then rotated into screen space.
    const float cs = 0.8660254f, sn = -0.5f; // cos/sin of -30 degrees
    const auto at = [&](float u, float v) {
        return ImVec2{centre.x + u * cs - v * sn, centre.y + u * sn + v * cs};
    };
    const float body = r * 0.26f;
    const float wing_in = r * 0.40f, wing_out = r * 1.0f, wing_h = r * 0.34f;
    dl->AddLine(at(-wing_in, 0.0f), at(wing_in, 0.0f), colour, 1.5f);
    dl->AddQuadFilled(at(-body, -body), at(body, -body), at(body, body), at(-body, body), colour);
    for (const float side : {-1.0f, 1.0f})
    {
        const ImVec2 a = at(side * wing_in, -wing_h), b = at(side * wing_out, -wing_h);
        const ImVec2 c = at(side * wing_out, wing_h), d = at(side * wing_in, wing_h);
        dl->AddQuad(a, b, c, d, colour, 1.5f);
        // One cell line across the wing, so it reads as a panel rather than a box.
        dl->AddLine(at(side * (wing_in + wing_out) * 0.5f, -wing_h), at(side * (wing_in + wing_out) * 0.5f, wing_h),
                    colour, 1.0f);
    }
}

void acquisition(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Two OUTLINED squares of different sizes with a short arrow running from
    // the small one into the large one: "a firm absorbed whole". The pair is
    // the silhouette — nothing else in the rail draws two boxes — and the
    // outline (not a fill) is what keeps it clear of `corporation`'s solid
    // seal at rail radius. The arrow gives the pair a direction: a buyout has
    // a buyer and a target, and a symmetric pair would read as a merger, which
    // this model does not have.
    // THE ARROW MUST END INSIDE THE LARGE SQUARE, not at its edge. The first
    // draft put the two boxes 0.08r apart and landed the head exactly on the
    // acquirer's outline; at rail radius the head was swallowed by that stroke
    // and the glyph read as two boxes touching — one blob, and close enough to
    // slot 1's solid seal to be the very collision BL-174 forbids. Caught by
    // looking at the capture, not by any check. The squares are pushed apart and
    // the head is driven THROUGH the acquirer's right edge, so "absorbed" is
    // carried by the picture rather than by the caption.
    const float big  = r * 0.58f;   // half-extent of the acquirer
    const float smal = r * 0.30f;   // half-extent of the target
    const ImVec2 bc{ centre.x - r * 0.45f, centre.y };
    const ImVec2 sc{ centre.x + r * 0.72f, centre.y };

    dl->AddRect({ bc.x - big,  bc.y - big  }, { bc.x + big,  bc.y + big  }, colour,
                0.0f, 0, 1.5f);
    dl->AddRect({ sc.x - smal, sc.y - smal }, { sc.x + smal, sc.y + smal }, colour,
                0.0f, 0, 1.5f);

    // Shaft: the target's left edge to a point INSIDE the acquirer, crossing its
    // outline on the way.
    const float x_from = sc.x - smal;
    const float x_to   = bc.x + big - r * 0.30f;
    dl->AddLine({ x_from, centre.y }, { x_to, centre.y }, colour, 1.5f);
    const float head = r * 0.26f;
    const ImVec2 arrow[3] = { { x_to,        centre.y },
                              { x_to + head, centre.y - head * 0.80f },
                              { x_to + head, centre.y + head * 0.80f } };
    dl->AddConvexPolyFilled(arrow, 3, colour);
}

void contract(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // A page with the top-right corner cut off for a dog-ear fold, plus a
    // short check mark near the bottom — "a signed document". The fold is
    // what keeps this distinct from `ledger` (a plain ruled box, no fold);
    // the rectangle baseline keeps it distinct from `history`'s hourglass.
    const float hw   = r * 0.62f;
    const float hh   = r * 0.85f;
    const float fold = r * 0.34f;
    const ImVec2 tl{ centre.x - hw, centre.y - hh };
    const ImVec2 tr{ centre.x + hw, centre.y - hh };
    const ImVec2 br{ centre.x + hw, centre.y + hh };
    const ImVec2 bl{ centre.x - hw, centre.y + hh };
    const ImVec2 pts[5] = {
        tl,
        { tr.x - fold, tr.y },
        { tr.x, tr.y + fold },
        br,
        bl,
    };
    dl->AddPolyline(pts, 5, colour, ImDrawFlags_Closed, 1.5f);
    // Check mark: a short down-stroke then a longer up-stroke, "accepted".
    dl->AddLine({ centre.x - hw * 0.45f, centre.y + hh * 0.30f },
               { centre.x - hw * 0.05f, centre.y + hh * 0.62f }, colour, 1.5f);
    dl->AddLine({ centre.x - hw * 0.05f, centre.y + hh * 0.62f },
               { centre.x + hw * 0.55f, centre.y - hh * 0.05f }, colour, 1.5f);
}

void unit_marker(ImDrawList* dl, ImVec2 centre, float r, ImU32 fill, bool committed)
{
    // Humanoid silhouette: filled circle head over a filled triangle body,
    // the same two-primitive shape as glyph_soldier (selection_panel.cpp) so
    // the canvas marker and the unit card's placeholder read as one
    // vocabulary. Owner-tinted like every other entity marker's fill, with
    // the standard dark outline stroke for contrast on any terrain.
    const ImVec2 head{ centre.x, centre.y - r * 0.42f };
    const float  head_r = r * 0.30f;
    dl->AddCircleFilled(head, head_r, fill, 14);
    dl->AddCircle(head, head_r, outline, 14, 1.0f);

    const ImVec2 top{ centre.x, centre.y - r * 0.05f };
    const ImVec2 bl { centre.x - r * 0.55f, centre.y + r * 0.80f };
    const ImVec2 br { centre.x + r * 0.55f, centre.y + r * 0.80f };
    dl->AddTriangleFilled(top, bl, br, fill);
    dl->AddTriangle(top, bl, br, outline, 1.0f);

    // BL-575 stub: nothing sets `committed` true yet — BL-573 (wave 4 of the
    // same batch) adds the real per-unit contract flag this reads. Amber ring
    // is a local convention (no palette entry exists for "under contract"
    // yet); revisit if/when BL-573/BL-576 settle a shared contract colour.
    if (committed)
    {
        constexpr ImU32 kCommittedRing = IM_COL32(255, 195, 60, 230);
        dl->AddCircle(centre, r * 1.20f, kCommittedRing, 20, 2.0f);
    }
}

void aircraft(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    aircraft(dl, centre, r, colour, true);
}

void helmet(ImDrawList* dl, ImVec2 c, float r, ImU32 colour)
{
    // The dome: the upper half of an ellipse taller than a circle's (ImGui angles run
    // clockwise from +x, so pi .. 2 pi passes the top), filled, its flat edge the brim
    // line. A round dome over a wide brim read as a saucer.
    constexpr float k_pi = 3.14159265358979f;
    const ImVec2 base{c.x, c.y + r * 0.22f};
    for (int i = 0; i <= 16; ++i)
    {
        const float a = k_pi + k_pi * static_cast<float>(i) / 16.0f;
        dl->PathLineTo({base.x + std::cos(a) * r * 0.62f, base.y + std::sin(a) * r * 0.78f});
    }
    dl->PathFillConvex(colour);
    // The brim, a little wider than the dome.
    dl->AddRectFilled({c.x - r * 0.86f, base.y - r * 0.02f}, {c.x + r * 0.86f, base.y + r * 0.16f},
                      colour, r * 0.06f);
    // The chin strap: a thin open curve hanging from the brim, inside the dome's width.
    const float t = std::max(1.0f, r * 0.12f);
    dl->PathArcTo({c.x, base.y + r * 0.16f}, r * 0.32f, 0.0f, k_pi, 10);
    dl->PathStroke(colour, 0, t);
}

void anchor(ImDrawList* dl, ImVec2 c, float r, ImU32 colour)
{
    // BL-1472: ring, shank, stock, then the arms - an arc through the shank's foot
    // (ImGui angles run clockwise from +x, so 0.15 pi .. 0.85 pi passes the bottom).
    const float t = std::max(1.2f, r * 0.16f);
    dl->AddCircle({c.x, c.y - r * 0.72f}, r * 0.20f, colour, 12, t);
    dl->AddLine({c.x, c.y - r * 0.52f}, {c.x, c.y + r * 0.86f}, colour, t);
    dl->AddLine({c.x - r * 0.42f, c.y - r * 0.28f}, {c.x + r * 0.42f, c.y - r * 0.28f}, colour, t);
    constexpr float k_pi = 3.14159265358979f;
    const ImVec2 hub{c.x, c.y + r * 0.16f};
    const float  ar = r * 0.70f;
    dl->PathArcTo(hub, ar, k_pi * 0.12f, k_pi * 0.88f, 14);
    dl->PathStroke(colour, 0, t);
    // The flukes: a short barb at each arm's tip, pointing up and out.
    for (const float a : {k_pi * 0.12f, k_pi * 0.88f})
    {
        const ImVec2 tip{hub.x + std::cos(a) * ar, hub.y + std::sin(a) * ar};
        const float  side = std::cos(a) > 0.0f ? 1.0f : -1.0f;
        dl->AddLine(tip, {tip.x + side * r * 0.10f, tip.y - r * 0.28f}, colour, t);
    }
}

void ship(ImDrawList* dl, ImVec2 c, float r, ship_class cls, ImU32 colour)
{
    const auto at = [&](float x, float y) { return ImVec2{c.x + x * r, c.y + y * r}; };
    const auto hull = [&](float top, float bottom, float stern, float keel) {
        const ImVec2 q[4] = {at(-stern, top), at(1.0f, top), at(keel, bottom), at(-stern + 0.12f, bottom)};
        dl->AddConvexPolyFilled(q, 4, colour);
    };
    const auto box = [&](float x0, float y0, float x1, float y1) {
        dl->AddRectFilled(at(x0, y0), at(x1, y1), colour);
    };
    const float t = std::max(1.0f, r * 0.10f);
    switch (cls)
    {
        case ship_class::submarine:
            dl->AddRectFilled(at(-1.0f, 0.02f), at(1.0f, 0.40f), colour, r * 0.18f);
            box(-0.22f, -0.30f, 0.12f, 0.06f);
            dl->AddLine(at(-0.05f, -0.30f), at(-0.05f, -0.56f), colour, t);
            break;
        case ship_class::destroyer:
            hull(0.06f, 0.42f, 0.95f, 0.68f);
            box(-0.26f, -0.20f, 0.22f, 0.08f);
            dl->AddLine(at(-0.02f, -0.20f), at(-0.02f, -0.62f), colour, t);
            break;
        case ship_class::capital:
            hull(0.00f, 0.50f, 1.00f, 0.76f);
            box(-0.48f, -0.28f, 0.34f, 0.02f);
            box(-0.20f, -0.60f, 0.10f, -0.26f);
            dl->AddLine(at(0.34f, -0.14f), at(0.78f, -0.14f), colour, t);
            dl->AddLine(at(-0.48f, -0.14f), at(-0.84f, -0.14f), colour, t);
            break;
        case ship_class::transport:
        default:
            hull(0.14f, 0.50f, 1.00f, 0.80f);
            box(-0.54f, -0.36f, 0.42f, 0.16f);
            box(-0.88f, -0.24f, -0.62f, 0.16f);
            break;
    }
}

void ship_marker(ImDrawList* dl, ImVec2 centre, float r, ship_class cls, ImU32 fill, int count, bool hovered)
{
    const ImVec2 q[4] = {{centre.x, centre.y - r}, {centre.x + r, centre.y}, {centre.x, centre.y + r}, {centre.x - r, centre.y}};
    dl->AddConvexPolyFilled(q, 4, IM_COL32(18, 20, 26, 235));
    dl->AddPolyline(q, 4, fill, ImDrawFlags_Closed, std::max(1.0f, r * 0.10f));
    ship(dl, centre, r * 0.62f, cls, fill);
    if (count > 1 && r >= 6.0f)
    {
        char buf[8];
        std::snprintf(buf, sizeof buf, "%d", count);
        ImFont*      font = ImGui::GetFont();
        const float  size = std::max(8.0f, std::min(ImGui::GetFontSize(), r * 0.95f));
        const ImVec2 ts   = font->CalcTextSizeA(size, FLT_MAX, 0.0f, buf);
        const ImVec2 at{ centre.x + r * 0.40f, centre.y + r * 0.40f };
        dl->AddRectFilled({ at.x - 1.0f, at.y }, { at.x + ts.x + 1.0f, at.y + ts.y }, IM_COL32(18, 20, 26, 235));
        dl->AddText(font, size, at, IM_COL32(235, 235, 240, 255), buf); // fit-exempt: on-canvas badge, sized to its own text
    }
    if (hovered)
    {
        const float o = r + std::max(1.5f, r * 0.18f);
        const ImVec2 h[4] = {{centre.x, centre.y - o}, {centre.x + o, centre.y}, {centre.x, centre.y + o}, {centre.x - o, centre.y}};
        dl->AddPolyline(h, 4, palette::hover, ImDrawFlags_Closed, 2.0f);
    }
}

void closed_port_mark(ImDrawList* dl, ImVec2 c, float r)
{
    const ImU32 red = IM_COL32(232, 84, 72, 245);
    const float t   = std::max(1.5f, r * 0.24f);
    dl->AddCircleFilled(c, r, IM_COL32(18, 20, 26, 235));
    dl->AddCircle(c, r, red, 0, t);
    dl->AddLine({c.x - r * 0.68f, c.y - r * 0.68f}, {c.x + r * 0.68f, c.y + r * 0.68f}, red, t);
}

void interception_mark(ImDrawList* dl, ImVec2 c, float r, ImU32 colour)
{
    const float t = std::max(1.5f, r * 0.20f);
    dl->AddCircleFilled(c, r, IM_COL32(18, 20, 26, 200));
    dl->AddCircle(c, r, colour, 0, t);
    dl->AddLine({c.x - r * 0.5f, c.y - r * 0.5f}, {c.x + r * 0.5f, c.y + r * 0.5f}, colour, t);
    dl->AddLine({c.x - r * 0.5f, c.y + r * 0.5f}, {c.x + r * 0.5f, c.y - r * 0.5f}, colour, t);
}

void wing_marker(ImDrawList* dl, ImVec2 centre, float r, ImU32 fill, int count, bool hovered)
{
    // A round dark plate — the land counter is square, so a wing never reads as a
    // unit standing on the tile — with the aircraft in the owner's colour on it.
    dl->AddCircleFilled(centre, r, IM_COL32(18, 20, 26, 235));
    dl->AddCircle(centre, r, fill, 0, std::max(1.0f, r * 0.12f));
    aircraft(dl, centre, r * 0.72f, fill, false);
    if (count > 1 && r >= 6.0f)
    {
        char buf[8];
        std::snprintf(buf, sizeof buf, "%d", count);
        ImFont*      font = ImGui::GetFont();
        const float  size = std::max(8.0f, std::min(ImGui::GetFontSize(), r * 1.1f));
        const ImVec2 ts   = font->CalcTextSizeA(size, FLT_MAX, 0.0f, buf);
        const ImVec2 at{ centre.x + r * 0.55f, centre.y + r * 0.35f };
        dl->AddRectFilled({ at.x - 1.0f, at.y }, { at.x + ts.x + 1.0f, at.y + ts.y },
                          IM_COL32(18, 20, 26, 235));
        dl->AddText(font, size, at, IM_COL32(235, 235, 240, 255), buf); // fit-exempt: on-canvas badge, sized to its own text
    }
    if (hovered)
        dl->AddCircle(centre, r + std::max(1.5f, r * 0.15f), palette::hover, 0, 2.0f);
}

void unit_counter(ImDrawList* dl, ImVec2 centre, float r, ImU32 fill, int count,
                  float hp, float readiness, bool show_bars, bool hovered)
{
    // A counter, not a figure (MILITARY.md § Land — on the canvas): a dark plate
    // with the owner's colour as a band down its left edge, the count in the
    // middle, and two VERTICAL condition bars at its right edge, each filling
    // bottom-up (Ben, 2026-10-27). Dark plate rather than an owner-filled one so
    // the count and the bars read on every identity colour.
    const float hw = r * 1.10f, hh = r * 0.75f;
    const ImVec2 tl{ centre.x - hw, centre.y - hh };
    const ImVec2 br{ centre.x + hw, centre.y + hh };
    const float  rounding = 0.0f; // square corners (Ben, 2026-10-27)
    dl->AddRectFilled(tl, br, IM_COL32(18, 20, 26, 235), rounding);

    // Ben, 2026-10-27: half the first cut's 0.22 — with a 3 px floor, because at the
    // counter's 9 px minimum 11% is 2 px and the 1 px outline would leave a hairline.
    const float band_w = std::max(3.0f, hw * 2.0f * 0.11f);
    dl->AddRectFilled(tl, { tl.x + band_w, br.y }, fill);

    // The bars: HP then readiness, left to right against the right edge, each a
    // dim track and a share filled from the bottom.
    const float pad    = std::max(1.0f, r * 0.12f);
    const float bar_w  = std::max(3.0f, r * 0.26f);
    const float gap    = std::max(1.0f, r * 0.08f);
    const float bar_t  = tl.y + pad;
    const float bar_b  = br.y - pad;
    const float ready_r = br.x - pad;
    const float ready_l = ready_r - bar_w;
    const float hp_r    = ready_l - gap;
    const float hp_l    = hp_r - bar_w;
    if (show_bars)
    {
        auto bar = [&](float l, float rr, float share, ImU32 col) {
            dl->AddRectFilled({ l, bar_t }, { rr, bar_b }, IM_COL32(60, 64, 74, 255));
            const float s = std::clamp(share, 0.0f, 1.0f);
            if (s > 0.0f)
                dl->AddRectFilled({ l, bar_b - (bar_b - bar_t) * s }, { rr, bar_b }, col);
        };
        bar(hp_l, hp_r, hp, palette::unit_hp);
        bar(ready_l, ready_r, readiness, palette::unit_readiness);
    }

    // The count, in what is left between the band and the bars — only where it
    // can be read.
    const float text_l = tl.x + band_w;
    const float text_r = show_bars ? hp_l - gap : br.x;
    const float text_w = text_r - text_l;
    const float text_h = br.y - tl.y;
    if (text_h >= 9.0f && text_w >= 5.0f && count > 0)
    {
        char buf[8];
        std::snprintf(buf, sizeof buf, "%d", count);
        ImFont* font = ImGui::GetFont();
        float   size = std::min(ImGui::GetFontSize(), text_h * 0.85f);
        ImVec2  ts   = font->CalcTextSizeA(size, FLT_MAX, 0.0f, buf);
        if (ts.x > text_w * 0.95f) // a wide count shrinks to its slot
        {
            size *= text_w * 0.95f / ts.x;
            ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, buf);
        }
        if (size >= 6.0f)
        {
            const ImVec2 at{ (text_l + text_r) * 0.5f - ts.x * 0.5f, centre.y - ts.y * 0.5f };
            dl->AddText(font, size, at, IM_COL32(235, 235, 240, 255), buf); // fit-exempt: on-canvas counter, sized to its own plate
        }
    }

    dl->AddRect(tl, br, outline, rounding, 0, 1.0f);

    // Hover: the shared hover colour, ringed just outside the plate so it reads
    // against both the plate and the ground.
    if (hovered)
    {
        const float o = std::max(1.5f, r * 0.12f);
        dl->AddRect({ tl.x - o, tl.y - o }, { br.x + o, br.y + o }, palette::hover,
                    0.0f, 0, 2.0f); // square, as the plate
    }
}

void settlement(ImDrawList* dl, ImVec2 centre, float r, int tier, ImU32 colour)
{
    // A small skyline: `bars` towers sitting on a baseline, the middle tallest, the
    // count rising with tier so an outpost reads as a lone tower and a metropolis as
    // a dense cluster. Tier drives complexity; colour stays civic-neutral.
    const int bars = std::max(1, std::min(tier, 5));
    const float baseline = centre.y + r * 0.85f;
    const float bw       = (2.0f * r) / (bars * 1.55f);   // tower width incl. a gap allowance
    const float gap      = bw * 0.55f;
    const float span     = bars * bw + (bars - 1) * gap;
    float x = centre.x - span * 0.5f;
    const float mid = (bars - 1) * 0.5f;
    for (int i = 0; i < bars; ++i)
    {
        // Height peaks at the middle tower and tapers to the edges.
        const float t = 1.0f - (mid > 0.0f ? std::abs(i - mid) / (mid + 0.6f) : 0.0f);
        const float h = r * (0.7f + 1.05f * t);
        const ImVec2 a{ x, baseline - h };
        const ImVec2 b{ x + bw, baseline };
        dl->AddRectFilled(a, b, colour);
        dl->AddRect(a, b, outline, 0.0f, 0, 1.0f);
        x += bw + gap;
    }
}

void settlement_razed(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // The skyline's silhouette with the life taken out: two hollow tower shells
    // of unequal height, outline only, on a faint rubble baseline. Dimmed here
    // rather than by the caller so every razed mark reads identically.
    const float baseline = centre.y + r * 0.85f;
    const ImU32 dim = (colour & 0x00FFFFFFu) | 0x96000000u;
    const float bw  = r * 0.55f;
    const ImVec2 a1{ centre.x - bw * 1.15f, baseline - r * 1.30f };
    const ImVec2 b1{ centre.x - bw * 0.15f, baseline };
    const ImVec2 a2{ centre.x + bw * 0.25f, baseline - r * 0.70f };
    const ImVec2 b2{ centre.x + bw * 1.15f, baseline };
    dl->AddRect(a1, b1, dim, 0.0f, 0, 1.0f);
    dl->AddRect(a2, b2, dim, 0.0f, 0, 1.0f);
    dl->AddLine({ centre.x - bw * 1.35f, baseline },
                { centre.x + bw * 1.35f, baseline }, dim, 1.0f);
}

void hq(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Eight-point star = a diamond (N/E/S/W points) overlaid with an axis-aligned
    // square (the NE/SE/SW/NW points), ringed. Reads as a "seat of power" distinct
    // from the building/market/settlement glyphs.
    const ImVec2 d[4] = {
        { centre.x, centre.y - r }, { centre.x + r, centre.y },
        { centre.x, centre.y + r }, { centre.x - r, centre.y },
    };
    dl->AddConvexPolyFilled(d, 4, colour);
    const float s = r * 0.62f;
    const ImVec2 sq[4] = {
        { centre.x - s, centre.y - s }, { centre.x + s, centre.y - s },
        { centre.x + s, centre.y + s }, { centre.x - s, centre.y + s },
    };
    dl->AddConvexPolyFilled(sq, 4, colour);
    dl->AddCircle(centre, r * 1.35f, colour, 0, 1.6f);
    // Dark centre dot so the star reads against a same-colour ownership fill.
    dl->AddCircleFilled(centre, std::max(1.0f, r * 0.18f), outline, 8);
}

void capital(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Five points, point up; the inner vertices at 0.45 r. A star is concave, so it
    // fills as its convex inner pentagon plus one triangle per point - AA-fringed
    // pieces whose seams lie inside the shape - then one closed outline over the ten
    // vertices, which is what carries it on any ground (the outline rule).
    constexpr float k_two_pi = 6.2831853f;
    const float ri = r * 0.45f;
    ImVec2 outer[5], inner[5], ring[10];
    for (int k = 0; k < 5; ++k)
    {
        const float ao = -k_two_pi * 0.25f + k_two_pi * static_cast<float>(k) / 5.0f;
        const float ai = ao + k_two_pi / 10.0f;
        outer[k] = { centre.x + r * std::cos(ao),  centre.y + r * std::sin(ao) };
        inner[k] = { centre.x + ri * std::cos(ai), centre.y + ri * std::sin(ai) };
        ring[2 * k]     = outer[k];
        ring[2 * k + 1] = inner[k];
    }
    dl->AddConvexPolyFilled(inner, 5, colour);
    for (int k = 0; k < 5; ++k)
        dl->AddTriangleFilled(inner[(k + 4) % 5], outer[k], inner[k], colour);
    dl->AddPolyline(ring, 10, outline, ImDrawFlags_Closed, std::max(1.0f, r * 0.12f));
}

void pin(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // A pushpin leaning right: the head up and to the right, the needle's point down
    // and to the left. The head is a filled circle; a short collar bar sits under it,
    // square to the needle; the needle is one stroke from the collar to the point.
    const ImVec2 dir   = { -0.7071f, 0.7071f };                  // head -> point
    const ImVec2 perp  = { 0.7071f, 0.7071f };                   // square to the needle
    const ImVec2 head  = { centre.x + r * 0.32f, centre.y - r * 0.32f };
    const float  hr    = r * 0.42f;
    const ImVec2 neck  = { head.x + dir.x * hr * 1.35f, head.y + dir.y * hr * 1.35f };
    const ImVec2 point = { centre.x - r * 0.95f, centre.y + r * 0.95f };
    const float  w     = std::max(1.0f, r * 0.14f);
    dl->AddLine(neck, point, colour, w);
    dl->AddLine({ neck.x - perp.x * hr * 0.9f, neck.y - perp.y * hr * 0.9f },
                { neck.x + perp.x * hr * 0.9f, neck.y + perp.y * hr * 0.9f }, colour,
                std::max(1.0f, r * 0.2f));
    dl->AddCircleFilled(head, hr, colour, 16);
}

void corp_emblem(ImDrawList* dl, ImVec2 centre, float r, int shape, ImU32 fill)
{
    // Simple, legible geometric primitives so the emblem reads at portrait size on
    // the identity card, at header size in the Selection panel, and shrunk to a
    // small on-canvas identity tag. Shape is chosen deterministically upstream by
    // palette::corp_emblem_shape; here we just wrap the index into range.
    const ImVec2 c = centre;
    switch (((shape % palette::corp_emblem_shape_count) + palette::corp_emblem_shape_count)
            % palette::corp_emblem_shape_count)
    {
        case 0: // circle
            dl->AddCircleFilled(c, r, fill, 24);
            break;
        case 1: // square
            dl->AddRectFilled({ c.x - r * 0.85f, c.y - r * 0.85f },
                              { c.x + r * 0.85f, c.y + r * 0.85f }, fill);
            break;
        case 2: // upward triangle
            dl->AddTriangleFilled({ c.x, c.y - r },
                                  { c.x + r * 0.92f, c.y + r * 0.7f },
                                  { c.x - r * 0.92f, c.y + r * 0.7f }, fill);
            break;
        case 3: // diamond
            dl->AddQuadFilled({ c.x, c.y - r }, { c.x + r, c.y },
                              { c.x, c.y + r }, { c.x - r, c.y }, fill);
            break;
        case 4: // hexagon
            dl->AddNgonFilled(c, r, fill, 6);
            break;
        default: // 5 — pentagon
            dl->AddNgonFilled(c, r, fill, 5);
            break;
    }
}

void unknown(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Question-mark hook: an arc across the top, opening at the lower-left.
    const ImVec2 hook_centre{ centre.x, centre.y - r * 0.25f };
    dl->PathArcTo(hook_centre, r * 0.45f, -2.7f, 0.9f, 16);
    dl->PathStroke(colour, 0, 1.6f);
    // Short stem from the hook down toward the centre.
    dl->AddLine({ centre.x, centre.y + r * 0.05f }, { centre.x, centre.y + r * 0.30f }, colour, 1.6f);
    // Dot below.
    dl->AddCircleFilled({ centre.x, centre.y + r * 0.62f }, std::max(1.0f, r * 0.10f), colour, 8);
}

void activity(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Concentric "pulse": a filled core ringed by a signal ring — reads as a live
    // commercial beacon, distinct from the survey magnifier and the unknown hook.
    dl->AddCircleFilled(centre, std::max(1.0f, r * 0.40f), colour, 12);
    dl->AddCircle(centre, r * 0.85f, colour, 12, 1.4f);
}

void survey_badge(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Magnifying glass: a lens circle with a diagonal handle (a "scan" connotation).
    const float    lr   = r * 0.55f;
    const ImVec2   lens{ centre.x - r * 0.18f, centre.y - r * 0.18f };
    dl->AddCircle(lens, lr, colour, 0, 1.6f);
    const ImVec2 h0{ lens.x + lr * 0.7f, lens.y + lr * 0.7f };
    const ImVec2 h1{ centre.x + r * 0.7f, centre.y + r * 0.7f };
    dl->AddLine(h0, h1, colour, 2.0f);
}

void value_mark(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // A simple filled dot with a thin dark outline for contrast on any terrain —
    // deliberately plain so the red→green colour itself carries the reading,
    // rather than a shape (BL-135, Workforce + Opportunity lenses).
    dl->AddCircleFilled(centre, r, colour, 16);
    dl->AddCircle(centre, r, IM_COL32(20, 20, 24, 200), 16, 1.2f);
}

void rail_line(ImDrawList* dl, ImVec2 centre, float r, ImU32 colour)
{
    // Two rails along the lower-left -> upper-right diagonal, sleepers across
    // them: the line itself, never the station's hub node (BL-1255).
    const float dx = 0.7071f, dy = -0.7071f;     // along the line
    const float nx = 0.7071f, ny = 0.7071f;      // across the line
    const float half = r * 0.9f, gauge = r * 0.28f;
    const float st = std::max(1.0f, r * 0.10f);
    for (int i = -3; i <= 3; ++i)
    {
        const float t = static_cast<float>(i) * half / 3.5f;
        const ImVec2 c = {centre.x + dx * t, centre.y + dy * t};
        dl->AddLine({c.x - nx * gauge * 1.6f, c.y - ny * gauge * 1.6f},
                    {c.x + nx * gauge * 1.6f, c.y + ny * gauge * 1.6f}, colour, st);
    }
    for (int s = -1; s <= 1; s += 2)
    {
        const float ox = nx * gauge * static_cast<float>(s), oy = ny * gauge * static_cast<float>(s);
        dl->AddLine({centre.x - dx * half + ox, centre.y - dy * half + oy},
                    {centre.x + dx * half + ox, centre.y + dy * half + oy}, colour, st * 1.6f);
    }
}

// BL-1454: the stat glyphs (icons.hpp `stat_glyph`). Line glyphs, one stroke width
// scaled from r so they hold at a cell's 6-8 px radius and at a tooltip's larger one.
void stat(ImDrawList* dl, ImVec2 c, float r, stat_glyph which, ImU32 col)
{
    const float t = std::max(1.2f, r * 0.17f);
    auto P = [&](float x, float y) { return ImVec2{c.x + x * r, c.y + y * r}; };
    switch (which)
    {
        case stat_glyph::hp:
        {
            // An outlined Greek cross: twelve corners, arms a third of the box wide.
            const float a = 0.32f, b = 0.90f;
            const ImVec2 v[12] = {P(-a, -b), P(a, -b), P(a, -a), P(b, -a), P(b, a), P(a, a),
                                  P(a, b),   P(-a, b), P(-a, a), P(-b, a), P(-b, -a), P(-a, -a)};
            dl->AddPolyline(v, 12, col, ImDrawFlags_Closed, t);
            break;
        }
        case stat_glyph::readiness:
        {
            // A gauge: the upper half-dial, a baseline, and the needle near full.
            const ImVec2 o = P(0.0f, 0.45f);
            dl->PathArcTo(o, r * 0.90f, 3.14159f, 6.28318f, 16);
            dl->PathStroke(col, ImDrawFlags_None, t);
            dl->AddLine(P(-0.90f, 0.45f), P(0.90f, 0.45f), col, t);
            dl->AddLine(o, P(0.45f, -0.25f), col, t);
            dl->AddCircleFilled(o, std::max(1.0f, r * 0.14f), col);
            break;
        }
        case stat_glyph::morale:
        {
            // An outlined heart: two lobes meeting at a point below.
            dl->PathLineTo(P(0.0f, 0.85f));
            dl->PathBezierCubicCurveTo(P(-0.55f, 0.40f), P(-1.05f, -0.10f), P(-0.62f, -0.62f));
            dl->PathBezierCubicCurveTo(P(-0.32f, -0.95f), P(-0.02f, -0.70f), P(0.0f, -0.38f));
            dl->PathBezierCubicCurveTo(P(0.02f, -0.70f), P(0.32f, -0.95f), P(0.62f, -0.62f));
            dl->PathBezierCubicCurveTo(P(1.05f, -0.10f), P(0.55f, 0.40f), P(0.0f, 0.85f));
            dl->PathStroke(col, ImDrawFlags_None, t);
            break;
        }
        case stat_glyph::food:
        {
            // A wheat ear: a stem, three pairs of grains angled up, a tip grain.
            dl->AddLine(P(0.0f, 0.95f), P(0.0f, -0.55f), col, t);
            for (int i = 0; i < 3; ++i)
            {
                const float y = 0.35f - static_cast<float>(i) * 0.38f;
                dl->AddLine(P(0.0f, y), P(-0.48f, y - 0.30f), col, t);
                dl->AddLine(P(0.0f, y), P(0.48f, y - 0.30f), col, t);
            }
            dl->AddLine(P(0.0f, -0.55f), P(0.0f, -0.95f), col, t * 1.4f);
            break;
        }
        case stat_glyph::ammunition:
        {
            // Two shells: a case under a pointed ogive, side by side, each banded.
            for (int s = -1; s <= 1; s += 2)
            {
                const float x = 0.40f * static_cast<float>(s), hw = 0.24f;
                const ImVec2 v[5] = {P(x - hw, 0.90f), P(x - hw, -0.25f), P(x, -0.90f),
                                     P(x + hw, -0.25f), P(x + hw, 0.90f)};
                dl->AddPolyline(v, 5, col, ImDrawFlags_Closed, t);
                dl->AddLine(P(x - hw, 0.55f), P(x + hw, 0.55f), col, t);
            }
            break;
        }
        case stat_glyph::equipment:
        {
            // A helmet: a dome over a brim that runs past it either side, a chin strap.
            dl->PathArcTo(P(0.0f, 0.25f), r * 0.68f, 3.14159f, 6.28318f, 16);
            dl->PathStroke(col, ImDrawFlags_None, t);
            dl->AddLine(P(-0.95f, 0.25f), P(0.95f, 0.25f), col, t);
            dl->AddLine(P(-0.40f, 0.25f), P(-0.40f, 0.65f), col, t);
            dl->AddLine(P(0.40f, 0.25f), P(0.40f, 0.65f), col, t);
            dl->AddLine(P(-0.40f, 0.65f), P(0.40f, 0.65f), col, t);
            break;
        }
        case stat_glyph::soft_attack:
        {
            dl->AddCircle(c, r * 0.62f, col, 20, t);
            dl->AddLine(P(0.0f, -0.98f), P(0.0f, -0.32f), col, t);
            dl->AddLine(P(0.0f, 0.32f),  P(0.0f, 0.98f),  col, t);
            dl->AddLine(P(-0.98f, 0.0f), P(-0.32f, 0.0f), col, t);
            dl->AddLine(P(0.32f, 0.0f),  P(0.98f, 0.0f),  col, t);
            break;
        }
        case stat_glyph::hard_attack:
        {
            // An arrow from the left striking a thick plate at the right.
            dl->AddLine(P(0.62f, -0.90f), P(0.62f, 0.90f), col, t * 2.2f);
            dl->AddLine(P(-0.95f, 0.0f), P(0.35f, 0.0f), col, t);
            dl->AddLine(P(0.35f, 0.0f), P(0.0f, -0.35f), col, t);
            dl->AddLine(P(0.35f, 0.0f), P(0.0f, 0.35f), col, t);
            break;
        }
        case stat_glyph::defence:
        {
            const ImVec2 v[6] = {P(0.0f, -0.92f), P(0.80f, -0.62f), P(0.72f, 0.15f),
                                 P(0.0f, 0.95f),  P(-0.72f, 0.15f), P(-0.80f, -0.62f)};
            dl->AddPolyline(v, 6, col, ImDrawFlags_Closed, t);
            break;
        }
        case stat_glyph::breakthrough:
        {
            // A wall in two pieces with a gap, an arrow running through the gap.
            dl->AddLine(P(0.15f, -0.95f), P(0.15f, -0.32f), col, t * 2.0f);
            dl->AddLine(P(0.15f, 0.32f),  P(0.15f, 0.95f),  col, t * 2.0f);
            dl->AddLine(P(-0.95f, 0.0f), P(0.92f, 0.0f), col, t);
            dl->AddLine(P(0.92f, 0.0f), P(0.58f, -0.32f), col, t);
            dl->AddLine(P(0.92f, 0.0f), P(0.58f, 0.32f), col, t);
            break;
        }
        case stat_glyph::hardness:
        {
            // A hexagonal plate, an inner plate filled.
            ImVec2 o[6], in[6];
            for (int i = 0; i < 6; ++i)
            {
                const float a = 0.5236f + static_cast<float>(i) * 1.0472f;
                o[i]  = P(0.92f * std::cos(a), 0.92f * std::sin(a));
                in[i] = P(0.42f * std::cos(a), 0.42f * std::sin(a));
            }
            dl->AddPolyline(o, 6, col, ImDrawFlags_Closed, t);
            dl->AddConvexPolyFilled(in, 6, col);
            break;
        }
        case stat_glyph::recon:
        case stat_glyph::stealth:
        {
            // An eye: two arcs meeting at the corners, a filled pupil; stealth strikes it.
            dl->PathLineTo(P(-0.95f, 0.0f));
            dl->PathBezierQuadraticCurveTo(P(0.0f, -0.95f), P(0.95f, 0.0f));
            dl->PathBezierQuadraticCurveTo(P(0.0f, 0.95f), P(-0.95f, 0.0f));
            dl->PathStroke(col, ImDrawFlags_None, t);
            dl->AddCircleFilled(c, r * 0.24f, col);
            if (which == stat_glyph::stealth)
                dl->AddLine(P(-0.80f, 0.80f), P(0.80f, -0.80f), col, t * 1.3f);
            break;
        }
        case stat_glyph::speed:
        {
            for (int k = 0; k < 2; ++k)
            {
                const float x = -0.55f + static_cast<float>(k) * 0.70f;
                dl->AddLine(P(x, -0.75f), P(x + 0.45f, 0.0f), col, t);
                dl->AddLine(P(x + 0.45f, 0.0f), P(x, 0.75f), col, t);
            }
            break;
        }
        case stat_glyph::air_attack:
        {
            dl->AddCircle(c, r * 0.90f, col, 20, t);
            dl->AddLine(P(-0.48f, 0.30f), P(0.0f, -0.40f), col, t);
            dl->AddLine(P(0.0f, -0.40f), P(0.48f, 0.30f), col, t);
            break;
        }
        case stat_glyph::strategic:
        {
            // A bomb, nose down, finned, over a ground line.
            dl->AddEllipse(P(0.0f, -0.05f), {r * 0.30f, r * 0.50f}, col, 0.0f, 16, t);
            dl->AddLine(P(0.0f, -0.55f), P(-0.30f, -0.92f), col, t);
            dl->AddLine(P(0.0f, -0.55f), P(0.30f, -0.92f), col, t);
            dl->AddLine(P(-0.30f, -0.92f), P(0.30f, -0.92f), col, t);
            dl->AddLine(P(-0.95f, 0.85f), P(0.95f, 0.85f), col, t);
            break;
        }
        case stat_glyph::range:
        {
            // A point at the lower left, three quarter-rings out from it.
            const ImVec2 o = P(-0.80f, 0.80f);
            dl->AddCircleFilled(o, std::max(1.0f, r * 0.16f), col);
            for (int k = 1; k <= 3; ++k)
            {
                dl->PathArcTo(o, r * 0.55f * static_cast<float>(k), -1.5708f, 0.0f, 10);
                dl->PathStroke(col, ImDrawFlags_None, t);
            }
            break;
        }
        case stat_glyph::supply:
            supply(dl, c, r * 0.85f, col);
            break;
        case stat_glyph::capacity:
        {
            const float t = std::max(1.0f, r * 0.14f);
            dl->AddLine({c.x - r, c.y + r * 0.62f}, {c.x + r, c.y + r * 0.62f}, col, t);
            dl->AddRect({c.x - r * 0.82f, c.y - r * 0.30f}, {c.x - r * 0.08f, c.y + r * 0.46f}, col, 0.0f, 0, t);
            dl->AddRect({c.x + r * 0.08f, c.y - r * 0.30f}, {c.x + r * 0.82f, c.y + r * 0.46f}, col, 0.0f, 0, t);
            break;
        }
        case stat_glyph::fuel:
        {
            // BL-1679: a jerrycan - a can with its upper left shoulder cut away, a spout
            // rising from the cut, and the pressed cross on its face.
            const ImVec2 v[5] = {P(-0.70f, 0.95f), P(-0.70f, -0.35f), P(-0.25f, -0.80f),
                                 P(0.70f, -0.80f), P(0.70f, 0.95f)};
            dl->AddPolyline(v, 5, col, ImDrawFlags_Closed, t);
            dl->AddLine(P(-0.48f, -0.58f), P(-0.85f, -0.95f), col, t * 1.4f);
            dl->AddLine(P(-0.35f, -0.10f), P(0.40f, 0.65f), col, t);
            dl->AddLine(P(0.40f, -0.10f), P(-0.35f, 0.65f), col, t);
            break;
        }
    }
}

// ---------------------------------------------------------------------------
// BL-1590: near-space markers (CIRCUMPLANETARY.md § Orbital nodes and what sits
// at them). Constant pixel size at any zoom; the caller passes r.
// ---------------------------------------------------------------------------

namespace {

ImU32 half_alpha(ImU32 c)
{
    const ImU32 a = (c >> IM_COL32_A_SHIFT) & 0xFFu;
    return (c & ~IM_COL32_A_MASK) | ((a / 2u) << IM_COL32_A_SHIFT);
}

} // namespace

void satellite_role(ImDrawList* dl, ImVec2 c, float r, space_satellite_role role, ImU32 colour)
{
    const float th = std::max(1.0f, r * 0.22f);
    switch (role)
    {
        case space_satellite_role::comms:
        {
            // A feed dot low-left, two signal arcs opening up-right from it.
            const ImVec2 o{ c.x - r * 0.55f, c.y + r * 0.55f };
            dl->AddCircleFilled(o, std::max(1.0f, r * 0.25f), colour, 8);
            constexpr float a0 = -1.5707963f, a1 = 0.0f; // up, round to the right
            dl->PathArcTo(o, r * 0.75f, a0, a1, 8);
            dl->PathStroke(colour, ImDrawFlags_None, th);
            dl->PathArcTo(o, r * 1.30f, a0, a1, 10);
            dl->PathStroke(colour, ImDrawFlags_None, th);
            break;
        }
        case space_satellite_role::navigation:
        {
            // A four-point compass star, filled as four convex kites.
            const float in = r * 0.28f;
            const ImVec2 pts[8] = {
                { c.x, c.y - r }, { c.x + in, c.y - in }, { c.x + r, c.y }, { c.x + in, c.y + in },
                { c.x, c.y + r }, { c.x - in, c.y + in }, { c.x - r, c.y }, { c.x - in, c.y - in },
            };
            for (int i = 0; i < 4; ++i)
                dl->AddQuadFilled(c, pts[(2 * i + 7) % 8], pts[2 * i], pts[2 * i + 1], colour);
            break;
        }
        case space_satellite_role::observation:
        {
            // An eye: a lens of two arcs round a filled pupil.
            const float rr   = r * 1.25f;
            const float dy   = std::sqrt(std::max(0.0f, rr * rr - r * r));
            const float half = std::atan2(r, dy);
            dl->PathArcTo({ c.x, c.y + dy }, rr, -1.5707963f - half, -1.5707963f + half, 10);
            dl->PathStroke(colour, ImDrawFlags_None, th);
            dl->PathArcTo({ c.x, c.y - dy }, rr, 1.5707963f - half, 1.5707963f + half, 10);
            dl->PathStroke(colour, ImDrawFlags_None, th);
            dl->AddCircleFilled(c, std::max(1.0f, r * 0.34f), colour, 10);
            break;
        }
        case space_satellite_role::survey:
        {
            // A lens up-left with a handle to the lower right.
            const ImVec2 lc{ c.x - r * 0.25f, c.y - r * 0.25f };
            const float  lr = r * 0.55f;
            dl->AddCircle(lc, lr, colour, 12, th);
            dl->AddLine({ lc.x + lr * 0.72f, lc.y + lr * 0.72f }, { c.x + r * 0.85f, c.y + r * 0.85f },
                        colour, th * 1.3f);
            break;
        }
        case space_satellite_role::none:
        default:
            dl->AddCircleFilled(c, std::max(1.0f, r * 0.3f), colour, 8);
            break;
    }
}

void satellite_marker(ImDrawList* dl, ImVec2 c, float r, space_satellite_role role, ImU32 fill,
                      bool in_transit)
{
    const ImU32 col = in_transit ? half_alpha(fill) : fill;
    // Solar wings first, so the plate's ring sits over their roots.
    const float wl = r * 0.55f, wh = std::max(1.5f, r * 0.30f);
    for (const float s : { -1.0f, 1.0f })
    {
        const float x0 = c.x + s * (r - 1.0f);
        const float x1 = c.x + s * (r + wl);
        dl->AddRectFilled({ std::min(x0, x1) - 1.0f, c.y - wh - 1.0f },
                          { std::max(x0, x1) + 1.0f, c.y + wh + 1.0f }, outline);
        dl->AddRectFilled({ std::min(x0, x1), c.y - wh }, { std::max(x0, x1), c.y + wh }, col);
    }
    dl->AddCircleFilled(c, r + 1.0f, outline, 16);
    dl->AddCircleFilled(c, r, IM_COL32(18, 20, 26, 235), 16);
    dl->AddCircle(c, r, col, 16, std::max(1.0f, r * 0.16f));
    satellite_role(dl, c, r * 0.58f, role, col);
}

void station_marker(ImDrawList* dl, ImVec2 c, float r, ImU32 fill, bool in_transit)
{
    const ImU32 col   = in_transit ? half_alpha(fill) : fill;
    const float core  = r * 0.42f;
    const float truss = std::max(1.0f, r * 0.12f);
    const float pw = r * 0.26f, ph = r * 0.62f; // a panel's half-width and half-height
    // The truss, outlined.
    dl->AddRectFilled({ c.x - r + pw, c.y - truss - 1.0f }, { c.x + r - pw, c.y + truss + 1.0f }, outline);
    dl->AddRectFilled({ c.x - r + pw, c.y - truss }, { c.x + r - pw, c.y + truss }, col);
    // A solar panel at each end.
    for (const float s : { -1.0f, 1.0f })
    {
        const float  xa = c.x + s * r, xb = c.x + s * (r - 2.0f * pw);
        const ImVec2 tl{ std::min(xa, xb), c.y - ph }, br{ std::max(xa, xb), c.y + ph };
        dl->AddRectFilled({ tl.x - 1.0f, tl.y - 1.0f }, { br.x + 1.0f, br.y + 1.0f }, outline);
        dl->AddRectFilled(tl, br, col);
        dl->AddLine({ tl.x, c.y }, { br.x, c.y }, outline, 1.0f); // the panel's cell line
    }
    // The core, over the truss, with a dark hatch so it reads as a hull.
    dl->AddRectFilled({ c.x - core - 1.0f, c.y - core - 1.0f }, { c.x + core + 1.0f, c.y + core + 1.0f }, outline);
    dl->AddRectFilled({ c.x - core, c.y - core }, { c.x + core, c.y + core }, col);
    dl->AddRectFilled({ c.x - core * 0.35f, c.y - core * 0.35f }, { c.x + core * 0.35f, c.y + core * 0.35f },
                      outline);
}

void space_fleet_marker(ImDrawList* dl, ImVec2 c, float r, int hull, ImU32 fill, int count, bool in_transit)
{
    const ImU32 col = in_transit ? half_alpha(fill) : fill;
    // The kite hull, nose up: outlined by a slightly larger kite underneath.
    const auto kite = [&](float s, ImU32 k) {
        const ImVec2 pts[4] = { { c.x, c.y - r * s }, { c.x + r * 0.62f * s, c.y + r * 0.35f * s },
                                { c.x, c.y + r * 0.78f * s }, { c.x - r * 0.62f * s, c.y + r * 0.35f * s } };
        dl->AddConvexPolyFilled(pts, 4, k);
    };
    kite(1.0f + 1.6f / std::max(r, 1.0f), outline);
    kite(1.0f, col);
    const float t = std::max(1.0f, r * 0.14f);
    const ImVec2 m{ c.x, c.y + r * 0.1f };
    switch (hull)
    {
        case 0: // hauler: a hold box
            dl->AddRect({ m.x - r * 0.24f, m.y - r * 0.24f }, { m.x + r * 0.24f, m.y + r * 0.24f }, outline, 0.0f, 0, t);
            break;
        case 1: // lander: two legs
            dl->AddLine({ m.x - r * 0.12f, m.y }, { m.x - r * 0.36f, m.y + r * 0.42f }, outline, t);
            dl->AddLine({ m.x + r * 0.12f, m.y }, { m.x + r * 0.36f, m.y + r * 0.42f }, outline, t);
            break;
        case 2: // tug: a claw
            dl->PathArcTo(m, r * 0.26f, 0.2f, 2.94f, 10);
            dl->PathStroke(outline, 0, t);
            break;
        case 3: // frigate: one stripe
            dl->AddLine({ m.x - r * 0.34f, m.y }, { m.x + r * 0.34f, m.y }, outline, t);
            break;
        case 4: // cruiser: two stripes
            dl->AddLine({ m.x - r * 0.38f, m.y - r * 0.14f }, { m.x + r * 0.38f, m.y - r * 0.14f }, outline, t);
            dl->AddLine({ m.x - r * 0.30f, m.y + r * 0.16f }, { m.x + r * 0.30f, m.y + r * 0.16f }, outline, t);
            break;
        default:
            dl->AddCircleFilled(m, t, outline);
            break;
    }
    if (count > 1)
    {
        char buf[8];
        std::snprintf(buf, sizeof buf, "%d", std::min(count, 99));
        const ImVec2 ts = ImGui::CalcTextSize(buf);
        const ImVec2 p{ c.x + r * 0.55f, c.y + r * 0.25f };
        dl->AddRectFilled({ p.x - 1.0f, p.y - 1.0f }, { p.x + ts.x + 1.0f, p.y + ts.y }, IM_COL32(18, 20, 26, 230), 2.0f);
        dl->AddText(p, IM_COL32(235, 235, 235, 255), buf); // fit-exempt: glyph badge sized from its own text
    }
}

void debris(ImDrawList* dl, ImVec2 c, float r, ImU32 colour)
{
    const float s = std::max(r, 4.0f);
    const float shards[3][3] = { { -0.55f, -0.35f, 0.42f }, { 0.45f, -0.15f, 0.36f }, { -0.05f, 0.5f, 0.32f } };
    for (int i = 0; i < 3; ++i)
    {
        const ImVec2 o{ c.x + shards[i][0] * s, c.y + shards[i][1] * s };
        const float  k = shards[i][2] * s;
        const ImVec2 tri[3] = { { o.x - k, o.y + k * 0.6f }, { o.x + k * 0.2f, o.y - k }, { o.x + k, o.y + k * 0.4f } };
        dl->AddTriangleFilled(tri[0], tri[1], tri[2], colour);
        dl->AddTriangle(tri[0], tri[1], tri[2], outline, 1.0f);
    }
}

void storm_bolt(ImDrawList* dl, ImVec2 c, float r, ImU32 colour)
{
    const float s = std::max(r, 4.0f);
    // Two convex halves of a zig-zag bolt, outlined, then filled.
    const ImVec2 top[4] = { { c.x + s * 0.15f, c.y - s }, { c.x - s * 0.45f, c.y + s * 0.15f },
                            { c.x + s * 0.05f, c.y + s * 0.15f }, { c.x + s * 0.45f, c.y - s } };
    const ImVec2 bot[4] = { { c.x - s * 0.05f, c.y - s * 0.15f }, { c.x - s * 0.15f, c.y + s },
                            { c.x + s * 0.45f, c.y - s * 0.15f }, { c.x - s * 0.05f, c.y - s * 0.15f } };
    dl->AddPolyline(top, 4, outline, ImDrawFlags_Closed, 2.0f);
    dl->AddPolyline(bot, 3, outline, ImDrawFlags_Closed, 2.0f);
    dl->AddConvexPolyFilled(top, 4, colour);
    dl->AddTriangleFilled(bot[0], bot[1], bot[2], colour);
}

} // namespace ui::icons
