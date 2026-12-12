#pragma once

// ---------------------------------------------------------------------------
// net_session — host-ordered deterministic lockstep (BL-1877, MP_NETCODE_CORE)
// ---------------------------------------------------------------------------
// docs/multiplayer/MULTIPLAYER_PRINCIPLES.md § Host-ordered lockstep. One
// instance hosts and ORDERS the commands: each client sends its corp_commands
// (and its time commands) to the host; the host stamps each with the session
// step it applies on, a fixed input delay ahead, and broadcasts every step's
// full ordered set - an empty set is still sent - to every client, itself
// included. No instance applies step s until it holds step s's set: that is the
// stall. The slowest instance sets the pace (the host does not run more than
// the input delay ahead of its slowest client's acknowledgement).
//
// THE SESSION STEP, AND WHY IT IS NOT THE ECONOMY TICK. A step is the unit the
// host orders commands in. Applying a step's set happens at the step boundary;
// then, unless the session is paused, the world advances one economy tick. A
// paused session keeps stepping - sets keep flowing - and advances no tick, so a
// RESUME can arrive while paused. Were the step the econ tick, a pause would
// stop the very stream that carries the resume.
//
// TIME BELONGS TO THE SESSION (Ben, 2026-12-11, NR-1376). Speed, pause and resume
// are session commands in the same stream, which ANY player may send; two
// stamped for one step apply in the host's order, so the last one stands.
//
// EVERY MESSAGE IS UNTRUSTED (io-standing-rules.md: an AI-facing seam is an
// untrusted input boundary; the doc applies it to every network message). Each
// field is decoded at its exact wire width and range-checked as the value that
// lands - before any narrowing cast; a violation rejects the WHOLE message and
// mutates nothing; nothing is clamped, wrapped or truncated. A length that is
// not exactly the message's own is a violation. The host decides which nation
// each connection may command (the session table, connection -> nation) and
// refuses a forged actor, exactly as --serve's session actor does.
//
// Nothing here touches a world until `apply_tick_set`, which runs at the step
// boundary and goes through apply_corp_command (the player-grade seam) only.
// No ENet here: the session speaks bytes; net_transport moves them.
//
// WIRE FORMAT (little-endian, one message per transport packet; byte 0 the type):
//   HELLO    c->h  type u8=1 | magic u32 'IOMP' | protocol u16 | build_id u64
//                  | world_save_version u32 | save_game_version u32
//                  | world_seed u32 | draw_seed u32 | start_hash u64      (39 B)
//   WELCOME  h->c  type=2 | protocol u16 | nation u32 | input_delay u16
//                  | first_step u32                                      (13 B)
//   REFUSE   h->c  type=3 | reason u8                                     (2 B)
//   COMMAND  c->h  type=4 | <command record>                             (82 B)
//   TIME     c->h  type=5 | kind u8 | speed u8                            (3 B)
//   TICK_SET h->c  type=6 | step u32 | count u16 | count x <entry>
//            entry: kind u8 (0 command, 1 time, 2 seat) | from_nation u32
//                   | <command record> or (kind u8 | speed u8) or nothing (seat)
//   ACK      c->h  type=7 | step u32                                      (5 B)
//   BYE      both  type=8                                                 (1 B)
// <command record> (81 B): verb u8 | corp u32 | subject u32 | tile u32 | type u8
//   | target u8 | recipe u16 | workforce u32 | road_tier u8 | road_side u8
//   | unit_type u16 | quantity f32 | floor_price f32 | order u32
//   | counterparty u32 | province u32 | as_nation u32 | air_provinces 8 x u32.
// corp_command::units (retired, inert) is not carried; tick is the stamped step.

#include "world/corp_command.hpp"
#include "world/entity.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

struct world;
class recipe_registry;

