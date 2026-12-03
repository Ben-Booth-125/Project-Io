// space_reach_census.cpp - BL-1789 (space reach budget). A MEASUREMENT, not a gate: what can
// each hull reach on the best kit each Early Space ring opens, against the home moon?
//
// docs/military/SPACE_FLEETS.md § Thrust - the Δv budget; docs/economy/SPACE_ASSETS.md § The
// orbital graph. Ben's space playtest (2026-12-02): the cheapest Frigate cannot reach the home
// moon's low orbit, and a passenger Lander idle in home low orbit cannot manoeuvre to the moon.
//
// Per seed (default: the 16 of docs/generation/seed_library.json) the world is generated in
// full (`make_hard_coded_world`; a stopped generation carries no moon), and the graph is read
// at its DEFAULT dials (`orbital_graph_params{}`, as every caller reads it). The moon is the
// lowest-id body of type moon whose parent is the home body. Three path figures:
//   A  home low orbit -> moon low orbit
//   B  home low orbit -> moon surface
//   C  moon surface   -> home low orbit (the trip back)
// and the moon's own climb (surface -> its low orbit).
//
// Per hull x ring (1..4): the BEST design the ring opens - every item whose key's node sits at
// that ring or inside it (the ring read off early_space_tree_data.hpp, never hard-coded; a bay
// carries no key and opens with its hull), drive x tanks chosen for the most Δv, every other
// slot filled with its lightest legal item. A hull whose own key sits outside the ring is
// printed LOCKED with the kit it would carry, so a later ring's numbers can be read early.
// Δv empty is the catalogue's `dv_capacity` (full tank, empty hold); laden is the same tank
// with the bay's whole cargo aboard (passengers carry no mass in space_units.cpp, so a
// passenger bay's laden figure equals its empty one). Verdicts, each "does the full tank pay":
//   A    reach the moon's low orbit
//   B    reach the moon's surface (Lander only may land; others print '-')
//   LR   land and climb back to the moon's low orbit   (B + moon climb)
//   RT   land and come home to home low orbit           (B + C)
// The Lander is printed twice: with its lightest bay (cargo) and with the passenger bay the
// playtest flew (drive.chemical/tanks.extended/bay.passenger is a row of its own: `pt`).
//
// VARIANTS. `--variant name:key=val,...` re-runs the arithmetic with catalogue figures
// overridden IN THE HARNESS ONLY (src is never touched): keys tank_std, tank_ext, ve_chem,
// ve_ntr, mass_chem, mass_ntr, and the graph dials lh (low_high_fraction), hl
// (high_lagrange_fraction), hop (lagrange_hop_fraction), cc (climb_mass_coeff). Used to size a
// data-change proposal with before/after rows.
//
// Asserts nothing about magnitudes. One invariant: the same seed generated twice gives the
// same path figures (--replay).
//
//   build_gen/verify/space_reach_census.exe [--seeds a,b,c] [--variant n:k=v,...]... [--replay]
//
// Build: node tools/verify/build_harness.js space_reach_census. Run from the repo root.

#include "world/early_space_tree_data.hpp"
#include "world/hard_coded_world.hpp"
#include "world/orbital_graph.hpp"
#include "world/space_units.hpp"
#include "world/world.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace {

const std::vector<uint32_t> k_library = {0, 46, 7, 3, 29, 92, 2, 54, 17, 27, 31, 22, 13, 64, 63, 60};

/// The Early Space ring whose node carries mechanic @p key; 0 for an empty key (opens with the
/// hull); 99 when no node carries it.
int ring_of_key(std::string_view key)
{
    if (key.empty())
        return 0;
    for (const io::es::effect& e : io::es::effects)
        if (e.kind == io::es::effect_kind::mechanic && key == e.target)
            return io::es::nodes[static_cast<std::size_t>(e.node)].ring;
    return 99;
}

struct overrides
{
    std::string name = "shipped";
    std::map<std::string, float> v;
};

/// One catalogue item's figures, overridden.
struct item_fig
{
    float mass, exhaust, tank, cargo;
};

item_fig fig_of(const overrides& o, std::size_t id)
{
    const space_item& it = space_item_catalogue()[id];
    item_fig f{it.mass, it.exhaust, it.tank, it.cargo};
    auto take = [&](const char* k, float& dst) {
        const auto x = o.v.find(k);
        if (x != o.v.end())
            dst = x->second;
    };
    const std::string id_s = it.id;
    if (id_s == "tanks.standard")        take("tank_std", f.tank);
    if (id_s == "tanks.extended")        take("tank_ext", f.tank);
    if (id_s == "drive.chemical")        { take("ve_chem", f.exhaust); take("mass_chem", f.mass); }
    if (id_s == "drive.nuclear_thermal") { take("ve_ntr", f.exhaust);  take("mass_ntr", f.mass); }
    return f;
}

