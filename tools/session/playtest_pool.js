#!/usr/bin/env node
// tools/session/playtest_pool.js - BL-1747 (virtual playtest recorder).
//
// Pools `--spectate-headless` runs (DIR/run_<seed>.json, each carrying the
// monthly `playtest` record of src/core/playtest_recorder.*) into:
//   * a scorecard on stdout: each metric's median and p10..p90 over seeds,
//     against its target band, with a verdict;
//   * DIR/pool.json: the same rows, yearly series bands for charts, the space
//     milestones per seed, the pooled building table and the never-built list.
//
// THE TARGET BANDS ARE PROPOSED, NOT RULED (Ben, 2026-11-25 asked for proposed
// figures; the NR entry filed with this item carries them for his ruling). A
// band moves here and in that entry together.
//
// Usage: node tools/session/playtest_pool.js <dir> [--json-only]

'use strict';
const fs = require('fs');
const path = require('path');

const dir = process.argv[2];
if (!dir || !fs.existsSync(dir)) {
    console.error('usage: node tools/session/playtest_pool.js <dir-of-run_N.json>');
    process.exit(2);
}
const jsonOnly = process.argv.includes('--json-only');

const TREE_NODES = (() => {
    try { return require(path.join(__dirname, '../../docs/economy/tech/digitisation_tree.json')).nodes.length; }
    catch (e) { return 132; }
})();

