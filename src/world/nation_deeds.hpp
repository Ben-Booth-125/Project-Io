#pragma once

/// @file
/// A nation's DEED RECORD (BL-1968; RESEARCH.md § Quests key the next age,
/// DIGITISATION_TREE.md § Quests and the next age): what it has done, as the quests read it.
///
/// Two kinds of entry. A COUNTER is months in a row one real quantity has held; a month it does
/// not hold resets it to 0, until the run is long enough, and then the deed is DONE and stays
/// done. A MARK is a thing done once. What each quest asks is the store's (`io::dg::deeds`); this
/// file only counts. A counter reads a quantity the game already carries, never one invented to
/// unlock a node.

#include "entity.hpp"

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

struct world;
struct building_component;
struct economy_report;
class recipe_registry;

/// What a counter counts months of. SERIALISED by index: append only.
enum class deed_counter : std::uint8_t
{
    mines_staffed = 0,         ///< Mines and Oil Platforms fully staffed.
    computer_works_staffed,    ///< Computer Works fully staffed.
    propellant_plants_staffed, ///< Propellant Plants fully staffed.
    land_units_supplied,       ///< Land units at full supply.
    count,
};
inline constexpr std::size_t deed_counter_count = static_cast<std::size_t>(deed_counter::count);

/// A thing done once. SERIALISED as bit positions: append only.
enum class deed_mark : std::uint8_t
{
    rocket_delivered = 0, ///< A rocket of the nation's set cargo down on another body.
    war_won,              ///< It stood on the winning side when a war ended.
    count,
};
inline constexpr std::size_t deed_mark_count = static_cast<std::size_t>(deed_mark::count);

/// One nation's record (`world::nation_deeds`). An absent entry is an empty one.
struct nation_deed_record
{
    std::array<std::uint16_t, deed_counter_count> months{}; ///< Months in a row, stopped at the deed's length.
    std::uint32_t                                 marks = 0; ///< Bit per `deed_mark`.

    bool empty() const;
    bool has(deed_mark m) const { return (marks >> static_cast<unsigned>(m)) & 1u; }
};

/// Records @p m for @p nation. A no-op for a nation the world does not have.
void mark_deed(world& w, entity_id nation, deed_mark m);

/// Whether building @p id is FULLY STAFFED this month (DIGITISATION_TREE.md § Quests and the next
/// age): finished, standing, asking for workers, and every worker it asked for came — at whatever
/// workforce target the game sets (Ben, 2026-12-29: no nation orders its target).
bool building_fully_staffed(const world& w, const economy_report& report, entity_id id,
                            const building_component& b);

/// How much of @p c's quantity @p nation has this month: buildings fully staffed, or land units
/// at full supply. Pure.
int deed_counter_now(const world& w, const recipe_registry& reg, const economy_report& report,
                     entity_id nation, deed_counter c);

/// THE MONTHLY PASS: every live nation's counters move by this month. Run once a month, before
/// research, so a deed met this month completes its quest this month. Never in the settle.
void advance_deeds(world& w, const recipe_registry& reg, const economy_report& report);

/// One way a quest's deed may be met, as a surface shows it. Any one met is the deed met.
struct deed_progress
{
    bool         mark   = false;
    std::uint8_t id     = 0;     ///< The `deed_counter`, or the `deed_mark`.
    int          count  = 0;     ///< Counter: how many buildings or units it asks for.
    int          months = 0;     ///< Counter: months in a row so far.
    int          length = 0;     ///< Counter: months in a row it asks for.
    bool         met    = false;
};
/// The ways Digitisation quest @p node's deed may be met, with @p nation's progress. Empty for a
/// node with no deed.
std::vector<deed_progress> deed_progress_of(const world& w, entity_id nation, int node);

/// The store's measure keys (`deed_effect`), for the generated table's reader. False: unknown.
bool parse_deed_counter(std::string_view key, deed_counter& out);
bool parse_deed_mark(std::string_view key, deed_mark& out);
