#pragma once
// net_play — a networked game inside the running app (BL-1879, MP_PRIVATE_LOBBY).
//
// docs/multiplayer/MULTIPLAYER_PRINCIPLES.md § Host-ordered lockstep, § Lobbies, § Seats.
//
// The headless runner (net_headless.cpp) drives a session with blocking loops;
// the app cannot block its frame. This is the same session, one frame at a
// time: `pump` reads the transport every frame, and the app asks for the next
// step's set only when its clock stands at a step boundary. Nothing here
// touches a world: the app applies each set (apply_tick_set) and steps its own
// economy, then reports the boundary's hash back through `finish_step`.
//
// A STEP is a TURN of k_turn_ms wall time, not a day or a month. The host
// closes one per turn and stamps into it how far every clock may run (a clock
// entry: a sim tick, grown by the turn's wall time at the session's speed, and
// not at all while paused). Every instance applies the turn's presses and then
// runs its clock to that tick, so presses land at the same clock point
// everywhere, about input-delay turns after they are pressed.
//
// THE SNAPSHOT IS THE SAVE. A joining or resyncing app receives the host's
// save game, written at the boundary, and opens it through the app's own load
// path, so the calendar, the generation report and every presentation cache
// arrive as a loaded save's do; the header's state_hash is checked against
// the loaded world before a step is played. (The headless runner sends the
// bare world stream instead: a headless client cannot join an app host.)