// --- PROPOSED target bands (lo/hi; null = open-ended) --------------------
const TARGETS = [
    { key: 'gdp_real_cagr',       label: 'GDP growth, majors, real (per yr)',     lo: 0.02, hi: 0.04, fmt: 'pct' },
    { key: 'gdp_nominal_cagr',    label: 'GDP growth, majors, nominal (per yr)',  lo: null, hi: null, fmt: 'pct' },
    { key: 'pop_cagr',            label: 'Population growth, majors (per yr)',    lo: 0.01, hi: 0.015, fmt: 'pct' },
    { key: 'net_positive_share',  label: 'Major-years with positive net',         lo: 0.90, hi: null, fmt: 'pct' },
    { key: 'net_margin',          label: 'Net margin, median major-year',         lo: 0.10, hi: 0.30, fmt: 'pct' },
    { key: 'neg_treasury_share',  label: 'Nation-years in the red',               lo: null, hi: 0.10, fmt: 'pct' },
    { key: 'max_neg_run_major',   label: 'Longest red run, any major (yrs)',      lo: null, hi: 2,    fmt: 'num' },
    { key: 'hoard_ratio',         label: 'Treasury / a year of income, majors',   lo: 0.25, hi: 2.0,  fmt: 'x' },
    { key: 'invest_rate',         label: 'Capex / income, majors',                lo: 0.15, hi: 0.30, fmt: 'pct' },
    { key: 'buildings_growth',    label: 'Buildings per major, end / start',      lo: 2.0,  hi: 5.0,  fmt: 'x' },
    { key: 'proc_running',        label: 'Processor-months running',              lo: 0.85, hi: null, fmt: 'pct' },
    { key: 'proc_starved',        label: 'Processor-months input-starved',        lo: null, hi: 0.05, fmt: 'pct' },
    { key: 'tech_2000',           label: 'Tree held by 2000, median major',       lo: 0.40, hi: 0.60, fmt: 'pct' },
    { key: 'tech_end',            label: 'Tree held at the end, median major',    lo: 0.90, hi: null, fmt: 'pct' },
    { key: 'tech_gap_years',      label: 'Years from first to last major at 50%', lo: null, hi: 15,   fmt: 'num' },
    { key: 'first_rocketry',      label: 'First Rocketry (year)',                 lo: 1965, hi: 1975, fmt: 'year' }, // Ben, 2026-12-02: re-banded from 1975-85; a launch trails Rocketry ~25 years
    { key: 'first_launch',        label: 'First launch (year)',                   lo: 1985, hi: 1995, fmt: 'year' },
    { key: 'majors_launch_2000',  label: 'Majors launched by 2000',               lo: 0.5,  hi: null, fmt: 'pct' },
    { key: 'first_station',       label: 'First station (year)',                  lo: 2000, hi: 2020, fmt: 'year' },
    // A unit's `count` is its fighting strength, not a headcount (hundreds of men
    // against millions of people), so this reads as information, not a band.
    { key: 'men_share',           label: 'Unit strength / population, majors',    lo: null, hi: null, fmt: 'pct' },
    { key: 'men_end',             label: 'Unit strength at the end, median major', lo: null, hi: null, fmt: 'num' },
    { key: 'units_end',           label: 'Units at the end, median major',        lo: null, hi: null, fmt: 'num' },
    { key: 'upkeep_share',        label: 'Upkeep / outgoings, majors',            lo: 0.05, hi: 0.15, fmt: 'pct' },
    { key: 'wars_per_decade',     label: 'Wars opened per decade, world',         lo: 1,    hi: 3,    fmt: 'num' },
    { key: 'war_length',          label: 'Median war length (yrs)',               lo: 1,    hi: 4,    fmt: 'num' },
    { key: 'majors_eliminated',   label: 'Majors ended by the last year',         lo: null, hi: 1,    fmt: 'num' },
    { key: 'discontent_share',    label: 'Nation-years with Discontent > 0.5',    lo: null, hi: 0.10, fmt: 'pct' },
    { key: 'price_drift',         label: 'Price index, end / first month',        lo: 0.8,  hi: 1.5,  fmt: 'x' },
    { key: 'first_build_month',   label: 'Months to first construction, majors', lo: null, hi: null, fmt: 'num' }, // BL-1751: measured, not targeted (Ben, 2026-11-25)
    { key: 'build_years',         label: 'Construction time, median new build (yrs)', lo: null, hi: 2, fmt: 'num' },
    { key: 'unfinished_share',    label: 'New sites unfinished at the end',       lo: null, hi: 0.10, fmt: 'pct' },
    { key: 'payback_5y_share',    label: 'New buildings paid back by 5 yrs',      lo: 0.5,  hi: null, fmt: 'pct' },
    { key: 'losing_10y_share',    label: 'Buildings losing money at 10 yrs',      lo: null, hi: 0.15, fmt: 'pct' },
    { key: 'wall_per_decade',     label: 'Wall seconds per decade (Release)',     lo: null, hi: 60,   fmt: 'num' },
];

// --- helpers ---------------------------------------------------------------
const median = a => quant(a, 0.5);
function quant(a, q) {
    const v = a.filter(x => x !== null && Number.isFinite(x)).sort((x, y) => x - y);
    if (!v.length) return null;
    const i = (v.length - 1) * q, lo = Math.floor(i), hi = Math.ceil(i);
    return v[lo] + (v[hi] - v[lo]) * (i - lo);
}
const sum = a => a.reduce((t, x) => t + (Number.isFinite(x) ? x : 0), 0);
const cagr = (a, b, years) => (a > 0 && b > 0 && years > 0) ? Math.pow(b / a, 1 / years) - 1 : null;
const yearOfMonth = (epoch, m) => m <= 0 ? epoch : epoch + Math.floor((m - 1) / 12);

function readRun(file) {
    const r = JSON.parse(fs.readFileSync(file, 'utf8'));
    if (!r.playtest) throw new Error(`${file}: no playtest record (built before BL-1747?)`);
    return r;
}