struct design_eval
{
    bool        ok = false;
    std::string kit;
    float       dry = 0, tank = 0, ve = 0, cargo = 0, dv_empty = 0, dv_laden = 0;
};

/// Best design of hull @p h at @p ring. @p force_bay: a catalogue id the bay must hold (or -1).
/// @p force_drive / @p force_tanks likewise (the playtest's own design).
design_eval best_design(space_hull h, int ring, const overrides& o, int force_bay = -1,
                        int force_drive = -1, int force_tanks = -1)
{
    const auto& cat = space_item_catalogue();
    const auto& hs  = space_hull_table()[static_cast<std::size_t>(h)];
    auto fits = [&](std::size_t id, space_unit_slot s) {
        const space_item& it = cat[id];
        return it.slot == s && (it.hull_mask & (1u << static_cast<unsigned>(h))) != 0
            && ring_of_key(it.key) <= ring;
    };
    // Fixed slots: lightest legal item (catalogue order breaks a tie).
    float fixed_mass = hs.mass, cargo = 0.0f;
    std::string fixed_kit;
    for (std::size_t s = 0; s < space_unit_slot_count; ++s)
    {
        const auto slot = static_cast<space_unit_slot>(s);
        if (slot == space_unit_slot::drive || slot == space_unit_slot::tanks || !space_hull_has_slot(h, slot))
            continue;
        int pick = -1;
        if (slot == space_unit_slot::bay && force_bay >= 0)
            pick = force_bay;
        else
            for (std::size_t id = 0; id < cat.size(); ++id)
                if (fits(id, slot) && (pick < 0 || fig_of(o, id).mass < fig_of(o, static_cast<std::size_t>(pick)).mass))
                    pick = static_cast<int>(id);
        if (pick < 0)
            return {};
        fixed_mass += fig_of(o, static_cast<std::size_t>(pick)).mass;
        cargo      += fig_of(o, static_cast<std::size_t>(pick)).cargo;
        fixed_kit  += std::string("/") + cat[static_cast<std::size_t>(pick)].id;
    }
    design_eval best;
    for (std::size_t d = 0; d < cat.size(); ++d)
    {
        if (force_drive >= 0 ? d != static_cast<std::size_t>(force_drive) : !fits(d, space_unit_slot::drive))
            continue;
        for (std::size_t t = 0; t < cat.size(); ++t)
        {
            if (force_tanks >= 0 ? t != static_cast<std::size_t>(force_tanks) : !fits(t, space_unit_slot::tanks))
                continue;
            const item_fig fd = fig_of(o, d), ft = fig_of(o, t);
            design_eval e;
            e.ok    = true;
            e.dry   = fixed_mass + fd.mass + ft.mass;
            e.tank  = ft.tank;
            e.ve    = fd.exhaust;
            e.cargo = cargo;
            e.dv_empty = static_cast<float>(e.ve * std::log((e.dry + e.tank) / e.dry));
            e.dv_laden = static_cast<float>(e.ve * std::log((e.dry + cargo + e.tank) / (e.dry + cargo)));
            e.kit = std::string(cat[d].id) + "/" + cat[t].id + fixed_kit;
            if (!best.ok || e.dv_empty > best.dv_empty)
                best = e;
        }
    }
    return best;
}

struct paths
{
    bool   ok = false;
    double a = 0, b = 0, c = 0, moon_climb = 0, home_climb = 0;
    std::string moon_name;
};

orbital_graph_params graph_of(const overrides& o)
{
    orbital_graph_params gp{};
    auto take = [&](const char* k, double& dst) {
        const auto x = o.v.find(k);
        if (x != o.v.end())
            dst = x->second;
    };
    take("lh", gp.low_high_fraction);
    take("hl", gp.high_lagrange_fraction);
    take("hop", gp.lagrange_hop_fraction);
    take("cc", gp.climb_mass_coeff);
    return gp;
}

paths read_paths_on(const world& w, const orbital_graph_params& gp)
{
    paths p;
    entity_id moon = null_entity;
    for (const auto& [id, b] : w.bodies) // ascending
        if (b.type == body_type::moon && b.parent == w.home_body)
        {
            moon = id;
            p.moon_name = b.name;
            break;
        }
    if (moon == null_entity)
        return p;
    using K = orbital_node_kind;
    const orbital_path_result ra = orbital_path(w, gp, {w.home_body, K::low_orbit}, {moon, K::low_orbit});
    const orbital_path_result rb = orbital_path(w, gp, {w.home_body, K::low_orbit}, {moon, K::surface});
    const orbital_path_result rc = orbital_path(w, gp, {moon, K::surface}, {w.home_body, K::low_orbit});
    p.ok = ra.ok && rb.ok && rc.ok;
    p.a = ra.dv;
    p.b = rb.dv;
    p.c = rc.dv;
    p.moon_climb = orbital_climb_dv(w, gp, moon);
    p.home_climb = orbital_climb_dv(w, gp, w.home_body);
    return p;
}

