#pragma once

// ---------------------------------------------------------------------------
// net_session — host-ordered deterministic lockstep (BL-1902, MP_NETCODE_CORE)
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
// THE WORLD ARRIVES AS THE SNAPSHOT (BL-1878, MP_JOIN_AND_RESYNC; § Lobbies,
// § Desync). A client never builds the world. The host welcomes it at its
// current step boundary and sends that boundary's world snapshot in framed
// pieces (SNAP_BEGIN, then SNAP_PIECEs), then every set already closed past the
// boundary; the client loads the snapshot, checks the loaded world's state_hash
// against the header's, and plays on from the header's first step. A late join
// and a resync are the same path. Each ACK carries the client's state_hash after
// that step; the host compares it with its own for the same step, and the first
// disagreement names the step and sends that client a fresh snapshot (a resync)
// under a new EPOCH, so ACKs still in flight from before it are told apart.
//
// A DROPPED SEAT (BL-1880, MP_DROPPED_SEAT_AI; § A dropped seat; AI_OPPONENT.md
// § 11, "A dropped human's nation is run by the rival layer"). A welcomed
// client whose connection is LOST - a disconnect with no BYE first - has its
// nation handed to the rival layer: the host stamps an UNSEAT entry into the
// next set it closes (never into one already closed), and every instance calls
// hand_seat_to_rival on that step. A BYE is a human leaving for good, which the
// grant does not admit: no unseat. When a connection is next welcomed onto that
// nation, the host stamps a RESEAT entry (return_seat_to_human) instead of a
// seat entry, and the client takes the snapshot exactly as a late joiner does.
// The host writes both and orders them so the handover is clean: a dropped
// human's last commands (already queued) apply BEFORE its unseat, and a
// rejoined human's first commands AFTER its reseat - unseats close at the back
// of a set, reseats at the front. An unseat and a reseat for one nation that
// never left the host's queue cancel, and the stream never names either. The
// host's own nation never drops.
// TODO (lobby identity, BL-1880): nothing yet proves the rejoining connection
// is the dropped human - the session table seats a HELLO on the first pooled
// nation the rival layer holds, before any never-seated nation. A rejoin that
// must match the human waits on lobby identity.
//
// WIRE FORMAT (little-endian, one message per transport packet; byte 0 the type):
//   HELLO    c->h  type u8=1 | magic u32 'IOMP' | protocol u16 | build_id u64
//                  | world_save_version u32 | save_game_version u32        (23 B)
//   WELCOME  h->c  type=2 | protocol u16 | nation u32 | input_delay u16
//                  | first_step u32                                      (13 B)
//   REFUSE   h->c  type=3 | reason u8                                     (2 B)
//   COMMAND  c->h  type=4 | <command record>                             (82 B)
//   TIME     c->h  type=5 | kind u8 | speed u8                            (3 B)
//   TICK_SET h->c  type=6 | step u32 | count u16 | count x <entry>
//            entry: kind u8 (0 command, 1 time, 2 seat, 3 unseat, 4 reseat)
//                   | from_nation u32 | <command record> or (kind u8 | speed u8)
//                   or nothing (seat, unseat, reseat: the nation is from_nation)
//   ACK      c->h  type=7 | epoch u16 | step u32 | state_hash u64        (15 B)
//   BYE      both  type=8                                                 (1 B)
//   SNAP_BEGIN h->c type=9 | epoch u16 | reason u8 (0 join, 1 resync)
//                  | first_step u32 | diverged_step u32 | host_hash u64
//                  | client_hash u64 | econ_tick i32 | day_tick i32
//                  | speed u8 | paused u8 | session_econ u32 | first_live i32
//                  | clock_sim_tick u64 | state_hash u64 | total_bytes u32
//                  | piece_count u16                                      (68 B)
//   SNAP_PIECE h->c type=10 | epoch u16 | index u16 | bytes (k_snap_piece_bytes,
//                  the last piece the remainder)
// <command record> (81 B): verb u8 | corp u32 | subject u32 | tile u32 | type u8
//   | target u8 | recipe u16 | workforce u32 | road_tier u8 | road_side u8
//   | unit_type u16 | quantity f32 | floor_price f32 | order u32
//   | counterparty u32 | province u32 | as_nation u32 | air_provinces 8 x u32.
// corp_command::units (retired, inert) is not carried; tick is the stamped step.