function analyseSeed(r) {
    const P = r.playtest, epoch = r.epoch_year, M = P.months, Y = Math.floor(M / 12);
    const F = Object.fromEntries(P.nation_fields.map((k, i) => [k, i]));
    const W = Object.fromEntries(P.world_fields.map((k, i) => [k, i]));
    const nations = P.nations.map(n => ({ ...n, s: n.series }));
    const majors = nations.filter(n => n.major);
    const at = (n, f, m) => n.s[F[f]][m];
    const ann = (n, f, y) => { let t = 0; for (let m = 12 * y + 1; m <= 12 * y + 12 && m <= M; ++m) t += at(n, f, m); return t; };
    const yEnd = y => Math.min(12 * (y + 1), M);
    const alive = (n, m) => n.firsts.ended < 0 || n.firsts.ended > m;
    const worldAt = (f, m) => P.world[W[f]][m];

    const out = { seed: r.seed, epoch, years: Y, nations: nations.length, majors: majors.length };

    // GDP and population (majors' totals), nominal and deflated by the price index.
    const gdpY = y => sum(majors.map(n => ann(n, 'gdp', y)));
    const priceY = y => { const a = []; for (let m = 12 * y + 1; m <= yEnd(y); ++m) a.push(worldAt('price_index', m)); return median(a) || 1; };
    out.gdp_nominal_cagr = cagr(gdpY(0), gdpY(Y - 1), Y - 1);
    out.gdp_real_cagr = cagr(gdpY(0) / priceY(0), gdpY(Y - 1) / priceY(Y - 1), Y - 1);
    out.pop_cagr = cagr(sum(majors.map(n => at(n, 'population_k', 0))), sum(majors.map(n => at(n, 'population_k', M))), M / 12);

    // Money.
    let pos = 0, cnt = 0; const margins = [], hoard = [];
    let invest = 0, income = 0, upkeep = 0, outgo = 0;
    for (const n of majors) {
        let run = 0;
        n.maxNeg = 0;
        for (let y = 0; y < Y; ++y) {
            if (!alive(n, yEnd(y))) continue;
            const net = ann(n, 'net', y), inc = ann(n, 'income', y);
            ++cnt; if (net > 0) ++pos;
            if (inc > 0) { margins.push(net / inc); hoard.push(at(n, 'treasury', yEnd(y)) / inc); }
            if (at(n, 'treasury', yEnd(y)) < 0) { ++run; n.maxNeg = Math.max(n.maxNeg, run); } else run = 0;
        }
        for (let m = 1; m <= M; ++m) {
            invest += at(n, 'capex', m); income += at(n, 'income', m);
            upkeep += at(n, 'upkeep', m);
            outgo += at(n, 'expenditure', m) + at(n, 'maintenance', m) + at(n, 'wages', m) + at(n, 'upkeep', m) + at(n, 'research', m);
        }
    }
    out.net_positive_share = cnt ? pos / cnt : null;
    out.net_margin = median(margins);
    out.hoard_ratio = median(hoard);
    out.invest_rate = income > 0 ? invest / income : null;
    out.upkeep_share = outgo > 0 ? upkeep / outgo : null;
    out.max_neg_run_major = Math.max(0, ...majors.map(n => n.maxNeg));
    // BL-1751 (Ben, 2026-11-25): how long a major's kit takes to afford its first construction on
    // top of the opening credits - the first month it pays capex. A major that never builds reads M.
    out.first_build_month = median(majors.map(n => { for (let m = 1; m <= M; ++m) if (at(n, 'capex', m) > 0) return m; return M; }));
    let red = 0, ny = 0, disc = 0;
    for (const n of nations) for (let y = 0; y < Y; ++y) {
        if (!alive(n, yEnd(y))) continue;
        ++ny;
        if (at(n, 'treasury', yEnd(y)) < 0) ++red;
        if (at(n, 'discontent', yEnd(y)) > 0.5) ++disc;
    }
    out.neg_treasury_share = ny ? red / ny : null;
    out.discontent_share = ny ? disc / ny : null;

    // Buildings and markets.
    const b0 = sum(majors.map(n => at(n, 'buildings', 0))), b1 = sum(majors.filter(n => alive(n, M)).map(n => at(n, 'buildings', M)));
    out.buildings_growth = b0 > 0 ? b1 / b0 : null;
    let pa = 0, ps = 0, pi = 0;
    for (let m = 1; m <= M; ++m) { pa += worldAt('proc_active', m); ps += worldAt('proc_starved', m); pi += worldAt('proc_idle', m); }
    out.proc_running = pa + ps + pi > 0 ? pa / (pa + ps + pi) : null;
    out.proc_starved = pa + ps + pi > 0 ? ps / (pa + ps + pi) : null;
    out.price_drift = worldAt('price_index', 1) > 0 ? worldAt('price_index', M) / worldAt('price_index', 1) : null;

    // Technology.
    const techAt = (n, m) => at(n, 'tech_held', m) / TREE_NODES;
    const y2000 = 2000 - epoch - 1;
    out.tech_2000 = y2000 >= 0 && y2000 < Y ? median(majors.filter(n => alive(n, yEnd(y2000))).map(n => techAt(n, yEnd(y2000)))) : null;
    out.tech_end = median(majors.filter(n => alive(n, M)).map(n => techAt(n, M)));
    const half = majors.map(n => { for (let m = 0; m <= M; ++m) if (techAt(n, m) >= 0.5) return yearOfMonth(epoch, m); return null; });
    out.tech_gap_years = half.every(x => x !== null) && half.length ? Math.max(...half) - Math.min(...half) : null;

    // Space firsts.
    const first = k => { const ms = nations.map(n => n.firsts[k]).filter(m => m >= 0); return ms.length ? yearOfMonth(epoch, Math.min(...ms)) : null; };
    out.first_rocketry = first('rocketry');
    out.first_pad = first('pad');
    out.first_launch = first('launch');
    out.first_station = first('station');
    out.first_far_unit = first('far_unit');
    out.majors_launch_2000 = majors.length ? majors.filter(n => n.firsts.launch >= 0 && yearOfMonth(epoch, n.firsts.launch) < 2000).length / majors.length : null;
    out.milestones = nations.filter(n => n.major || n.firsts.rocketry >= 0).map(n => ({
        id: n.id, major: n.major,
        ...Object.fromEntries(Object.entries(n.firsts).map(([k, m]) => [k, m >= 0 ? yearOfMonth(epoch, m) : null])),
    }));

    // Military.
    const menShare = [];
    for (const n of majors) for (let y = 0; y < Y; ++y) {
        const m = yEnd(y), pop = at(n, 'population_k', m) * 1000;
        if (alive(n, m) && pop > 0) menShare.push(at(n, 'men', m) / pop);
    }
    out.men_share = median(menShare);
    out.men_end = median(majors.filter(n => alive(n, M)).map(n => at(n, 'men', M)));
    out.units_end = median(majors.filter(n => alive(n, M)).map(n => at(n, 'units', M)));
    out.wars = P.wars.length;
    out.wars_per_decade = P.wars.length / (M / 120);
    out.war_length = median(P.wars.map(w => ((w.close_m >= 0 ? w.close_m : M) - w.open_m) / 12));
    out.wars_involving_major = P.wars.filter(w => majors.some(n => n.id === w.declarer || n.id === w.defender)).length;
    out.provinces_changed = sum(P.world[W.province_changes]);
    out.majors_eliminated = majors.filter(n => n.firsts.ended >= 0).length;
    out.nations_ended = nations.filter(n => n.firsts.ended >= 0).length;

    // Buildings: payback and losing.
    const B = P.building_fields, bi = Object.fromEntries(B.map((k, i) => [k, i]));
    const rows = P.buildings.map(b => Object.fromEntries(B.map((k, i) => [k, b[i]])));
    const fresh = rows.filter(b => b.placed_m > 0 && b.done_m >= 0 && b.capex > 0);
    const r5 = fresh.filter(b => b.net_5y !== null);
    out.payback_5y_share = r5.length ? r5.filter(b => b.net_5y >= b.capex).length / r5.length : null;
    // Losing (Ben, 2026-11-27): only buildings meant to earn - mines and plants;
    // infrastructure earns nothing by design - and not one mothballed (the dial at
    // zero) or without workforce at its 10-year mark.
    const earns = b => b.kind === 'Extraction Site' || b.kind === 'Processing Facility';
    const r10 = rows.filter(b => b.net_10y !== null && earns(b) && b.idle_10y !== 1);
    out.losing_10y_share = r10.length ? r10.filter(b => b.net_10y < 0).length / r10.length : null;
    out.buildings_new = rows.filter(b => b.placed_m > 0).length;
    out.build_years = median(rows.filter(b => b.placed_m > 0 && b.done_m >= 0).map(b => (b.done_m - b.placed_m) / 12));
    const placed = rows.filter(b => b.placed_m > 0 && b.end_m < 0);
    out.unfinished_share = placed.length ? placed.filter(b => b.done_m < 0).length / placed.length : null;
    out.buildings_opening = rows.filter(b => b.placed_m === 0).length;
    out._rows = rows;

    out.wall_per_decade = r.timing ? median(r.timing.seconds_per_decade) : null;

    // Yearly series for charts: the seed's median major (or world value).
    const ser = {};
    const put = (k, y, v) => { (ser[k] = ser[k] || [])[y] = v; };
    for (let y = 0; y < Y; ++y) {
        const live = majors.filter(n => alive(n, yEnd(y)));
        put('gdp', y, median(live.map(n => ann(n, 'gdp', y))));
        put('treasury', y, median(live.map(n => at(n, 'treasury', yEnd(y)))));
        put('net', y, median(live.map(n => ann(n, 'net', y))));
        put('income', y, median(live.map(n => ann(n, 'income', y))));
        put('tech_pct', y, median(live.map(n => techAt(n, yEnd(y)))));
        put('men', y, median(live.map(n => at(n, 'men', yEnd(y)))));
        put('buildings', y, median(live.map(n => at(n, 'buildings', yEnd(y)))));
        put('population_k', y, median(live.map(n => at(n, 'population_k', yEnd(y)))));
        let wa = 0, a = 0, s = 0, i = 0;
        for (let m = 12 * y + 1; m <= yEnd(y); ++m) {
            wa += worldAt('wars_active', m);
            a += worldAt('proc_active', m); s += worldAt('proc_starved', m); i += worldAt('proc_idle', m);
        }
        put('wars_active', y, wa / 12);
        put('proc_running', y, a + s + i > 0 ? a / (a + s + i) : null);
        put('price_index', y, priceY(y));
        put('minor_gdp', y, median(nations.filter(n => !n.major && alive(n, yEnd(y))).map(n => ann(n, 'gdp', y))));
    }
    out._series = ser;
    out._catalogue = { recipes: P.recipes || [], resources: P.resources || [] };
    return out;
}

