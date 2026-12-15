#include "sim_loop.hpp"

#include <SDL3/SDL.h>

#include <algorithm>

sim_loop::sim_loop()
    : m_last_ms(SDL_GetTicks())
{}

double sim_loop::speed_multiplier(int s)
{
    // Non-linear curve: 0.25× / 1× / 5× / 10× / 16× (III and IV raised, Ben 2026-11-19; III to 5×, 2026-11-20;
    // II to real time, Ben 2026-11-22).
    static constexpr double table[max_speed + 1] = { 0.0, 0.25, 1.0, 5.0, 10.0, 16.0 };
    if (s <= 0 || s > max_speed) return 0.0;
    return table[s];
}

void sim_loop::set_speed(int speed)
{
    m_speed = (speed <= 0) ? 0 : std::min(speed, max_speed);
}

void sim_loop::tick()
{
    const uint64_t now   = SDL_GetTicks();
    const double   delta = static_cast<double>(now - m_last_ms);
    m_last_ms = now;

    // Paused: consume elapsed wall-clock but advance nothing, and drop any
    // backlog so unpausing does not fast-forward.
    // BL-1902: a clock held at its lockstep step limit is paused for this frame
    // the same way - nothing advances and no backlog builds up behind the stall.
    if (m_speed == 0 || held())
    {
        m_accum_ms = 0.0;
        return;
    }

    // Real milliseconds per sim step at the current speed. Derived so that one
    // day (sim_ticks_per_day steps) takes seconds_per_day_1x / multiplier seconds.
    const double mult    = speed_multiplier(m_speed);
    const double step_ms = (seconds_per_day_1x * 1000.0)
                         / (sim_ticks_per_day * mult);

    // Continuous day counter for smooth visual motion. One day passes every
    // seconds_per_day_1x / multiplier real seconds, so days advance by delta scaled
    // accordingly. Decoupled from the discrete sim-step accumulator below.
    m_elapsed_days += (delta * mult) / (seconds_per_day_1x * 1000.0);

    m_accum_ms += delta;

    // Clamp to avoid a spiral of death when a frame hitch lets the accumulator
    // grow faster than the sim can drain it.
    if (m_accum_ms > step_ms * max_catchup_steps)
        m_accum_ms = step_ms * max_catchup_steps;

    while (m_accum_ms >= step_ms)
    {
        if (held()) // BL-1902: the stall lands mid-frame; drop what is left
        {
            m_accum_ms = 0.0;
            break;
        }
        on_sim_step();
        m_accum_ms -= step_ms;
    }
}

double sim_loop::motion_days() const
{
    double part = 0.0;
    if (m_speed > 0)
    {
        const double step_ms = (seconds_per_day_1x * 1000.0)
                             / (sim_ticks_per_day * speed_multiplier(m_speed));
        part = std::clamp(m_accum_ms / step_ms, 0.0, 1.0);
    }
    const double into_day = static_cast<double>(m_sim_tick % sim_ticks_per_day) + part;
    return static_cast<double>(m_day_tick)
         + std::min(into_day / static_cast<double>(sim_ticks_per_day), 1.0);
}

void sim_loop::advance_days(int days)
{
    if (days <= 0)
        return;
    // Step the discrete counters through on_sim_step so the day/econ boundary
    // logic stays single-sourced; move the continuous day counter in lockstep
    // so orbital motion and the survey clock see the same elapsed time.
    // BL-1902: never past the lockstep step limit; the continuous counter moves
    // by the steps actually taken.
    int taken = 0;
    for (int i = 0; i < days * sim_ticks_per_day && !held(); ++i, ++taken)
        on_sim_step();
    m_elapsed_days += static_cast<double>(taken) / static_cast<double>(sim_ticks_per_day);
}

void sim_loop::step_to_limit(int max_steps)
{
    m_last_ms  = SDL_GetTicks(); // a later tick() must not see the networked span as a backlog
    m_accum_ms = 0.0;
    if (m_step_limit == no_step_limit)
        return;
    int taken = 0;
    for (; taken < max_steps && !held(); ++taken)
        on_sim_step();
    m_elapsed_days += static_cast<double>(taken) / static_cast<double>(sim_ticks_per_day);
}

void sim_loop::restore(uint64_t sim_tick_v, uint64_t day_tick_v, uint64_t econ_tick_v,
                       double elapsed_days_v, int speed_v)
{
    m_sim_tick     = sim_tick_v;
    m_day_tick     = day_tick_v;
    m_econ_tick    = econ_tick_v;
    m_elapsed_days = elapsed_days_v;
    set_speed(speed_v); // clamps, so a corrupt speed cannot run the sim off the table

    // NOT restored, deliberately: m_accum_ms and m_last_ms are the frame-pacing
    // accumulator, and they mean "time since the previous frame". A save has no
    // answer for that. Zeroing m_accum_ms drops at most one partial sim step;
    // leaving m_last_ms alone lets the next tick() re-seed it against the real
    // clock. Restoring a stale m_last_ms would instead hand tick() an enormous
    // delta and burn the whole catch-up budget on the first frame after a load.
    m_accum_ms = 0.0;
}

void sim_loop::on_sim_step()
{
    ++m_sim_tick;

    // Day boundary: every sim_ticks_per_day steps.
    if (m_sim_tick % sim_ticks_per_day == 0)
    {
        ++m_day_tick;

        // Economy boundary: every econ_tick_days days.
        // Layer 1+: supply/demand resolution, tick-boundary snapshots, and
        // in-flight convoy progress evaluation hang off this boundary.
        if (m_day_tick % econ_tick_days == 0)
            ++m_econ_tick;
    }
}