#include "world/corp_command.hpp"
#include "world/entity.hpp"
#include "world/space_command.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

struct world;
class recipe_registry;

namespace net
{

using conn_id = std::uint32_t; // net_transport.hpp's handle, repeated so this header stands alone
using bytes   = std::vector<std::uint8_t>;

inline constexpr std::uint32_t k_magic            = 0x504D4F49u; // "IOMP" little-endian
inline constexpr std::uint16_t k_protocol_version = 6;       ///< 2: the snapshot join (BL-1878); 3: unseat / reseat (BL-1880), the clock and press entries (BL-1879); 4: the rejoin token in HELLO and WELCOME (NR-1410); 5: a space command carries an amount (BL-1920); 6: and no satellite role
inline constexpr std::uint16_t k_default_input_delay = 2;    ///< steps between submission and application
inline constexpr std::uint16_t k_max_input_delay  = 64;
inline constexpr std::size_t   k_max_set_entries  = 512;     ///< per step; more is refused, never truncated
inline constexpr std::uint64_t k_max_clock_until  = 1ull << 48; ///< a clock entry's sim tick, at most
inline constexpr std::size_t   k_max_sender_entries = 64;    ///< per step, per sender (commands + time), within the 512
/// BL-1879 review 2: per step, per sender, the bytes its entries take in the set.
/// A space press can carry about 1.1 KB, so the count cap alone let one client put
/// about 72 KB into every 50 ms set, fanned out to every peer. Eight KiB holds a
/// few full space presses or 64 commands; more is refused (set_full), never truncated.
inline constexpr std::size_t   k_max_sender_bytes = 8u * 1024u;
inline constexpr std::size_t   k_max_connections  = 64;      ///< rows the session table holds at once
inline constexpr std::size_t   k_command_record_bytes = 81;
inline constexpr std::size_t   k_snap_piece_bytes = 256u * 1024u;  ///< one SNAP_PIECE's payload (under the transport's 1 MiB)
inline constexpr std::size_t   k_max_snapshot_bytes = 256u * 1024u * 1024u; ///< a larger snapshot is refused
inline constexpr std::size_t   k_hash_window      = 1024;    ///< steps of the host's own hashes kept for comparison
inline constexpr int           k_max_resyncs      = 8;       ///< a seat diverging again after this many is dropped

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
    snap_begin = 9,
    snap_piece = 10,
    press      = 11, ///< BL-1879: a player press the corp verbs do not carry (net_press)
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
    world_mismatch,      ///< retired with protocol 1 (the world now arrives as the snapshot); never sent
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

/// Why a snapshot is sent: a client taking its first world, or a diverged client
/// taking the host's again.
enum class snap_reason : std::uint8_t { join = 0, resync = 1 };

/// SNAP_BEGIN: everything a client needs, beside the snapshot's own bytes, to
/// stand where the host stands at the boundary and play on from `first_step`.
/// `econ_tick` and `day_tick` are the world's counters the snapshot stream does
/// not carry; `speed` .. `clock_sim_tick` are the session's own clock.
struct snapshot_header
{
    std::uint16_t epoch         = 0;  ///< >= 1, strictly rising per connection
    snap_reason   reason        = snap_reason::join;
    std::uint32_t first_step    = 0;  ///< the first set applied after loading
    std::uint32_t diverged_step = 0;  ///< resync: the first step whose hashes disagreed (join: 0)
    std::uint64_t host_hash     = 0;  ///< resync: the host's state_hash at diverged_step
    std::uint64_t client_hash   = 0;  ///< resync: the client's, as its ACK reported it
    std::int32_t  econ_tick     = 0;
    std::int32_t  day_tick      = 0;
    std::uint8_t  speed         = 1;  ///< [1, max_speed]
    bool          paused        = false;
    std::uint32_t session_econ  = 0;  ///< economy ticks the session has played
    std::int32_t  first_live    = 0;  ///< the econ step the session's first tick ran as
    std::uint64_t clock_sim_tick = 0;
    std::uint64_t state_hash    = 0;  ///< the boundary world's; the loaded world must match it
    std::uint32_t total_bytes   = 0;  ///< [1, k_max_snapshot_bytes]
    std::uint16_t piece_count   = 0;  ///< exactly ceil(total_bytes / k_snap_piece_bytes)
};

struct ack_msg
{
    std::uint16_t epoch      = 0;
    std::uint32_t step       = 0;
    std::uint64_t state_hash = 0;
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
    /// The last clock entry applied (BL-1879): the sim tick every instance's clock
    /// may run to. Set only by a clock entry; the headless runner never sends one.
    std::uint64_t clock_until   = 0;
    bool          clock_stamped = false;
};

/// BL-1879: a player's press that is not a corp verb - the app's own executors
/// (the queueing build, the Build here "-", a queued order's cancel, mothball, a
/// space press, an army group made of several units). Applied by the very
/// functions the single-player app calls, as the sender's nation, so a press
/// lands the same in a networked game as alone. Untrusted: every field is
/// checked as the value that lands, and the nation is always the sender's.
struct net_press
{
    enum class op : std::uint8_t
    {
        build = 0,         ///< construct_or_queue_nation(tile, type, target, recipe)
        demolish = 1,      ///< demolish_building(subject)
        reduce = 2,        ///< reduce_on_tile(tile, type, target, recipe)
        cancel_queued = 3, ///< cancel_queued_build: the sender's own order of (tile, type, target, recipe), at index if still there
        mothball = 4,      ///< toggle subject's decommissioned flag, the sender's own building
        space = 5,         ///< apply_space_command(space), as the sender's nation
        army_group = 6,    ///< form (1) / merge (2) / split off (3) units into one group
    };
    op            what    = op::build;
    entity_id     tile    = null_entity;
    entity_id     subject = null_entity;  ///< demolish / mothball: a building; army_group: the merge target
    std::uint8_t  type    = 0;            ///< a building_type
    std::uint8_t  target  = 0;            ///< a resource_type
    std::uint16_t recipe  = 0xFFFF;
    std::uint32_t index   = 0;            ///< cancel_queued: the order's index
    std::uint8_t  group_kind = 0;         ///< army_group: 1 form, 2 merge, 3 split off
    std::vector<entity_id> units;         ///< army_group: at most k_max_press_units, ascending
    space_command space{};                ///< space: its nation is set to the sender at apply
};
inline constexpr std::size_t k_max_press_units       = 64;
inline constexpr std::size_t k_max_press_name_bytes  = 64;
inline constexpr std::size_t k_max_press_layout_bytes = 1024;

struct set_entry
{
    /// seat (BL-1899 x BL-1902): the host seats `from` in the world's seat set
    /// at this step, so every instance seats the same human at the same step
    /// and the scored AI stops playing that nation. Only the host writes one,
    /// when it welcomes a connection; a client never sends it.
    /// unseat (BL-1880): `from`'s human has dropped; the rival layer holds the
    /// nation from this step (hand_seat_to_rival). reseat: the human holds it
    /// again from this step (return_seat_to_human). Host-written only, like seat;
    /// a client never sends either. Both carry nothing past the nation.
    ///
    /// clock (BL-1879): the host's turn clock. A step in the app is a short
    /// wall-clock turn, not a day; each set carries how far every instance's
    /// sim clock may run (`until`, a sim tick), so presses land at the same
    /// clock point everywhere within a turn or two, at any game speed. Only the
    /// host writes one, last in its set; (3 and 4 are
    /// the dropped-seat entries above.)
    /// press (BL-1879): a player press the corp verbs do not carry (net_press).
    enum class kind : std::uint8_t { command = 0, time = 1, seat = 2, unseat = 3, reseat = 4, clock = 5, press = 6 };
    kind          what = kind::command;
    entity_id     from = null_entity; ///< the nation that sent it (seat: the nation seated)
    corp_command  cmd{};
    time_command  tc{};
    std::uint64_t until = 0;          ///< clock: the sim tick the clock may run to
    net_press     press{};            ///< press: what was pressed
};

struct tick_set
{
    std::uint32_t          step = 0;
    std::vector<set_entry> entries;
};

/// BL-1880: how many of @p s's entries are of kind @p k. For a runner's log; pure.
std::size_t count_entries(const tick_set& s, set_entry::kind k);

// --- codec: pure, total, and refusing ------------------------------------------
// Every decoder leaves its output untouched unless it returns true.

bytes encode_hello(const build_identity& id, std::uint64_t token = 0);
bytes encode_welcome(entity_id nation, std::uint16_t input_delay, std::uint32_t first_step,
                     std::uint64_t token = 1);
bytes encode_refuse(refusal r);
bytes encode_command(const corp_command& c);
bytes encode_time(const time_command& t);
bytes encode_press(const net_press& p);
bytes encode_tick_set(const tick_set& s);
bytes encode_ack(const ack_msg& a);
bytes encode_bye();
/// SNAP_BEGIN alone, exactly as @p h says (the codec does not fill the counts).
bytes encode_snap_begin(const snapshot_header& h);
bytes encode_snap_piece(std::uint16_t epoch, std::uint16_t index, const std::uint8_t* p, std::size_t n);
/// The whole framed snapshot: SNAP_BEGIN (with total_bytes and piece_count set
/// from @p snapshot) and then every SNAP_PIECE, in order. Empty when the
/// snapshot is empty or larger than k_max_snapshot_bytes.
std::vector<bytes> encode_snapshot(snapshot_header h, const bytes& snapshot);

struct hello_msg
{
    std::uint32_t  magic    = 0;
    std::uint16_t  protocol = 0;
    build_identity id{};
    /// NR-1410: the rejoin token a WELCOME gave this human for a seat, or 0. A
    /// held nation is offered only to the HELLO that carries its token.
    std::uint64_t  token    = 0;
};
struct welcome_msg
{
    std::uint16_t protocol    = 0;
    entity_id     nation      = null_entity;
    std::uint16_t input_delay = 0;
    std::uint32_t first_step  = 0;
    std::uint64_t token       = 0; ///< NR-1410: this seat's rejoin token, never 0
};

bool decode_hello(const std::uint8_t* p, std::size_t n, hello_msg& out);
bool decode_welcome(const std::uint8_t* p, std::size_t n, welcome_msg& out);
bool decode_refuse(const std::uint8_t* p, std::size_t n, refusal& out);
bool decode_command(const std::uint8_t* p, std::size_t n, corp_command& out);
bool decode_time(const std::uint8_t* p, std::size_t n, time_command& out);
bool decode_press(const std::uint8_t* p, std::size_t n, net_press& out);
bool decode_tick_set(const std::uint8_t* p, std::size_t n, tick_set& out);
bool decode_ack(const std::uint8_t* p, std::size_t n, ack_msg& out);
bool decode_snap_begin(const std::uint8_t* p, std::size_t n, snapshot_header& out);
/// A SNAP_PIECE's fields; @p data points into @p p. The piece's length is checked
/// against the header it belongs to by the client, not here.
bool decode_snap_piece(const std::uint8_t* p, std::size_t n, std::uint16_t& epoch, std::uint16_t& index,
                       const std::uint8_t*& data, std::size_t& len);

/// The host's actor gate for one command from the holder of @p nation: the verb
/// must be one a nation may send as itself on a wire, and both `corp` and
/// `as_nation` must name @p nation. refusal::none when it passes.
refusal gate_command(const corp_command& c, entity_id nation);

// --- the host ------------------------------------------------------------------

struct host_config
{
    build_identity         id{};
    std::uint16_t          input_delay = k_default_input_delay;
    entity_id              host_nation = null_entity;
    std::vector<entity_id> seat_pool;  ///< nations a joining connection may be given, in order
    /// NR-1410: seeds the rejoin tokens. The app draws it from the OS; a harness
    /// fixes it. Tokens are the host's, never world state.
    std::uint64_t          token_seed = 0;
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
        std::uint16_t epoch    = 0;  ///< the last snapshot sent; 0 = none yet
        bool          needs_snapshot = false; ///< owed one at the next boundary
        snap_reason   reason   = snap_reason::join;
        std::uint32_t diverged_step = 0;
        std::uint64_t host_hash   = 0;
        std::uint64_t client_hash = 0;
        int           resyncs  = 0;
        std::map<std::uint32_t, std::uint64_t> unverified; ///< ACKed hashes for steps the host has not applied
    };