// --- pool -------------------------------------------------------------------
const files = fs.readdirSync(dir).filter(f => /^run_\d+\.json$/.test(f)).sort((a, b) => parseInt(a.slice(4)) - parseInt(b.slice(4)));
if (!files.length) { console.error(`no run_N.json in ${dir}`); process.exit(2); }
const seeds = files.map(f => analyseSeed(readRun(path.join(dir, f))));

function verdict(t, v) {
    if (v === null || v === undefined || !Number.isFinite(v)) return 'n/a';
    if (t.lo === null && t.hi === null) return 'info';
    const lo = t.lo ?? -Infinity, hi = t.hi ?? Infinity;
    if (v >= lo && v <= hi) return 'green';
    const width = (Number.isFinite(lo) && Number.isFinite(hi)) ? hi - lo : Math.abs(Number.isFinite(lo) ? lo : hi) * 0.5;
    const off = v < lo ? lo - v : v - hi;
    return off <= 0.25 * width ? 'amber' : 'red';
}
const scorecard = TARGETS.map(t => {
    const vals = seeds.map(s => s[t.key]);
    const med = median(vals);
    return {
        ...t, median: med, p10: quant(vals, 0.1), p90: quant(vals, 0.9),
        seeds_reporting: vals.filter(v => v !== null && Number.isFinite(v)).length,
        seeds_in_band: vals.filter(v => verdict(t, v) === 'green').length,
        verdict: verdict(t, med),
        per_seed: Object.fromEntries(seeds.map(s => [s.seed, s[t.key]])),
    };
});

