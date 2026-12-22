#include "route_paint.hpp"

#include "ground_bake.hpp"
#include "terrain_palette.hpp"
#include "structure_stamps.hpp"
#include "world/hex_neighbors.hpp"
#include "world/river_generation.hpp" // BL-1340: hex_side_for_offset — a road crosses an edge
#include "world/world.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

// BL-1253 (roads painted). See route_paint.hpp and RENDERING.md § Roads and
// sea lanes. Everything here is a pure function of the bake source: hashes key
// on WRAPPED grid coordinates, positions are tile-relative, so every wrap copy
// and every chunk paints a route identically.

namespace ui::ground {

namespace {

constexpr double kSqrt3 = 1.7320508075688772;
constexpr double kPi    = 3.14159265358979323846;

/// The same FNV-style lattice hash the rest of the bake uses (a local copy:
/// this TU keeps the route pass self-contained).
float rh01(int x, int y, std::uint32_t salt)
{
    std::uint32_t h = 2166136261u;
    auto mix = [&h](std::uint32_t v) { h ^= v; h *= 16777619u; h ^= h >> 13; };
    mix(static_cast<std::uint32_t>(x) * 73856093u);
    mix(static_cast<std::uint32_t>(y) * 19349663u);
    mix(salt * 83492791u);
    h ^= h >> 16;
    return static_cast<float>(h & 0x00FFFFFFu) / 16777216.0f;
}

/// Bilinear value noise, smoothstepped, wrap-periodic in x (@p period_cells
/// lattice cells per wrap).
float rnoise(double x, double y, double cell, int period_cells, std::uint32_t salt)
{
    const double fx = x / cell, fy = y / cell;
    const int ix = static_cast<int>(std::floor(fx));
    const int iy = static_cast<int>(std::floor(fy));
    float tx = static_cast<float>(fx - ix), ty = static_cast<float>(fy - iy);
    tx = tx * tx * (3.0f - 2.0f * tx);
    ty = ty * ty * (3.0f - 2.0f * ty);
    auto wrap = [&](int v) { return ((v % period_cells) + period_cells) % period_cells; };
    const float v00 = rh01(wrap(ix), iy, salt),     v10 = rh01(wrap(ix + 1), iy, salt);
    const float v01 = rh01(wrap(ix), iy + 1, salt), v11 = rh01(wrap(ix + 1), iy + 1, salt);
    const float a = v00 + (v10 - v00) * tx, b = v01 + (v11 - v01) * tx;
    return a + (b - a) * ty;
}

/// One lattice cell's hash, wrap-periodic in x — a speckle of cell @p cell.
float rspeck(double x, double y, double cell, int period_cells, std::uint32_t salt)
{
    const int ix = static_cast<int>(std::floor(x / cell));
    const int iy = static_cast<int>(std::floor(y / cell));
    return rh01(((ix % period_cells) + period_cells) % period_cells, iy, salt);
}

inline double sq(double v) { return v * v; }

inline double smooth01(double e0, double e1, double x)
{
    const double t = std::clamp((x - e0) / (e1 - e0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

/// Centre-to-centre offset across hex side i (0=E, 1=NE, 2=NW, 3=W, 4=SW,
/// 5=SE): row-parity independent (hex_neighbors' side table).
constexpr double kNbDx[6] = { kSqrt3, kSqrt3 * 0.5, -kSqrt3 * 0.5, -kSqrt3, -kSqrt3 * 0.5, kSqrt3 * 0.5 };
constexpr double kNbDy[6] = { 0.0, -1.5, -1.5, 0.0, 1.5, 1.5 };

inline int nb_index(const bake_source& s, int i, int side)
{
    const int r = i / s.gw, c = i % s.gw;
    const hex_neighbors::coord nb = hex_neighbors::neighbour(c, r, side);
    if (nb.gy < 0 || nb.gy >= s.gh)
        return -1;
    const int cw = ((nb.gx % s.gw) + s.gw) % s.gw;
    return nb.gy * s.gw + cw;
}

inline bool has_routes(const bake_source& s)
{
    const std::size_t n = static_cast<std::size_t>(s.gw) * s.gh;
    return n > 0 && s.road.size() == n && s.lane.size() == n && s.road_sides.size() == n
        && s.route_links.size() == n
        && s.route_first.size() == n && s.route_count.size() == n && s.near_route.size() == n;
}

// ---------------------------------------------------------------------------
// The cardinal links — the canvas's four directions, in its order: E, W, S, N
// (`card_off`). E/W are the row neighbours; S/N the same COLUMN one row down /
// up, which on the odd-r grid is the SE or SW (NE or NW) hex by row parity —
// a true hex neighbour, so the centre-to-centre midpoint is the shared edge's.
// ---------------------------------------------------------------------------

constexpr int k_card[4][2] = { { +1, 0 }, { -1, 0 }, { 0, +1 }, { 0, -1 } };

// A ROAD's links number six (BL-1862, Ben 2026-12-10: every side may carry a road): the
// four above, then 4 = the row's north ROAD DIAGONAL and 5 = its south one
// (`road_diagonal_side`) — the two hexes a column step does not reach, which lean the
// opposite way to S/N. A lane keeps the four.
constexpr int k_road_links = 6;

/// The unwrapped grid offset of link @p n (0..5) from a tile on row @p r.
inline void link_off(int r, int n, int& dc, int& dr)
{
    if (n < 4)
    {
        dc = k_card[n][0];
        dr = k_card[n][1];
        return;
    }
    dc = road_diagonal_dc(r);
    dr = road_diagonal_dr(n - 4);
}

inline void link_mid(int r, int n, double& mx, double& my)
{
    const double sx = (r & 1) ? -kSqrt3 * 0.25 : kSqrt3 * 0.25;
    switch (n)
    {
        case 0:  mx =  kSqrt3 * 0.5; my =  0.0;  break;
        case 1:  mx = -kSqrt3 * 0.5; my =  0.0;  break;
        case 2:  mx = sx;            my =  0.75; break;
        case 4:  mx = -sx;           my = -0.75; break; // the north road diagonal
        case 5:  mx = -sx;           my =  0.75; break; // the south road diagonal
        default: mx = sx;            my = -0.75; break;
    }
}

/// A tile's six road link bits (0-3 cardinal, 4-5 the road diagonals) out of its packed
/// `route_links` word (bits 0-3, and 8-9 for the diagonals).
inline std::uint8_t road_links6(std::uint16_t packed)
{
    return static_cast<std::uint8_t>((packed & 0x0Fu) | (((packed >> 8) & 0x3u) << 4));
}

inline bool on_net(const std::vector<std::uint8_t>& lv, const bake_source& s, int c, int r)
{
    if (r < 0 || r >= s.gh)
        return false;
    const int cw = ((c % s.gw) + s.gw) % s.gw;
    return lv[static_cast<std::size_t>(r) * s.gw + cw] != 0;
}

/// Link bits (E, W, S, N = bits 0-3) of tile (c, r) on network @p lv. Lanes
/// skip RUNGS: a link between two tiles that both run straight through along
/// the other axis (the canvas rule, symmetric so the halves still meet).
/// BL-1340: the ROAD's link bits. A link exists where the tile's own edge mask carries a
/// tier across that boundary and the neighbour is on the network and revealed — so a run
/// is drawn across the edge the world laid, never between two tiles that merely both
/// carry roads elsewhere. RAIL stays a tile field (BL-1255) and keeps the neighbour rule:
/// a rail tile at either end of the step links as it always did.
std::uint8_t road_links_of(const bake_source& s, int c, int r)
{
    const std::size_t i = static_cast<std::size_t>(r) * s.gw + c;
    const std::uint16_t mask = i < s.road_sides.size() ? s.road_sides[i] : 0;
    const bool self_rail = i < s.road.size() && s.road[i] == k_route_rail;
    std::uint8_t bits = 0;
    for (int n = 0; n < k_road_links; ++n)
    {
        int dc = 0, dr = 0;
        link_off(r, n, dc, dr);
        const int nc = c + dc, nr = r + dr;
        if (!on_net(s.road, s, nc, nr))
            continue;
        const int cw = ((nc % s.gw) + s.gw) % s.gw;
        const std::size_t ni = static_cast<std::size_t>(nr) * s.gw + cw;
        // Rail keeps its four-way neighbour rule (a tile field, BL-1255); a diagonal link
        // is drawn only across a ROAD edge (BL-1862).
        const bool rail = n < 4 && (self_rail || (ni < s.road.size() && s.road[ni] == k_route_rail));
        const int side = hex_side_for_offset(dc, dr, (r & 1) != 0);
        const std::uint8_t tier = (side >= 0)
            ? static_cast<std::uint8_t>((mask >> (2 * side)) & 0x3u) : 0;
        if (!rail && tier == 0)
            continue;
        bits |= static_cast<std::uint8_t>(1u << n);
    }
    return bits;
}

std::uint8_t links_of(const std::vector<std::uint8_t>& lv, const bake_source& s, int c, int r,
                      bool skip_rungs)
{
    const auto through = [&](int cc, int rr, bool horizontal) {
        return horizontal ? (on_net(lv, s, cc + 1, rr) && on_net(lv, s, cc - 1, rr))
                          : (on_net(lv, s, cc, rr + 1) && on_net(lv, s, cc, rr - 1));
    };
    std::uint8_t bits = 0;
    for (int n = 0; n < 4; ++n)
    {
        const int nc = c + k_card[n][0], nr = r + k_card[n][1];
        if (!on_net(lv, s, nc, nr))
            continue;
        if (skip_rungs)
        {
            const bool other_axis_horizontal = n >= 2;
            if (through(c, r, other_axis_horizontal) && through(nc, nr, other_axis_horizontal))
                continue;
        }
        bits |= static_cast<std::uint8_t>(1u << n);
    }
    return bits;
}

/// Painted half-width and the reach beyond it (verge, ditch, shoulder, wake).
inline double tier_hw(std::uint8_t tier)
{
    if (tier & 0x80u)
        return 0.5 * k_lane_paint_width;
    return 0.5 * k_route_width[std::min<int>(tier, k_route_rail)];
}
inline double tier_out(std::uint8_t tier)
{
    // BL-1257: margins in proportion to the thread (about a master pixel
    // each); a ditch or kerb a few pixels wide beside a 2 px road would read
    // as a second, darker road.
    if (tier & 0x80u)
        return 0.016; // the wake's spread past the lane's width
    switch (tier)
    {
        case k_route_track:   return 0.010; // the lane's banks
        case k_route_road:    return 0.012; // the verge
        case k_route_highway: return 0.012; // the verge
        default:              return 0.016; // ballast spill
    }
}

// The edge each tier carries past its surface (Ben, 2026-12-21, RENDERING.md § Routes as
// built things: the same on every ground). Canonical units past the surfaced half-width,
// for a Road; treat_scale sizes them per tier.
constexpr double k_verge_w    = 0.014; ///< A Road's verge; a Track's banks; a Highway's verge.
constexpr double k_kerb_w     = 0.006; ///< A town: the street's kerb.
/// BL-1375: open water — the deck's shadow on it, the only mark a bridge makes
/// beside the run itself (no verge, no bank: there is no ground to build one on).
constexpr double k_deck_sh_w  = 0.012;

/// A tier's scale for its treatments: a Track's cut is shallower than a
/// Highway's; a railway's cuttings and embankments are deeper than a road's.
inline double treat_scale(std::uint8_t tier)
{
    switch (tier)
    {
        case k_route_track:   return 0.7;
        case k_route_road:    return 1.0;
        case k_route_highway: return 1.2;
        default:              return 1.7; // rail
    }
}

/// The painted reach past the surface: the tier's own margin, or its widest
/// treatment (a town's street keeps to its kerb).
inline double piece_out(std::uint8_t tier, std::uint8_t flags)
{
    if ((tier & 0x80u) || (flags & route_piece::f_street))
        return tier_out(tier) + ((tier & 0x80u) ? 0.0 : k_kerb_w);
    if (flags & route_piece::f_deck) // BL-1375: a deck reaches only as far as its shadow
        return std::max(tier_out(tier), k_deck_sh_w);
    // Ben, 2026-12-21: one treatment per tier, the same on every ground (its verge or banks).
    return std::max(tier_out(tier), k_verge_w * treat_scale(tier));
}

void finish_piece(route_piece& pc)
{
    pc.cum[0] = 0.0f;
    pc.bx0 = pc.bx1 = pc.x[0];
    pc.by0 = pc.by1 = pc.y[0];
    for (int k = 1; k < route_piece::k_pts; ++k)
    {
        const double dx = pc.x[k] - pc.x[k - 1], dy = pc.y[k] - pc.y[k - 1];
        pc.cum[k] = pc.cum[k - 1] + static_cast<float>(std::sqrt(dx * dx + dy * dy));
        pc.bx0 = std::min(pc.bx0, pc.x[k]); pc.bx1 = std::max(pc.bx1, pc.x[k]);
        pc.by0 = std::min(pc.by0, pc.y[k]); pc.by1 = std::max(pc.by1, pc.y[k]);
    }
    pc.split = pc.kind == route_piece::curve ? pc.cum[route_piece::k_pts / 2] : 0.0f;
}

/// A straight piece from (ax, ay) to (bx, by): a lone tile's yard (a point)
/// and a forecourt spur. The far end (b) is where a dash pattern is pinned.
route_piece straight(double ax, double ay, double bx, double by, std::uint8_t tier, std::uint8_t kind,
                     std::uint8_t flags)
{
    route_piece pc;
    pc.tier = tier;
    pc.tier_b = tier; // a straight piece is one edge's: both halves are the same (BL-1390)
    pc.kind = kind;
    pc.flags = flags;
    for (int k = 0; k < route_piece::k_pts; ++k)
    {
        const double t = static_cast<double>(k) / (route_piece::k_pts - 1);
        pc.x[k] = static_cast<float>(ax + (bx - ax) * t);
        pc.y[k] = static_cast<float>(ay + (by - ay) * t);
    }
    finish_piece(pc);
    return pc;
}

// ---------------------------------------------------------------------------
// BL-1291 (roads as tile sets) — the in-tile routing. RENDERING.md § Roads and
// sea lanes: a road crosses each edge at its own point and, inside the tile,
// finds its way — a smooth curve that keeps to the lower side of the tile's
// relief and clear of its road-plan cluster.
//
// A piece runs from one END to another; an end is a point and a heading (at a
// crossing, the edge's normal: the piece arrives straight across the edge, and
// its neighbour leaves the same point the same way, so the two meet tangent-
// continuous). Between them it is the cubic Bezier those headings set, plus a
// BOW along the chord's perpendicular weighted 64 t^3 (1-t)^3 — zero, with its
// first two derivatives, at both ends, so a bow never moves an end, its heading
// or its curvature there (the bend lives in the tile's middle). The
// bow is the search's one free parameter: a bounded grid of candidates, each
// costed by the ground under it, kept inside the hex, clear of the cluster and
// above the tier's least turning radius; the cheapest wins, ties to the first.
// ---------------------------------------------------------------------------

constexpr int kK = route_piece::k_pts;

/// The cubic's Bernstein weights and the bow profile at t = k / (kK - 1):
/// polynomials only, so the table is exact and identical on every compiler.
struct curve_weights
{
    double b0[kK], b1[kK], b2[kK], b3[kK], w[kK];
    curve_weights()
    {
        for (int k = 0; k < kK; ++k)
        {
            const double t = static_cast<double>(k) / (kK - 1), u = 1.0 - t;
            b0[k] = u * u * u;
            b1[k] = 3.0 * u * u * t;
            b2[k] = 3.0 * u * t * t;
            b3[k] = t * t * t;
            w[k]  = 64.0 * t * t * t * u * u * u;
        }
    }
};
const curve_weights& cw()
{
    static const curve_weights t;
    return t;
}

/// The search's view of the ground: the tile's land ring (its own centre and
/// its six neighbours', with their heights) interpolated as the hillshade's
/// slope is, plus the hills field — each in the hillshade's own units
/// (relief_gain x height, hill_amp x hills), so "lower" is what the light
/// shows. A masked or water neighbour contributes nothing. Flat land renders
/// flat (Ben, 2026-10-10): the hills weigh by the interpolated roll weight,
/// as the hillshade's do, so a road on a plain is not steered round hills
/// the ground no longer shows.
struct tile_ground
{
    double cx = 0.0, cy = 0.0; ///< Absolute centre (wrapped column).
    int    n = 0;
    double ox[7] = {}, oy[7] = {}, h[7] = {}, roll[7] = {};
    double gain = 9.0, hill = 0.7;
    bool   rolls = false; ///< Any tile of the ring rolls (else the hills field is skipped).
};

tile_ground make_ground(const bake_source& s, std::size_t i)
{
    tile_ground tg;
    const int r = static_cast<int>(i) / s.gw, c = static_cast<int>(i) % s.gw;
    tg.cx = kSqrt3 * (c + ((r & 1) ? 0.5 : 0.0));
    tg.cy = 1.5 * r;
    const bake_params defaults{}; // geometry, not a look: the route never moves with a dial
    tg.gain = defaults.relief_gain;
    tg.hill = defaults.hill_amp;
    const auto land = static_cast<std::uint8_t>(bake_source::tile_class::land);
    for (int k = -1; k < 6; ++k)
    {
        const int t = k < 0 ? static_cast<int>(i) : nb_index(s, static_cast<int>(i), k);
        if (t < 0 || s.cls[static_cast<std::size_t>(t)] != land)
            continue;
        tg.ox[tg.n] = k < 0 ? 0.0 : kNbDx[k];
        tg.oy[tg.n] = k < 0 ? 0.0 : kNbDy[k];
        tg.h[tg.n]  = s.height[static_cast<std::size_t>(t)];
        tg.roll[tg.n] = s.roll[static_cast<std::size_t>(t)];
        tg.rolls = tg.rolls || tg.roll[tg.n] > 0.0;
        ++tg.n;
    }
    return tg;
}

double ground_v(const bake_source& s, const tile_ground& tg, double x, double y)
{
    double hs = 0.0, ws = 0.0, rs = 0.0;
    for (int k = 0; k < tg.n; ++k)
    {
        const double dx = x - tg.ox[k], dy = y - tg.oy[k];
        double w = std::max(0.0, 2.1 - (dx * dx + dy * dy));
        w *= w;
        hs += w * tg.h[k];
        rs += w * tg.roll[k];
        ws += w;
    }
    const double roll = ws > 0.0 ? rs / ws : 0.0;
    double hv = 0.0;
    if (tg.rolls && roll > 0.0)
    {
        float gx, gy;
        hv = hill_field(s, tg.cx + x, tg.cy + y, gx, gy);
    }
    return tg.gain * (ws > 0.0 ? hs / ws : 0.0) + tg.hill * roll * hv;
}

/// Hex distance: the largest projection on the six edge normals (inside the
/// hex where it is at most the 0.866 inradius).
inline double hex_dist(double x, double y)
{
    const double a = std::fabs(x);
    const double b = std::fabs(0.5 * x + 0.8660254037844386 * y);
    const double c = std::fabs(-0.5 * x + 0.8660254037844386 * y);
    return std::max(a, std::max(b, c));
}

/// One end of a piece: a point and its unit heading (at the start, the way
/// the piece leaves; at the end, the way it arrives).
struct route_end { double x, y, tx, ty; };

/// The tier's routing character. A rail cannot turn as tightly as a road: its
/// arms are longer (a flatter cubic), its bends cost more, and its least
/// turning radius is larger (RENDERING.md § Roads and sea lanes).
struct route_char { double arm, r_min, bend_w; };
inline route_char route_character(std::uint8_t tier, std::uint8_t kind)
{
    if (tier == k_route_rail)
        return { kind == route_piece::spoke ? 0.42 : 0.52, 0.60, 0.20 };
    return { kind == route_piece::spoke ? 0.30 : 0.38, 0.22, 0.02 };
}

inline void sample(const route_end& a, const route_end& b, double arm, double beta, double dx, double dy,
                   double* px, double* py)
{
    const curve_weights& W = cw();
    const double L = std::hypot(b.x - a.x, b.y - a.y);
    const double p1x = a.x + a.tx * arm * L, p1y = a.y + a.ty * arm * L;
    const double p2x = b.x - b.tx * arm * L, p2y = b.y - b.ty * arm * L;
    for (int k = 0; k < kK; ++k)
    {
        px[k] = W.b0[k] * a.x + W.b1[k] * p1x + W.b2[k] * p2x + W.b3[k] * b.x + W.w[k] * beta * dx;
        py[k] = W.b0[k] * a.y + W.b1[k] * p1y + W.b2[k] * p2y + W.b3[k] * b.y + W.w[k] * beta * dy;
    }
}

/// The routed piece from @p a to @p b. @p keep > 0: the interior must stay
/// that far from (kx, ky) (the roaded cluster's disc grown by the road and its
/// verges). @p search false: no bow (a sea lane: the water is flat).
route_piece routed(const bake_source& s, const tile_ground& tg, const route_end& a, const route_end& b,
                   std::uint8_t tier, std::uint8_t kind, std::uint8_t flags, bool search,
                   double kx, double ky, double keep, std::uint8_t tier_b = 0)
{
    route_piece pc;
    pc.tier = tier;
    // BL-1390: the half past the apex takes the OTHER crossing's tier. The geometry is
    // unchanged - the bow, the clearance and the character are the run's, taken from the
    // heavier end below - only the painted weight differs between the halves.
    pc.tier_b = tier_b != 0 ? tier_b : tier;
    pc.kind = kind;
    pc.flags = flags;
    const double chord = std::hypot(b.x - a.x, b.y - a.y);
    const route_char rc = route_character(tier, kind);
    double dx = 0.0, dy = 0.0;
    if (chord > 1e-9)
    {
        dx = -(b.y - a.y) / chord;
        dy =  (b.x - a.x) / chord;
    }
    double px[kK], py[kK];
    // The ground along each costed sample's bow line, fitted once per piece:
    // V(B_k + s d) ~ q0 + q1 s + q2 s^2 through s = -0.4, 0, +0.4 at its
    // quarter points (the bow moves a sample only along d), so a candidate
    // costs its ground without sampling the field again.
    constexpr int kNv = 3;              // samples k = 3, 6, 9: the quarters of the piece
    constexpr int kSt = (kK - 1) / 4;
    double q0[kNv] = {}, q1[kNv] = {}, q2[kNv] = {};
    if (search && chord > 1e-9)
    {
        sample(a, b, rc.arm, 0.0, dx, dy, px, py);
        for (int j = 0; j < kNv; ++j)
        {
            const int k = kSt * (j + 1);
            const double vm = ground_v(s, tg, px[k] - 0.4 * dx, py[k] - 0.4 * dy);
            const double v0 = ground_v(s, tg, px[k], py[k]);
            const double vp = ground_v(s, tg, px[k] + 0.4 * dx, py[k] + 0.4 * dy);
            q0[j] = v0;
            q1[j] = (vp - vm) / 0.8;
            q2[j] = (vp + vm - 2.0 * v0) / 0.32;
        }
    }
    // A candidate's cost (+inf when infeasible) and how far it misses the
    // disc (the fallback's measure when no bow clears it).
    const auto cost_of = [&](double beta, double& miss) -> double {
        sample(a, b, rc.arm, beta, dx, dy, px, py);
        miss = 0.0;
        bool inside = true;
        for (int k = 1; k < kK - 1; ++k)
        {
            if (hex_dist(px[k], py[k]) > 0.8660254037844386)
                inside = false;
            if (keep > 0.0)
                miss = std::max(miss, keep - std::sqrt(sq(px[k] - kx) + sq(py[k] - ky)));
        }
        if (!inside || miss > 0.0)
            return 1e30;
        // Length, bends and the least turning radius (a vertex's turn from
        // its chord angle: theta^2 ~ 2 (1 - cos theta)).
        double len = 0.0, bend = 0.0, rmin = 1e9;
        double ex = px[1] - px[0], ey = py[1] - py[0];
        double el = std::sqrt(ex * ex + ey * ey);
        len += el;
        for (int k = 1; k < kK - 1; ++k)
        {
            const double fx = px[k + 1] - px[k], fy = py[k + 1] - py[k];
            const double fl = std::sqrt(fx * fx + fy * fy);
            len += fl;
            if (el > 1e-9 && fl > 1e-9)
            {
                const double cs = std::clamp((ex * fx + ey * fy) / (el * fl), -1.0, 1.0);
                const double th2 = 2.0 * (1.0 - cs);
                bend += th2;
                if (th2 > 1e-18)
                    rmin = std::min(rmin, 0.5 * (el + fl) / std::sqrt(th2));
            }
            ex = fx; ey = fy; el = fl;
        }
        double c = 0.35 * (chord > 1e-9 ? len / chord - 1.0 : 0.0) + rc.bend_w * bend;
        // The least turning radius is a hard floor while any candidate keeps
        // it (a railway cannot turn tighter); a tile whose crossings force a
        // tighter bend takes the gentlest candidate.
        if (rmin < rc.r_min)
            c += 1e6 * (rc.r_min - rmin) / rc.r_min;
        // The ground under it: the mean at the quarter points.
        const curve_weights& W = cw();
        double v = 0.0;
        for (int j = 0; j < kNv; ++j)
        {
            const double sj = beta * W.w[kSt * (j + 1)];
            v += q0[j] + q1[j] * sj + q2[j] * sj * sj;
        }
        return c + v / kNv;
    };

    double best_beta = 0.0;
    if (search && chord > 1e-9)
    {
        // A coarse grid either side, then a refinement about the winner.
        double best = 1e30, best_miss = 1e30, miss_beta = 0.0;
        const auto consider = [&](double beta) {
            double miss = 0.0;
            const double cst = cost_of(beta, miss);
            if (cst < best) { best = cst; best_beta = beta; }
            if (cst >= 1e30 && miss > 0.0 && miss < best_miss) { best_miss = miss; miss_beta = beta; }
        };
        // A spoke (an end, a fork's branch) is half a through-curve's length
        // and bows half as far.
        static constexpr double kGrid[7] = { 0.0, -0.20, 0.20, -0.40, 0.40, -0.60, 0.60 };
        const double gs = kind == route_piece::spoke ? 0.5 : 1.0;
        for (double beta : kGrid)
            consider(beta * gs);
        if (best < 1e30)
        {
            const double c0 = best_beta;
            for (double dlt : { -0.10, 0.10, -0.05, 0.05 })
                consider(c0 + dlt * gs);
        }
        else if (keep > 0.0)
        {
            // Nothing inside the hex clears the cluster: bow farther, the hex
            // edge given up before the cluster is (a road is never painted
            // across a roof or a pad).
            best_beta = miss_beta;
            for (int m = 1; m <= 20; ++m)
            {
                const double beta = (miss_beta < 0.0 ? -1.0 : 1.0) * (0.60 + 0.04 * m);
                sample(a, b, rc.arm, beta, dx, dy, px, py);
                double miss = 0.0;
                for (int k = 1; k < kK - 1; ++k)
                    miss = std::max(miss, keep - std::sqrt(sq(px[k] - kx) + sq(py[k] - ky)));
                best_beta = beta;
                if (miss <= 0.0)
                    break;
            }
        }
    }
    sample(a, b, rc.arm, best_beta, dx, dy, px, py);
    for (int k = 0; k < kK; ++k)
    {
        pc.x[k] = static_cast<float>(px[k]);
        pc.y[k] = static_cast<float>(py[k]);
    }
    finish_piece(pc);
    return pc;
}

/// The tile's own treatment flags: a town's street; low wet ground (marsh, or
/// a river's floodplain) where a road runs on an embankment.
std::uint8_t tile_flags(const bake_source& s, std::size_t i)
{
    std::uint8_t f = 0;
    if (s.inst.of_tile.size() == s.cls.size() && s.inst.of_tile[i] >= 0
        && s.inst.list[static_cast<std::size_t>(s.inst.of_tile[i])].settlement.subject == stamp_subject::settlement)
        f |= route_piece::f_street;
    const bool marsh = static_cast<terrain_cover>(s.cover[i]) == terrain_cover::marsh;
    const bool river = (s.river_in.size() == s.cls.size() && (s.river_in[i] | s.river_out[i]) != 0);
    if (marsh || river)
        f |= route_piece::f_wet;
    // Trees can stand within the piece's reach (its tile or its ring): it
    // carries the forest corridor's wider reach, which the trees keep off.
    const auto land = static_cast<std::uint8_t>(bake_source::tile_class::land);
    for (int k = -1; k < 6; ++k)
    {
        const int t = k < 0 ? static_cast<int>(i) : nb_index(s, static_cast<int>(i), k);
        if (t < 0 || s.cls[static_cast<std::size_t>(t)] != land)
            continue;
        const auto cv = static_cast<terrain_cover>(s.cover[static_cast<std::size_t>(t)]);
        if (cv == terrain_cover::forest || cv == terrain_cover::scrub)
        {
            f |= route_piece::f_wood;
            break;
        }
    }
    return f;
}

/// The pieces of tile @p i on one network: through-curves paired most-opposite
/// first (by the links' directions), an odd branch or an end a spoke, a lone
/// tile a yard. Every curve and spoke ends at its edge's crossing point
/// (route_crossing). On a roaded built tile (@p plan) a through-curve keeps
/// clear of the cluster, an arriving road ends at the forecourt apron, and a
/// short spur joins a through-road to it.
void tile_pieces(const bake_source& s, std::size_t i, std::uint8_t links, std::uint8_t tier,
                 const road_plan* plan, std::vector<route_piece>& out)
{
    const bool lane = (tier & 0x80u) != 0;
    // BL-1375: a road piece on a WATER tile is a bridge DECK (LOGISTICS.md § 4). It is the
    // same run carried over the strait — same tier, same crossing points — so it spans
    // straight (no ground to bow along) and carries no terrain treatment.
    const bool deck = !lane && i < s.cls.size()
                   && s.cls[i] == static_cast<std::uint8_t>(bake_source::tile_class::water);
    const int r = static_cast<int>(i) / s.gw, c = static_cast<int>(i) % s.gw;
    double mx[k_road_links], my[k_road_links];
    route_end xc[k_road_links]; // the crossings, heading OUT across their edges
    std::uint8_t xt[k_road_links]; // BL-1390: and the TIER laid across each of them
    int deg = 0;
    // A road's six links (BL-1862: 4-5 the road diagonals); a lane passes only bits 0-3.
    for (int n = 0; n < k_road_links; ++n)
        if (links & (1u << n))
        {
            int ldc = 0, ldr = 0;
            link_off(r, n, ldc, ldr);
            link_mid(r, n, mx[deg], my[deg]);
            // THIS EDGE'S OWN TIER (BL-1390). A rail tile and a sea lane are TILE fields
            // and keep the passed tier; a road reads its own side of the mask, so a tile
            // carrying a Track one way and a Highway the other paints each half right.
            xt[deg] = tier;
            if (!lane && tier != k_route_rail && i < s.road_sides.size())
            {
                const int side = hex_side_for_offset(ldc, ldr, (r & 1) != 0);
                const std::uint8_t et = (side >= 0)
                    ? static_cast<std::uint8_t>((s.road_sides[i] >> (2 * side)) & 0x3u) : 0;
                if (et != 0)
                    xt[deg] = et;
            }
            int net = lane ? 2 : 0;
            if (!lane && tier == k_route_rail)
            {
                const int nc = c + ldc, nr = r + ldr;
                if (nr >= 0 && nr < s.gh
                    && s.road[static_cast<std::size_t>(nr) * s.gw + ((nc % s.gw) + s.gw) % s.gw] == k_route_rail)
                    net = 1;
            }
            route_crossing(s.gw, c, r, n, net, xc[deg].x, xc[deg].y, xc[deg].tx, xc[deg].ty);
            ++deg;
        }
    const double hw = tier_hw(tier);
    const bool roaded = plan && plan->roaded;
    const std::uint8_t flags = lane  ? 0
                             : deck  ? static_cast<std::uint8_t>(route_piece::f_deck)
                                     : tile_flags(s, i);
    const std::size_t mine = out.size(); // this tile's pieces start here

    if (deg == 0)
    {
        // A lone tile: a small yard where the canvas drew a cap. Nothing on a
        // tile that stands something: its own forms carry the ground there.
        // BL-1375: and nothing at all on water — a yard is a piece of ground, and a
        // deck whose far end is masked or unroaded is simply not a crossing yet.
        if (deck)
            return;
        const bool built = s.inst.of_tile.size() == s.cls.size() && s.inst.of_tile[i] >= 0;
        if (!built)
            out.push_back(straight(0.0, 0.0, 0.0, 0.0, tier, route_piece::yard, flags));
        return;
    }

    const tile_ground tg = (lane || deck) ? tile_ground{} : make_ground(s, i);
    const bool search = !lane && !deck; // a deck spans; the water is flat (as a lane's is)
    const double keep = roaded ? plan->radius + hw + tier_out(tier) + 0.02 : 0.0;
    const double kx = roaded ? plan->kx : 0.0, ky = roaded ? plan->ky : 0.0;

    bool   used[k_road_links] = { false, false, false, false, false, false };
    double hubx = 0.0, huby = 0.0;
    bool   have_curve = false;
    for (int left = deg; left >= 2; left -= 2)
    {
        int pa = -1, pb = -1;
        double best = 2.0;
        for (int a = 0; a < deg; ++a)
        {
            if (used[a]) continue;
            for (int b = a + 1; b < deg; ++b)
            {
                if (used[b]) continue;
                const double la = std::sqrt(mx[a] * mx[a] + my[a] * my[a]);
                const double lb = std::sqrt(mx[b] * mx[b] + my[b] * my[b]);
                double d = (mx[a] * mx[b] + my[a] * my[b]) / (la * lb);
                d = std::round(d * 1e6) / 1e6; // exact ties keep the first pair, on any compiler
                if (d < best) { best = d; pa = a; pb = b; }
            }
        }
        if (pa < 0)
            break;
        used[pa] = used[pb] = true;
        const route_end ea{ xc[pa].x, xc[pa].y, -xc[pa].tx, -xc[pa].ty }; // in across edge a
        const route_end eb = xc[pb];                                       // out across edge b
        // BL-1390: each half at its OWN crossing's tier - a into the apex, b out of it.
        // The run's SHAPE still comes from the heavier of the two (route_character reads
        // the first argument), so a Track meeting a Highway bows like the highway it joins
        // and only the painted weight tapers at the apex.
        const std::uint8_t ta = xt[pa], tb = xt[pb];
        out.push_back(routed(s, tg, ea, eb, std::max(ta, tb), route_piece::curve, flags,
                             search, kx, ky, keep));
        // `routed` walks a -> b, so the half INTO the apex is a's and the half out of it
        // is b's. The shape was built from the heavier of the two; the painted weight is
        // each half's own.
        route_piece& just = out.back();
        just.tier   = ta;
        just.tier_b = tb;
        // The hub an odd branch joins: this curve's middle.
        hubx = out.back().x[kK / 2];
        huby = out.back().y[kK / 2];
        have_curve = true;
    }
    for (int a = 0; a < deg; ++a)
        if (!used[a])
        {
            // An end (or a fork's odd branch): from the forecourt, the hub or
            // the centre, heading at the crossing first, out across its edge.
            const bool to_apron = roaded && !have_curve;
            const double sx = to_apron ? plan->apx : hubx, sy = to_apron ? plan->apy : huby;
            const double ddx = xc[a].x - sx, ddy = xc[a].y - sy;
            const double dl = std::max(1e-9, std::hypot(ddx, ddy));
            const route_end es{ sx, sy, ddx / dl, ddy / dl };
            out.push_back(routed(s, tg, es, xc[a], xt[a], route_piece::spoke, flags, search, kx, ky,
                                 to_apron ? plan->radius + hw : keep)); // the apron stands just off the disc
        }
    // BL-1954 (motorway junctions; RENDERING.md § Routes as built things): where a Highway
    // meets another route, slip roads join them - one in each angle between a highway arm
    // and the arm beside it, leaving the carriageway's edge toward the junction and
    // turning out along the other arm. A town's street, a roaded works, a deck and rail
    // take none.
    if (!lane && !deck && !roaded && tier != k_route_rail && !(flags & route_piece::f_street) && deg >= 3)
    {
        bool any_hwy = false;
        for (int a = 0; a < deg; ++a)
            any_hwy = any_hwy || xt[a] == k_route_highway;
        if (any_hwy && have_curve)
        {
            const std::size_t end_mine = out.size();
            // Each arm: a point a set distance from the hub along its piece, the heading
            // toward the hub there, and the arm's direction from the hub.
            struct arm_t { bool ok = false; double px, py, tx, ty, ang; };
            arm_t arm[k_road_links];
            for (int a = 0; a < deg; ++a)
            {
                arm[a].ang = std::atan2(xc[a].y - huby, xc[a].x - hubx);
                const double want = xt[a] == k_route_highway ? 0.32 : 0.20;
                for (std::size_t q = mine; q < end_mine && !arm[a].ok; ++q)
                {
                    const route_piece& pc = out[q];
                    if (pc.kind != route_piece::curve && pc.kind != route_piece::spoke)
                        continue;
                    for (int e = (pc.kind == route_piece::curve ? 0 : 1); e < 2 && !arm[a].ok; ++e)
                    {
                        const int k0 = e == 0 ? 0 : kK - 1, dk = e == 0 ? 1 : -1;
                        if (std::hypot(pc.x[k0] - xc[a].x, pc.y[k0] - xc[a].y) > 1e-4)
                            continue;
                        // Walk in from the crossing until the arm comes within `want` of the hub.
                        for (int k = k0 + dk; k >= 0 && k < kK; k += dk)
                        {
                            const double d1 = std::hypot(pc.x[k] - hubx, pc.y[k] - huby);
                            if (d1 > want)
                                continue;
                            const int kp = k - dk;
                            const double d0 = std::hypot(pc.x[kp] - hubx, pc.y[kp] - huby);
                            const double u = d0 > d1 ? std::clamp((d0 - want) / (d0 - d1), 0.0, 1.0) : 1.0;
                            const double vx = pc.x[k] - pc.x[kp], vy = pc.y[k] - pc.y[kp];
                            const double vl = std::max(1e-9, std::hypot(vx, vy));
                            arm[a] = { true, pc.x[kp] + vx * u, pc.y[kp] + vy * u, vx / vl, vy / vl, arm[a].ang };
                            break;
                        }
                    }
                }
            }
            // The arms in turn round the hub; a slip in each angle with a highway on one side.
            int order[k_road_links];
            for (int a = 0; a < deg; ++a)
                order[a] = a;
            std::sort(order, order + deg, [&](int x, int y) { return arm[x].ang < arm[y].ang; });
            for (int j = 0; j < deg; ++j)
            {
                const int a = order[j], b = order[(j + 1) % deg];
                if (!arm[a].ok || !arm[b].ok || (xt[a] != k_route_highway && xt[b] != k_route_highway))
                    continue;
                double gap = arm[b].ang - arm[a].ang;
                if (gap <= 0.0)
                    gap += 2.0 * kPi;
                if (gap < kPi / 9.0 || gap > kPi * 0.86)
                    continue; // too tight to fit, or a straight run through with nothing between
                // Each end stands at its arm's edge, on the side facing the other arm.
                const auto edge = [&](const arm_t& m, const arm_t& o, std::uint8_t t, double& ex, double& ey) {
                    double nx = -m.ty, ny = m.tx;
                    if (nx * std::cos(o.ang) + ny * std::sin(o.ang) < 0.0) { nx = -nx; ny = -ny; }
                    const double off = tier_hw(t) * 0.9;
                    ex = m.px + nx * off; ey = m.py + ny * off;
                };
                double ax, ay, bx, by;
                edge(arm[a], arm[b], xt[a], ax, ay);
                edge(arm[b], arm[a], xt[b], bx, by);
                const double k = 0.45 * std::hypot(bx - ax, by - ay);
                route_piece sp;
                sp.tier = sp.tier_b = k_route_highway;
                sp.kind = route_piece::slip;
                sp.flags = flags;
                bool inside = true;
                for (int q = 0; q < kK; ++q)
                {
                    const double t = static_cast<double>(q) / (kK - 1), u = 1.0 - t;
                    const double x = u * u * u * ax + 3 * u * u * t * (ax + arm[a].tx * k) + 3 * u * t * t * (bx + arm[b].tx * k) + t * t * t * bx;
                    const double y = u * u * u * ay + 3 * u * u * t * (ay + arm[a].ty * k) + 3 * u * t * t * (by + arm[b].ty * k) + t * t * t * by;
                    sp.x[q] = static_cast<float>(x);
                    sp.y[q] = static_cast<float>(y);
                    inside = inside && hex_dist(x, y) < 0.80; // well inside the hex (apothem 0.866)
                }
                if (!inside)
                    continue;
                finish_piece(sp);
                out.push_back(sp);
            }
        }
    }
    if (roaded && have_curve)
    {
        // The access spur: from the through-road's nearest sample to the
        // forecourt, when the apron does not already touch the road.
        double bx = 0.0, by = 0.0, bd = 1e9;
        for (std::size_t q = mine; q < out.size(); ++q)
            for (int k = 0; k < kK; ++k)
            {
                const route_piece& pc = out[q];
                const double d = std::hypot(pc.x[k] - plan->apx, pc.y[k] - plan->apy);
                if (d < bd) { bd = d; bx = pc.x[k]; by = pc.y[k]; }
            }
        if (bd > hw * 1.5)
            out.push_back(straight(plan->apx, plan->apy, bx, by, tier, route_piece::spur, flags));
    }
}

/// The nearest tile centre to canonical point (x, y): unwrapped column @p c,
/// row @p r, and its raster index (or -1 off the grid).
int nearest_tile(const bake_source& s, double x, double y, int& c_out, int& r_out)
{
    const int rr = static_cast<int>(std::floor(y / 1.5 + 0.5));
    double best = 1e30;
    int bi = -1;
    for (int r = rr - 1; r <= rr + 1; ++r)
    {
        if (r < 0 || r >= s.gh)
            continue;
        const double odd = (r & 1) ? 0.5 : 0.0;
        const int c = static_cast<int>(std::floor(x / kSqrt3 - odd + 0.5));
        const double dx = x - kSqrt3 * (c + odd), dy = y - 1.5 * r;
        const double d2 = dx * dx + dy * dy;
        if (d2 < best)
        {
            best = d2;
            c_out = c;
            r_out = r;
            bi = r * s.gw + ((c % s.gw) + s.gw) % s.gw;
        }
    }
    return bi;
}

/// The nearest piece to a point, and how many pieces' surfaces cover it.
struct route_hit
{
    double e     = 1e9;   ///< d - hw of the chosen piece (negative: on its surface).
    double d     = 1e9;   ///< Lateral distance to its centreline.
    double hw    = 0.0;
    double along = 0.0;   ///< Arclength from the piece's nearer pinned end.
    double half  = 1.0;   ///< Length of that half (dash counts are whole per half).
    std::uint8_t tier = 0, kind = 0, flags = 0;
    int    covers = 0;    ///< Pieces whose surface covers the point (>= 2: a junction).
    int    tile = -1;
    double out   = 0.0;   ///< The chosen piece's reach past its surface (piece_out).
    double nx = 0.0, ny = 0.0; ///< Unit vector from the chosen centreline to the point (0 on it).
    double clr   = 1e9;   ///< min over pieces of (e - out): negative inside some piece's reach.
};

/// Walk the pieces of the point's nearest tile and its six neighbours on one
/// network (@p lanes) — every piece that can reach a point lies on one of them.
/// @p slack widens the bounding-box cull: the paint needs only what can
/// touch the point; a clearance query wants the distance from farther out.
void query(const bake_source& s, double x, double y, bool lanes, route_hit& h,
           int* t0_out = nullptr, double* cx_out = nullptr, double slack = 0.0)
{
    int c0 = 0, r0 = 0;
    const int t0 = nearest_tile(s, x, y, c0, r0);
    if (t0_out) *t0_out = t0;
    if (t0 < 0)
        return;
    const double cx0 = kSqrt3 * (c0 + ((r0 & 1) ? 0.5 : 0.0)), cy0 = 1.5 * r0;
    if (cx_out) *cx_out = cx0;
    if (!(s.near_route[static_cast<std::size_t>(t0)] & (lanes ? 2u : 1u)))
        return;
    for (int k = -1; k < 6; ++k)
    {
        const int t = k < 0 ? t0 : nb_index(s, t0, k);
        if (t < 0)
            continue;
        const int n = s.route_count[static_cast<std::size_t>(t)];
        if (n == 0)
            continue;
        const double qx = x - cx0 - (k < 0 ? 0.0 : kNbDx[k]);
        const double qy = y - cy0 - (k < 0 ? 0.0 : kNbDy[k]);
        const std::size_t first = static_cast<std::size_t>(s.route_first[static_cast<std::size_t>(t)]);
        for (int j = 0; j < n; ++j)
        {
            const route_piece& pc = s.route_pieces[first + static_cast<std::size_t>(j)];
            if (((pc.tier & 0x80u) != 0) != lanes)
                continue;
            // BL-1390: A CURVE CAN CARRY TWO TIERS, one a half. The cull below must admit
            // the piece at its WIDEST, or the heavier half would be clipped at the bbox;
            // which half a pixel actually belongs to is known only once the nearest point
            // is found, so the weight is resolved again there.
            const std::uint8_t wide_tier = pc.tier_b > pc.tier ? pc.tier_b : pc.tier;
            double hw = tier_hw(wide_tier);
            if (pc.kind == route_piece::yard)
                hw *= 1.5;
            else if (pc.kind == route_piece::slip)
                hw *= k_slip_share;
            const double pout = piece_out(wide_tier, pc.flags);
            const double reach = hw + pout + slack;
            if (qx < pc.bx0 - reach || qx > pc.bx1 + reach || qy < pc.by0 - reach || qy > pc.by1 + reach)
                continue;
            double bd2 = 1e30, bs = 0.0, bdx = 0.0, bdy = 0.0;
            for (int q = 1; q < route_piece::k_pts; ++q)
            {
                const double ax = pc.x[q - 1], ay = pc.y[q - 1];
                const double vx = pc.x[q] - ax, vy = pc.y[q] - ay;
                const double l2 = vx * vx + vy * vy;
                const double u = l2 > 0.0 ? std::clamp(((qx - ax) * vx + (qy - ay) * vy) / l2, 0.0, 1.0) : 0.0;
                const double dx = qx - (ax + vx * u), dy = qy - (ay + vy * u);
                const double d2 = dx * dx + dy * dy;
                if (d2 < bd2)
                {
                    bd2 = d2;
                    bs  = pc.cum[q - 1] + u * (pc.cum[q] - pc.cum[q - 1]);
                    bdx = dx; bdy = dy;
                }
            }
            // THE HALF THIS PIXEL IS ON (BL-1390). `bs` is its arclength along the piece
            // and `split` is the apex, so past the split the second crossing's tier is the
            // one that paints here. Uniform pieces resolve to exactly what they did before.
            const std::uint8_t hit_tier =
                (pc.kind == route_piece::curve && pc.tier_b != pc.tier && bs > pc.split)
                    ? pc.tier_b : pc.tier;
            if (hit_tier != wide_tier)
            {
                hw = tier_hw(hit_tier);
                if (pc.kind == route_piece::yard)
                    hw *= 1.5;
            }
            const double hit_out = (hit_tier == wide_tier) ? pout : piece_out(hit_tier, pc.flags);
            const double d = std::sqrt(bd2);
            const double e = d - hw;
            if (e < 0.0)
                ++h.covers;
            h.clr = std::min(h.clr, e - hit_out);
            if (e < h.e)
            {
                const double total = pc.cum[route_piece::k_pts - 1];
                h.e = e; h.d = d; h.hw = hw; h.tier = hit_tier; h.kind = pc.kind; h.tile = t;
                h.flags = pc.flags; h.out = hit_out;
                h.nx = d > 1e-12 ? bdx / d : 0.0;
                h.ny = d > 1e-12 ? bdy / d : 0.0;
                if (pc.kind == route_piece::curve)
                {
                    if (bs <= pc.split) { h.along = bs;         h.half = pc.split; }
                    else                { h.along = total - bs; h.half = total - pc.split; }
                }
                else
                {
                    h.along = total - bs; // pinned at the far end: the edge's crossing point
                    h.half  = total;
                }
            }
        }
    }
}

inline void mixc(float& r, float& g, float& b, float tr, float tg, float tb, double a)
{
    const float af = static_cast<float>(std::clamp(a, 0.0, 1.0));
    r += (tr - r) * af;
    g += (tg - g) * af;
    b += (tb - b) * af;
}

/// The 0..1 coverage of a dash pattern centred on whole phases: @p along
/// arclength into a half of length @p half, dashes @p period apart, each
/// @p duty of the period long, anti-aliased over one pixel @p pxc.
inline double dashes(double along, double half, double period, double duty, double pxc)
{
    const double n = std::max(1.0, std::round(half / period));
    const double per = half / n;                 // a whole number of dashes per half
    const double ph = along / per;
    const double f = ph - std::floor(ph);
    const double dist = std::min(f, 1.0 - f) * per; // arclength to the dash centre
    return std::clamp((0.5 * duty * per - dist) / pxc + 0.5, 0.0, 1.0);
}

} // namespace

void tile_side_tiers(const bake_source& s, std::size_t i, std::uint8_t (&out)[6])
{
    for (std::uint8_t& t : out)
        t = 0;
    if (s.gw <= 0 || i >= s.road.size() || i >= s.road_sides.size() || i >= s.cls.size()
        || s.cls[i] != static_cast<std::uint8_t>(bake_source::tile_class::land))
        return;
    const int r = static_cast<int>(i / static_cast<std::size_t>(s.gw)), c = static_cast<int>(i % static_cast<std::size_t>(s.gw));
    const std::uint8_t links = road_links_of(s, c, r);
    const bool rail = s.road[i] == k_route_rail;
    for (int n = 0; n < k_road_links; ++n)
        if (links >> n & 1u)
        {
            int dc = 0, dr = 0;
            link_off(r, n, dc, dr);
            const int side = hex_side_for_offset(dc, dr, (r & 1) != 0);
            if (side < 0)
                continue;
            const std::uint8_t et = static_cast<std::uint8_t>((s.road_sides[i] >> (2 * side)) & 0x3u);
            out[side] = rail ? k_route_rail : et ? et : std::max<std::uint8_t>(1, s.road[i]);
        }
}

// =============================================================================
// The plan and the derivation
// =============================================================================

void route_crossing(int gw, int c, int r, int n, int net, double& x, double& y, double& nx, double& ny)
{
    double mx, my;
    link_mid(r, n, mx, my);
    const double ml = std::sqrt(mx * mx + my * my);
    nx = mx / ml;
    ny = my / ml;
    // The edge's key tile is its WEST (E/W links) or NORTH (S/N links) tile:
    // the same column one row up is the S link's far tile (k_card), so both
    // tiles name one edge, and the wrapped column names it on both sides of
    // the cylinder seam.
    // A ROAD DIAGONAL (BL-1862) is keyed on its NORTH tile too: link 4 (north) names
    // the far tile, link 5 (south) this one — the north tile's south diagonal is exactly
    // the south tile's north one, since the lean flips with the row — on an axis of its
    // own, so it never shares a hash with the same tile's S link.
    int kc = c, kr = r;
    double sgn = 1.0;
    if (n == 1) { kc = c - 1; sgn = -1.0; }
    else if (n == 3) { kr = r - 1; sgn = -1.0; }
    else if (n == 4) { kc = c + road_diagonal_dc(r); kr = r - 1; sgn = -1.0; }
    const int axis = n >= 4 ? 2 : n >= 2 ? 1 : 0;
    const int kw = gw > 0 ? ((kc % gw) + gw) % gw : 0;
    // Along the edge: the key tile's outward normal turned a quarter, so both
    // tiles measure the offset in one direction.
    const double ax = sgn * nx, ay = sgn * ny;
    const double tx = -ay, ty = ax;
    double f = rh01(kw, kr, (net == 2 ? 0xC5A7u : 0xC511u) + static_cast<std::uint32_t>(axis));
    if (net == 1)
        f = f + 0.5 - std::floor(f + 0.5); // half the band from the road's point
    const double u = k_cross_band * (2.0 * f - 1.0);
    x = mx + u * tx;
    y = my + u * ty;
}

double route_piece_out(const route_piece& pc)
{
    return piece_out(pc.tier, pc.flags);
}

road_plan tile_road_plan(const bake_source& s, std::size_t i)
{
    road_plan pl;
    const std::size_t n = static_cast<std::size_t>(s.gw) * s.gh;
    if (i >= n || s.route_links.size() != n || s.inst.of_tile.size() != n)
        return pl;
    const std::int32_t li = s.inst.of_tile[i];
    if (li < 0)
        return pl;
    const tile_installation& ti = s.inst.list[static_cast<std::size_t>(li)];
    if (ti.n_stacks == 0 || ti.settlement.subject != stamp_subject::none)
        return pl;
    const std::uint8_t links = road_links6(s.route_links[i]); // BL-1862: six road links
    if (!links)
        return pl;
    const int r = static_cast<int>(i) / s.gw;
    double ang[k_road_links];
    int deg = 0;
    for (int k = 0; k < k_road_links; ++k)
        if (links & (1u << k))
        {
            // The link's direction (its edge's midpoint), not its crossing
            // point (BL-1291): a road along a row whose two crossings both
            // sit a little north would otherwise send the cluster south, in
            // front of the road, where its standing forms hide it. The
            // route's search keeps the road clear of the disc wherever the
            // crossings fall.
            double mx, my;
            link_mid(r, k, mx, my);
            ang[deg++] = std::atan2(my, mx);
        }
    // The free side: of 24 headings, the one farthest by angle from every
    // link; north first, then alternating either side of it, so a tie prefers
    // the cluster BEHIND the road (the road runs past its front).
    double best = -1.0, th = -kPi * 0.5;
    for (int k = 0; k < 24; ++k)
    {
        const int step = (k + 1) / 2;
        const double cand = -kPi * 0.5 + ((k & 1) ? 1.0 : -1.0) * step * (kPi / 12.0);
        double score = 1e9;
        for (int a = 0; a < deg; ++a)
        {
            double dlt = std::fabs(cand - ang[a]);
            dlt = std::fmod(dlt, 2.0 * kPi);
            if (dlt > kPi) dlt = 2.0 * kPi - dlt;
            score = std::min(score, dlt);
        }
        score = std::round(score * 1e6) / 1e6;
        if (score > best)
        {
            best = score;
            th = cand;
        }
    }
    pl.roaded = true;
    pl.scale  = deg == 1 ? 0.80 : deg == 2 ? 0.70 : 0.60;
    pl.radius = 0.72 * pl.scale;
    const double kappa = std::min(0.30, 0.84 - pl.radius);
    pl.fx = std::cos(th);
    pl.fy = std::sin(th);
    pl.kx = kappa * pl.fx;
    pl.ky = kappa * pl.fy;
    pl.apx = pl.kx - pl.fx * (pl.radius + 0.05);
    pl.apy = pl.ky - pl.fy * (pl.radius + 0.05);
    return pl;
}

void rederive_routes(bake_source& s)
{
    const std::size_t n = static_cast<std::size_t>(s.gw) * s.gh;
    s.road.resize(n, 0);
    s.road_sides.resize(n, 0); // BL-1340
    s.lane.resize(n, 0);
    s.route_links.assign(n, 0);
    s.near_route.assign(n, 0);
    s.route_first.assign(n, 0);
    s.route_count.assign(n, 0);
    s.route_pieces.clear();
    if (n == 0)
        return;
    for (std::size_t i = 0; i < n; ++i)
    {
        const int r = static_cast<int>(i) / s.gw, c = static_cast<int>(i) % s.gw;
        std::uint16_t bits = 0;
        if (s.road[i])
        {
            // BL-1340: the edges, not the neighbours. Six links (BL-1862): the cardinal
            // four in bits 0-3, the two road diagonals packed into bits 8-9.
            const std::uint8_t rl = road_links_of(s, c, r);
            bits |= static_cast<std::uint16_t>(rl & 0x0Fu);
            bits |= static_cast<std::uint16_t>(((rl >> 4) & 0x3u) << 8);
        }
        if (s.lane[i])
            bits |= static_cast<std::uint16_t>(links_of(s.lane, s, c, r, true) << 4);
        s.route_links[i] = bits;
    }
    for (std::size_t i = 0; i < n; ++i)
    {
        s.route_first[i] = static_cast<std::int32_t>(s.route_pieces.size());
        if (s.road[i])
        {
            const road_plan pl = tile_road_plan(s, i);
            tile_pieces(s, i, road_links6(s.route_links[i]), s.road[i], &pl, s.route_pieces);
        }
        if (s.lane[i])
            tile_pieces(s, i, static_cast<std::uint8_t>((s.route_links[i] >> 4) & 0x0Fu),
                        static_cast<std::uint8_t>(0x80u | s.lane[i]), nullptr, s.route_pieces);
        s.route_count[i] = static_cast<std::uint8_t>(
            std::min<std::size_t>(255, s.route_pieces.size() - static_cast<std::size_t>(s.route_first[i])));
    }
    // The cull: a point whose nearest tile is i can be reached only by the
    // pieces of i and its six neighbours — scattered from the route tiles.
    for (std::size_t i = 0; i < n; ++i)
    {
        const std::uint8_t bits = static_cast<std::uint8_t>((s.road[i] ? 1u : 0u) | (s.lane[i] ? 2u : 0u));
        if (!bits)
            continue;
        s.near_route[i] |= bits;
        for (int k = 0; k < 6; ++k)
        {
            const int t = nb_index(s, static_cast<int>(i), k);
            if (t >= 0)
                s.near_route[static_cast<std::size_t>(t)] |= bits;
        }
    }
}

double route_clearance(const bake_source& s, double x, double y)
{
    if (!has_routes(s) || s.route_pieces.empty())
        return 1e9;
    route_hit h;
    query(s, x, y, /*lanes=*/false, h, nullptr, nullptr, /*slack=*/0.6);
    if (h.tile < 0)
        return 1e9;
    return h.clr;
}

// =============================================================================
// The pass
// =============================================================================

void paint_routes(const bake_source& s, const geometry& g, const bake_params& p,
                  int px0, int py0, int pw, int ph, std::uint32_t* out,
                  const std::uint8_t* tag, const std::uint8_t* cover, const float* ground_lift)
{
    if (p.route_strength <= 0.0f || !has_routes(s) || s.route_pieces.empty())
        return;
    const double period = g.gw * kSqrt3;
    const auto periodic_cell = [&](double target, int& cells_out) -> double {
        cells_out = std::max(1, static_cast<int>(std::lround(period / target)));
        return period / cells_out;
    };
    int wear_n, speck_n, wake_n;
    const double wear_c  = periodic_cell(0.32, wear_n);
    const double speck_c = periodic_cell(0.012, speck_n);
    const double wake_c  = periodic_cell(0.24, wake_n);
    const double ns   = nominal_s(g);
    const double pxc  = 1.0 / g.s;          // one actual pixel (edge coverage)
    const bool   fine = ns >= 40.0;         // the rail bed's detail: sleepers, rails, speckle (nominal-keyed)
    const bool   mid  = ns >= 20.0;         // verges, ditches, kerbs
    const double k    = std::clamp(static_cast<double>(p.route_strength), 0.0, 1.0);
    const float  Lx = -0.554700196f, Ly = -0.832050323f; // the NW light every pass uses
    const auto   land = static_cast<std::uint8_t>(bake_source::tile_class::land);
    std::vector<std::pair<int, bool>> drawn_seen; // the tiles this window asked about, and the answer
    const auto drawn_tile = [&](int t) {
        for (const auto& q : drawn_seen)
            if (q.first == t)
                return q.second;
        const bool d = tile_drawn(s, static_cast<std::size_t>(t));
        drawn_seen.emplace_back(t, d);
        return d;
    };

    for (int y = 0; y < ph; ++y)
        for (int x = 0; x < pw; ++x)
        {
            const std::size_t idx = static_cast<std::size_t>(y) * pw + x;
            if (!tag[idx] || cover[idx] == 0)
                continue;
            const bool water = cover[idx] == 100;
            const double qx = (px0 + x + 0.5) / g.s;
            const double qy = (py0 + y + 0.5) / g.s + g.y_min + ground_lift[idx];
            route_hit h;
            int t0 = -1;
            double cx0 = 0.0;
            if (water)
            {
                // BL-1375: WATER CARRIES BOTH MARKS, in the order they lie. The lane's
                // WAKE is the water's own (it is the water disturbed), so it is painted
                // first; a bridge DECK stands over it and is painted after, by the road
                // path below — so a strait that is both a sea lane and a crossing reads
                // as a bridge over a shipping lane rather than one or the other.
                route_hit hl;
                int tl = -1;
                double cl = 0.0;
                query(s, qx, qy, /*lanes=*/true, hl, &tl, &cl);
                if (hl.tile >= 0 && hl.e - hl.out < 0.0)
                {
                    // THE WAKE: a faint, broken, pale trail on the lane's water — at a
                    // thread's width (BL-1257) a soft profile broken along its length; no
                    // edge line or foam flecks, which alias there.
                    const int    lw  = tl % s.gw;
                    const double lbx = qx - cl + kSqrt3 * (lw + (((tl / s.gw) & 1) ? 0.5 : 0.0));
                    std::uint32_t& wdst = out[idx];
                    float wr = static_cast<float>(palette::col_r(wdst));
                    float wg = static_cast<float>(palette::col_g(wdst));
                    float wb = static_cast<float>(palette::col_b(wdst));
                    const double prof = 1.0 - smooth01(hl.hw * 0.4, hl.hw + tier_out(hl.tier), hl.d);
                    const double brk  = smooth01(0.34, 0.62, rnoise(lbx, qy, wake_c, wake_n, 0x3A11u));
                    mixc(wr, wg, wb, 216.0f, 230.0f, 236.0f, 0.26 * prof * brk * k);
                    wdst = palette::col32(std::clamp(static_cast<int>(wr + 0.5f), 0, 255),
                                          std::clamp(static_cast<int>(wg + 0.5f), 0, 255),
                                          std::clamp(static_cast<int>(wb + 0.5f), 0, 255), 255);
                }
            }
            query(s, qx, qy, /*lanes=*/false, h, &t0, &cx0);
            if (h.tile < 0)
                continue;
            // BL-1957: a tile laid from its drawing carries its roads in the drawing.
            if (!p.standing && !water && drawn_tile(h.tile))
                continue;
            if (h.e - h.out >= 0.0)
                continue; // past the chosen piece's reach (its surface, margin and treatment)
            // Absolute position for the noise, from the WRAPPED tile centre.
            const int c0w = t0 % s.gw;
            const double abx = qx - cx0 + kSqrt3 * (c0w + (((t0 / s.gw) & 1) ? 0.5 : 0.0));
            const double aby = qy;

            std::uint32_t& dst = out[idx];
            float r_ = static_cast<float>(palette::col_r(dst));
            float g_ = static_cast<float>(palette::col_g(dst));
            float b_ = static_cast<float>(palette::col_b(dst));
            const float gr = r_, gg = g_, gb = b_; // the ground under the road
            const double d = h.d, hw = h.hw;
            // The surface, anti-aliased as a box filter: the share of this
            // pixel's span across the road that the surface covers. For a
            // surface wider than a pixel this is the familiar one-pixel ramp;
            // for a thread narrower than one (BL-1257: a Track is under 1.5
            // master pixels, and a fraction of one on the far page) it is the
            // thread's true area, not a half-strength pixel-wide line.
            const double cov = std::clamp((std::min(d + 0.5 * pxc, hw) - std::max(d - 0.5 * pxc, -hw)) / pxc, 0.0, 1.0);
            const bool junction = h.covers >= 2;
            const bool lined = !junction && (h.kind == route_piece::curve || h.kind == route_piece::spoke);
            // Verges, ditches and shoulders are ground; over water (BL-1375) the deck
            // carries none of them, so its surface edge is its own.
            const bool edged = !water
                            && (h.kind == route_piece::curve || h.kind == route_piece::spoke);

            // The ground's VISUAL slope under the road (BL-1291): the tile
            // gradient interpolated over the nearest centres plus the hills
            // field, each in the hillshade's units — what the light shows. It
            // lights the surface as the ground is lit (the hillshade's own
            // sign: one NW light), and its cross-fall cuts the road into a
            // slope.
            double L = 1.0, Gx = 0.0, Gy = 0.0;
            {
                double gx = 0.0, gy = 0.0, ws = 0.0, hs = 0.0, bs = 0.0, rs = 0.0;
                int cc = 0, rr0 = 0;
                const int tn = nearest_tile(s, qx, qy, cc, rr0);
                if (tn >= 0)
                {
                    const double ccx = kSqrt3 * (cc + ((rr0 & 1) ? 0.5 : 0.0)), ccy = 1.5 * rr0;
                    for (int kk = -1; kk < 6; ++kk)
                    {
                        const int t = kk < 0 ? tn : nb_index(s, tn, kk);
                        if (t < 0 || s.cls[static_cast<std::size_t>(t)] != land)
                            continue;
                        const double dx = qx - ccx - (kk < 0 ? 0.0 : kNbDx[kk]);
                        const double dy = qy - ccy - (kk < 0 ? 0.0 : kNbDy[kk]);
                        const double w = std::max(0.0, 2.1 - (dx * dx + dy * dy));
                        gx += w * w * s.grad_x[static_cast<std::size_t>(t)];
                        gy += w * w * s.grad_y[static_cast<std::size_t>(t)];
                        hs += w * w * s.height[static_cast<std::size_t>(t)];
                        // Flat land renders flat: the rolling tiles' bias and
                        // the roll weight, as the base hillshade reads them.
                        const double rl = s.roll[static_cast<std::size_t>(t)];
                        bs += w * w * rl * s.relief_bias[static_cast<std::size_t>(t)];
                        rs += w * w * rl;
                        ws += w * w;
                    }
                    if (ws > 0.0)
                    {
                        const double tilt = tilt_weight(p, static_cast<float>(rs / ws));
                        Gx = gx / ws * p.relief_gain * tilt;
                        Gy = gy / ws * p.relief_gain * tilt;
                    }
                }
                // The folds and the hills: the sub-tile relief the eye reads
                // (none on flat ground: no hillside cut on a plain).
                float hx = 0.0f, hy = 0.0f;
                relief_slope(s, g, p, abx, aby, ws > 0.0 ? static_cast<float>(bs / ws) : 0.0f,
                             ws > 0.0 ? static_cast<float>(hs / ws) : 0.0f,
                             ws > 0.0 ? static_cast<float>(rs / ws) : 0.0f, hx, hy);
                Gx += hx;
                Gy += hy;
                // The ground's own shade (bake_window's hillshade term and
                // clamp at the master), so the road is lit as the land is.
                const double rk = 0.8 + 0.2 * std::clamp((nominal_s(g) - 24.0) / 48.0, 0.0, 1.0);
                L = 1.0 + std::clamp(static_cast<double>(p.hillshade_sign) * (Gx * Lx + Gy * Ly),
                                     -static_cast<double>(p.shade_lo) * rk, static_cast<double>(p.shade_hi) * rk);
            }
            const double wear  = 0.92 + 0.16 * rnoise(abx, aby, wear_c, wear_n, 0x3A01u);
            // The speckle is the rail bed's alone: the road tiers are too
            // thin to carry a pixel-scale grain (BL-1257).
            const double speck = fine && h.tier == k_route_rail ? (rspeck(abx, aby, speck_c, speck_n, 0x3A02u) - 0.5) : 0.0;
            // BL-1291: the surface takes a share of the ground it crosses —
            // dust off a dark slope darkens it, a pale plain lifts it — so a
            // road reads as made of the land it runs on, not laid over it.
            // A DECK TAKES NOTHING FROM THE WATER (BL-1375): the share above is dust off
            // the ground a road is cut into, and a bridge is not made of the strait it
            // crosses — so over water the surface keeps its own tier value.
            const double gl  = 0.299 * gr + 0.587 * gg + 0.114 * gb;
            const double env = water ? 1.0 : std::clamp(0.62 + 0.38 * gl / 100.0, 0.70, 1.10);
            const double lit = L * wear * env;

            // THE TREATMENT (BL-1291, RENDERING.md § Roads and sea lanes: the
            // road's tile set): the ground either side of the surface, by the
            // terrain under the pixel. It widens the road's footprint in the
            // ground, never the line: each band is a few master pixels, and
            // its strength is its share of a pixel where a pixel is wider
            // than it (the far page), so a treatment never smears.
            //
            // OVER WATER (BL-1375) there is no ground to treat: the deck's one mark on the
            // water is its SHADOW, cast the way the NW light every pass uses throws it.
            // A verge, a ditch or an embankment on open water would be a bank built on
            // nothing, which is why the branch is a different mark and not a narrower one.
            if (water)
            {
                const double o    = d - hw;
                const double face = h.nx * Lx + h.ny * Ly; // > 0: the side facing the light
                const double side = 0.45 + 0.55 * std::max(0.0, -face);
                const double a = 0.70 * side * smooth01(-pxc, 0.0, o)
                               * (1.0 - smooth01(0.35 * k_deck_sh_w, k_deck_sh_w, o))
                               * std::min(1.0, k_deck_sh_w / pxc);
                mixc(r_, g_, b_, gr * 0.50f, gg * 0.54f, gb * 0.62f, a * k);
            }
            else if (h.flags & route_piece::f_street)
            {
                // A town's street: a kerb line along its edge.
                const double o = d - hw;
                const double a = 0.30 * (1.0 - smooth01(0.4 * k_kerb_w, k_kerb_w, o)) * smooth01(-pxc, 0.0, o);
                mixc(r_, g_, b_, gr * 0.74f, gg * 0.74f, gb * 0.76f, a * std::min(1.0, k_kerb_w / pxc) * k);
            }
            else if (edged)
            {
                // THE EDGE (Ben, 2026-12-21, RENDERING.md § Routes as built things): one
                // treatment per tier, the same on every ground. A Track's lane is sunk between
                // banks, the one facing the light lit and the other in shade; a Road and a
                // Highway run between grass verges; the rail bed's spill is its own surface's.
                const double o  = d - hw;
                const double wv = k_verge_w * treat_scale(h.tier);
                const double band = (1.0 - smooth01(0.45 * wv, wv, o)) * std::min(1.0, wv / pxc);
                const double face = h.nx * Lx + h.ny * Ly; // > 0: the side facing the NW light
                if (h.tier == k_route_track)
                {
                    const double sh = face < 0.0 ? 0.62 : 1.10;
                    mixc(r_, g_, b_, static_cast<float>(gr * sh), static_cast<float>(gg * sh), static_cast<float>(gb * sh * 0.96),
                         0.55 * band * k);
                }
                else if (h.tier != k_route_rail)
                {
                    mixc(r_, g_, b_, static_cast<float>(gr * 0.55 + 96.0 * 0.45 * L), static_cast<float>(gg * 0.55 + 122.0 * 0.45 * L),
                         static_cast<float>(gb * 0.55 + 64.0 * 0.45 * L), 0.55 * band * k);
                    if (mid && h.tier == k_route_road) // the foot of the dry-stone wall at the verge's edge
                    {
                        const double foot = smooth01(0.70 * wv, 0.85 * wv, o) * (1.0 - smooth01(0.85 * wv, wv, o));
                        mixc(r_, g_, b_, 120.0f * static_cast<float>(L), 116.0f * static_cast<float>(L), 106.0f * static_cast<float>(L),
                             0.45 * foot * k);
                    }
                }
            }

            switch (h.tier)
            {
                // THE TIERS (Ben, 2026-12-21, RENDERING.md § Routes as built things): far off
                // each reads by colour and width together - dirt, grey setts, a dark motorway,
                // a brown-grey rail bed, narrow to wide - and close up by its own pattern,
                // which comes in only where the master resolves it.
                case k_route_track:
                {
                    // A sunken lane: packed dirt, two worn ruts close up.
                    double sr = 124.0 * lit, sg = 101.0 * lit, sb = 74.0 * lit;
                    if (lined && ns * 2.0 * hw >= 5.0)
                    {
                        const double rd = std::fabs(d - 0.42 * hw);
                        const double rut = std::clamp((0.18 * hw - rd) / pxc + 0.5, 0.0, 1.0);
                        sr *= 1.0 - 0.22 * rut; sg *= 1.0 - 0.22 * rut; sb *= 1.0 - 0.20 * rut;
                    }
                    mixc(r_, g_, b_, static_cast<float>(sr), static_cast<float>(sg), static_cast<float>(sb), 0.92 * cov * k);
                    break;
                }
                case k_route_road:
                {
                    // Grey setts: a stone grid close up, laid across the road.
                    double sr = 150.0 * lit, sg = 147.0 * lit, sb = 140.0 * lit;
                    if (lined && ns * 2.0 * hw >= 6.0)
                    {
                        const double pa = 0.010, pc = hw / std::max(1.0, std::round(hw / 0.008));
                        const double fa = h.along / pa - std::floor(h.along / pa);
                        const double fc = d / pc - std::floor(d / pc);
                        const double ja = std::clamp((0.12 * pa - std::min(fa, 1.0 - fa) * pa) / pxc + 0.5, 0.0, 1.0);
                        const double jc = std::clamp((0.12 * pc - std::min(fc, 1.0 - fc) * pc) / pxc + 0.5, 0.0, 1.0);
                        const double j = std::max(ja, jc) * (0.9 + 0.2 * speck);
                        sr *= 1.0 - 0.20 * j; sg *= 1.0 - 0.20 * j; sb *= 1.0 - 0.18 * j;
                    }
                    mixc(r_, g_, b_, static_cast<float>(sr), static_cast<float>(sg), static_cast<float>(sb), cov * k);
                    break;
                }
                case k_route_highway:
                {
                    // A motorway: two dark carriageways on a grass median, white edge lines and
                    // a dashed lane line in each where the master resolves them.
                    const double base = 0.96 + 0.08 * wear;
                    double sr = 76.0 * L * env * base, sg = 78.0 * L * env * base, sb = 82.0 * L * env * base;
                    if (lined && ns * 2.0 * hw >= 5.0)
                    {
                        const double med = std::clamp((0.15 * hw - d) / pxc + 0.5, 0.0, 1.0);
                        sr += (92.0 * L - sr) * med; sg += (112.0 * L - sg) * med; sb += (66.0 * L - sb) * med;
                        if (ns * 2.0 * hw >= 9.0)
                        {
                            const double lw = std::max(0.0025, 0.5 / ns);
                            const double e1 = std::clamp((lw - std::fabs(d - 0.20 * hw)) / pxc + 0.5, 0.0, 1.0);
                            const double e2 = std::clamp((lw - std::fabs(d - 0.94 * hw)) / pxc + 0.5, 0.0, 1.0);
                            const double ln = std::clamp((lw - std::fabs(d - 0.57 * hw)) / pxc + 0.5, 0.0, 1.0)
                                            * dashes(h.along, h.half, 0.06, 0.45, pxc);
                            const double w = std::max({ e1, e2, ln });
                            sr += (214.0 - sr) * w; sg += (214.0 - sg) * w; sb += (206.0 - sb) * w;
                        }
                    }
                    mixc(r_, g_, b_, static_cast<float>(sr), static_cast<float>(sg), static_cast<float>(sb), cov * k);
                    break;
                }
                default: // k_route_rail
                {
                    // Electrified double track: two lines on one ballast bed, each its sleepers
                    // and twin rails; the wires and masts stand close up (build_routes).
                    if (mid)
                        mixc(r_, g_, b_, 116.0f * static_cast<float>(L * env), 108.0f * static_cast<float>(L * env),
                             98.0f * static_cast<float>(L * env),
                             0.40 * (1.0 - smooth01(hw, hw + tier_out(h.tier), d)) * k);
                    const double base = 1.0 + 0.36 * speck;
                    double sr = 118.0 * lit * base, sg = 110.0 * lit * base, sb = 100.0 * lit * base;
                    if (ns * 2.0 * hw >= 8.0 && !junction && h.kind != route_piece::yard)
                    {
                        const double td = std::fabs(d - 0.48 * hw); // from the nearer line's middle
                        const double sl = std::clamp((0.36 * hw - td) / pxc + 0.5, 0.0, 1.0)
                                        * dashes(h.along, h.half, 0.030, 0.40, pxc);
                        sr += (78.0 * L * env - sr) * sl; sg += (62.0 * L * env - sg) * sl; sb += (48.0 * L * env - sb) * sl;
                        const double rd = std::fabs(td - 0.20 * hw);
                        const double rw = std::max(0.0022, 0.45 / ns);
                        const double rail = std::clamp((rw - rd) / pxc + 0.5, 0.0, 1.0);
                        sr += (176.0 * L * env - sr) * rail; sg += (180.0 * L * env - sg) * rail; sb += (188.0 * L * env - sb) * rail;
                    }
                    mixc(r_, g_, b_, static_cast<float>(sr), static_cast<float>(sg), static_cast<float>(sb), cov * k);
                    break;
                }
            }
            dst = palette::col32(std::clamp(static_cast<int>(r_ + 0.5f), 0, 255),
                                 std::clamp(static_cast<int>(g_ + 0.5f), 0, 255),
                                 std::clamp(static_cast<int>(b_ + 0.5f), 0, 255), 255);
        }
}

// =============================================================================
// Hash and the partial re-bake
// =============================================================================

namespace {

/// Tiles whose route can change a pixel of the window, as unwrapped columns:
/// the window grown by @p margin canonical units (and the oblique lift above).
template <class F>
void walk_tiles(const bake_source& s, const geometry& g, int px0, int py0, int pw, int ph,
                double margin, F&& f)
{
    const double x0 = px0 / g.s - margin, x1 = (px0 + pw) / g.s + margin;
    const double y0 = py0 / g.s + g.y_min - margin;
    const double y1 = (py0 + ph) / g.s + g.y_min + margin + g.lift;
    const int r_lo = std::max(0, static_cast<int>(std::floor(y0 / 1.5)));
    const int r_hi = std::min(s.gh - 1, static_cast<int>(std::ceil(y1 / 1.5)));
    for (int r = r_lo; r <= r_hi; ++r)
    {
        const double odd = (r & 1) ? 0.5 : 0.0;
        const int c_lo = static_cast<int>(std::floor(x0 / kSqrt3 - odd)) - 1;
        const int c_hi = static_cast<int>(std::ceil(x1 / kSqrt3 - odd)) + 1;
        for (int c = c_lo; c <= c_hi; ++c)
            f(c, r, static_cast<std::size_t>(r) * s.gw + ((c % s.gw) + s.gw) % s.gw);
    }
}

/// The route-dependency reach: a pixel is painted by pieces of tiles within
/// ~1.1 of it, a tree beside a road stands up to ~1.9 above its root, a
/// piece is decided by tiles two rings out (a lane's rung test), and a
/// roaded cluster reaches as far as any structure.
constexpr double k_route_margin = 7.0;

bool same_pieces(const bake_source& a, const bake_source& b, std::size_t i)
{
    const bool ha = has_routes(a), hb = has_routes(b);
    const int na = ha ? a.route_count[i] : 0, nb = hb ? b.route_count[i] : 0;
    if (na != nb)
        return false;
    for (int j = 0; j < na; ++j)
        if (std::memcmp(&a.route_pieces[static_cast<std::size_t>(a.route_first[i] + j)],
                        &b.route_pieces[static_cast<std::size_t>(b.route_first[i] + j)],
                        sizeof(route_piece)) != 0)
            return false;
    return true;
}

bool same_plan(const road_plan& x, const road_plan& y)
{
    return x.roaded == y.roaded && x.kx == y.kx && x.ky == y.ky && x.scale == y.scale;
}

} // namespace

std::uint64_t route_hash(const bake_source& s, const geometry& g, int px0, int py0, int pw, int ph)
{
    if (!has_routes(s) || s.route_pieces.empty())
        return 0; // no route anywhere: nothing to fold
    std::uint64_t h = 0x52A7E5D1C0FFEE11ull;
    bool any = false;
    auto mix = [&h](std::uint64_t v) { h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2); };
    walk_tiles(s, g, px0, py0, pw, ph, k_route_margin, [&](int, int, std::size_t i) {
        if (s.road[i] | s.lane[i] | s.road_sides[i])
        {
            any = true;
            // BL-1375: the SIDE MASK folds in too. A tile's tier alone cannot see a
            // crossing laid on a fresh side at a tier the tile already carried — and a
            // window whose hash does not move is never re-baked, so the new crossing
            // simply never appeared (BL-1340 added the mask and not this).
            mix((static_cast<std::uint64_t>(i) << 32)
                | (static_cast<std::uint64_t>(s.road_sides[i]) << 16)
                | (static_cast<std::uint64_t>(s.road[i]) << 8) | s.lane[i]);
        }
    });
    // No route in reach: nothing to fold, so a window far from every road keeps
    // its hash when roads are laid elsewhere (no needless sweep job).
    return any ? h : 0;
}

int route_patch_boxes(const bake_source& a, const bake_source& b, const geometry& g,
                      const bake_params& p, int px0, int py0, int pw, int ph,
                      std::vector<pixel_rect>& out)
{
    if (a.gw != b.gw || a.gh != b.gh || b.gw <= 0)
        return -1;
    if (!has_routes(a) && !has_routes(b))
        return 0;
    const bool trees = nominal_s(g) >= 40.0 && p.tree_density > 0.0f;
    const auto land = static_cast<std::uint8_t>(bake_source::tile_class::land);
    int n = 0;
    const auto box = [&](double cx, double cy, double x0, double y0, double x1, double y1) {
        out.push_back({ static_cast<int>(std::floor((cx + x0) * g.s)) - 2,
                        static_cast<int>(std::floor((cy + y0 - g.y_min) * g.s)) - 2,
                        0, 0 });
        pixel_rect& r = out.back();
        const int ex = static_cast<int>(std::ceil((cx + x1) * g.s)) + 2;
        const int ey = static_cast<int>(std::ceil((cy + y1 - g.y_min) * g.s)) + 2;
        r.w = ex - r.x0;
        r.h = ey - r.y0;
        ++n;
    };
    // A tree whose root stands within its crown of a road's reach is left out
    // of the stamp, and one whose canopy or shadow stands over the road draws
    // after it (ground_bake.cpp stamp_trees); tree_patch_boxes (BL-1291) boxes
    // exactly the trees of a stand whose root a changed reach band can touch.
    // A structure's reach is rasterised (installation_tile_bounds) once per
    // tile per call, however many changed pieces pass near it: a settle that
    // lays every road at once would otherwise bound each town many times over.
    std::vector<std::int64_t> bounded;
    const auto bound_tile = [&](int col, int row) {
        const std::int64_t key = (static_cast<std::int64_t>(col) << 20) ^ static_cast<std::int64_t>(row);
        if (std::find(bounded.begin(), bounded.end(), key) != bounded.end())
            return;
        bounded.push_back(key);
        int x0, y0, x1, y1;
        for (const bake_source* src : { &a, &b })
            if (installation_tile_bounds(*src, g, p, col, row, x0, y0, x1, y1))
            {
                out.push_back({ x0, y0, x1 - x0, y1 - y0 });
                ++n;
            }
    };
    walk_tiles(b, g, px0, py0, pw, ph, 4.0, [&](int c, int r, std::size_t i) {
        const road_plan pa = has_routes(a) ? tile_road_plan(a, i) : road_plan{};
        const road_plan pb = has_routes(b) ? tile_road_plan(b, i) : road_plan{};
        const bool same = same_pieces(a, b, i);
        const bool pieces_moved = !same;
        const bool plan_moved = !same_plan(pa, pb);
        if (!pieces_moved && !plan_moved)
            return;
        const double cx = kSqrt3 * (c + ((r & 1) ? 0.5 : 0.0)), cy = 1.5 * r;
        // Trees stand only on forest and scrub; a tree a piece can touch roots
        // on the piece's own tile or a neighbour (within ~1.5 of its centre).
        const auto wooded_at = [&](int t) {
            if (t < 0 || b.cls[static_cast<std::size_t>(t)] != land)
                return false;
            const auto cv = static_cast<terrain_cover>(b.cover[static_cast<std::size_t>(t)]);
            return cv == terrain_cover::forest || cv == terrain_cover::scrub;
        };
        // A tile's own stand reaches this far from its centre (the plan_moved
        // box below): roots within 0.9, crowns and shadows past them, the
        // standing canopy lifted up the oblique.
        const double st_side = 0.9 + 0.16 * 1.5;
        const double st_up   = 0.9 + g.lift + 2.85 * 0.16 / g.tilt_sy;
        const double st_down = 0.9 + 0.16 * 1.5;
        bool wooded = false;
        for (int kk = -1; kk < 6 && trees && !wooded; ++kk)
            wooded = wooded_at(kk < 0 ? static_cast<int>(i) : nb_index(b, static_cast<int>(i), kk));
        const auto settled_at = [&](const bake_source& src, int t) {
            if (src.inst.of_tile.size() != src.cls.size() || src.inst.of_tile[static_cast<std::size_t>(t)] < 0)
                return false;
            return src.inst.list[static_cast<std::size_t>(src.inst.of_tile[static_cast<std::size_t>(t)])]
                       .settlement.subject == stamp_subject::settlement;
        };
        if (pieces_moved)
        {
            // The oblique lift a pixel here can be drawn at: the ground's
            // height there is a convex blend of centres within two rings of
            // the tile, so it lies between their least and greatest height.
            double hmax = b.height[i], hmin = b.height[i];
            for (int k1 = 0; k1 < 6; ++k1)
            {
                const int t1 = nb_index(b, static_cast<int>(i), k1);
                if (t1 < 0)
                    continue;
                const double h1 = b.height[static_cast<std::size_t>(t1)];
                hmax = std::max(hmax, h1); hmin = std::min(hmin, h1);
                for (int k2 = 0; k2 < 6; ++k2)
                {
                    const int t2 = nb_index(b, t1, k2);
                    if (t2 < 0)
                        continue;
                    const double h2 = b.height[static_cast<std::size_t>(t2)];
                    hmax = std::max(hmax, h2); hmin = std::min(hmin, h2);
                }
            }
            const double hl = std::clamp(hmax, 0.0, 1.0) * g.lift; // drawn this far up at most
            const double hs = std::clamp(hmin, 0.0, 1.0) * g.lift; // and at least this far
            for (const bake_source* src : { &a, &b })
            {
                if (!has_routes(*src))
                    continue;
                const int cnt = src->route_count[i];
                for (int j = 0; j < cnt; ++j)
                {
                    const route_piece& pc = src->route_pieces[static_cast<std::size_t>(src->route_first[i] + j)];
                    const double reach = tier_hw(pc.tier) * 1.5 + piece_out(pc.tier, pc.flags);
                    // Only a road clears trees (a lane lies on open water),
                    // and only where trees grow.
                    const bool road = (pc.tier & 0x80u) == 0 && wooded;
                    // One box per half (a bend's two halves box far tighter
                    // than the whole curve), grown by the reach, the lift and
                    // the trees.
                    constexpr int mid = route_piece::k_pts / 2;
                    for (int half = 0; half < 2; ++half)
                    {
                        const int k0 = half ? mid : 0, k1 = half ? route_piece::k_pts - 1 : mid;
                        double x0 = pc.x[k0], x1 = pc.x[k0], y0 = pc.y[k0], y1 = pc.y[k0];
                        for (int k = k0 + 1; k <= k1; ++k)
                        {
                            x0 = std::min(x0, static_cast<double>(pc.x[k])); x1 = std::max(x1, static_cast<double>(pc.x[k]));
                            y0 = std::min(y0, static_cast<double>(pc.y[k])); y1 = std::max(y1, static_cast<double>(pc.y[k]));
                        }
                        box(cx, cy, x0 - reach, y0 - reach - hl, x1 + reach, y1 + reach - hs);
                        if (!road)
                            continue;
                        // The trees it clears, restores or now stands under
                        // (BL-1291): the stand's own trees whose root the
                        // half's reach band can touch, each boxed exactly
                        // (tree_patch_boxes), on this tile and its ring.
                        for (int kk = -1; kk < 6; ++kk)
                        {
                            if (!wooded_at(kk < 0 ? static_cast<int>(i) : nb_index(b, static_cast<int>(i), kk)))
                                continue;
                            const double ox = kk < 0 ? 0.0 : kNbDx[kk], oy = kk < 0 ? 0.0 : kNbDy[kk];
                            const int    tr  = r + (kk < 0 ? 0 : static_cast<int>(std::lround(oy / 1.5)));
                            const int    tc  = static_cast<int>(std::lround((cx + ox) / kSqrt3 - ((tr & 1) ? 0.5 : 0.0)));
                            n += tree_patch_boxes(b, g, p, tc, tr, x0 - reach - ox, y0 - reach - oy,
                                                  x1 + reach - ox, y1 + reach - oy, out);
                        }
                    }
                }
            }
            // A town's blocks keep off the road: every town tile the pieces
            // pass near re-lays its blocks.
            for (int kk = -1; kk < 6; ++kk)
            {
                const int t = kk < 0 ? static_cast<int>(i) : nb_index(b, static_cast<int>(i), kk);
                if (t < 0 || !(settled_at(a, t) || settled_at(b, t)))
                    continue;
                // The neighbour's row and UNWRAPPED column: its centre beside ours.
                const int    tr  = r + (kk < 0 ? 0 : static_cast<int>(std::lround(kNbDy[kk] / 1.5)));
                const double ncx = cx + (kk < 0 ? 0.0 : kNbDx[kk]);
                const int ncol = static_cast<int>(std::lround(ncx / kSqrt3 - ((tr & 1) ? 0.5 : 0.0)));
                bound_tile(ncol, tr);
            }
        }
        if (plan_moved)
            bound_tile(c, r);
        // The tile's own trees, when its cluster moved (a roaded cluster's
        // disc clears them).
        if (plan_moved && trees && wooded_at(static_cast<int>(i)))
        {
            box(cx, cy, -st_side, -st_up, st_side, st_down);
        }
    });
    return n;
}

} // namespace ui::ground
