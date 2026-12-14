#pragma once

#include <cstdint>

/// Three-layer fixed-timestep simulation clock.
///
/// Tick layers, finest to coarsest:
///   - **sim tick**  smallest step; `sim_ticks_per_day` of them make one day.
///                   Fine enough to interpolate smooth visual motion between.
///   - **day tick**  fires once per in-game day.
///   - **econ tick** fires every `econ_tick_days` — one 30-day month (Ben,
///                   2026-11-11; it was a quarter). Supply/demand and prices
///                   resolve here.
///
/// Real-time pacing is a speed multiplier (1x–5x). At 1x a day takes
/// `seconds_per_day_1x` real seconds; higher speeds divide that. Speed 0 pauses
/// the clock.
///
/// These calendar and pacing values are deliberately tentative — they are the
/// single place to retune game time. The render layer reads the tick counters
/// but never writes them.
class sim_loop
{
public:
    // --- tunable calendar / pacing constants ---
    static constexpr int    sim_ticks_per_day  = 12;  ///< Sim steps per in-game day.
    static constexpr int    days_per_month     = 30;  ///< Days per in-game month.
    static constexpr int    months_per_econ    = 1;   ///< Economy resolves monthly (Ben, 2026-11-11; was 3).
    static constexpr int    econ_tick_days     = days_per_month * months_per_econ; ///< 30 days.
    /// Real seconds per day at 1x. 6.0 (Ben, 2026-11-11): a month takes the real time a
    /// quarter did at 2.0, so a campaign year plays three times slower.
    static constexpr double seconds_per_day_1x = 6.0;
    static constexpr int    max_speed          = 5;

    /// Non-linear time multiplier for speed level s (1–5).
    /// Returns the real multiplier applied to the 1× pace reference.
    static double speed_multiplier(int s);

    sim_loop();

    /// Advance by wall-clock delta. Call exactly once per rendered frame.
    void tick();

    /// Set the speed multiplier. 0 pauses; any positive value is clamped to
    /// [1, max_speed].
    void set_speed(int speed);

    /// Advance the clock by exactly @p days in-game days, wall clock be
    /// damned — the counters step through the same on_sim_step path tick()
    /// uses, so every day/econ boundary fires exactly as if the time had
    /// elapsed. Works while paused (that is the point): BL-412's live agent
    /// seam gates the clock, and a TICK request releases one econ tick
    /// (`advance_days(econ_tick_days)`) without touching the speed dial.
    void advance_days(int days);
    /// BL-1879: in a networked game the session paces the clock, not the frame.
    /// Steps the clock towards its step limit, at most @p max_steps this call,
    /// moving the continuous day counter by the steps taken. No limit set: nothing
    /// moves. The speed dial is not consulted: the session stamped the limit, and a
    /// pause in the same turn as a stamp still owes that stamp's ticks.
    void step_to_limit(int max_steps);

    /// Restore the clock from a save (BL-536).
    ///
    /// The three counters and the elapsed-days accumulator ARE the clock; the
    /// frame-pacing members (`m_accum_ms`, `m_last_ms`) deliberately are not
    /// restored -- they measure wall-clock time between frames, and a save
    /// carries no meaningful value for "how long since the last frame". They
    /// re-seed on the next `tick()`.
    ///
    /// The speed is restored as SAVED rather than forced to paused. A campaign
    /// that was running at 4x resumes at 4x, which is what a player means by
    /// "resume"; the alternative silently changes a setting on every load.
    ///
    /// @param sim_tick_v     Sim tick to resume at.
    /// @param day_tick_v     Day tick to resume at.
    /// @param econ_tick_v    Econ tick to resume at.
    /// @param elapsed_days_v Fractional elapsed days.
    /// @param speed_v        Speed index, clamped to [0, max_speed].
    void restore(uint64_t sim_tick_v, uint64_t day_tick_v, uint64_t econ_tick_v,
                 double elapsed_days_v, int speed_v);

    /// THE LOCKSTEP STALL (BL-1877; MULTIPLAYER_PRINCIPLES.md § Host-ordered
    /// lockstep: "No client advances past a tick until it holds that tick's
    /// set"). The clock never steps past sim tick @p max_sim_tick: tick() and
    /// advance_days() stop there, and tick() treats a held frame as paused (the
    /// backlog dropped, so a release does not fast-forward). The session raises
    /// the limit as each boundary's set arrives. Unlimited by default, so a
    /// single-player clock is untouched. Never saved: it is session state.
    void set_step_limit(uint64_t max_sim_tick) { m_step_limit = max_sim_tick; }
    void clear_step_limit() { m_step_limit = no_step_limit; }
    uint64_t step_limit() const { return m_step_limit; }
    /// True while the clock stands at its step limit.
    bool held() const { return m_sim_tick >= m_step_limit; }
    static constexpr uint64_t no_step_limit = ~uint64_t{0};

    int  speed()  const { return m_speed; }
    bool paused() const { return m_speed == 0; }

    /// Total simulation steps completed since construction.
    uint64_t sim_tick()  const { return m_sim_tick; }

    /// In-game days elapsed since construction.
    uint64_t day_tick()  const { return m_day_tick; }

    /// Economy ticks (months) elapsed since construction.
    uint64_t econ_tick() const { return m_econ_tick; }

    /// Continuous in-game days elapsed since construction, including the
    /// fractional part of the current day. Advances smoothly with wall-clock
    /// time (scaled by speed) and freezes while paused — drives visual orbital
    /// motion, which wants finer resolution than the discrete day counter.
    double elapsed_days() const { return m_elapsed_days; }

    /// THE MOTION CLOCK (Ben, 2026-11-09: "convoys and units moving on the map seem to
    /// jitter"). The discrete day counter plus how far the sim has stepped into the
    /// current day, with the accumulator's partial step for smoothness. Unlike
    /// elapsed_days() it can never run ahead of or behind the day ticks the march and
    /// the convoys advance on: the catch-up clamp (max_catchup_steps) drops steps on a
    /// slow frame at speed while elapsed_days() keeps every millisecond, so the two
    /// drifted apart and a glide read "progress + rate x the day's fraction" against
    /// a fraction from the wrong clock - a step forward at each tick, a step back at
    /// each wrap. Its fraction is 0 exactly on the frame a day tick lands.
    double motion_days() const;

private:
    void on_sim_step();

    int m_speed = 1; ///< 0 = paused, otherwise 1..max_speed.

    static constexpr int max_catchup_steps = 8;

    double   m_accum_ms  = 0.0;
    uint64_t m_last_ms   = 0;
    uint64_t m_sim_tick  = 0;
    uint64_t m_day_tick  = 0;
    uint64_t m_econ_tick = 0;
    double   m_elapsed_days = 0.0; ///< Continuous in-game days; smooth, advanced in tick().
    uint64_t m_step_limit   = no_step_limit; ///< BL-1877: the lockstep stall.
};