    void on_connect(conn_id c);
    /// BL-1880: a welcomed connection that did not say BYE has DROPPED: its
    /// nation's unseat is owed to the next set closed, and the nation is held by
    /// the rival layer (rival_held) until a connection is welcomed onto it again.
    void on_disconnect(conn_id c);

    /// BL-1880: nations the host has handed to the rival layer and not yet back,
    /// as the stream will stand once every owed entry is closed. Ascending.
    const std::set<entity_id>& rival_held() const { return m_rival_held; }
    /// BL-1880: unseat / reseat entries written but not yet closed into a set.
    std::size_t owed() const { return m_owed_front.size() + m_owed_back.size(); }

    /// Feed one received message. Never touches a world. Returns the replies.
    /// A refused message changes nothing but the refusal counters - except a
    /// refused handshake, which closes the connection's seat for good. A HELLO
    /// is admitted at any step: the welcomed client is then owed a snapshot of
    /// the host's current boundary (snapshot_requests / begin_snapshot).
    std::vector<outgoing> on_message(conn_id c, const std::uint8_t* p, std::size_t n);

    /// The host's own state_hash after applying @p step. The runner records every
    /// step, in order; it is what clients' ACKs are compared against, and the
    /// last recorded step is the boundary a snapshot is taken at.
    void record_hash(std::uint32_t step, std::uint64_t hash);

