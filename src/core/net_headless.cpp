#include "net_headless.hpp"

#include "net_session.hpp"
#include "net_transport.hpp"
#include "save_game.hpp" // save_game_version: the handshake's second save-stream word
#include "sim_loop.hpp"

#include "scripting/lua_state.hpp"
#include "world/campaign_settle.hpp"
#include "world/corp_command.hpp"
#include "world/digitisation_tree_data.hpp"
#include "world/finish_campaign_world.hpp"
#include "world/hard_coded_world.hpp"
#include "world/orbital_system.hpp"
#include "world/recipe_registry.hpp"
#include "world/spawn_seat.hpp"
#include "world/works_roster.hpp"
#include "world/world.hpp"
#include "world/world_gen_config.hpp"
#include "world/world_save.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace net
{
namespace
{

using clk = std::chrono::steady_clock;

// --- the seeded generator (tools/verify/lockstep_twin.cpp's, over a named nation) ---

std::uint64_t splitmix64(std::uint64_t x)
{
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

/// One draw keyed (seed, step, i, salt) - keyed, never sequenced.
std::uint64_t draw(std::uint32_t seed, std::uint32_t step, int i, std::uint32_t salt)
{
    std::uint64_t k = splitmix64(0x1877u ^ (static_cast<std::uint64_t>(seed) << 32));
    k = splitmix64(k ^ static_cast<std::uint64_t>(step));
    k = splitmix64(k ^ (static_cast<std::uint64_t>(static_cast<std::uint32_t>(i)) << 20));
    return splitmix64(k ^ salt);
}

template <class M>
std::vector<entity_id> sorted_keys(const M& m)
{
    std::vector<entity_id> v;
    v.reserve(m.size());
    for (const auto& kv : m)
        v.push_back(kv.first);
    std::sort(v.begin(), v.end());
    return v;
}

/// Commands nation @p me may send as itself, READ-ONLY off @p w.
std::vector<corp_command> propose_commands(const world& w, entity_id me, std::uint32_t seed,
                                           std::uint32_t step, int count)
{
    std::vector<corp_command> out;
    const auto nit = w.nations.find(me);
    if (nit == w.nations.end())
        return out;
    std::vector<entity_id> assets = nit->second.state_assets;
    std::sort(assets.begin(), assets.end());
    std::vector<entity_id> others;
    for (const entity_id n : sorted_keys(w.nations))
        if (n != me && !w.nations.at(n).ended)
            others.push_back(n);
    std::vector<entity_id> my_units;
    for (const entity_id u : sorted_keys(w.units))
        if (w.units.at(u).owner == me)
            my_units.push_back(u);

    for (int i = 0; i < count; ++i)
    {
        corp_command c;
        c.corp      = me;
        c.as_nation = me;
        const std::uint64_t r = draw(seed, step, i, 0xA1u);
        const std::uint64_t a = draw(seed, step, i, 0xB2u);
        switch (r % 8)
        {
        case 0:
            c.verb  = corp_verb::set_tax_tier;
            c.order = 1u + static_cast<std::uint32_t>(a % 5u);
            break;
        case 1:
            c.verb     = corp_verb::set_trade_reserve;
            c.quantity = static_cast<float>(a % 9u);
            break;
        case 2:
        case 3:
        {
            if (assets.empty())
                continue;
            const entity_id b   = assets[a % assets.size()];
            const auto      bit = w.buildings.find(b);
            if (bit == w.buildings.end())
                continue;
            c.verb    = bit->second.decommissioned ? corp_verb::resume : corp_verb::idle;
            c.subject = b;
            break;
        }
        case 4:
            if (a % 4u == 0u)
            {
                c.verb  = corp_verb::unqueue_research;
                c.order = unqueue_last;
            }
            else
            {
                c.verb  = corp_verb::queue_research;
                c.order = static_cast<std::uint32_t>(a % static_cast<std::uint64_t>(io::dg::node_count));
            }
            break;
        case 5:
            if (others.empty())
                continue;
            c.verb         = corp_verb::set_embargo;
            c.counterparty = others[a % others.size()];
            c.order        = static_cast<std::uint32_t>((a >> 17) & 1u);
            break;
        case 6:
        {
            if (my_units.size() < 2)
                continue;
            const entity_id u  = my_units[a % my_units.size()];
            const entity_id to = my_units[(a >> 21) % my_units.size()];
            c.verb    = corp_verb::march_unit;
            c.subject = u;
            c.tile    = w.units.at(to).position;
            break;
        }
        default:
            if (my_units.empty())
                continue;
            c.verb    = corp_verb::halt_unit;
            c.subject = my_units[a % my_units.size()];
            break;
        }
        out.push_back(c);
    }
    return out;
}

/// At most one time command per side per step: pause now and then, resume half
/// the steps it finds the session paused, change speed now and then.
bool propose_time(const session_time& clock, std::uint32_t seed, std::uint32_t step,
                  time_command& out)
{
    const std::uint64_t r = draw(seed, step, 99, 0xC3u);
    if (clock.paused)
    {
        if (r % 2u != 0u)
            return false;
        out = {time_kind::resume, 0};
        return true;
    }
    switch (r % 24u)
    {
        case 0: out = {time_kind::pause, 0}; return true;
        case 1:
        case 2: out = {time_kind::set_speed, static_cast<std::uint8_t>(1u + (r >> 8) % 5u)}; return true;
        default: return false;
    }
}

// --- the world: built on the host, received by a client ----------------------------------

struct built_world
{
    recipe_registry        reg;
    world                  w;
    entity_id              host_nation = null_entity;
    std::vector<entity_id> seat_pool;   ///< majors in seat-ranking order (host only)
};

/// The registry both sides load from the same scripts (the client needs it to
/// apply sets; it never builds a world).
void load_registry(recipe_registry& reg, world_gen_config* cfg_out, works_registry* works_out)
{
    lua_state lua;
    lua.load("scripts/world_gen.lua");
    if (cfg_out)
        cfg_out->load_from_lua(lua);
    lua.load("scripts/works.lua");
    if (works_out)
        works_out->load_from_lua(lua);
    lua.load("scripts/recipes.lua");
    lua.load("scripts/economy.lua");
    reg.load_from_lua(lua);
}

std::unique_ptr<built_world> build_world(const headless_args& a)
{
    const clk::time_point t0 = clk::now();
    auto             bw = std::make_unique<built_world>();
    world_gen_config cfg{};
    works_registry   works;
    load_registry(bw->reg, &cfg, &works);

    world_params params{};
    params.seed = a.world_seed;
    generation_report rep;
    bw->w = make_hard_coded_world(params, &rep, cfg, /*progress=*/nullptr, &works);
    const finish_campaign_result fin =
        finish_campaign_world(bw->w, rep, bw->reg, params, cfg, /*progress=*/nullptr);

    // The seat: by the session's draw seed when one is pinned (STARTUP.md § The
    // seat, BL-1876), else the world-seed draw the autostart paths take.
    if (a.draw_seed_set)
    {
        const spawn_seat_result ranked = rank_spawn_candidates(bw->w, fin.search.winner_score);
        const entity_id         seat   = draw_spawn_seat(ranked, a.draw_seed);
        if (seat == null_entity || !repoint_player(bw->w, seat))
            std::fprintf(stderr, "[net] the draw seed %u seated nobody\n", a.draw_seed);
    }
    else
        (void)seat_player_corporation(bw->w, a.world_seed, fin.search.winner_score);
    bw->host_nation = bw->w.player_entity;

    // The pool joiners are seated from. A test convenience, in seat-ranking
    // order; the lobby's random draw per joiner is BL-1879's.
    const spawn_seat_result ranked = rank_spawn_candidates(bw->w, fin.search.winner_score);
    for (const spawn_seat_candidate& c : ranked.candidates)
        if (c.nation != bw->host_nation)
            bw->seat_pool.push_back(c.nation);

    std::printf("[net] world built in %.1f s: seed %u, draw seed %s%u, %zu nations, host seat %u, "
                "%zu majors pooled; start state_hash %016llX\n",
                std::chrono::duration<double>(clk::now() - t0).count(), a.world_seed,
                a.draw_seed_set ? "" : "(world draw) ", a.draw_seed, bw->w.nations.size(),
                static_cast<unsigned>(bw->host_nation), bw->seat_pool.size(),
                static_cast<unsigned long long>(bw->w.state_hash(bw->w.current_day_tick)));
    std::fflush(stdout);
    return bw;
}

bytes snapshot_bytes(const world& w)
{
    std::ostringstream os(std::ios::binary);
    write_world_snapshot(w, os);
    const std::string s = os.str();
    return bytes(s.begin(), s.end());
}

/// Load @p snap into a fresh world and check it reproduces the host's boundary.
/// False (and @p out untouched) when the bytes do not read or the loaded world's
/// state_hash differs from the header's: a client cannot play on a world it
/// cannot prove is the host's.
bool load_snapshot(const snapshot_header& h, const bytes& snap, world& out, recipe_registry& reg)
{
    world w;
    std::istringstream is(std::string(snap.begin(), snap.end()), std::ios::binary);
    if (!read_world_snapshot(w, is))
    {
        std::fprintf(stderr, "[net] join: the host's snapshot does not read (%zu bytes)\n", snap.size());
        return false;
    }
    // The two counters the snapshot stream does not carry (lockstep_twin's join).
    w.current_econ_tick = h.econ_tick;
    w.current_day_tick  = h.day_tick;
    const std::uint64_t got = w.state_hash(w.current_day_tick);
    if (got != h.state_hash)
    {
        std::fprintf(stderr, "[net] join: the loaded snapshot hashes %016llX, the host's boundary %016llX\n",
                     static_cast<unsigned long long>(got), static_cast<unsigned long long>(h.state_hash));
        return false;
    }
    out = std::move(w);
    // Review fix (2026-12-13): the registry's era is not in the snapshot either.
    // finish_campaign_world sets it on the host; a client that never builds the
    // world must set it from the loaded world, exactly as the app's load does
    // (app.cpp, BL-1101), or upkeep and the scorer read another basket and the
    // client diverges on its first economy tick.
    reg.set_era(campaign_band_from_world(out));
    return true;
}

// --- one session step -------------------------------------------------------------------

constexpr std::uint64_t k_econ_sim_steps =
    static_cast<std::uint64_t>(sim_loop::econ_tick_days) * sim_loop::sim_ticks_per_day;

/// What both sides do at a step boundary with that step's set, identically:
/// apply it (commands, then the clock), and - unless the session is paused -
/// release the stall by one economy tick and run that tick as the app's live
/// econ boundary does (orbits over the month, the day mirrored, run_settle_tick).
struct stepper
{
    built_world& bw;
    sim_loop     clock;           ///< counters only; held at its step limit between releases
    session_time time;
    int          econ_done   = 0;
    int          first_live  = 0;
    std::FILE*   log         = nullptr;
    int          applied_sum = 0;
    int          double_time_steps = 0; ///< steps whose set held two or more time commands
    std::uint64_t last_hash  = 0;

    explicit stepper(built_world& b, const std::string& log_path) : bw(b)
    {
        clock.set_speed(0);       // the clock is moved only by advance_days below
        clock.set_step_limit(0);  // held until the first set is applied
        first_live = bw.w.current_econ_tick + 1;
        if (!log_path.empty())
            log = std::fopen(log_path.c_str(), "wb");
        log_start();
    }
    ~stepper()
    {
        if (log)
            std::fclose(log);
    }

    void log_start()
    {
        last_hash = bw.w.state_hash(bw.w.current_day_tick);
        if (log)
        {
            std::fprintf(log, "start econ %d hash %016llX\n", bw.w.current_econ_tick,
                         static_cast<unsigned long long>(last_hash));
            std::fflush(log);
        }
    }

    /// Stand where the host's boundary stands: its session clock, its econ count.
    void resume(const snapshot_header& h)
    {
        time.speed  = h.speed;
        time.paused = h.paused;
        econ_done   = static_cast<int>(h.session_econ);
        first_live  = h.first_live;
        const std::uint64_t days = h.clock_sim_tick / sim_loop::sim_ticks_per_day;
        clock.restore(h.clock_sim_tick, days, days / sim_loop::econ_tick_days, static_cast<double>(days), 0);
        clock.set_step_limit(h.clock_sim_tick);
        bw.host_nation = bw.w.player_entity; // the first seat is the host's, in the world
        if (log)
            std::fprintf(log, "resume first_step %u epoch %u reason %s\n", h.first_step, h.epoch,
                         h.reason == snap_reason::join ? "join" : "resync");
        log_start();
    }

    /// The session's clock as a header's fields, for a snapshot of this boundary.
    void fill(snapshot_header& h) const
    {
        h.econ_tick      = bw.w.current_econ_tick;
        h.day_tick       = bw.w.current_day_tick;
        h.speed          = static_cast<std::uint8_t>(time.speed);
        h.paused         = time.paused;
        h.session_econ   = static_cast<std::uint32_t>(econ_done);
        h.first_live     = first_live;
        h.clock_sim_tick = clock.sim_tick();
        h.state_hash     = bw.w.state_hash(bw.w.current_day_tick);
    }

    /// @p perturb (verify-only, --net-desync-at): after the step, move one
    /// hashed field on this instance alone, so its hash disagrees from here on.
    void run(const tick_set& set, bool perturb = false)
    {
        int times = 0, from_host = 0, from_other = 0;
        for (const set_entry& e : set.entries)
        {
            times += e.what == set_entry::kind::time ? 1 : 0;
            (e.from == bw.host_nation ? from_host : from_other) += 1;
        }
        if (times >= 2)
            ++double_time_steps;
        const int applied = apply_tick_set(bw.w, bw.reg, set, time);
        applied_sum += applied;
        // BL-1880: a handover is applied inside apply_tick_set, on host and client
        // alike; the runner only says so.
        for (const set_entry& e : set.entries)
            if (e.what == set_entry::kind::unseat || e.what == set_entry::kind::reseat)
            {
                const bool to_rival = e.what == set_entry::kind::unseat;
                std::printf("[net] step %u: nation %u %s (held by the rival layer: %s)\n", set.step,
                            static_cast<unsigned>(e.from),
                            to_rival ? "handed to the rival layer" : "held by its human again",
                            is_rival_held(bw.w, e.from) ? "yes" : "no");
                std::fflush(stdout);
                if (log)
                    std::fprintf(log, "handover at step %u: %s %u held %d\n", set.step, to_rival ? "unseat" : "reseat",
                                 static_cast<unsigned>(e.from), is_rival_held(bw.w, e.from) ? 1 : 0);
            }
        if (time.effective() > 0)
        {
            // Release the stall by exactly one economy tick, then take it.
            clock.set_step_limit(clock.sim_tick() + k_econ_sim_steps);
            clock.advance_days(sim_loop::econ_tick_days);
            ++econ_done;
            const int day = econ_done * sim_loop::econ_tick_days;
            advance_orbits(bw.w, static_cast<double>(sim_loop::econ_tick_days));
            bw.w.current_day_tick = day;
            (void)run_settle_tick(bw.w, bw.reg, first_live + econ_done - 1, day,
                                  /*spectating=*/false);
        }
        if (perturb)
        {
            // One unit of one nation's treasury: hashed, and nothing reads it back
            // within a step, so the divergence is exactly one field wide.
            // The next representable float up: a change at any magnitude.
            if (auto it = bw.w.nations.find(bw.host_nation); it != bw.w.nations.end())
                it->second.treasury = std::nextafter(it->second.treasury, std::numeric_limits<float>::max());
        }
        const unsigned long long h = bw.w.state_hash(bw.w.current_day_tick);
        last_hash = h;
        if (log)
        {
            std::fprintf(log, "step %u econ %d clock_econ %llu speed %d paused %d entries %zu "
                              "host %d other %d time %d applied %d hash %016llX\n",
                         set.step, econ_done, static_cast<unsigned long long>(clock.econ_tick()),
                         time.speed, time.paused ? 1 : 0, set.entries.size(), from_host, from_other,
                         times, applied, h);
            std::fflush(log);
        }
        if (set.step % 10u == 0u)
        {
            std::printf("[net] step %u econ %d speed %d%s entries %zu applied %d hash %016llX\n",
                        set.step, econ_done, time.speed, time.paused ? " PAUSED" : "",
                        set.entries.size(), applied, h);
            std::fflush(stdout);
        }
    }
};

build_identity local_identity()
{
    build_identity id;
    id.build_id           = this_build_id();
    id.world_save_version = world_save_version;
    id.save_game_version  = save_game_version;
    return id;
}

// The two sides salt the generator differently, so they do not send twins.
constexpr std::uint32_t k_host_salt   = 0x484F5354u; // "HOST"
constexpr std::uint32_t k_client_salt = 0x4A4F494Eu; // "JOIN"

// --- the host -----------------------------------------------------------------------------

int run_host(const headless_args& a)
{
    std::unique_ptr<built_world> bw = build_world(a);
    if (bw->host_nation == null_entity)
    {
        std::fprintf(stderr, "[net] host: nobody is seated; no session\n");
        return 1;
    }
    host_config cfg;
    cfg.id          = local_identity();
    cfg.input_delay = k_default_input_delay;
    cfg.host_nation = bw->host_nation;
    cfg.seat_pool   = bw->seat_pool;
    host_session hs(cfg);

    // The transport opens at the boundary the host first admits a client (step 0,
    // or --net-solo-steps): no HELLO can arrive during solo play, so a late join
    // lands at exactly that boundary (review fix 2026-12-13).
    std::unique_ptr<transport> t;
    const auto open_transport = [&]() -> bool {
        std::string err;
        t = transport::listen(a.bind_address, a.port, 8, &err);
        if (!t)
        {
            std::fprintf(stderr, "[net] host: cannot listen on %u: %s\n", a.port, err.c_str());
            return false;
        }
        std::printf("[net] host: listening on port %u (build %016llX)\n", a.port,
                    static_cast<unsigned long long>(cfg.id.build_id));
        std::fflush(stdout);
        return true;
    };
    bool had_client = false;
    // A failed send leaves a client waiting on a set or piece that never comes;
    // the host ends rather than play on with a client it has silently lost.
    const auto send_or_die = [&](conn_id c, const bytes& b) {
        if (!t->send(c, b))
        {
            std::fprintf(stderr, "[net] host: a %zu-byte send to connection %u failed\n", b.size(), c);
            std::exit(5);
        }
    };

    stepper st(*bw, a.hash_log);
    std::map<std::uint32_t, bytes>    sent; // every set closed and not yet applied, as broadcast
    std::map<std::uint32_t, tick_set> own;  // the host plays the DECODED broadcast, as a client does
    std::size_t snapshots_sent = 0, snapshot_size = 0;

    // A snapshot of the current boundary to each connection owed one (a join or
    // a resync), then every set already closed past the boundary. Called only at
    // a step boundary - the world stands after the last recorded step.
    const auto serve_snapshots = [&]() {
        for (const conn_id c : hs.snapshot_requests())
        {
            snapshot_header h = hs.begin_snapshot(c);
            st.fill(h);
            const bytes snap = snapshot_bytes(bw->w);
            const std::vector<bytes> framed = encode_snapshot(h, snap);
            if (framed.empty())
            {
                std::fprintf(stderr, "[net] host: a %zu-byte snapshot cannot be framed\n", snap.size());
                std::exit(5);
            }
            for (const bytes& m : framed)
                send_or_die(c, m);
            for (auto it = sent.lower_bound(h.first_step); it != sent.end(); ++it)
                send_or_die(c, it->second);
            t->flush();
            ++snapshots_sent;
            snapshot_size = snap.size();
            if (h.reason == snap_reason::resync)
                std::printf("[net] host: DESYNC on connection %u at step %u (host %016llX, client "
                            "%016llX); resync epoch %u from boundary %u, %zu bytes in %u pieces\n",
                            c, h.diverged_step, static_cast<unsigned long long>(h.host_hash),
                            static_cast<unsigned long long>(h.client_hash), h.epoch, h.first_step,
                            snap.size(), static_cast<unsigned>(framed.size() - 1));
            else
                std::printf("[net] host: snapshot to connection %u: boundary %u, first step %u, "
                            "%zu bytes in %u pieces\n",
                            c, h.first_step, h.first_step, snap.size(),
                            static_cast<unsigned>(framed.size() - 1));
            std::fflush(stdout);
        }
    };

    const auto broadcast = [&](const bytes& b) {
        if (!t)
            return;
        for (const auto& [conn, s] : hs.seats())
            if (hs.streaming(conn))
                send_or_die(conn, b);
        t->flush();
    };
    const auto pump = [&](std::uint32_t timeout_ms) {
        if (!t)
            return;
        transport_event ev;
        bool            any = false;
        while (t->poll(ev, any ? 0 : timeout_ms))
        {
            any = true;
            switch (ev.what)
            {
                case transport_event::kind::connected:
                    hs.on_connect(ev.conn);
                    std::printf("[net] host: connection %u\n", ev.conn);
                    break;
                case transport_event::kind::received:
                    for (outgoing& o : hs.on_message(ev.conn, ev.data.data(), ev.data.size()))
                    {
                        t->send(o.conn, o.data);
                        t->flush();
                        if (o.then_disconnect)
                            t->disconnect(o.conn);
                    }
                    break;
                case transport_event::kind::disconnected:
                    hs.on_disconnect(ev.conn);
                    std::printf("[net] host: connection %u left\n", ev.conn);
                    break;
                default: break;
            }
        }
        // A seat that kept diverging after k_max_resyncs is dropped, not healed
        // forever (review fix 2026-12-13).
        for (const conn_id c : hs.take_dropped())
        {
            std::printf("[net] host: connection %u dropped: it diverged again after %d resyncs\n", c,
                        static_cast<int>(k_max_resyncs));
            t->disconnect(c);
        }
        serve_snapshots(); // every pump is at a step boundary
    };

    const std::uint32_t D = cfg.input_delay;
    const auto close_and_send = [&](std::uint32_t step) {
        const bytes b = hs.close_step(step);
        broadcast(b);
        tick_set s;
        if (!decode_tick_set(b.data(), b.size(), s))
        {
            std::fprintf(stderr, "[net] host: its own set %u failed to decode\n", step);
            std::exit(5);
        }
        sent.emplace(step, b);
        own.emplace(step, std::move(s));
    };
    for (std::uint32_t s = 0; s < D; ++s)
        close_and_send(s);

    const auto wait_for_client = [&]() -> bool {
        if (!t && !open_transport())
            return false;
        const clk::time_point wait0 = clk::now();
        std::printf("[net] host: waiting for a client at boundary %lld\n",
                    static_cast<long long>(hs.last_applied()));
        std::fflush(stdout);
        while (!hs.any_client_welcomed())
        {
            pump(100);
            if (std::chrono::duration<double>(clk::now() - wait0).count() > a.wait_seconds)
            {
                std::fprintf(stderr, "[net] host: no client joined within %d s\n", a.wait_seconds);
                return false;
            }
        }
        for (const auto& [conn, s] : hs.seats())
            if (s.welcomed)
                std::printf("[net] host: connection %u seated as nation %u (the session table)\n", conn,
                            static_cast<unsigned>(s.nation));
        std::fflush(stdout);
        had_client = true;
        return true;
    };

    const clk::time_point play0 = clk::now();
    for (std::uint32_t step = 0;; ++step)
    {
        // --net-solo-steps: the host plays alone until this step, then waits, so
        // the client joins LATE, at a boundary the session has already passed.
        if (step == static_cast<std::uint32_t>(a.solo_steps) && !wait_for_client())
            return 2;
        pump(0);
        // BL-1880 (§ A dropped seat): the session does not pause for a drop - a
        // dropped seat's nation is handed to the rival layer and play goes on.
        // The proof ends only when every client has LEFT (said BYE) and none is
        // held for. A left row is erased on disconnect, so the host remembers
        // that it had one.
        if (had_client && hs.all_clients_left() && hs.rival_held().empty())
        {
            std::fprintf(stderr, "[net] host: the client left at step %u\n", step);
            return 3;
        }
        // The slowest instance sets the pace: no more than D steps ahead.
        while (!hs.clients_caught_up(step))
        {
            if (hs.all_clients_left())
            {
                std::fprintf(stderr, "[net] host: the client left at step %u\n", step);
                return 3;
            }
            pump(50);
        }
        // The host's own seat proposes off its world at this boundary.
        for (const corp_command& c :
             propose_commands(bw->w, bw->host_nation, a.world_seed ^ k_host_salt, step, a.cmds_per_step))
            hs.submit_local(c);
        time_command tc;
        if (propose_time(st.time, a.world_seed ^ k_host_salt, step, tc))
            hs.submit_local_time(tc);
        if (step == 7)
        {
            // Two time commands on one step, every run (NR-1376): the last stands.
            hs.submit_local_time({time_kind::set_speed, 3});
            hs.submit_local_time({time_kind::set_speed, 5});
        }
        close_and_send(step + D);

        const auto it = own.find(step);
        if (it == own.end())
        {
            std::fprintf(stderr, "[net] host: no set for step %u\n", step);
            return 5;
        }
        st.run(it->second);
        own.erase(it);
        sent.erase(step);
        hs.record_hash(step, st.last_hash);
        if (st.econ_done >= a.econ_ticks && step >= static_cast<std::uint32_t>(a.solo_steps))
            break;
    }
    std::printf("[net] host: %d econ ticks in %.1f s; %d commands applied; %d step(s) with two+ time "
                "commands; refused %llu (forged_actor %llu, malformed %llu, verb_not_allowed %llu, "
                "out_of_phase %llu); snapshots %zu (last %zu bytes); desyncs %llu\n",
                st.econ_done, std::chrono::duration<double>(clk::now() - play0).count(), st.applied_sum,
                st.double_time_steps, static_cast<unsigned long long>(hs.refused_total()),
                static_cast<unsigned long long>(hs.refused(refusal::forged_actor)),
                static_cast<unsigned long long>(hs.refused(refusal::malformed)),
                static_cast<unsigned long long>(hs.refused(refusal::verb_not_allowed)),
                static_cast<unsigned long long>(hs.refused(refusal::out_of_phase)), snapshots_sent,
                snapshot_size, static_cast<unsigned long long>(hs.desyncs()));
    std::fflush(stdout);

    // Wait for the client's BYE so every set it needs has been delivered. A
    // resync asked for now is still served (pump serves at this final boundary),
    // so the client can finish its last steps on the host's world.
    const clk::time_point bye0 = clk::now();
    while (t && !hs.all_clients_left()
           && std::chrono::duration<double>(clk::now() - bye0).count() < 600.0)
        pump(100);
    if (t)
        t->flush();
    return 0;
}

// --- the client ---------------------------------------------------------------------------

/// § Desync: "each desync also saves both snapshots for diagnosis". The client's
/// own world as it stood when the resync arrived, the host's boundary snapshot,
/// and a report naming the step and both hashes.
void write_desync_folder(const headless_args& a, const snapshot_header& h, const bytes& host_snap,
                         const world& mine, std::int64_t my_last_step)
{
    namespace fs = std::filesystem;
    const fs::path dir = fs::path(a.desync_dir.empty() ? std::string("desync") : a.desync_dir)
                       / ("step" + std::to_string(h.diverged_step) + "_epoch" + std::to_string(h.epoch));
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec)
    {
        std::fprintf(stderr, "[net] join: cannot create %s: %s\n", dir.string().c_str(), ec.message().c_str());
        return;
    }
    const bytes my_snap = snapshot_bytes(mine);
    const auto  put = [&](const char* name, const bytes& b) {
        std::ofstream f(dir / name, std::ios::binary);
        f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
        f.close();
        if (!f)
            std::fprintf(stderr, "[net] join: writing %s/%s failed\n", dir.string().c_str(), name);
    };
    put("client.iosv", my_snap);
    put("host.iosv", host_snap);
    std::ofstream r(dir / "report.txt");
    char line[512];
    std::snprintf(line, sizeof line,
                  "desync caught at step %u\n"
                  "host state_hash %016llX\nclient state_hash %016llX\n"
                  "host.iosv: the host's boundary after step %u (the resync's first step is %u)\n"
                  "client.iosv: this client's world after step %lld, when the resync arrived\n"
                  "econ_tick %d day_tick %d (not in the snapshot stream)\n",
                  h.diverged_step, static_cast<unsigned long long>(h.host_hash),
                  static_cast<unsigned long long>(h.client_hash), h.first_step - 1u, h.first_step,
                  static_cast<long long>(my_last_step), h.econ_tick, h.day_tick);
    r << line;
    std::printf("[net] join: desync folder %s (client %zu B, host %zu B)\n", dir.string().c_str(),
                my_snap.size(), host_snap.size());
}

int run_join(const headless_args& a)
{
    // No world is built here: it arrives as the host's snapshot (BL-1878).
    auto bw = std::make_unique<built_world>();
    load_registry(bw->reg, nullptr, nullptr);
    client_session cs(local_identity());

    // Review fix (2026-12-13): the client builds no world, so it is ready long
    // before a host that is still generating one (or, with --net-solo-steps,
    // still playing alone) listens. Keep trying for --net-wait seconds.
    std::string err;
    std::unique_ptr<transport> t;
    const clk::time_point conn0 = clk::now();
    while (!t)
    {
        t = transport::connect(a.address, a.port, 5000, &err);
        if (!t && std::chrono::duration<double>(clk::now() - conn0).count() > a.wait_seconds)
        {
            std::fprintf(stderr, "[net] join: cannot reach %s:%u within %d s: %s\n", a.address.c_str(),
                         a.port, a.wait_seconds, err.c_str());
            return 1;
        }
    }
    const conn_id host = 1;
    t->send(host, cs.hello());
    t->flush();

    bool host_gone = false;
    const auto pump = [&](std::uint32_t timeout_ms) -> bool {
        transport_event ev;
        bool            any = false;
        while (t->poll(ev, any ? 0 : timeout_ms))
        {
            any = true;
            if (ev.what == transport_event::kind::received)
            {
                if (!cs.on_message(ev.data.data(), ev.data.size()))
                {
                    std::fprintf(stderr, "[net] join: the host sent a malformed or out-of-order "
                                         "message; the stream cannot be trusted\n");
                    return false;
                }
            }
            else if (ev.what == transport_event::kind::disconnected)
                host_gone = true;
        }
        return true;
    };

    const clk::time_point wait0 = clk::now();
    while (cs.state() == client_session::phase::awaiting_welcome)
    {
        if (!pump(100) || host_gone
            || std::chrono::duration<double>(clk::now() - wait0).count() > 120.0)
        {
            std::fprintf(stderr, "[net] join: no welcome from the host\n");
            return 2;
        }
    }
    if (cs.state() == client_session::phase::refused)
    {
        std::fprintf(stderr, "[net] join: REFUSED by the host: %s\n", refusal_name(cs.refused_because()));
        return 3;
    }
    std::printf("[net] join: welcomed as nation %u, input delay %u, at boundary %u\n",
                static_cast<unsigned>(cs.nation()), cs.input_delay(), cs.first_step());
    std::fflush(stdout);

    // The world: the host's snapshot of its boundary.
    const clk::time_point snap0 = clk::now();
    while (!cs.snapshot_ready())
    {
        if (!pump(100) || host_gone
            || std::chrono::duration<double>(clk::now() - snap0).count() > 600.0)
        {
            std::fprintf(stderr, "[net] join: no snapshot from the host\n");
            return 2;
        }
    }
    snapshot_header sh;
    bytes           snap;
    cs.take_snapshot(sh, snap);
    if (!load_snapshot(sh, snap, bw->w, bw->reg))
        return 6;
    const entity_id me = cs.nation();
    if (bw->w.nations.find(me) == bw->w.nations.end())
    {
        std::fprintf(stderr, "[net] join: the host seated us as %u, which names no nation here\n",
                     static_cast<unsigned>(me));
        return 3;
    }
    std::printf("[net] join: snapshot loaded in %.1f s: %zu bytes, boundary hash %016llX, first step %u\n",
                std::chrono::duration<double>(clk::now() - snap0).count(), snap.size(),
                static_cast<unsigned long long>(sh.state_hash), sh.first_step);
    std::fflush(stdout);

    stepper st(*bw, a.hash_log);
    st.resume(sh);
    const std::uint32_t first_play = sh.first_step;
    bool probe_sent = false, desync_sent = false;
    int  resyncs = 0;
    std::int64_t last_step = static_cast<std::int64_t>(sh.first_step) - 1;
    const clk::time_point play0 = clk::now();
    for (std::uint32_t step = sh.first_step;;)
    {
        for (const corp_command& c :
             propose_commands(bw->w, me, a.world_seed ^ k_client_salt, step, a.cmds_per_step))
            t->send(host, encode_command(c));
        time_command tc;
        if (propose_time(st.time, a.world_seed ^ k_client_salt, step, tc))
            t->send(host, encode_time(tc));
        if (a.probe_once && !probe_sent && step == first_play + 3)
        {
            // The host must refuse each of these whole and play on unchanged.
            probe_sent = true;
            corp_command forged;
            forged.verb      = corp_verb::set_tax_tier;
            forged.order     = 5;
            forged.corp      = bw->host_nation; // a nation this connection does not hold
            forged.as_nation = bw->host_nation;
            t->send(host, encode_command(forged));
            bytes truncated = encode_command(forged);
            truncated.resize(truncated.size() / 2);
            t->send(host, truncated);
            bytes overlong = encode_time({time_kind::set_speed, 2}); // a TIME with 4093 B of junk after it
            overlong.resize(4096, 0xEEu);
            t->send(host, overlong);
            corp_command bad_verb;
            bad_verb.corp = bad_verb.as_nation = me;
            bytes bv = encode_command(bad_verb);
            bv[1] = 0xFFu; // verb byte past corp_verb_count
            t->send(host, bv);
            std::printf("[net] join: probe sent at step %u (forged actor, truncated command, overlong TIME, bad verb)\n",
                        step);
        }
        t->flush();

        // THE STALL: no step is applied before its set is held - unless a resync
        // arrives first, which replaces the world and the step to play.
        while (!cs.has_set(step) && !cs.snapshot_ready())
        {
            if (!pump(50))
                return 4;
            if (host_gone && !cs.has_set(step) && !cs.snapshot_ready())
            {
                std::fprintf(stderr, "[net] join: the host left before step %u's set\n", step);
                return 4;
            }
        }
        if (cs.snapshot_ready())
        {
            // § Desync: the host caught our hash disagreeing. Save both worlds,
            // take the host's boundary, replay every set since.
            cs.take_snapshot(sh, snap);
            write_desync_folder(a, sh, snap, bw->w, last_step);
            if (!load_snapshot(sh, snap, bw->w, bw->reg))
                return 6;
            st.resume(sh);
            ++resyncs;
            std::printf("[net] join: RESYNC epoch %u: desync at step %u (host %016llX, ours %016llX); "
                        "replaying from step %u\n",
                        sh.epoch, sh.diverged_step, static_cast<unsigned long long>(sh.host_hash),
                        static_cast<unsigned long long>(sh.client_hash), sh.first_step);
            std::fflush(stdout);
            step      = sh.first_step;
            last_step = static_cast<std::int64_t>(step) - 1;
            continue;
        }
        tick_set set;
        cs.take_set(step, set);
        // --net-desync-at (verify-only): diverge this instance once, at this step.
        const bool perturb = a.desync_at >= 0 && !desync_sent
                          && step == static_cast<std::uint32_t>(a.desync_at);
        if (perturb)
        {
            desync_sent = true;
            std::printf("[net] join: INJECTED a divergence at step %u (verify-only)\n", step);
        }
        st.run(set, perturb);
        last_step = step;
        t->send(host, encode_ack({cs.epoch(), step, st.last_hash}));
        t->flush();
        // Stop only on a step the host can vouch for: never on the injected one,
        // whose resync is still on its way.
        if (st.econ_done >= a.econ_ticks && !(desync_sent && resyncs == 0))
            break;
        if (!pump(0))
            return 4;
        ++step;
    }
    std::printf("[net] join: %d econ ticks in %.1f s; %d commands applied; %d step(s) with two+ time "
                "commands; resyncs %d\n",
                st.econ_done, std::chrono::duration<double>(clk::now() - play0).count(), st.applied_sum,
                st.double_time_steps, resyncs);
    std::fflush(stdout);
    t->send(host, encode_bye());
    t->flush();
    t->disconnect(host);
    for (int i = 0; i < 20 && !host_gone; ++i)
        pump(100);
    return 0;
}

} // namespace

int run_headless(const headless_args& a)
{
    return a.hosting ? run_host(a) : run_join(a);
}

} // namespace net