// Series bands across seeds.
const years = Math.min(...seeds.map(s => s.years));
const epoch = seeds[0].epoch;
const seriesKeys = Object.keys(seeds[0]._series);
const series = { years: Array.from({ length: years }, (_, y) => epoch + y + 1) };
for (const k of seriesKeys) {
    series[k] = { p10: [], median: [], p90: [] };
    for (let y = 0; y < years; ++y) {
        const v = seeds.map(s => s._series[k][y]);
        series[k].p10.push(quant(v, 0.1)); series[k].median.push(median(v)); series[k].p90.push(quant(v, 0.9));
    }
}

// Building table: one row per kind + what.
const table = new Map();
for (const s of seeds) for (const b of s._rows) {
    const key = `${b.kind}|${b.what}`;
    const T = table.get(key) || { kind: b.kind, what: b.what, opening: 0, built: 0, seeds_built: new Set(), builders: new Set(), capex: [], build: [], r1: [], r5: [], r10: [], r20: [], net10: [], ended: 0, starved: 0, run: 0, pay: { y1: 0, y5: 0, y10: 0, y20: 0, later: 0, open: 0 } };
    if (b.placed_m === 0) ++T.opening;
    else {
        ++T.built; T.seeds_built.add(s.seed); T.builders.add(`${s.seed}:${b.owner}`);
        if (b.done_m >= 0) T.build.push((b.done_m - b.placed_m) / 12);
        if (b.capex > 0 && b.done_m >= 0) {
            T.capex.push(b.capex);
            T.r1.push(b.net_y1 / b.capex);
            if (b.net_5y !== null) T.r5.push(b.net_5y / b.capex);
            if (b.net_10y !== null) T.r10.push(b.net_10y / b.capex);
            if (b.net_20y !== null) T.r20.push(b.net_20y / b.capex);
            const p = b.net_y1 >= b.capex ? 'y1' : b.net_5y !== null && b.net_5y >= b.capex ? 'y5'
                : b.net_10y !== null && b.net_10y >= b.capex ? 'y10' : b.net_20y !== null && b.net_20y >= b.capex ? 'y20'
                : b.net_total >= b.capex ? 'later' : 'open';
            ++T.pay[p];
        }
    }
    if (b.net_10y !== null && b.idle_10y !== 1) T.net10.push(b.net_10y);
    if (b.end_m >= 0) ++T.ended;
    T.starved += b.months_starved; T.run += b.months_run;
    table.set(key, T);
}
const buildings = [...table.values()].map(T => ({
    kind: T.kind, what: T.what, opening_total: T.opening, built_total: T.built,
    built_per_seed: T.built / seeds.length, seeds_built: T.seeds_built.size, builders: T.builders.size,
    capex_median: median(T.capex), build_years: median(T.build), x_capex_1y: median(T.r1), x_capex_5y: median(T.r5), x_capex_10y: median(T.r10), x_capex_20y: median(T.r20),
    n_5y: T.r5.length, n_10y: T.r10.length, n_20y: T.r20.length,
    losing_10y: T.net10.length ? T.net10.filter(x => x < 0).length / T.net10.length : null,
    ended: T.ended, starved_share: T.run ? T.starved / T.run : null, payback: T.pay,
})).sort((a, b) => b.built_total - a.built_total || b.opening_total - a.opening_total);