#include "net_session.hpp"
#include "net_transport.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace net
{

inline constexpr std::uint16_t k_default_port   = 47877;
/// A step in the app is one TURN of this much wall time, paused or running: a
/// press lands input-delay turns later (about 100 ms), at any game speed.
inline constexpr std::uint32_t k_turn_ms        = 50;
/// BL-1896: a welcomed client the session is waiting on that has acked nothing
/// for this long is dropped (its nation goes to the rival layer), so the rest play
/// on in seconds instead of the transport's two to ten minutes.
inline constexpr std::uint32_t k_drop_silence_ms   = 10000;
/// BL-1896: a client just sent a snapshot is loading it and acks nothing until it
/// has; it is not dropped for silence until this long after the snapshot went.
inline constexpr std::uint32_t k_snapshot_grace_ms = 120000;
/// BL-1896: a client that has heard nothing from the host for this long ends. Twice
/// the host's own drop span, since the host sends nothing while it waits on another.
inline constexpr std::uint32_t k_host_silence_ms   = 2 * k_drop_silence_ms + 5000;
/// BL-1896: a pump this long after the last one is a hitch on this machine, not
/// silence from the others; every silence clock restarts.
inline constexpr std::uint32_t k_hitch_ms          = 2000;

/// A private lobby's join code: an IPv4 address and port as ten characters of
/// Crockford base32 (no I, L, O, U), so it can be read aloud. Empty when
/// @p ipv4 is not a dotted IPv4 address.
std::string encode_join_code(const std::string& ipv4, std::uint16_t port);
/// The address and port a join code, or a typed "host[:port]", names. False
/// when it is neither; @p host and @p port untouched then.
bool parse_join_target(const std::string& text, std::string& host, std::uint16_t& port);
/// This machine's first non-loopback IPv4 address, for the lobby's code; empty
/// when none is found.
std::string local_ipv4();

class net_play
{
public:
    enum class role : std::uint8_t { host, client };

    /// What the app must do after a pump, read and cleared by the app.
    struct events
    {
        bool snapshot_arrived = false; ///< client: take_snapshot, open it, then `snapshot_loaded`
        bool lost             = false; ///< the session cannot go on (see `why`)
        std::vector<std::string> notes; ///< lines for the lobby's log
    };

    /// Host on @p port (every interface when @p bind is empty). @p host_nation is
    /// the host's own seat; @p seat_pool the majors a joiner may be drawn, in the
    /// draw's order. Null with @p err set on failure.
    static std::unique_ptr<net_play> host(std::uint16_t port, const std::string& bind, entity_id host_nation,
                                          std::vector<entity_id> seat_pool, std::string* err);
    /// Join @p host_name:@p port; blocks up to @p timeout_ms for the connection.
    static std::unique_ptr<net_play> join(const std::string& host_name, std::uint16_t port,
                                          std::uint32_t timeout_ms, std::string* err);

    role kind() const { return m_role; }
    bool is_host() const { return m_role == role::host; }

    /// Read the transport (never blocks). @p at_boundary: the app's clock stands
    /// at a step boundary, so a snapshot the host owes may be served now through
    /// @p save_now, which writes the boundary's save and returns its bytes
    /// (empty on failure) and @p fill, which fills the header's clock fields.
    template <class SaveFn, class FillFn>
    events pump(bool at_boundary, SaveFn&& save_now, FillFn&& fill);

    /// The set for the next step, when it may be played now (false otherwise).
    /// Host: once a turn has passed and every client is within D steps, closes
    /// step+D with its clock entry, grown from the last by the turn's wall time
    /// at @p clock's effective speed.
    bool next_set(const session_time& clock, tick_set& out);
    /// Host: the sim tick the clock stands at as hosting begins.
    void start_clock(std::uint64_t sim_tick) { m_clock_target = sim_tick; }
    /// The step just played ends at a boundary hashing @p hash.
    void finish_step(std::uint64_t hash);

    /// A local press: the host's own seat submits; a client sends it.
    void submit(const corp_command& cmd);
    void submit_time(const time_command& tc);
    /// BL-1879: a press the corp verbs do not carry (net_press).
    void submit_press(const net_press& p);

    /// Client: the arrived snapshot (after `events::snapshot_arrived`).
    bool take_snapshot(snapshot_header& h, bytes& snap);
    /// Client: the snapshot is open and hashed as the header says; play from its first step.
    void snapshot_loaded(const snapshot_header& h);

    std::uint32_t step() const { return m_step; }
    bool          playing() const; ///< client: has a world to play; host: always
    entity_id     nation() const;  ///< this instance's seat
    const std::string& why() const { return m_why; }

    /// The lobby's roster: the host first, then each welcomed connection.
    struct seat_row { entity_id nation = null_entity; conn_id conn = 0; bool host = false; };
    std::vector<seat_row> roster() const;
    std::uint16_t port() const { return m_port; }
    std::uint64_t desyncs() const;
    int           resyncs() const { return m_resyncs; }

private:
    net_play() = default;
    void broadcast(const bytes& b);
    void close_and_send(std::uint32_t step);
    void fail(const std::string& why);

    role                               m_role = role::host;
    std::unique_ptr<transport>         m_t;
    std::unique_ptr<host_session>      m_hs;
    std::unique_ptr<client_session>    m_cs;
    entity_id                          m_host_nation = null_entity;
    std::uint16_t                      m_port = 0;
    std::uint16_t                      m_delay = k_default_input_delay;
    std::uint32_t                      m_step = 0;
    std::map<std::uint32_t, bytes>     m_sent; ///< host: closed sets not yet played here
    std::map<std::uint32_t, tick_set>  m_own;
    std::chrono::steady_clock::time_point m_last_step{};
    std::uint64_t                      m_clock_target = 0;   ///< host: the last clock entry stamped
    double                             m_clock_acc    = 0.0; ///< host: sim ticks owed, below one
    bool                               m_lost = false;
    std::string                        m_why;
    int                                m_resyncs = 0;
    events                             m_ev;
    /// Host: HELLOs that arrived between boundaries, answered at the next one, so
    /// the welcome's first step and the snapshot's are the same step (a welcome
    /// mid-turn named one step and the snapshot, served at the boundary, the next).
    std::vector<std::pair<conn_id, bytes>> m_held_hellos;
    void host_receive(conn_id c, const bytes& data);

    // BL-1896: wall-clock silence, the app's own (never world state).
    using clock_t = std::chrono::steady_clock;
    struct progress { std::int64_t acked = -2; clock_t::time_point since{}; };
    std::map<conn_id, progress>             m_progress;  ///< host: each seat's last ack and when it moved
    /// host: when each seat was last sent a snapshot, and the step it opens on.
    /// The grace ends at the first ACK of that step (the load is done), not at
    /// the end of its span, so a client lost just after joining drops in seconds.
    struct snap_grace { clock_t::time_point sent{}; std::uint32_t first_step = 0; };
    std::map<conn_id, snap_grace>           m_snap_sent;
    clock_t::time_point                     m_last_pump{};
    clock_t::time_point                     m_heard{};    ///< client: the host's last message
    void drop_silent_seats();
    /// NR-1410: the client's key into the process's rejoin tokens ("host:port").
    std::string m_join_key;
    void remember_token();
    static std::map<std::string, std::uint64_t>& rejoin_tokens();
};

// --- the pump, inline: it calls back into the app ------------------------------

template <class SaveFn, class FillFn>
net_play::events net_play::pump(bool at_boundary, SaveFn&& save_now, FillFn&& fill)
{
    if (!m_t || m_lost)
    {
        events out = std::move(m_ev);
        m_ev = {};
        out.lost = m_lost;
        return out;
    }
    if (m_role == role::host && at_boundary && !m_held_hellos.empty())
    {
        std::vector<std::pair<conn_id, bytes>> held;
        held.swap(m_held_hellos);
        for (const auto& [c, data] : held)
            host_receive(c, data);
    }
    {
        // BL-1896: a long gap since the last pump is this machine's hitch; restart
        // every silence clock rather than read it as the others going quiet.
        const auto now = clock_t::now();
        if (m_last_pump != clock_t::time_point{} && now - m_last_pump > std::chrono::milliseconds(k_hitch_ms))
        {
            for (auto& [c, pr] : m_progress)
                pr.since = now;
            m_heard = now;
        }
        m_last_pump = now;
    }
    transport_event ev;
    while (m_t->poll(ev, 0))
    {
        if (m_role == role::host)
        {
            switch (ev.what)
            {
                case transport_event::kind::connected:
                    m_hs->on_connect(ev.conn);
                    m_ev.notes.push_back("a player is connecting");
                    break;
                case transport_event::kind::received:
                    if (!at_boundary && !ev.data.empty() && ev.data[0] == static_cast<std::uint8_t>(msg_type::hello))
                        m_held_hellos.emplace_back(ev.conn, std::move(ev.data));
                    else
                        host_receive(ev.conn, ev.data);
                    break;
                case transport_event::kind::disconnected:
                    m_held_hellos.erase(std::remove_if(m_held_hellos.begin(), m_held_hellos.end(),
                                                       [&](const auto& h) { return h.first == ev.conn; }),
                                        m_held_hellos.end());
                    m_hs->on_disconnect(ev.conn);
                    m_ev.notes.push_back("a player left");
                    break;
                default: break;
            }
        }
        else
        {
            if (ev.what == transport_event::kind::disconnected)
            {
                fail("the host closed the session");
                break;
            }
            if (ev.what == transport_event::kind::received)
                m_heard = clock_t::now();
            if (ev.what == transport_event::kind::received && !m_cs->on_message(ev.data.data(), ev.data.size()))
            {
                if (m_cs->state() == client_session::phase::refused)
                    fail("the host refused this game (another build or a full table)");
                else
                    fail("the host sent a message this game cannot read");
                break;
            }
        }
    }
    if (m_role == role::host)
    {
        for (const conn_id c : m_hs->take_dropped())
        {
            // NR-1410: the rival layer takes the nation now, not when the
            // transport's disconnect completes.
            m_hs->on_disconnect(c);
            m_ev.notes.push_back("a player kept diverging and was dropped; the AI holds their nation");
            m_t->disconnect(c);
        }
        drop_silent_seats();
        if (at_boundary)
            for (const conn_id c : m_hs->snapshot_requests())
            {
                const bytes snap = save_now();
                if (snap.empty())
                {
                    fail("the host could not write its snapshot");
                    break;
                }
                snapshot_header h = m_hs->begin_snapshot(c);
                fill(h);
                const std::vector<bytes> framed = encode_snapshot(h, snap);
                if (framed.empty())
                {
                    fail("the host's snapshot is too large to send");
                    break;
                }
                for (const bytes& m : framed)
                    m_t->send(c, m);
                m_snap_sent[c] = {clock_t::now(), h.first_step}; // BL-1896: its load is not silence
                for (auto it = m_sent.lower_bound(h.first_step); it != m_sent.end(); ++it)
                    m_t->send(c, it->second);
                m_ev.notes.push_back(h.reason == snap_reason::resync ? "a player diverged and was resynced"
                                                                     : "a player joined");
            }
        m_t->flush();
    }
    else
    {
        remember_token();
        if (m_cs->snapshot_ready())
            m_ev.snapshot_arrived = true;
        // BL-1896: a host that has sent nothing for this long is gone. Only while
        // this client is the one waiting: before the WELCOME the host may still be
        // generating its world; while a snapshot is arriving or loading, or sets
        // sit here unapplied (the ground still painting), the host is waiting on
        // US and rightly sends nothing new.
        const bool waiting_on_host = m_cs->state() == client_session::phase::playing
                                  && !m_cs->snapshot_pending() && m_cs->buffered() == 0
                                  && m_step >= m_cs->first_step();
        if (!waiting_on_host)
            m_heard = clock_t::now();
        if (!m_lost && waiting_on_host
            && clock_t::now() - m_heard > std::chrono::milliseconds(k_host_silence_ms))
            fail("the host stopped answering");
    }
    events out = std::move(m_ev);
    m_ev = {};
    out.lost = m_lost;
    return out;
}

} // namespace net
