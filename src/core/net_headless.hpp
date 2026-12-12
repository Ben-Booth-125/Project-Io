#pragma once

// ---------------------------------------------------------------------------
// net_headless — `--host <port>` / `--join <addr:port>`: the loopback proof
// (BL-1877, MP_NETCODE_CORE, R8)
// ---------------------------------------------------------------------------
// Two headless instances, each building the campaign world the app opens on
// (world_gen.lua's parsed config, make_hard_coded_world, finish_campaign_world,
// then the seat - by --draw-seed when given, else the world-seed draw) from the
// same --seed, play host-ordered lockstep over net_session + net_transport and
// write one state_hash line per session step. Identical logs are the proof.
//
// Until the snapshot join (BL-1878) the client BUILDS the world rather than
// receiving it; the handshake refuses a client whose seeds or start hash differ.
// Until the seat set (BL-1874) the host's session table says which nation the
// joining connection commands: the first major in the seat ranking that is not
// the host's own seat. That nation stays under the rival layer in the world -
// widening the seat to N nations is BL-1874's - so the proof exercises the
// command stream and the actor gate, not the seat set.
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
};

/// Run the session. 0 on a completed run; non-zero on a refusal, a dropped peer
/// or a malformed stream from the host.
int run_headless(const headless_args& a);

} // namespace net