struct tally
{
    int seeds = 0, a = 0, b = 0, lr = 0, rt = 0, la = 0, lb = 0, llr = 0, lrt = 0;
};

const char* yn(bool v) { return v ? "Y" : "n"; }

int item_index(const char* id)
{
    const auto& cat = space_item_catalogue();
    for (std::size_t i = 0; i < cat.size(); ++i)
        if (std::strcmp(cat[i].id, id) == 0)
            return static_cast<int>(i);
    return -1;
}

} // namespace

int main(int argc, char** argv)
{
    std::vector<uint32_t> seeds = k_library;
    std::vector<overrides> variants(1);
    bool replay = false;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--seeds") == 0 && i + 1 < argc)
        {
            seeds.clear();
            for (char* s = std::strtok(argv[++i], ","); s; s = std::strtok(nullptr, ","))
                seeds.push_back(static_cast<uint32_t>(std::strtoul(s, nullptr, 10)));
        }
        else if (std::strcmp(argv[i], "--variant") == 0 && i + 1 < argc)
        {
            overrides o;
            std::string spec = argv[++i];
            const auto colon = spec.find(':');
            o.name = spec.substr(0, colon);
            std::string rest = colon == std::string::npos ? "" : spec.substr(colon + 1);
            std::size_t pos = 0;
            while (pos < rest.size())
            {
                std::size_t comma = rest.find(',', pos);
                if (comma == std::string::npos) comma = rest.size();
                const std::string kv = rest.substr(pos, comma - pos);
                const auto eq = kv.find('=');
                if (eq != std::string::npos)
                    o.v[kv.substr(0, eq)] = std::strtof(kv.substr(eq + 1).c_str(), nullptr);
                pos = comma + 1;
            }
            variants.push_back(o);
        }
        else if (std::strcmp(argv[i], "--replay") == 0)
            replay = true;
    }

    std::printf("== space_reach_census (BL-1789) ==\n");
    std::printf("rings (Early Space): ");
    for (const auto& it : space_item_catalogue())
        std::printf("%s=%d ", it.id, ring_of_key(it.key));
    std::printf("\nhulls: ");
    for (const auto& hs : space_hull_table())
        std::printf("%s=%d ", hs.name, ring_of_key(hs.key));
    std::printf("\n\n");

    // per variant: (seed, paths)
    std::vector<std::vector<std::pair<uint32_t, paths>>> vpaths(variants.size());
    int replay_fail = 0;
    for (const uint32_t s : seeds)
    {
        world_params wp;
        wp.seed = s;
        const world w = make_hard_coded_world(wp);
        for (std::size_t vi = 0; vi < variants.size(); ++vi)
            vpaths[vi].emplace_back(s, read_paths_on(w, graph_of(variants[vi])));
        const paths p = vpaths[0].back().second;
        if (replay)
        {
            world_params wq;
            wq.seed = s;
            const world w2 = make_hard_coded_world(wq);
            const paths q = read_paths_on(w2, orbital_graph_params{});
            if (q.a != p.a || q.b != p.b || q.c != p.c)
                ++replay_fail;
        }
        std::printf("PATH seed %3u moon=%-12s ok=%d home_climb=%.3f moon_climb=%.3f  A(homeLO->moonLO)=%.3f "
                    "B(homeLO->moonSurf)=%.3f C(moonSurf->homeLO)=%.3f  LR=B+climb=%.3f RT=B+C=%.3f\n",
                    s, p.moon_name.c_str(), p.ok ? 1 : 0, p.home_climb, p.moon_climb, p.a, p.b, p.c,
                    p.b + p.moon_climb, p.b + p.c);
        std::fflush(stdout);
    }
    std::printf("\n");

    const int pax = item_index("bay.passenger");
    const int chem = item_index("drive.chemical");
    const int ext = item_index("tanks.extended");
    struct row_kind { const char* label; space_hull h; int bay, drive, tanks; };
    const std::vector<row_kind> kinds = {
        {"hauler",     space_hull::hauler,  -1, -1, -1},
        {"lander",     space_hull::lander,  -1, -1, -1},
        {"lander/pax", space_hull::lander,  pax, -1, -1},
        {"lander/pt",  space_hull::lander,  pax, chem, ext},
        {"tug",        space_hull::tug,     -1, -1, -1},
        {"frigate",    space_hull::frigate, -1, -1, -1},
        {"cruiser",    space_hull::cruiser, -1, -1, -1},
    };

    for (std::size_t vi = 0; vi < variants.size(); ++vi)
    {
        const overrides& o = variants[vi];
        const auto& world_paths = vpaths[vi];
        std::printf("######## variant %s", o.name.c_str());
        for (const auto& [k, v] : o.v) std::printf(" %s=%.3f", k.c_str(), v);
        std::printf("\n");
        std::map<std::pair<int, int>, tally> sum; // (kind, ring)
        for (std::size_t ki = 0; ki < kinds.size(); ++ki)
        {
            const row_kind& k = kinds[ki];
            const bool lander = k.h == space_hull::lander;
            const int hull_ring = ring_of_key(space_hull_table()[static_cast<std::size_t>(k.h)].key);
            for (int ring = 1; ring <= 4; ++ring)
            {
                const design_eval d = best_design(k.h, ring, o, k.bay, k.drive, k.tanks);
                if (!d.ok)
                {
                    std::printf("DESIGN %-10s ring %d  no kit (a slot has no item open)\n", k.label, ring);
                    continue;
                }
                std::printf("DESIGN %-10s ring %d %s %s  dry=%.1f tank=%.1f ve=%.1f cargo=%.1f  dv empty=%.3f laden=%.3f\n",
                            k.label, ring, hull_ring <= ring ? "open  " : "LOCKED", d.kit.c_str(), d.dry, d.tank,
                            d.ve, d.cargo, d.dv_empty, d.dv_laden);
                tally& t = sum[{static_cast<int>(ki), ring}];
                for (const auto& [s, p] : world_paths)
                {
                    if (!p.ok) continue;
                    ++t.seeds;
                    const double lr = p.b + p.moon_climb, rt = p.b + p.c;
                    const bool a = d.dv_empty >= p.a, b = lander && d.dv_empty >= p.b,
                               l = lander && d.dv_empty >= lr, r = lander && d.dv_empty >= rt;
                    const bool la = d.dv_laden >= p.a, lb = lander && d.dv_laden >= p.b,
                               ll = lander && d.dv_laden >= lr, lrr = lander && d.dv_laden >= rt;
                    t.a += a; t.b += b; t.lr += l; t.rt += r;
                    t.la += la; t.lb += lb; t.llr += ll; t.lrt += lrr;
                    std::printf("ROW seed %3u %-10s ring %d %s dv %.2f/%.2f  A %.2f %s/%s  B %.2f %s/%s  LR %.2f %s/%s  RT %.2f %s/%s\n",
                                s, k.label, ring, hull_ring <= ring ? "open  " : "LOCKED", d.dv_empty, d.dv_laden,
                                p.a, yn(a), yn(la), p.b, lander ? yn(b) : "-", lander ? yn(lb) : "-",
                                lr, lander ? yn(l) : "-", lander ? yn(ll) : "-",
                                rt, lander ? yn(r) : "-", lander ? yn(lrr) : "-");
                }
            }
        }
        std::printf("\nSUMMARY variant %s  (seeds reaching, empty/laden; LOCKED = hull not yet open at that ring)\n", o.name.c_str());
        std::printf("  %-10s ring  state    dv_empty  dv_laden    A       B       LR      RT\n", "hull");
        for (std::size_t ki = 0; ki < kinds.size(); ++ki)
            for (int ring = 1; ring <= 4; ++ring)
            {
                const auto it = sum.find({static_cast<int>(ki), ring});
                if (it == sum.end()) continue;
                const tally& t = it->second;
                const design_eval d = best_design(kinds[ki].h, ring, o, kinds[ki].bay, kinds[ki].drive, kinds[ki].tanks);
                const int hull_ring = ring_of_key(space_hull_table()[static_cast<std::size_t>(kinds[ki].h)].key);
                const bool lander = kinds[ki].h == space_hull::lander;
                char bb[16], lr[16], rt[16];
                std::snprintf(bb, sizeof bb, "%d/%d", t.b, t.lb);
                std::snprintf(lr, sizeof lr, "%d/%d", t.lr, t.llr);
                std::snprintf(rt, sizeof rt, "%d/%d", t.rt, t.lrt);
                std::printf("  %-10s %d     %-7s  %7.2f   %7.2f    %2d/%-2d   %-6s  %-6s  %-6s (of %d)\n",
                            kinds[ki].label, ring, hull_ring <= ring ? "open" : "LOCKED", d.dv_empty, d.dv_laden,
                            t.a, t.la, lander ? bb : "-", lander ? lr : "-", lander ? rt : "-", t.seeds);
            }
        std::printf("\n");
    }
    if (replay)
        std::printf("REPLAY %s (%d seed(s) differ)\n", replay_fail == 0 ? "PASS" : "FAIL", replay_fail);
    return replay_fail == 0 ? 0 : 1;
}
