#include "format.hpp"

#include "core/sim_loop.hpp"
#include "world/placement_rules.hpp" // promotion_threshold (BL-1861)
#include "world/world.hpp"
#include "world/hard_coded_world.hpp" // world_params{}.epoch_year — the pre-world default

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>

namespace ui::fmt {

namespace {

// Calendar constants. The first three mirror sim_loop's tentative calendar so
// there is one source of truth for month/quarter lengths; quarters_per_year
// completes the calendar (sim_loop defines no year) and is documented as the
// natural 4-quarter year.
constexpr int days_per_month     = sim_loop::days_per_month;   // 30
constexpr int months_per_quarter = 3; // the calendar's quarter (no longer the econ tick, BL-1642)
constexpr int quarters_per_year  = 4;
constexpr int months_per_year    = months_per_quarter * quarters_per_year; // 12
constexpr int days_per_year      = days_per_month * months_per_year;       // 360

// The live campaign's epoch year (BL-705). Seeded from `world_params`' own
// default so a menu-only session — no world generated yet — reads the year a
// default campaign would, and republished by the app whenever a world is made
// or loaded. Single-threaded by construction: the app writes it on the main
// thread at world-swap time, and every reader is an ImGui draw on that thread.
// Display only; nothing simulated is derived from it.
int g_campaign_epoch_year = static_cast<int>(world_params{}.epoch_year);

// Magnitude abbreviation thresholds, ascending. Each suffix applies once the
// magnitude reaches its divisor.
struct magnitude_suffix
{
    double      divisor;
    const char* suffix;
};
constexpr std::array<magnitude_suffix, 4> magnitude_suffixes = {{
    { 1e12, "T" },
    { 1e9,  "B" },
    { 1e6,  "M" },
    { 1e3,  "k" },
}};


// Month abbreviations, indexed 0-11 (January..December). The 12 thirty-day
// calendar months map directly onto Jan–Dec.
constexpr std::array<const char*, months_per_year> month_abbrevs = {{
    "Jan", "Feb", "Mar", "Apr", "May", "Jun",
    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
}};

} // namespace

sign sign_of(double value, double epsilon)
{
    if (value > epsilon)  return sign::positive;
    if (value < -epsilon) return sign::negative;
    return sign::zero;
}

std::string abbreviate(double value)
{
    char buf[32];

    const double magnitude = std::fabs(value);
    for (const magnitude_suffix& m : magnitude_suffixes)
    {
        if (magnitude >= m.divisor)
        {
            std::snprintf(buf, sizeof(buf), "%.1f%s", value / m.divisor, m.suffix);
            return buf;
        }
    }

    // Below 1000: print as a whole number — fractional units are noise at this
    // scale and the abbreviated forms above already carry the only decimal.
    std::snprintf(buf, sizeof(buf), "%.0f", value);
    return buf;
}

namespace {

/// @p m (0 < m) to three significant figures in plain decimal, never more than two
/// decimal places (Ben, 2026-12-10: 0.01, 1.01, 10.1, 100); @p m is assumed below
/// 1000 before rounding. Returns false when rounding carries it to 1000.
bool sig3_plain(double m, char* buf, std::size_t n)
{
    int decimals = 2 - static_cast<int>(std::floor(std::log10(m)));
    if (decimals < 0)
        decimals = 0;
    if (decimals > 2)
        decimals = 2;
    // Rounding may carry across a power of ten (9.996 -> 10.00): one fewer decimal.
    const double scale   = std::pow(10.0, decimals);
    const double rounded = std::round(m * scale) / scale;
    if (rounded >= 1000.0)
        return false;
    if (decimals > 0 && rounded >= std::pow(10.0, 3 - decimals))
        --decimals;
    std::snprintf(buf, n, "%.*f", decimals, m);
    return true;
}

} // namespace

std::string sig3(double value)
{
    char buf[32];
    if (!std::isfinite(value))
        return "-";
    const double magnitude = std::fabs(value);
    if (magnitude == 0.0)
        return "0";
    const char* sign_str = (value < 0.0) ? "-" : "";
    // Two decimal places at most: a non-zero figure that would print "0.00" says so
    // rather than reading as a zero.
    if (magnitude < 0.005)
        return value < 0.0 ? ">-0.01" : "<0.01";

    if (magnitude < 1000.0 && sig3_plain(magnitude, buf, sizeof buf))
        return std::string(sign_str) + buf;

    // 1000 and above (or rounded up to it). `magnitude_suffixes` is held largest
    // first, so walk it from the back (k, M, B, T): the first suffix whose mantissa
    // stays below 1000 once rounded to three figures. That carries a rounding
    // boundary up a suffix (999.96k -> 1.00M) without a special case.
    for (std::size_t i = magnitude_suffixes.size(); i-- > 0;)
    {
        const magnitude_suffix& m = magnitude_suffixes[i];
        if (sig3_plain(magnitude / m.divisor, buf, sizeof buf))
            return std::string(sign_str) + buf + m.suffix;
    }
    // Past the largest suffix: whole units of it.
    std::snprintf(buf, sizeof buf, "%.0f%s", magnitude / magnitude_suffixes[0].divisor,
                  magnitude_suffixes[0].suffix);
    return std::string(sign_str) + buf;
}

std::string credits(double amount)
{
    return "Cr " + abbreviate(amount);
}

std::string signed_delta(double value)
{
    switch (sign_of(value))
    {
        case sign::zero:     return "±0"; // ±0 — matches the header placeholder style
        case sign::positive: return "+" + abbreviate(value);
        case sign::negative: return abbreviate(value); // abbreviate keeps the '-'
    }
    return abbreviate(value);
}

std::string rate(double value, const char* per_unit)
{
    return signed_delta(value) + " / " + (per_unit ? per_unit : "");
}

std::string percent(double fraction, int decimals)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.*f%%", decimals, fraction * 100.0);
    return buf;
}