namespace net
{

using conn_id = std::uint32_t; // net_transport.hpp's handle, repeated so this header stands alone
using bytes   = std::vector<std::uint8_t>;

inline constexpr std::uint32_t k_magic            = 0x504D4F49u; // "IOMP" little-endian
inline constexpr std::uint16_t k_protocol_version = 1;
inline constexpr std::uint16_t k_default_input_delay = 2;    ///< steps between submission and application
inline constexpr std::uint16_t k_max_input_delay  = 64;
inline constexpr std::size_t   k_max_set_entries  = 512;     ///< per step; more is refused, never truncated
inline constexpr std::size_t   k_max_sender_entries = 64;    ///< per step, per sender (commands + time), within the 512
inline constexpr std::size_t   k_max_connections  = 64;      ///< rows the session table holds at once
inline constexpr std::size_t   k_command_record_bytes = 81;

enum class msg_type : std::uint8_t
{
    hello    = 1,
    welcome  = 2,
    refuse   = 3,
    command  = 4,
    time     = 5,
    tick_set = 6,
    ack      = 7,
    bye      = 8,
};

/// Why a join was refused (REFUSE's reason byte) - or, for the counters, why a
/// message was.
enum class refusal : std::uint8_t
{
    none = 0,
    malformed,           ///< wrong length, unknown type, a field outside its domain
    bad_magic,
    protocol_version,
    build_id,            ///< a different binary: same-build play is the guarantee
    world_save_version,
    save_game_version,
    world_mismatch,      ///< seed, draw seed or the start state_hash disagree
    session_full,        ///< no nation left to seat this connection as
    out_of_phase,        ///< a message the connection's phase does not admit
    forged_actor,        ///< a command naming a nation this connection does not hold
    verb_not_allowed,    ///< a firm's verb, or take_seat: refused on every wire
    set_full,            ///< the step being filled already holds k_max_set_entries
    count_                ///< one past the last
};
const char* refusal_name(refusal r);

/// What the handshake compares (MULTIPLAYER_PRINCIPLES.md: "the join handshake
/// compares the build identity and the save-stream versions").
struct build_identity
{
    std::uint64_t build_id           = 0;
    std::uint32_t world_save_version = 0;
    std::uint32_t save_game_version  = 0;
};

/// The identity of THIS executable: a hash of its own image on disk, so two
/// instances agree exactly when they run the same binary.
std::uint64_t this_build_id();

/// The world both sides must hold before the first step. Until the snapshot join
/// (BL-1878) both instances BUILD it from the same seeds, so the host refuses a
/// client whose seeds or start hash disagree.
struct world_identity
{
    std::uint32_t world_seed = 0;
    std::uint32_t draw_seed  = 0;
    std::uint64_t start_hash = 0;
};

enum class time_kind : std::uint8_t
{
    set_speed = 0, ///< speed in [1, max_speed]
    pause     = 1, ///< speed must be 0
    resume    = 2, ///< speed must be 0
};

struct time_command
{
    time_kind    kind  = time_kind::set_speed;
    std::uint8_t speed = 1;
};

/// The session's clock state, changed only by applied time commands.
struct session_time
{
    int  speed  = 1;
    bool paused = false;
    int  effective() const { return paused ? 0 : speed; }
};

struct set_entry
{
    /// seat (BL-1874 x BL-1877): the host seats `from` in the world's seat set
    /// at this step, so every instance seats the same human at the same step
    /// and the scored AI stops playing that nation. Only the host writes one,
    /// when it welcomes a connection; a client never sends it.
    enum class kind : std::uint8_t { command = 0, time = 1, seat = 2 };
    kind         what = kind::command;
    entity_id    from = null_entity; ///< the nation that sent it (seat: the nation seated)
    corp_command cmd{};
    time_command tc{};
};

struct tick_set
{
    std::uint32_t          step = 0;
    std::vector<set_entry> entries;
};

// --- codec: pure, total, and refusing ------------------------------------------
// Every decoder leaves its output untouched unless it returns true.

bytes encode_hello(const build_identity& id, const world_identity& wi);
bytes encode_welcome(entity_id nation, std::uint16_t input_delay, std::uint32_t first_step);
bytes encode_refuse(refusal r);
bytes encode_command(const corp_command& c);
bytes encode_time(const time_command& t);
bytes encode_tick_set(const tick_set& s);
bytes encode_ack(std::uint32_t step);
bytes encode_bye();

struct hello_msg
{
    std::uint32_t  magic    = 0;
    std::uint16_t  protocol = 0;
    build_identity id{};
    world_identity wi{};
};
struct welcome_msg
{
    std::uint16_t protocol    = 0;
    entity_id     nation      = null_entity;
    std::uint16_t input_delay = 0;
    std::uint32_t first_step  = 0;
};

bool decode_hello(const std::uint8_t* p, std::size_t n, hello_msg& out);
bool decode_welcome(const std::uint8_t* p, std::size_t n, welcome_msg& out);
bool decode_refuse(const std::uint8_t* p, std::size_t n, refusal& out);
bool decode_command(const std::uint8_t* p, std::size_t n, corp_command& out);
bool decode_time(const std::uint8_t* p, std::size_t n, time_command& out);
bool decode_tick_set(const std::uint8_t* p, std::size_t n, tick_set& out);
bool decode_ack(const std::uint8_t* p, std::size_t n, std::uint32_t& out);

/// The host's actor gate for one command from the holder of @p nation: the verb
/// must be one a nation may send as itself on a wire, and both `corp` and
/// `as_nation` must name @p nation. refusal::none when it passes.
refusal gate_command(const corp_command& c, entity_id nation);

// --- the host ------------------------------------------------------------------

struct host_config
{
    build_identity         id{};
    world_identity         wi{};
    std::uint16_t          input_delay = k_default_input_delay;
    entity_id              host_nation = null_entity;
    std::vector<entity_id> seat_pool;  ///< nations a joining connection may be given, in order
};

struct outgoing
{
    conn_id conn            = 0;
    bytes   data;
    bool    then_disconnect = false;
};

class host_session
{
public:
    explicit host_session(host_config cfg);