// Never built new, anywhere: catalogue entries with no new building.
// Recipes: the registry's whole list, split into those that stood at the
// opening but were never built again, and those that never stood anywhere.
// Extraction: only goods some world extracted at the opening (the catalogue
// lists every resource, refined goods included, which no site can target).
const cat = seeds[0]._catalogue;
const procNew = new Set(buildings.filter(b => b.kind === 'Processing Facility' && b.built_total > 0).map(b => b.what));
const procOpen = new Set(buildings.filter(b => b.kind === 'Processing Facility' && b.opening_total > 0).map(b => b.what));
const extNew = new Set(buildings.filter(b => b.kind === 'Extraction Site' && b.built_total > 0).map(b => b.what));
const extOpen = buildings.filter(b => b.kind === 'Extraction Site' && b.opening_total > 0).map(b => b.what);
const otherNew = new Set(buildings.filter(b => b.kind !== 'Processing Facility' && b.kind !== 'Extraction Site' && b.built_total > 0).map(b => b.kind));
const neverBuilt = {
    recipes_opening_only: cat.recipes.filter(r => r && procOpen.has(r) && !procNew.has(r)),
    recipes_never: cat.recipes.filter(r => r && !procOpen.has(r) && !procNew.has(r)),
    extraction_opening_only: extOpen.filter(r => !extNew.has(r)),
    other_opening_only: [...new Set(buildings.filter(b => b.kind !== 'Processing Facility' && b.kind !== 'Extraction Site' && b.opening_total > 0).map(b => b.kind))].filter(k => !otherNew.has(k)),
};