    /// Connections owed a snapshot (a fresh join, or a desync caught), in conn
    /// order. The runner serves each at its next step boundary, BEFORE it applies
    /// another step or broadcasts another set.
    std::vector<conn_id> snapshot_requests() const;

    /// Start serving @p c's snapshot of the current boundary: a new epoch, the
    /// first step the last recorded step + 1, the client's ack reset to the
    /// boundary and its unverified hashes dropped. Returns the header's session
    /// fields (epoch, reason, first_step, diverged_step, the two hashes); the
    /// runner fills the world's. After it, the runner sends encode_snapshot and
    /// then every set already closed from first_step on.
    snapshot_header begin_snapshot(conn_id c);

    /// May @p c be sent this step's set? Welcomed, not gone, and not owed a snapshot.
    bool streaming(conn_id c) const;

    /// Connections dropped since the last call because they diverged again after
    /// k_max_resyncs resyncs: a divergence that recurs is a bug a snapshot cannot
    /// heal, and resending the world forever would wedge the session (and wrap the
    /// epoch). Their seats are left; the runner disconnects them.
    std::vector<conn_id> take_dropped();

    /// The last step record_hash was given; -1 before the first.
    std::int64_t last_applied() const { return m_last_applied; }
    std::uint64_t desyncs() const { return m_desyncs; }