    struct seat
    {
        entity_id     nation   = null_entity;
        bool          welcomed = false;
        bool          left     = false;
        std::int64_t  acked    = -1; ///< the last step this client has applied
    };

    void on_connect(conn_id c);
    void on_disconnect(conn_id c);

    /// Feed one received message. Never touches a world. Returns the replies.
    /// A refused message changes nothing but the refusal counters - except a
    /// refused handshake, which closes the connection's seat for good. A HELLO
    /// after step 0 has closed is refused (out_of_phase): late join is BL-1878's.
    std::vector<outgoing> on_message(conn_id c, const std::uint8_t* p, std::size_t n);

    /// The host's own seat submits through the same gate, and its command
    /// through the wire's own encode/decode domain checks. False (and nothing
    /// queued) when refused.
    bool submit_local(const corp_command& cmd);
    bool submit_local_time(const time_command& tc);

    /// Close step @p step: every entry queued so far, in arrival order, becomes
    /// its set. Returns the encoded TICK_SET to broadcast; the host applies the
    /// DECODED bytes too, so it plays exactly what its clients play.
    bytes close_step(std::uint32_t step);

    /// The next step close_step expects (steps are closed in order, once).
    std::uint32_t next_step_to_close() const { return m_next_close; }

    /// Pacing: may the host apply @p step? True when every seated, connected
    /// client has applied step - input_delay or later.
    bool clients_caught_up(std::uint32_t step) const;

    bool any_client_welcomed() const;
    bool all_clients_left() const;
    const std::map<conn_id, seat>& seats() const { return m_seats; }
    std::size_t pending() const { return m_pending.size(); }
    std::uint64_t refused(refusal r) const { return m_refused[static_cast<std::size_t>(r)]; }
    std::uint64_t refused_total() const;
    const host_config& config() const { return m_cfg; }

private:
    refusal handshake(const hello_msg& h, entity_id& nation_out) const;
    bool    enqueue(const set_entry& e); ///< both caps; counts set_full on refusal
    void    count(refusal r) { ++m_refused[static_cast<std::size_t>(r)]; }

    host_config               m_cfg;
    std::map<conn_id, seat>   m_seats;
    std::vector<set_entry>    m_pending;
    std::map<entity_id, int>  m_pending_by; ///< this step's entries per sender
    std::uint32_t             m_next_close = 0;
    std::uint64_t             m_refused[static_cast<std::size_t>(refusal::count_)] = {};
};

// --- the client ----------------------------------------------------------------

class client_session
{
public:
    client_session(build_identity id, world_identity wi) : m_id(id), m_wi(wi) {}

    enum class phase : std::uint8_t { awaiting_welcome, playing, refused, failed };

    bytes hello() const { return encode_hello(m_id, m_wi); }

    /// Feed one message from the host. A malformed or out-of-order message is
    /// refused whole; from the host that is fatal (phase::failed), since a
    /// client cannot play on without the host's stream.
    bool on_message(const std::uint8_t* p, std::size_t n);

    bool has_set(std::uint32_t step) const { return m_sets.count(step) != 0; }
    /// Move step @p step's set out (false when it has not arrived).
    bool take_set(std::uint32_t step, tick_set& out);

    phase         state() const { return m_phase; }
    entity_id     nation() const { return m_nation; }
    std::uint16_t input_delay() const { return m_delay; }
    std::uint32_t first_step() const { return m_first_step; } ///< WELCOME's first step
    refusal       refused_because() const { return m_refusal; }
    std::uint64_t malformed() const { return m_malformed; }
    std::size_t   buffered() const { return m_sets.size(); }

private:
    build_identity                    m_id;
    world_identity                    m_wi;
    phase                             m_phase  = phase::awaiting_welcome;
    entity_id                         m_nation = null_entity;
    std::uint16_t                     m_delay  = 0;
    std::uint32_t                     m_next_set = 0;
    std::uint32_t                     m_first_step = 0;
    refusal                           m_refusal = refusal::none;
    std::uint64_t                     m_malformed = 0;
    std::map<std::uint32_t, tick_set> m_sets;
};

// --- the step boundary -----------------------------------------------------------

/// Apply one step's set at the step boundary, in the host's order: commands
/// through apply_corp_command (stamped `tick = set.step`), time commands onto
/// @p clock. Returns how many commands applied. Deterministic: a pure function
/// of (world, set, clock).
int apply_tick_set(world& w, const recipe_registry& reg, const tick_set& set, session_time& clock,
                   std::vector<corp_command_result>* results = nullptr);

} // namespace net