const pool = {
    schema: 'playtest_pool/1', generated: new Date().toISOString().slice(0, 10),
    seeds: seeds.map(s => s.seed), epoch, years, tree_nodes: TREE_NODES,
    targets_note: 'PROPOSED bands (BL-1747), not ruled',
    scorecard, series, buildings, never_built: neverBuilt,
    milestones: seeds.map(s => ({ seed: s.seed, rows: s.milestones })),
    seed_rows: seeds.map(s => Object.fromEntries(Object.entries(s).filter(([k]) => !k.startsWith('_') && k !== 'milestones'))),
};
fs.writeFileSync(path.join(dir, 'pool.json'), JSON.stringify(pool));

// Flat row files for the dashboard (one JSON array of records each).
const rowsDir = path.join(dir, 'rows');
fs.mkdirSync(rowsDir, { recursive: true });
const r4 = v => v === null || v === undefined || !Number.isFinite(v) ? null : Math.round(v * 1e4) / 1e4;
const writeRows = (name, rows) => fs.writeFileSync(path.join(rowsDir, name), '[\n' + rows.map(r => JSON.stringify(r)).join(',\n') + '\n]\n');
writeRows('scorecard.json', scorecard.map((r, i) => ({
    order: i, metric: r.key, label: r.label, fmt: r.fmt, lo: r.lo, hi: r.hi,
    median: r4(r.median), p10: r4(r.p10), p90: r4(r.p90), verdict: r.verdict,
    seeds_in_band: r.seeds_in_band, seeds_reporting: r.seeds_reporting,
})));
const seriesRows = [];
for (const k of seriesKeys) for (let y = 0; y < years; ++y)
    seriesRows.push({ metric: k, year: series.years[y], p10: r4(series[k].p10[y]), median: r4(series[k].median[y]), p90: r4(series[k].p90[y]) });
