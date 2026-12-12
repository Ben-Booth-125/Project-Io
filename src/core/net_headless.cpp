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
#include <cstdio>
#include <map>
#include <memory>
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

// --- the world both sides build ---------------------------------------------------------

struct built_world
{
    recipe_registry        reg;
    world                  w;
    entity_id              host_nation = null_entity;
    std::vector<entity_id> seat_pool;   ///< majors in seat-ranking order
};

std::unique_ptr<built_world> build_world(const headless_args& a)
{
    const clk::time_point t0 = clk::now();
    auto      bw = std::make_unique<built_world>();
    lua_state lua;
    lua.load("scripts/world_gen.lua");
    world_gen_config cfg{};
    cfg.load_from_lua(lua);
    works_registry works;
    lua.load("scripts/works.lua");
    works.load_from_lua(lua);
    lua.load("scripts/recipes.lua");
    lua.load("scripts/economy.lua");
    bw->reg.load_from_lua(lua);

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

// --- one session step -------------------------------------------------------------------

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

    explicit stepper(built_world& b, const std::string& log_path) : bw(b)
    {
        clock.set_speed(0);       // the clock is moved only by advance_days below
        clock.set_step_limit(0);  // held until the first set is applied
        first_live = bw.w.current_econ_tick + 1;
        if (!log_path.empty())
            log = std::fopen(log_path.c_str(), "wb");
        if (log)
            std::fprintf(log, "start econ %d hash %016llX\n", bw.w.current_econ_tick,
                         static_cast<unsigned long long>(bw.w.state_hash(bw.w.current_day_tick)));
    }
    ~stepper()
    {
        if (log)
            std::fclose(log);
    }

    void run(const tick_set& set)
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
        if (time.effective() > 0)
        {
            // Release the stall by exactly one economy tick, then take it.
            constexpr std::uint64_t econ_steps =
                static_cast<std::uint64_t>(sim_loop::econ_tick_days) * sim_loop::sim_ticks_per_day;
            clock.set_step_limit(clock.sim_tick() + econ_steps);
            clock.advance_days(sim_loop::econ_tick_days);
            ++econ_done;
            const int day = econ_done * sim_loop::econ_tick_days;
            advance_orbits(bw.w, static_cast<double>(sim_loop::econ_tick_days));
            bw.w.current_day_tick = day;
            (void)run_settle_tick(bw.w, bw.reg, first_live + econ_done - 1, day,
                                  /*spectating=*/false);
        }
        const unsigned long long h = bw.w.state_hash(bw.w.current_day_tick);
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

world_identity local_world_identity(const headless_args& a, const world& w)
{
    world_identity wi;
    wi.world_seed = a.world_seed;
    wi.draw_seed  = a.draw_seed_set ? a.draw_seed : 0u;
    wi.start_hash = w.state_hash(w.current_day_tick);
    return wi;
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
    cfg.wi          = local_world_identity(a, bw->w);
    cfg.input_delay = k_default_input_delay;
    cfg.host_nation = bw->host_nation;
    cfg.seat_pool   = bw->seat_pool;
    host_session hs(cfg);

    std::string err;
    std::unique_ptr<transport> t = transport::listen(a.bind_address, a.port, 8, &err);
    if (!t)
    {
        std::fprintf(stderr, "[net] host: cannot listen on %u: %s\n", a.port, err.c_str());
        return 1;
    }
    std::printf("[net] host: listening on port %u (build %016llX); waiting for a client\n", a.port,
                static_cast<unsigned long long>(cfg.id.build_id));
    std::fflush(stdout);

    const auto broadcast = [&](const bytes& b) {
        for (const auto& [conn, s] : hs.seats())
            if (s.welcomed && !s.left)
                t->send(conn, b);
        t->flush();
    };
    const auto pump = [&](std::uint32_t timeout_ms) {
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
    };

    const clk::time_point wait0 = clk::now();
    while (!hs.any_client_welcomed())
    {
        pump(100);
        if (std::chrono::duration<double>(clk::now() - wait0).count() > a.wait_seconds)
        {
            std::fprintf(stderr, "[net] host: no client joined within %d s\n", a.wait_seconds);
            return 2;
        }
    }
    for (const auto& [conn, s] : hs.seats())
        if (s.welcomed)
            std::printf("[net] host: connection %u seated as nation %u (the session table)\n", conn,
                        static_cast<unsigned>(s.nation));
    std::fflush(stdout);

    const std::uint32_t D = cfg.input_delay;
    std::map<std::uint32_t, tick_set> own; // the host plays the DECODED broadcast, as a client does
    const auto close_and_send = [&](std::uint32_t step) {
        const bytes b = hs.close_step(step);
        broadcast(b);
        tick_set s;
        if (!decode_tick_set(b.data(), b.size(), s))
        {
            std::fprintf(stderr, "[net] host: its own set %u failed to decode\n", step);
            std::exit(5);
        }
        own.emplace(step, std::move(s));
    };
    for (std::uint32_t s = 0; s < D; ++s)
        close_and_send(s);

    stepper st(*bw, a.hash_log);
    const clk::time_point play0 = clk::now();
    for (std::uint32_t step = 0;; ++step)
    {
        pump(0);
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
        if (st.econ_done >= a.econ_ticks)
            break;
    }
    std::printf("[net] host: %d econ ticks in %.1f s; %d commands applied; %d step(s) with two+ time "
                "commands; refused %llu (forged_actor %llu, malformed %llu, verb_not_allowed %llu, "
                "out_of_phase %llu)\n",
                st.econ_done, std::chrono::duration<double>(clk::now() - play0).count(), st.applied_sum,
                st.double_time_steps, static_cast<unsigned long long>(hs.refused_total()),
                static_cast<unsigned long long>(hs.refused(refusal::forged_actor)),
                static_cast<unsigned long long>(hs.refused(refusal::malformed)),
                static_cast<unsigned long long>(hs.refused(refusal::verb_not_allowed)),
                static_cast<unsigned long long>(hs.refused(refusal::out_of_phase)));
    std::fflush(stdout);

    // Wait for the client's BYE so every set it needs has been delivered.
    const clk::time_point bye0 = clk::now();
    while (!hs.all_clients_left()
           && std::chrono::duration<double>(clk::now() - bye0).count() < 600.0)
        pump(100);
    t->flush();
    return 0;
}

// --- the client ---------------------------------------------------------------------------

int run_join(const headless_args& a)
{
    std::unique_ptr<built_world> bw = build_world(a);
    client_session cs(local_identity(), local_world_identity(a, bw->w));

    std::string err;
    std::unique_ptr<transport> t = transport::connect(a.address, a.port, 30000, &err);
    if (!t)
    {
        std::fprintf(stderr, "[net] join: cannot reach %s:%u: %s\n", a.address.c_str(), a.port,
                     err.c_str());
        return 1;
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
    // The host admits a join only before step 0 closes (late join is BL-1878's
    // snapshot join), so a welcome naming any other first step is a broken host.
    if (cs.first_step() != 0)
    {
        std::fprintf(stderr, "[net] join: the host welcomed us at step %u, not 0; no late join here\n",
                     cs.first_step());
        return 3;
    }
    const entity_id me = cs.nation();
    if (bw->w.nations.find(me) == bw->w.nations.end())
    {
        std::fprintf(stderr, "[net] join: the host seated us as %u, which names no nation here\n",
                     static_cast<unsigned>(me));
        return 3;
    }
    std::printf("[net] join: welcomed as nation %u, input delay %u\n", static_cast<unsigned>(me),
                cs.input_delay());
    std::fflush(stdout);

    stepper st(*bw, a.hash_log);
    const clk::time_point play0 = clk::now();
    for (std::uint32_t step = 0;; ++step)
    {
        for (const corp_command& c :
             propose_commands(bw->w, me, a.world_seed ^ k_client_salt, step, a.cmds_per_step))
            t->send(host, encode_command(c));
        time_command tc;
        if (propose_time(st.time, a.world_seed ^ k_client_salt, step, tc))
            t->send(host, encode_time(tc));
        if (a.probe_once && step == 3)
        {
            // The host must refuse each of these whole and play on unchanged.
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
            std::printf("[net] join: probe sent at step 3 (forged actor, truncated command, overlong TIME, bad verb)\n");
        }
        t->flush();

        // THE STALL: no step is applied before its set is held.
        while (!cs.has_set(step))
        {
            if (!pump(50))
                return 4;
            if (host_gone && !cs.has_set(step))
            {
                std::fprintf(stderr, "[net] join: the host left before step %u's set\n", step);
                return 4;
            }
        }
        tick_set set;
        cs.take_set(step, set);
        st.run(set);
        t->send(host, encode_ack(step));
        t->flush();
        if (st.econ_done >= a.econ_ticks)
            break;
        if (!pump(0))
            return 4;
    }
    std::printf("[net] join: %d econ ticks in %.1f s; %d commands applied; %d step(s) with two+ time "
                "commands\n",
                st.econ_done, std::chrono::duration<double>(clk::now() - play0).count(), st.applied_sum,
                st.double_time_steps);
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
