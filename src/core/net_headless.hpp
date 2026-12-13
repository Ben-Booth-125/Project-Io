#pragma once

// ---------------------------------------------------------------------------
// net_headless — `--host <port>` / `--join <addr:port>`: the loopback proof
// (BL-1877, MP_NETCODE_CORE, R8)
// ---------------------------------------------------------------------------
// Two headless instances play host-ordered lockstep over net_session +
// net_transport and write one state_hash line per session step. The HOST builds
// the campaign world the app opens on (world_gen.lua's parsed config,
// make_hard_coded_world, finish_campaign_world, then the seat - by --draw-seed
// when given, else the world-seed draw) from --seed. The CLIENT builds none: it
// takes the host's snapshot of its current boundary (BL-1878), at step 0 or,
// with --net-solo-steps, late. Agreeing logs are the proof.
//
// The host's session table says which nation the joining connection commands:
// the first major in the seat ranking no live connection holds (a test
// convenience; the lobby's random draw is BL-1879's). The seat entry the host
// stamps at the welcome seats it in the world on every instance (BL-1874).
//
// Every ACK carries the client's state_hash; the host compares it with its own
// and, on the first disagreement, sends a resync snapshot. --net-desync-at
// injects one divergence (verify-only) so that path runs; the client writes
// both worlds to --net-desync-dir.
//
// Both sides drive a SEEDED command generator over their own nation (the
// lockstep_twin generator: keyed (seed, step, i), read-only off the world), plus
// time commands; the host also sends two time commands on one step so "two on
// one tick apply in host order" (NR-1376) is exercised every run.

#include <cstdint>
#include <string>

namespace net
{

struct headless_args
{
    bool          hosting    = false;
    std::string   address;              ///< --join: the host's address
    std::string   bind_address;         ///< --host: the interface to listen on; empty = every one
    std::uint16_t port       = 0;
    std::uint32_t world_seed = 0;
    bool          draw_seed_set = false;
    std::uint32_t draw_seed  = 0;
    int           econ_ticks = 100;     ///< play until this many economy ticks have run
    int           cmds_per_step = 4;    ///< generator draws per step, per side
    std::string   hash_log;             ///< per-step state_hash log; empty = none
    bool          probe_once = false;   ///< --join: send one forged / truncated / overlong-TIME / bad-verb
                                        ///< message each at step 3 (the host must refuse them)
    int           wait_seconds = 1800;  ///< how long the host waits for a client
    int           solo_steps = 0;       ///< --host: steps played alone before waiting, so the client joins late
    int           desync_at  = -1;      ///< --join, verify-only: diverge this instance once, after this step
    std::string   desync_dir;           ///< --join: where a desync's snapshots go; empty = ./desync
};

/// Run the session. 0 on a completed run; non-zero on a refusal, a dropped peer
/// or a malformed stream from the host.
int run_headless(const headless_args& a);

} // namespace net