    /// The host's own seat submits through the same gate, and its command
    /// through the wire's own encode/decode domain checks. False (and nothing
    /// queued) when refused.
    bool submit_local(const corp_command& cmd);
    bool submit_local_time(const time_command& tc);
    /// BL-1879: the host's own press, through the wire's checks like a command.
    bool submit_local_press(const net_press& p);

    /// Close step @p step: every entry queued so far, in arrival order, becomes
    /// its set - BL-1880: after the owed reseats and before the owed unseats,
    /// as many of those as the set's k_max_set_entries leaves room for (the rest
    /// close into the next step; an owed entry is never dropped). Returns the encoded TICK_SET to broadcast; the host applies the
    /// DECODED bytes too, so it plays exactly what its clients play.
    bytes close_step(std::uint32_t step);
    /// The same, with the host's clock entry last: every instance's clock may run
    /// to sim tick @p clock_until once this step's set is applied (BL-1879).
    bytes close_step(std::uint32_t step, std::uint64_t clock_until);
private:
    bytes close_step_with(std::uint32_t step, const set_entry* clock);
public:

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
    void    flag_desync(conn_id c, seat& s, std::uint32_t step, std::uint64_t host_h, std::uint64_t client_h);

    host_config               m_cfg;
    std::map<conn_id, seat>   m_seats;
    std::vector<set_entry>    m_pending;
    std::vector<set_entry>    m_owed_front;   ///< BL-1880: reseats, closed ahead of m_pending
    std::vector<set_entry>    m_owed_back;    ///< BL-1880: unseats, closed after m_pending
    std::set<entity_id>       m_rival_held;   ///< BL-1880: see rival_held()
    std::map<entity_id, std::uint64_t> m_tokens; ///< NR-1410: each seated nation's rejoin token
    std::uint64_t             m_token_state = 0;
    std::uint64_t             next_token();
public:
    /// NR-1410: a nation's rejoin token, or 0 (verification and the roster only).
    std::uint64_t token_of(entity_id n) const
    {
        const auto it = m_tokens.find(n);
        return it == m_tokens.end() ? 0 : it->second;
    }
private:
    std::map<entity_id, int>  m_pending_by; ///< this step's entries per sender
    std::map<entity_id, std::size_t> m_pending_bytes_by; ///< this step's entry bytes per sender
    std::uint32_t             m_next_close = 0;
    std::int64_t              m_last_applied = -1;
    std::map<std::uint32_t, std::uint64_t> m_hashes; ///< the host's own, the last k_hash_window steps
    std::uint64_t             m_desyncs = 0;
    std::vector<conn_id>      m_dropped;
    std::uint64_t             m_refused[static_cast<std::size_t>(refusal::count_)] = {};
};