writeRows('series.json', seriesRows);
writeRows('buildings.json', buildings.map(b => ({
    building: b.what ? `${b.kind}: ${b.what}` : b.kind, kind: b.kind, what: b.what,
    new_builds: b.built_total, new_per_seed: r4(b.built_per_seed), opening: b.opening_total, seeds_built: b.seeds_built,
    capex: r4(b.capex_median), build_years: r4(b.build_years), x_capex_1y: r4(b.x_capex_1y), x_capex_5y: r4(b.x_capex_5y), x_capex_10y: r4(b.x_capex_10y),
    x_capex_20y: r4(b.x_capex_20y), n_5y: b.n_5y, n_10y: b.n_10y, n_20y: b.n_20y,
    losing_10y: r4(b.losing_10y), starved: r4(b.starved_share), ended: b.ended,
})));
writeRows('never_built.json', [
    ...neverBuilt.extraction_opening_only.map(r => ({ group: 'opening_only', kind: 'extraction', name: r })),
    ...neverBuilt.recipes_opening_only.map(r => ({ group: 'opening_only', kind: 'recipe', name: r })),
    ...neverBuilt.other_opening_only.map(r => ({ group: 'opening_only', kind: 'building', name: r })),
    ...neverBuilt.recipes_never.map(r => ({ group: 'never', kind: 'recipe', name: r })),
]);
const msRows = [];
for (const s of seeds) for (const m of s.milestones)
    for (const k of ['rocketry', 'pad', 'launch', 'station', 'far_unit'])
        if (m[k] !== null) msRows.push({ seed: s.seed, nation: m.id, major: m.major, milestone: k, year: m[k] });
writeRows('milestones.json', msRows);
writeRows('seeds.json', seeds.map(s => Object.fromEntries(Object.entries(s)
    .filter(([k, v]) => !k.startsWith('_') && k !== 'milestones' && typeof v !== 'object')
    .map(([k, v]) => [k, typeof v === 'number' ? r4(v) : v]))));

if (!jsonOnly) {
    const f = (t, v) => v === null || v === undefined || !Number.isFinite(v) ? '-' :
        t.fmt === 'pct' ? (100 * v).toFixed(1) + '%' : t.fmt === 'x' ? v.toFixed(2) + 'x' : t.fmt === 'year' ? v.toFixed(0) : v.toFixed(2);
    const band = t => `${t.lo === null ? '' : f(t, t.lo)}..${t.hi === null ? '' : f(t, t.hi)}`;
    console.log(`playtest pool: ${seeds.length} seeds (${pool.seeds.join(',')}), ${epoch}..${epoch + years}, tree ${TREE_NODES} nodes`);
    for (const r of scorecard)
        console.log(`${r.verdict.padEnd(6)} ${r.label.padEnd(44)} median ${f(r, r.median).padStart(8)}  p10..p90 ${f(r, r.p10)}..${f(r, r.p90)}  band ${band(r)}  in band ${r.seeds_in_band}/${r.seeds_reporting}`);
    console.log(`\nbuildings (top 25 by new builds):`);
    for (const b of buildings.slice(0, 25))
        console.log(`  ${(b.kind + ':' + b.what).padEnd(44)} new ${String(b.built_total).padStart(5)} opening ${String(b.opening_total).padStart(5)}  x capex 5y ${b.x_capex_5y === null ? '-' : b.x_capex_5y.toFixed(2)} 10y ${b.x_capex_10y === null ? '-' : b.x_capex_10y.toFixed(2)}  losing@10y ${b.losing_10y === null ? '-' : (100 * b.losing_10y).toFixed(0) + '%'}`);
    console.log(`\nopening only, never built again: ${neverBuilt.extraction_opening_only.length} extraction goods, ${neverBuilt.recipes_opening_only.length} recipes, ${neverBuilt.other_opening_only.length} other kinds`);
    console.log(`  extraction: ${neverBuilt.extraction_opening_only.join(', ')}`);
    console.log(`  recipes: ${neverBuilt.recipes_opening_only.join(', ')}`);
    console.log(`  other: ${neverBuilt.other_opening_only.join(', ')}`);
    console.log(`never stood anywhere: ${neverBuilt.recipes_never.length} recipes`);
    console.log(`wrote ${path.join(dir, 'pool.json')}`);
}
