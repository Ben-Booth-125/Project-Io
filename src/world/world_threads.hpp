#pragma once

// ---------------------------------------------------------------------------
// world_threads — the process-wide worker cap for world/* threaded passes
// (BL-1875, MP_TWIN_SIM_HARNESS; MULTIPLAYER_PRINCIPLES.md § The work,
// "Deterministic threaded passes").
// ---------------------------------------------------------------------------
// Three passes in src/world spread work over threads:
//   * logistics.cpp     — the batched flood-field build (strided jobs, each
//                         result at its own index, inserted in job order);
//   * market_clearing.cpp — the attraction field (per-thread partial fields,
//                         merged cell by cell as a lexicographic minimum);
//   * landscape_search.cpp — the scored-ahead walk (each candidate scored into
//                         its own slot, the serial walk replayed over them).
// Each one is written so its RESULT cannot depend on how many workers ran it;
// the count only moves wall time. This cap lets an instrument prove that —
// tools/verify/lockstep_twin.cpp ticks one world at cap 1 and its twin at the
// machine's count and compares digests every tick — and lets two lockstep
// instances on different machines be reasoned about as one.
//
// PROCESS STATE, NEVER WORLD STATE. The cap is not on `world`, is never saved
// and never enters `world::state_hash`: two instances with different caps must
// hold byte-identical worlds, which is the whole claim. 0 (the default) means
// "no cap": every pass keeps exactly the thread count it chose before this seam
// existed, so a default build is byte-identical in behaviour to one without it.

#include <atomic>

namespace world_threads_detail
{
inline std::atomic<unsigned>& cap_storage()
{
    static std::atomic<unsigned> cap{ 0u };
    return cap;
}

/// Diagnostic tallies (process state, read by instruments only): how many
/// threaded-pass entries asked for more than one worker, and how many ran with
/// more than one under the cap. Nothing in world/* reads them.
inline std::atomic<unsigned long long>& wanted_parallel()
{
    static std::atomic<unsigned long long> n{ 0ull };
    return n;
}
inline std::atomic<unsigned long long>& ran_parallel()
{
    static std::atomic<unsigned long long> n{ 0ull };
    return n;
}
} // namespace world_threads_detail

/// Set the process-wide ceiling on worker threads any world/* pass may use.
/// 0 removes the ceiling (each pass's own choice, the default); 1 makes every
/// pass serial on the calling thread.
inline void set_world_thread_cap(unsigned cap)
{
    world_threads_detail::cap_storage().store(cap, std::memory_order_relaxed);
}

/// The current ceiling; 0 = none.
inline unsigned world_thread_cap()
{
    return world_threads_detail::cap_storage().load(std::memory_order_relaxed);
}

/// @p wanted (a pass's own thread count) under the ceiling: unchanged when no
/// cap is set, otherwise min(wanted, cap), and never below 1.
template <class T>
inline T world_thread_budget(T wanted)
{
    const unsigned cap = world_thread_cap();
    T n = wanted;
    if (cap != 0u && n > static_cast<T>(cap))
        n = static_cast<T>(cap);
    if (n < static_cast<T>(1))
        n = static_cast<T>(1);
    if (wanted > static_cast<T>(1))
        world_threads_detail::wanted_parallel().fetch_add(1ull, std::memory_order_relaxed);
    if (n > static_cast<T>(1))
        world_threads_detail::ran_parallel().fetch_add(1ull, std::memory_order_relaxed);
    return n;
}

/// The two diagnostic tallies above: (passes that wanted >1 worker, passes that
/// ran with >1). For an instrument proving a threaded pass actually ran threaded.
inline unsigned long long world_threaded_passes_wanted()
{
    return world_threads_detail::wanted_parallel().load(std::memory_order_relaxed);
}
inline unsigned long long world_threaded_passes_ran()
{
    return world_threads_detail::ran_parallel().load(std::memory_order_relaxed);
}