// --- the client ----------------------------------------------------------------

class client_session
{
public:
    explicit client_session(build_identity id, std::uint64_t token = 0) : m_id(id), m_token(token) {}

    /// awaiting_welcome -> (WELCOME) awaiting_snapshot -> (the last SNAP_PIECE)
    /// playing. A resync's SNAP_BEGIN may arrive while playing: the client then
    /// drops its buffered sets and takes TICK_SETs again only once every piece
    /// of the new snapshot has arrived.
    enum class phase : std::uint8_t { awaiting_welcome, awaiting_snapshot, playing, refused, failed };

    bytes hello() const { return encode_hello(m_id, m_token); }
    /// NR-1410: the rejoin token this seat holds (the HELLO's until a WELCOME gives one).
    std::uint64_t token() const { return m_token; }

    /// Feed one message from the host. A malformed or out-of-order message is
    /// refused whole and changes nothing but the malformed counter; the caller,
    /// which knows a client cannot play on without the host's stream, ends.
    bool on_message(const std::uint8_t* p, std::size_t n);

    bool has_set(std::uint32_t step) const { return m_sets.count(step) != 0; }
    /// Move step @p step's set out (false when it has not arrived).
    bool take_set(std::uint32_t step, tick_set& out);

    /// A whole snapshot has arrived and not yet been taken.
    bool snapshot_ready() const { return m_snap_ready; }
    /// BL-1879: a snapshot is arriving or arrived and not yet taken - the world
    /// being played is about to be replaced, so its steps are not acked.
    bool snapshot_pending() const { return m_receiving || m_snap_ready; }
    /// Move the arrived snapshot out (false when none is ready). The caller
    /// loads it, checks the loaded world against `state_hash`, and plays from
    /// `first_step`; sets for first_step on may already be buffered.
    bool take_snapshot(snapshot_header& h, bytes& snapshot);

    phase         state() const { return m_phase; }
    entity_id     nation() const { return m_nation; }
    std::uint16_t input_delay() const { return m_delay; }
    std::uint32_t first_step() const { return m_first_step; } ///< WELCOME's first step
    std::uint16_t epoch() const { return m_epoch; }           ///< the snapshot ACKs answer to
    refusal       refused_because() const { return m_refusal; }
    std::uint64_t malformed() const { return m_malformed; }
    std::size_t   buffered() const { return m_sets.size(); }

private:
    build_identity                    m_id;
    std::uint64_t                     m_token  = 0;
    phase                             m_phase  = phase::awaiting_welcome;
    std::uint16_t                     m_epoch  = 0;
    bool                              m_receiving = false; ///< a snapshot's pieces are still arriving
    bool                              m_snap_ready = false;
    snapshot_header                   m_snap{};
    bytes                             m_snap_bytes;
    std::uint16_t                     m_next_piece = 0;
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
/// @p clock, seat entries through add_seat, and (BL-1880) unseat / reseat
/// entries through hand_seat_to_rival / return_seat_to_human. Returns how many commands applied. Deterministic: a pure function
/// of (world, set, clock).
int apply_tick_set(world& w, const recipe_registry& reg, const tick_set& set, session_time& clock,
                   std::vector<corp_command_result>* results = nullptr);

/// BL-1879: apply one press as @p nation, through the functions the app's own
/// executors call. Refuses (mutating nothing) a press the nation could not make
/// alone. Returns whether it acted. Deterministic.
bool apply_net_press(world& w, const recipe_registry& reg, entity_id nation, const net_press& p);

} // namespace net
