#pragma once

// BL-1747 (virtual playtest): the MONTHLY recorder `--spectate-headless` carries.
//
// A spectated campaign is the virtual playtest: every nation, the seat among
// them, is played by the AI on the app's own monthly tick. This recorder reads
// the world after each tick and keeps, per month:
//
//   * per nation - treasury, the filed return's flows, GDP (NATIONS.md § GDP:
//     the value of production on its tiles at local prices, the diplomacy
//     ledger's own read), population, men under arms, buildings, provinces,
//     technology, tax and Discontent;
//   * per world  - a price index, how many processors run or starve, how many
//     wars stand and how many provinces changed hands;
//   * per building - its whole life: when placed and finished, what it cost,
//     its cumulative net at 5, 10 and 20 years of operation and at the end;
//   * per war - who, when, how long, men lost, provinces taken;
//   * per nation - the month of each space first and of its end.
//
// READS ONLY. It holds no world state and calls nothing that writes, so a
// recorded run's final state hash equals an unrecorded one's.

#include "world/entity.hpp"

#include <cstdint>
#include <map>
#include <ostream>
#include <utility>
#include <vector>

struct world;
class recipe_registry;
struct settle_tick_result;

class playtest_recorder
{
public:
    /// Month 0: the settled world before the first live tick.
    void begin(const world& w, const recipe_registry& reg);

    /// After the live tick that ends month @p month (1-based).
    void after_tick(const world& w, const recipe_registry& reg, const settle_tick_result& t, int month);

    /// Writes the recorder's JSON object (no trailing comma, no key).
    void write_json(std::ostream& o, const recipe_registry& reg) const;

private:
    void sample(const world& w, const recipe_registry& reg, const settle_tick_result* t, int month);

    struct building_life
    {
        entity_id id = null_entity;
        uint8_t   type = 0;
        uint16_t  recipe = 0xFFFF;
        uint8_t   resource = 0;
        entity_id owner = null_entity;
        int       placed_m = -1;
        int       done_m = -1;
        int       end_m = -1;
        double    capex = 0.0;
        double    cum_net = 0.0;
        double    cum_revenue = 0.0;
        double    net_y1 = 0.0;      ///< Net over the first 12 months of operation.
        double    net_at[3] = {};    ///< Cumulative net at 5, 10, 20 years of operation.
        bool      reached[3] = {};
        bool      idle_at[3] = {};   ///< At that mark: mothballed (dial at zero) or no workforce.
        int       months_run = 0;    ///< Months with a profit reading.
        int       months_active = 0; ///< Months it produced output.
        int       months_starved = 0;///< Processor months idle on a binding input.
        double    net_active = 0.0;  ///< Net summed over the months it produced.
        int       months_dial = 0;   ///< Idle months the workforce dial held it at zero.
        int       months_unfunded = 0; ///< Idle months the state gate left it unfunded.
        int       months_unstaffed = 0; ///< Idle months with no workforce assigned.
        int       months_exhausted = 0; ///< Months its deposit reported spent.
        int       months_nolabour = 0; ///< Idle months whose effective workforce was zero (contention).
        int       months_nolp = 0;   ///< Of those: its Logistic Point grant was zero.
        int       months_noreach = 0; ///< Of the zero-point months: no source's reach covered it.
        int       max_streak = 0;    ///< Longest loss streak the reflex counted.
        int       months_neg_reset = 0; ///< Months it read a loss yet its streak stood at 0.
        int       months_norow = 0;  ///< Finished months the production pass filed no row for.
    };

    struct war_life
    {
        entity_id declarer = null_entity, defender = null_entity;
        int       open_m = -1, close_m = -1;
        long long declarer_men_lost = 0, defender_men_lost = 0;
        int       provinces_to_declarer = 0, provinces_to_defender = 0;
        float     declarer_exhaustion = 0.0f, defender_exhaustion = 0.0f;
    };

    struct firsts
    {
        int rocketry = -1, pad = -1, launch = -1, station = -1, far_unit = -1, ended = -1;
    };

    std::vector<entity_id> m_nations; ///< Ascending id, fixed at begin().
    std::map<entity_id, bool> m_major;
    /// m_series[nation index][field][month].
    std::vector<std::vector<std::vector<double>>> m_series;
    std::vector<std::vector<double>> m_world; ///< [field][month]
    std::vector<std::vector<double>> m_goods; ///< [resource * goods field][month], summed over markets
    std::map<entity_id, building_life> m_buildings;
    std::vector<war_life> m_wars;
    std::map<std::pair<entity_id, entity_id>, std::size_t> m_open_wars;
    std::vector<entity_id> m_prev_holder;
    std::map<entity_id, firsts> m_firsts;
    int m_months = 0;
};
