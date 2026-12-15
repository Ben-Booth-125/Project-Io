// app_net.cpp — a networked game inside the app (BL-1879, MP_PRIVATE_LOBBY).
//
// docs/multiplayer/MULTIPLAYER_PRINCIPLES.md § Host-ordered lockstep, § Lobbies,
// § Seats. The session itself is net_play (net_play.hpp); this file is where it
// meets the app: the clock held at each month boundary until that step's set is
// applied, the snapshot opened as a save, the lobby and the Join box.

#include "core/app.hpp"
#include "core/viewer.hpp"
#include "ui/header_panel.hpp"
#include "ui/nav_pane.hpp"
#include "world/spawn_seat.hpp"

#include <algorithm>
#include "ui/ui_scale.hpp"

#include <imgui.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace
{
// A step in the app is a wall-clock TURN (net_play.hpp): its set carries the
// sim tick the clock may run to. The headless runner's step is a month; the two
// never share a session.

std::filesystem::path net_dir() { return std::filesystem::path("net"); }

bool read_file(const std::filesystem::path& p, net::bytes& out)
{
    std::ifstream f(p, std::ios::binary);
    if (!f)
        return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

bool write_file(const std::filesystem::path& p, const net::bytes& b)
{
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
    f.close();
    return static_cast<bool>(f);
}

/// splitmix64: the draw's one generator, so the order is a function of the seed.
std::uint64_t mix(std::uint64_t& s)
{
    std::uint64_t z = (s += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
} // namespace

// --- starting and ending ------------------------------------------------------------

void app::net_start_host()
{
    m_net_host_pending = false;
    // The session starts from a world with one seat: a seat left in it (a loaded
    // multiplayer save) has no human until one joins, and is drawn afresh.
    release_extra_seats(m_world);
    const entity_id me = viewing_seat(m_world);
    // § Seats: every joining human is a major DRAWN at random; reproducible from
    // the draw seed, and never two the same (the pool holds each major once).
    std::vector<entity_id> pool;
    for (const seat_major& m : seat_majors())
        if (m.nation != me)
            pool.push_back(m.nation);
    std::uint64_t s = static_cast<std::uint64_t>(m_seat_draw_seed) ^ 0x4C4F4242594E4554ull; // "LOBBYNET"
    for (std::size_t i = pool.size(); i > 1; --i)
        std::swap(pool[i - 1], pool[static_cast<std::size_t>(mix(s) % i)]);

    std::string err;
    m_net = net::net_play::host(m_net_port, std::string(), me, pool, &err);
    if (!m_net)
    {
        m_net_message = "Could not host on port " + std::to_string(m_net_port) + ": " + err;
        m_lobby_log.push_back(m_net_message);
        m_lobby_open = true;
        return;
    }
    // The session opens paused: Start in the lobby is the first resume.
    m_net_time        = {};
    m_net_time.speed  = m_prev_speed > 0 ? m_prev_speed : 2;
    m_net_time.paused = true;
    m_sim_loop.set_speed(0);
    m_net_speed_shown = 0;
    m_sim_loop.set_step_limit(m_sim_loop.sim_tick());
    m_net->start_clock(m_sim_loop.sim_tick());
    m_net_between = true;
    m_join_code   = net::encode_join_code(net::local_ipv4(), m_net_port);
    m_lobby_log.clear();
    m_lobby_log.push_back("Hosting on port " + std::to_string(m_net_port) + ".");
    m_lobby_open  = true;
}

bool app::join_session(const std::string& target)
{
    std::string host;
    std::uint16_t port = net::k_default_port;
    if (!net::parse_join_target(target, host, port))
    {
        m_net_message = "That is neither a join code nor an address.";
        return false;
    }
    std::string err;
    m_net = net::net_play::join(host, port, 5000, &err);
    if (!m_net)
    {
        m_net_message = "Could not reach " + host + ":" + std::to_string(port) + ": " + err;
        return false;
    }
    m_net_joining = true;
    m_join_open   = false;
    m_lobby_log.clear();
    m_net_message = "Connected to " + host + ":" + std::to_string(port) + "; receiving the world.";
    return true;
}

void app::net_end(const std::string& why)
{
    const bool was_client = m_net && !m_net->is_host();
    const bool was_host   = m_net && m_net->is_host();
    m_net.reset();
    if (was_host)
        release_extra_seats(m_world); // the host plays on alone: no seat is held for anyone
    m_sim_loop.clear_step_limit();
    m_net_between  = true;
    m_net_joining  = false;
    m_lobby_open   = false;
    m_net_message  = why;
    if (was_client)
    {
        set_viewing_nation(null_entity);
        m_menu_message = why.empty() ? std::string() : why + ".";
        if (m_screen == app_screen::in_game)
            m_exit_to_menu_requested = true;
        else if (m_screen == app_screen::painting_ground)
            m_net_abandon_load = true; // the joined world must not open as a single-player game
    }
}

// --- the snapshot ---------------------------------------------------------------------

net::bytes app::net_save_bytes()
{
    const std::filesystem::path p = net_dir() / "host_boundary.iosv";
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    net::bytes b;
    if (!save_game_to(p.string()) || !read_file(p, b))
        return {};
    return b;
}

bool app::net_open_snapshot(const net::snapshot_header& h, const net::bytes& snap)
{
    if (h.reason == net::snap_reason::resync)
    {
        // § Desync: both worlds kept for diagnosis (NR-1407: the host's boundary,
        // and this client's world as it stood when the resync arrived).
        char sub[64];
        std::snprintf(sub, sizeof sub, "step%u_epoch%u", h.diverged_step, h.epoch);
        const std::filesystem::path d = net_dir() / "desync" / sub;
        std::error_code ec;
        std::filesystem::create_directories(d, ec);
        (void)save_game_to((d / "client.iosv").string());
        (void)write_file(d / "host.iosv", snap);
        if (std::ofstream r(d / "report.txt"); r)
            r << "desync at step " << h.diverged_step << "\nhost hash " << std::hex << h.host_hash
              << "\nclient hash " << h.client_hash << std::dec << "\nresync epoch " << h.epoch
              << " from boundary " << h.first_step << "\n";
    }
    const std::filesystem::path p = net_dir() / "joined.iosv";
    if (!write_file(p, snap))
    {
        net_end("Could not write the host's world to disk");
        return false;
    }
    std::string why;
    if (!load_game_from(p.string(), &why))
    {
        net_end("The host's world did not open" + (why.empty() ? std::string() : ": " + why));
        return false;
    }
    const std::uint64_t got = m_world.state_hash(m_world.current_day_tick);
    if (got != h.state_hash)
    {
        char buf[160];
        std::snprintf(buf, sizeof buf, "The host's world opened but does not match it (%016llX, host %016llX)",
                      static_cast<unsigned long long>(got), static_cast<unsigned long long>(h.state_hash));
        net_end(buf);
        return false;
    }
    // This instance looks from, and commands as, its own seat; the world's seat
    // entry for it arrives in a set, like every other instance's.
    set_viewing_nation(m_net->nation());
    m_ui.spectating   = false;
    // The snapshot is the host's save: its standings were stamped for the host's seat
    // and its selection is the host's. Both are re-read as this seat (review fix).
    stamp_standings_for_viewer(m_last_corp_standings, viewing_seat(m_world));
    ui::clear_selection_to_resting(m_ui);
    m_net_time = {};
    m_net_time.speed  = h.speed;
    m_net_time.paused = h.paused != 0;
    m_sim_loop.set_speed(0);
    m_net_speed_shown = 0;
    m_sim_loop.set_step_limit(m_sim_loop.sim_tick());
    m_net_between = true;
    m_net_joining = false;
    m_net->snapshot_loaded(h);
    if (h.reason == net::snap_reason::join)
        m_lobby_open = true;
    m_lobby_log.push_back(h.reason == net::snap_reason::join ? "Joined the session."
                                                              : "Resynced with the host.");
    return true;
}

// --- the frame -------------------------------------------------------------------------

void app::net_frame()
{
    if (m_net_host_pending && m_screen == app_screen::in_game && !m_net)
        net_start_host();
    if (!m_pending_join.empty() && !m_net && m_screen == app_screen::menu
        && std::chrono::steady_clock::now() - m_pending_join_tried > std::chrono::seconds(2))
    {
        m_pending_join_tried = std::chrono::steady_clock::now();
        if (join_session(m_pending_join))
            m_pending_join.clear();
    }
    if (!m_net)
        return;
    const bool at_boundary = m_screen == app_screen::in_game && m_net_between;
    net::net_play::events ev = m_net->pump(
        at_boundary, [&]() { return net_save_bytes(); },
        [&](net::snapshot_header& h) {
            h.econ_tick      = m_world.current_econ_tick;
            h.day_tick       = m_world.current_day_tick;
            h.speed          = static_cast<std::uint8_t>(m_net_time.speed);
            h.paused         = m_net_time.paused ? 1 : 0;
            h.session_econ   = static_cast<std::uint32_t>(m_last_econ_tick);
            h.first_live     = 0;
            h.clock_sim_tick = m_sim_loop.sim_tick();
            h.state_hash     = m_world.state_hash(m_world.current_day_tick);
        });
    for (std::string& n : ev.notes)
        m_lobby_log.push_back(std::move(n));
    if (ev.lost)
    {
        net_end(m_net->why());
        return;
    }
    if (ev.snapshot_arrived)
    {
        net::snapshot_header h;
        net::bytes snap;
        if (m_net->take_snapshot(h, snap))
            (void)net_open_snapshot(h, snap);
    }
}

void app::net_boundary()
{
    while (m_net && m_net_between && m_net->playing())
    {
        net::tick_set set;
        if (!m_net->next_set(m_net_time, set))
            return;
        const net::session_time before = m_net_time;
        const bool sel_was_building = m_ui.selected_entity != null_entity
                                   && m_world.buildings.count(m_ui.selected_entity) != 0;
        (void)net::apply_tick_set(m_world, m_registry, set, m_net_time);
        // BL-1879 review 2: what the single-player executors do after a press,
        // done here for every instance's presses alike. Presentation only.
        for (const net::set_entry& e : set.entries)
            if (e.what == net::set_entry::kind::press || e.what == net::set_entry::kind::command)
            {
                m_ground.touch(); // a placed or removed building re-bakes inside the 1 s target
                if (sel_was_building && m_world.buildings.count(m_ui.selected_entity) == 0)
                    m_ui.selected_entity = null_entity; // demolished under the selection
                break;
            }
        if (before.speed != m_net_time.speed || before.paused != m_net_time.paused)
            std::fprintf(stderr, "[net] step %u: session speed %d%s\n", set.step, m_net_time.speed,
                         m_net_time.paused ? " paused" : "");
        m_net_speed_shown = m_net_time.effective();
        m_sim_loop.set_speed(m_net_speed_shown);
        // Space resumes to the SESSION's speed, not a tier last set on this machine.
        m_prev_speed = m_net_time.speed;
        if (m_net_speed_shown > 0 && m_lobby_open)
            m_lobby_open = false; // play has started
        const std::uint64_t now = m_sim_loop.sim_tick();
        const std::uint64_t until = m_net_time.clock_stamped ? m_net_time.clock_until : now;
        if (until < now)
        {
            net_end("The host's clock went backwards");
            return;
        }
        if (until > now)
        {
            // Run the clock to the turn's tick; the step ends when it stands there.
            m_sim_loop.set_step_limit(until);
            m_net_between = false;
        }
        else
        {
            // A turn that moves no time. Its presses may free a queued order's tile or
            // funds; the queue starts now, inside the step, as the frame would after a
            // turn that moves time. Otherwise a client draining two such turns in one
            // frame hashes the second before the start the host made between them.
            start_queue_now();
            m_net->finish_step(m_world.state_hash(m_world.current_day_tick));
        }
    }
}

void app::net_after_econ_step()
{
    // Called once the frame's day passes and any economy step have run: the step
    // ends when the clock stands at the turn's tick.
    if (!m_net || m_net_between || !m_sim_loop.held())
        return;
    m_net->finish_step(m_world.state_hash(m_world.current_day_tick));
    m_net_between = true;
}

void app::net_catch_speed_presses()
{
    if (!m_net)
        return;
    const int pressed = m_sim_loop.speed();
    if (pressed == m_net_speed_shown)
        return;
    // A press changed the local clock: undo it, and send it to the session, which
    // applies it on every instance on the same step.
    m_sim_loop.set_speed(m_net_speed_shown);
    std::fprintf(stderr, "[net] speed press %d (session %d%s) at step %u\n", pressed, m_net_time.speed,
                 m_net_time.paused ? " paused" : "", m_net->step());
    if (pressed == 0)
    {
        if (!m_net_time.paused)
            m_net->submit_time({net::time_kind::pause, 0});
        return;
    }
    if (pressed != m_net_time.speed)
        m_net->submit_time({net::time_kind::set_speed, static_cast<std::uint8_t>(pressed)});
    if (m_net_time.paused)
        m_net->submit_time({net::time_kind::resume, 0});
}

// --- the surfaces ----------------------------------------------------------------------

void app::draw_join_box()
{
    ImGui::SetNextItemWidth(280.0f);
    const bool enter = ImGui::InputTextWithHint("##join_target", "join code or address",
                                                m_join_text, sizeof m_join_text,
                                                ImGuiInputTextFlags_EnterReturnsTrue);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("The ten-letter code the host's lobby shows, or the host's address\n"
                          "(port %u unless one is given after a colon).",
                          static_cast<unsigned>(net::k_default_port));
    if (ImGui::Button("Connect", {137.0f, 32.0f}) || enter)
        (void)join_session(m_join_text);
    ImGui::SameLine();
    if (ImGui::Button("Cancel", {137.0f, 32.0f}))
        m_join_open = false;
}

void app::draw_lobby()
{
    if (m_net && !m_lobby_open && !m_net_joining && m_screen == app_screen::in_game)
    {
        // The way back to the Lobby once it is closed: one press, top centre, under the header.
        const ImVec2 d = ImGui::GetIO().DisplaySize;
        ImGui::SetNextWindowPos({d.x * 0.5f, static_cast<float>(ui::header_panel_height) + ui::px(34.0f)},
                                ImGuiCond_Always, {0.5f, 0.0f}); // under the header and its alert chips
        constexpr ImGuiWindowFlags f = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove
                                     | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize
                                     | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings;
        if (ImGui::Begin("##net_lobby_reopen", nullptr, f))
        {
            if (ImGui::SmallButton("Lobby"))
                m_lobby_open = true;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("The players in this game and the join code.");
        }
        ImGui::End();
        return;
    }
    if (!m_lobby_open && !m_net_joining)
        return;
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({disp.x * 0.5f, disp.y * 0.5f}, ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize(ui::px(420.0f, 0.0f), ImGuiCond_Always);
    constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove
                                     | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize;
    if (!ImGui::Begin("Lobby##net_lobby", nullptr, flags))
    {
        ImGui::End();
        return;
    }
    if (m_net_joining)
        ImGui::TextUnformatted("Receiving the host's world...");
    else if (m_net && m_net->is_host())
    {
        ImGui::Text("Join code: %s", m_join_code.empty() ? "(no network address found)" : m_join_code.c_str());
        ImGui::SameLine();
        if (!m_join_code.empty() && ImGui::SmallButton("Copy"))
            ImGui::SetClipboardText(m_join_code.c_str());
        ImGui::TextDisabled("Port %u. Players on another network need the port forwarded.",
                            static_cast<unsigned>(m_net->port()));
    }
    ImGui::SeparatorText("Players");
    // The host knows its connections; a client reads the world's seat set, which
    // every instance holds alike (the first seat is the host's).
    std::vector<net::net_play::seat_row> rows;
    if (m_net && m_net->is_host())
        rows = m_net->roster();
    else if (m_net)
    {
        rows.push_back({m_world.player_entity, 0, true});
        for (const entity_id n : m_world.extra_seats)
            rows.push_back({n, 0, false});
    }
    // A nation the AI holds for a dropped human (BL-1880) is listed and marked,
    // on every instance alike: the held set is world state. The host's own rows
    // are its connections, so a held nation is added there.
    for (const entity_id n : m_world.rival_held_seats)
        if (std::none_of(rows.begin(), rows.end(), [n](const net::net_play::seat_row& r) { return r.nation == n; }))
            rows.push_back({n, 0, false});
    if (m_net)
        for (const net::net_play::seat_row& r : rows)
        {
            const auto it = m_world.nations.find(r.nation);
            const char* name = it != m_world.nations.end() ? it->second.name.c_str() : "(drawn on join)";
            const bool  held = !r.host && is_rival_held(m_world, r.nation);
            const char* mark = r.host                      ? "  (host)"
                             : held                        ? "  (AI)"
                             : r.nation == m_net->nation() ? "  (you)"
                                                           : "";
            ImGui::Text("%s%s", name, mark);
            if (held && ImGui::IsItemHovered())
                ImGui::SetTooltip("Its player dropped. The AI holds this nation until they rejoin.");
        }
    if (!m_lobby_log.empty())
    {
        ImGui::SeparatorText("Log");
        const std::size_t from = m_lobby_log.size() > 6 ? m_lobby_log.size() - 6 : 0;
        for (std::size_t i = from; i < m_lobby_log.size(); ++i)
            ImGui::TextDisabled("%s", m_lobby_log[i].c_str());
    }
    ImGui::Separator();
    if (m_net && m_net->is_host())
    {
        // Start is the session's first resume: every instance un-pauses on one step.
        if (ImGui::Button("Start", ui::px(130.0f, 30.0f)))
        {
            if (m_net_time.paused)
                m_net->submit_time({net::time_kind::resume, 0});
            m_lobby_open = false;
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Start the clock for everyone. Players may still join later.");
        ImGui::SameLine();
    }
    if (m_net && !m_net_joining && ImGui::Button("Close", ui::px(130.0f, 30.0f)))
        m_lobby_open = false;
    ImGui::SameLine();
    if (ImGui::Button("Leave", ui::px(130.0f, 30.0f)))
        net_end(std::string());
    ImGui::End();
}