std::string ordinal_day(int day)
{
    const int rem100 = day % 100;
    const char* suffix = "th";
    if (rem100 < 11 || rem100 > 13)
    {
        switch (day % 10)
        {
            case 1: suffix = "st"; break;
            case 2: suffix = "nd"; break;
            case 3: suffix = "rd"; break;
            default: suffix = "th"; break;
        }
    }
    return std::to_string(day) + suffix;
}

const char* month_abbrev(int month)
{
    if (month < 1 || month > months_per_year)
        return "?";
    return month_abbrevs[static_cast<std::size_t>(month - 1)];
}

int campaign_epoch_year()
{
    return g_campaign_epoch_year;
}

void set_campaign_epoch_year(int year)
{
    g_campaign_epoch_year = year;
}

calendar_date date_from_day(uint64_t day_tick)
{
    const uint64_t day_of_year = day_tick % static_cast<uint64_t>(days_per_year);
    const int      month_index = static_cast<int>(day_of_year) / days_per_month; // 0-11

    calendar_date d;
    d.year    = static_cast<int>(day_tick / static_cast<uint64_t>(days_per_year)) + g_campaign_epoch_year;
    d.month   = month_index + 1;
    d.day     = static_cast<int>(day_of_year % static_cast<uint64_t>(days_per_month)) + 1;
    d.quarter = month_index / months_per_quarter + 1;
    return d;
}

float month_progress(uint64_t day_tick)
{
    const int day_of_month = static_cast<int>(day_tick % static_cast<uint64_t>(days_per_month)); // 0..29
    return static_cast<float>(day_of_month) / static_cast<float>(days_per_month);
}

std::string labour_contention(float scalar)
{
    if (scalar >= 1.0f)
        return {};
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%.0f%% (labour short)", scalar * 100.0f);
    return buf;
}


std::string people_k(long long thousands)
{
    char buf[32];
    if (thousands >= 1000)
        std::snprintf(buf, sizeof buf, "%.1fM", static_cast<double>(thousands) / 1000.0);
    else
        std::snprintf(buf, sizeof buf, "%lldk", thousands);
    return buf;
}

std::string centre_next_tier_suffix(const world& w, entity_id centre)
{
    const auto cit = w.population_centres.find(centre);
    if (cit == w.population_centres.end() || cit->second.razed)
        return {};
    const auto tit = w.population_centre_tile.find(centre);
    if (tit == w.population_centre_tile.end())
        return {};
    // The next tier is the centre's own scale + 1, the rung promotion_tier_at
    // names for its tile; past the top there is none.
    const int scale = cit->second.scale;
    if (scale < 1 || scale >= 5)
        return {};
    const int threshold = placement_rules::promotion_threshold(w, tit->second, scale + 1);
    if (threshold <= 0)
        return {};
    return " (" + people_k(cit->second.population) + " / " + people_k(threshold) + ")";
}

} // namespace ui::fmt
