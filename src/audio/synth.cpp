#include "synth.hpp"

#include <sol/sol.hpp>

#include <algorithm>
#include <cmath>

namespace audio
{
namespace
{
constexpr double k_two_pi = 6.283185307179586;

bool parse_wave(const std::string& s, wave& w)
{
    if (s == "sine")   { w = wave::sine;   return true; }
    if (s == "tri")    { w = wave::tri;    return true; }
    if (s == "square") { w = wave::square; return true; }
    if (s == "noise")  { w = wave::noise;  return true; }
    return false;
}

float num(const sol::table& t, const char* key, float fallback)
{
    sol::optional<double> v = t[key];
    return v ? static_cast<float>(*v) : fallback;
}

/// One step of the shared noise generator (an LCG; the page uses the same constants).
inline float next_noise(std::uint32_t& state)
{
    state = state * 1664525u + 1013904223u;
    return static_cast<float>(state / 2147483648.0 - 1.0);
}
} // namespace

bool load_cue_table(const std::string& path, cue_table& out, std::string& error)
{
    out = {};
    sol::state lua;
    lua.open_libraries(sol::lib::base);
    sol::protected_function_result res = lua.safe_script_file(path, sol::script_pass_on_error);
    if (!res.valid())
    {
        sol::error e = res;
        error = e.what();
        return false;
    }
    sol::optional<sol::table> root = res.get<sol::optional<sol::table>>();
    if (!root) { error = "sounds.lua must return a table"; return false; }

    sol::optional<sol::table> cues = (*root)["cues"];
    if (!cues) { error = "sounds.lua: no `cues` table"; return false; }
    for (const auto& [key, value] : *cues)
    {
        if (!key.is<std::string>() || !value.is<sol::table>()) continue;
        sol::table c = value.as<sol::table>();
        cue_def def;
        def.name     = key.as<std::string>();
        def.group    = c.get_or<std::string>("group", "ui") == "event" ? cue_group::event : cue_group::ui;
        def.priority = static_cast<int>(num(c, "priority", 1.f));
        def.gain     = std::clamp(num(c, "gain", 0.5f), 0.f, 1.f);
        sol::optional<sol::table> notes = c["notes"];
        if (!notes) { error = def.name + ": no notes"; return false; }
        for (const auto& [nk, nv] : *notes)
        {
            (void)nk;
            if (!nv.is<sol::table>()) continue;
            sol::table n = nv.as<sol::table>();
            note o;
            if (!parse_wave(n.get_or<std::string>("wave", ""), o.shape))
            {
                error = def.name + ": unknown wave";
                return false;
            }
            o.f  = num(n, "f", 440.f);
            o.f1 = num(n, "f1", o.f);
            o.at = std::max(0.f, num(n, "at", 0.f));
            o.a  = std::max(0.0005f, num(n, "a", 0.005f));
            o.h  = std::max(0.f, num(n, "h", 0.f));
            o.r  = std::max(0.005f, num(n, "r", 0.1f));
            o.g  = std::clamp(num(n, "g", 1.f), 0.f, 1.f);
            o.lp = std::max(0.f, num(n, "lp", 0.f));
            o.lp1 = o.lp > 0.f ? std::max(20.f, num(n, "lp1", o.lp)) : 0.f;
            def.notes.push_back(o);
        }
        out.cues.push_back(std::move(def));
    }
    // Lua's pairs order is unspecified; sort so the table is the same every run.
    std::sort(out.cues.begin(), out.cues.end(),
              [](const cue_def& x, const cue_def& y) { return x.name < y.name; });

    if (sol::optional<sol::table> bed = (*root)["bed"])
    {
        out.bed.gain = std::clamp(num(*bed, "gain", 0.f), 0.f, 1.f);
        if (sol::optional<sol::table> ps = (*bed)["partials"])
            for (const auto& [pk, pv] : *ps)
            {
                (void)pk;
                if (!pv.is<sol::table>()) continue;
                sol::table p = pv.as<sol::table>();
                out.bed.partials.push_back({num(p, "f", 55.f), num(p, "g", 0.5f),
                                            num(p, "lfo", 0.03f), num(p, "depth", 0.5f)});
            }
        if (sol::optional<sol::table> nz = (*bed)["noise"])
        {
            out.bed.noise_g  = num(*nz, "g", 0.f);
            out.bed.noise_lp = num(*nz, "lp", 300.f);
        }
        if (sol::optional<sol::table> d = (*bed)["duck"])
        {
            out.bed.duck_depth = std::clamp(num(*d, "depth", 0.5f), 0.f, 1.f);
            out.bed.duck_a     = std::max(0.001f, num(*d, "a", 0.03f));
            out.bed.duck_r     = std::max(0.001f, num(*d, "r", 0.6f));
        }
    }

    if (sol::optional<sol::table> bt = (*root)["battle"])
    {
        battle_def& b = out.battle;
        const auto range = [](const sol::table& t, const char* key, float& lo, float& hi) {
            if (sol::optional<sol::table> r = t[key])
            {
                lo = num(*r, "lo", lo);
                hi = std::max(lo, num(*r, "hi", hi));
            }
        };
        b.gain     = std::clamp(num(*bt, "gain", 0.f), 0.f, 1.f);
        b.fade_in  = std::max(0.01f, num(*bt, "fade_in", b.fade_in));
        b.fade_out = std::max(0.01f, num(*bt, "fade_out", b.fade_out));
        range(*bt, "distance", b.distance_lo, b.distance_hi);
        b.distance_lo = std::clamp(b.distance_lo, 0.f, 1.f);
        b.distance_hi = std::clamp(b.distance_hi, b.distance_lo, 1.f);
        if (sol::optional<sol::table> r = (*bt)["rifle"])
        {
            b.rifle_rate = std::max(0.f, num(*r, "rate", b.rifle_rate));
            b.rifle_g    = std::clamp(num(*r, "g", b.rifle_g), 0.f, 1.f);
            range(*r, "crack_lp", b.crack_lp_lo, b.crack_lp_hi);
            b.crack_hp   = std::max(20.f, num(*r, "crack_hp", b.crack_hp));
            range(*r, "crack_r", b.crack_r_lo, b.crack_r_hi);
            b.crack_r_lo = std::max(0.002f, b.crack_r_lo);
            b.tail_g     = std::clamp(num(*r, "tail_g", b.tail_g), 0.f, 1.f);
            b.tail_lp    = std::max(20.f, num(*r, "tail_lp", b.tail_lp));
            range(*r, "tail_r", b.tail_r_lo, b.tail_r_hi);
            b.tail_r_lo  = std::max(0.005f, b.tail_r_lo);
        }
        if (sol::optional<sol::table> m = (*bt)["mg"])
        {
            b.mg_rate = std::max(0.f, num(*m, "rate", b.mg_rate));
            float lo = float(b.mg_shots_lo), hi = float(b.mg_shots_hi);
            range(*m, "shots", lo, hi);
            b.mg_shots_lo = std::clamp(int(lo), 1, 40);
            b.mg_shots_hi = std::clamp(int(hi), b.mg_shots_lo, 40);
            b.mg_gap = std::clamp(num(*m, "gap", b.mg_gap), 0.03f, 0.5f);
            b.mg_g   = std::clamp(num(*m, "g", b.mg_g), 0.f, 1.f);
        }
        if (sol::optional<sol::table> a = (*bt)["artillery"])
        {
            b.art_rate = std::max(0.f, num(*a, "rate", b.art_rate));
            b.art_g    = std::clamp(num(*a, "g", b.art_g), 0.f, 1.f);
            b.art_lp   = std::max(20.f, num(*a, "lp", b.art_lp));
            range(*a, "r", b.art_r_lo, b.art_r_hi);
            b.art_r_lo = std::max(0.05f, b.art_r_lo);
            b.thump_f  = std::max(10.f, num(*a, "thump_f", b.thump_f));
            b.thump_r  = std::max(0.02f, num(*a, "thump_r", b.thump_r));
        }
        if (sol::optional<sol::table> r = (*bt)["rumble"])
        {
            b.rumble_g   = std::clamp(num(*r, "g", b.rumble_g), 0.f, 1.f);
            b.rumble_lp  = std::max(10.f, num(*r, "lp", b.rumble_lp));
            b.rumble_lfo = std::max(0.f, num(*r, "lfo", b.rumble_lfo));
        }
    }

    if (sol::optional<sol::table> et = (*root)["engine"])
    {
        engine_def& e = out.engine;
        e.gain       = std::clamp(num(*et, "gain", 0.f), 0.f, 1.f);
        e.fade_in    = std::max(0.01f, num(*et, "fade_in", e.fade_in));
        e.fade_out   = std::max(0.01f, num(*et, "fade_out", e.fade_out));
        e.roar_g     = std::clamp(num(*et, "roar_g", e.roar_g), 0.f, 1.f);
        e.roar_lp    = std::max(10.f, num(*et, "roar_lp", e.roar_lp));
        e.hiss_g     = std::clamp(num(*et, "hiss_g", e.hiss_g), 0.f, 1.f);
        e.hiss_lp    = std::max(10.f, num(*et, "hiss_lp", e.hiss_lp));
        e.tone_g     = std::clamp(num(*et, "tone_g", e.tone_g), 0.f, 1.f);
        e.tone_f     = std::max(10.f, num(*et, "tone_f", e.tone_f));
        e.flutter    = std::clamp(num(*et, "flutter", e.flutter), 0.f, 1.f);
        e.flutter_hz = std::max(0.f, num(*et, "flutter_hz", e.flutter_hz));
        e.near       = std::max(0.01f, num(*et, "near", e.near));
        e.far        = std::max(e.near + 0.01f, num(*et, "far", e.far));
    }
    return true;
}

std::vector<float> render_cue(const cue_def& cue)
{
    double len = 0.0;
    for (const note& n : cue.notes) len = std::max(len, double(n.at + n.a + n.h + n.r));
    std::vector<float> out(static_cast<std::size_t>(std::ceil(len * k_sample_rate)) + 1, 0.f);

    for (std::size_t idx = 0; idx < cue.notes.size(); ++idx)
    {
        const note& n   = cue.notes[idx];
        const auto start = static_cast<std::size_t>(std::lround(n.at * k_sample_rate));
        const double dur = double(n.a) + n.h + n.r;
        const auto count = static_cast<std::size_t>(std::lround(dur * k_sample_rate));
        const bool   sweep    = n.lp > 0.f && n.lp1 > 0.f && n.lp1 != n.lp;
        const double lp_ratio = sweep ? double(n.lp1) / n.lp : 1.0;
        double alpha = n.lp > 0.f ? 1.0 - std::exp(-k_two_pi * n.lp / k_sample_rate) : 1.0;
        const double ratio = n.f > 0.f ? double(n.f1) / n.f : 1.0;
        double phase = 0.0, y = 0.0;
        std::uint32_t seed = 0x9E3779B9u ^ static_cast<std::uint32_t>((idx + 1) * 2654435761u);
        for (std::size_t k = 0; k < count && start + k < out.size(); ++k)
        {
            const double t = double(k) / k_sample_rate;
            const double env = t < n.a ? t / n.a
                             : t < double(n.a) + n.h ? 1.0
                             : std::exp(-6.9078 * (t - n.a - n.h) / n.r);
            double v;
            if (n.shape == wave::noise)
                v = next_noise(seed);
            else
            {
                const double freq = n.f * std::pow(ratio, t / dur);
                phase += k_two_pi * freq / k_sample_rate;
                if (phase > k_two_pi) phase -= k_two_pi;
                const double s = std::sin(phase);
                v = n.shape == wave::sine ? s
                  : n.shape == wave::tri  ? (2.0 / 3.141592653589793) * std::asin(s)
                  : (s >= 0.0 ? 1.0 : -1.0);
            }
            if (sweep)
                alpha = 1.0 - std::exp(-k_two_pi * n.lp * std::pow(lp_ratio, t / dur) / k_sample_rate);
            y += alpha * (v - y);
            out[start + k] += static_cast<float>(env * n.g * y * cue.gain);
        }
    }
    return out;
}

float bed_sample(const bed_def& bed, std::uint64_t k, std::uint32_t& noise_state, float& noise_y)
{
    const double t = double(k) / k_sample_rate;
    double s = 0.0;
    for (std::size_t i = 0; i < bed.partials.size(); ++i)
    {
        const bed_partial& p = bed.partials[i];
        const double lvl = 1.0 - p.depth * 0.5 * (1.0 + std::sin(k_two_pi * p.lfo * t + double(i) * 1.7));
        s += p.g * lvl * std::sin(k_two_pi * std::fmod(p.f * t, 1.0));
    }
    const float alpha = 1.f - std::exp(static_cast<float>(-k_two_pi * bed.noise_lp / k_sample_rate));
    noise_y += alpha * (next_noise(noise_state) - noise_y);
    return static_cast<float>((s + bed.noise_g * noise_y) * bed.gain);
}

namespace
{
inline float unit_rand(std::uint32_t& s) { return 0.5f * (next_noise(s) + 1.f); } // [0, 1)
inline float lerp_rand(std::uint32_t& s, float lo, float hi) { return lo + (hi - lo) * unit_rand(s); }
inline float pole(float hz) { return 1.f - std::exp(static_cast<float>(-k_two_pi * hz / k_sample_rate)); }
inline float decay_per_sample(float r) { return std::exp(-6.9078f / (r * k_sample_rate)); }

/// A rifle round, @p delay samples from now. Distance dulls and quietens it.
battle_state::shot make_crack(const battle_def& d, std::uint32_t& rng, float g, std::uint32_t delay)
{
    battle_state::shot s;
    const float dist = lerp_rand(rng, d.distance_lo, d.distance_hi);
    const float lp   = lerp_rand(rng, d.crack_lp_lo, d.crack_lp_hi) * (1.f - 0.55f * dist);
    const float cr   = lerp_rand(rng, d.crack_r_lo, d.crack_r_hi);
    const float tr   = lerp_rand(rng, d.tail_r_lo, d.tail_r_hi);
    s.at        = delay;
    s.g         = g * (1.f - 0.65f * dist) * lerp_rand(rng, 0.7f, 1.f);
    s.crack_dec = decay_per_sample(cr);
    s.tail_dec  = decay_per_sample(tr);
    s.tail_g    = d.tail_g * (0.6f + 0.8f * dist); // far off, more of a shot is its echo
    s.a_lp      = pole(std::max(200.f, lp));
    s.a_hp      = pole(d.crack_hp);
    s.a_tail    = pole(d.tail_lp * (1.f - 0.4f * dist));
    s.len       = static_cast<std::uint32_t>(std::max(cr, tr) * k_sample_rate);
    return s;
}

battle_state::shot make_boom(const battle_def& d, std::uint32_t& rng)
{
    battle_state::shot s;
    const float r = lerp_rand(rng, d.art_r_lo, d.art_r_hi);
    s.boom      = true;
    s.g         = d.art_g * lerp_rand(rng, 0.5f, 1.f);
    s.crack_dec = decay_per_sample(r);
    s.a_lp      = pole(d.art_lp * lerp_rand(rng, 0.7f, 1.3f));
    s.thump_dec = decay_per_sample(d.thump_r);
    s.len       = static_cast<std::uint32_t>(std::max(r, d.thump_r) * k_sample_rate);
    return s;
}
} // namespace

float battle_sample(const battle_def& d, battle_state& st, float intensity)
{
    if (d.gain <= 0.f)
        return 0.f;
    // New shots: a Poisson stream per kind, scaled by how much fighting there is.
    if (intensity > 0.f && st.shots.size() < 64)
    {
        const float per = intensity / float(k_sample_rate);
        if (unit_rand(st.rng) < d.rifle_rate * per)
            st.shots.push_back(make_crack(d, st.rng, d.rifle_g, 0));
        if (unit_rand(st.rng) < d.mg_rate * per)
        {
            const int n = d.mg_shots_lo + int(unit_rand(st.rng) * float(d.mg_shots_hi - d.mg_shots_lo + 1));
            const float dist_g = lerp_rand(st.rng, 0.5f, 1.f); // one gun: one distance for the burst
            std::uint32_t at = 0;
            for (int i = 0; i < n && st.shots.size() < 64; ++i)
            {
                st.shots.push_back(make_crack(d, st.rng, d.mg_g * dist_g, at));
                at += static_cast<std::uint32_t>(d.mg_gap * lerp_rand(st.rng, 0.85f, 1.15f) * k_sample_rate);
            }
        }
        if (unit_rand(st.rng) < d.art_rate * per)
            st.shots.push_back(make_boom(d, st.rng));
    }

    float out = 0.f;
    for (battle_state::shot& s : st.shots)
    {
        if (s.at > 0) { --s.at; continue; }
        const float n = next_noise(st.rng);
        if (s.boom)
        {
            s.y_lp += s.a_lp * (n - s.y_lp);
            const double f = d.thump_f * (0.7 + 0.3 * double(s.env_th));
            s.phase += k_two_pi * f / k_sample_rate;
            out += s.g * (3.f * s.env_c * s.y_lp + 0.6f * s.env_th * float(std::sin(s.phase)));
            s.env_c  *= s.crack_dec;
            s.env_th *= s.thump_dec;
        }
        else
        {
            // The crack: noise low-passed, then its lows removed (no drum body); the tail: a
            // duller copy that rings longer.
            s.y_lp += s.a_lp * (n - s.y_lp);
            s.y_hp += s.a_hp * (s.y_lp - s.y_hp);
            s.y_tail += s.a_tail * (n - s.y_tail);
            out += s.g * (s.env_c * (s.y_lp - s.y_hp) * 2.f + s.tail_g * s.env_t * s.y_tail * 2.f);
            s.env_c *= s.crack_dec;
            s.env_t *= s.tail_dec;
        }
        ++s.k;
    }
    st.shots.erase(std::remove_if(st.shots.begin(), st.shots.end(),
                                  [](const battle_state::shot& s) { return s.at == 0 && s.k >= s.len; }),
                   st.shots.end());

    // The rumble: two poles of low noise, swelling slowly.
    const float a = pole(d.rumble_lp);
    st.rumble_y  += a * (next_noise(st.rng) - st.rumble_y);
    st.rumble_y2 += a * (st.rumble_y - st.rumble_y2);
    const double t = double(st.k++) / k_sample_rate;
    const float swell = 0.75f + 0.25f * float(std::sin(k_two_pi * d.rumble_lfo * t));
    out += d.rumble_g * 6.f * swell * st.rumble_y2 * std::min(1.f, intensity * 2.f);
    return out * d.gain;
}

float engine_level_for_distance(const engine_def& d, float dist)
{
    if (!(dist == dist))
        return 0.f;
    const float t = std::clamp((d.far - dist) / std::max(1e-3f, d.far - d.near), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

float engine_sample(const engine_def& d, engine_state& st, float level)
{
    if (d.gain <= 0.f || level <= 1e-4f)
        return 0.f;
    const float n = next_noise(st.rng);
    const float a = pole(d.roar_lp);
    st.y1 += a * (n - st.y1);
    st.y2 += a * (st.y1 - st.y2);
    st.yh += pole(d.hiss_lp) * (n - st.yh);
    st.phase += k_two_pi * d.tone_f / k_sample_rate;
    const double t = double(st.k++) / k_sample_rate;
    // The burn is unsteady: two slow wobbles, never in step.
    const float fl = 1.f - d.flutter * (0.5f + 0.25f * float(std::sin(k_two_pi * d.flutter_hz * t))
                                        + 0.25f * float(std::sin(k_two_pi * d.flutter_hz * 0.37 * t + 1.3)));
    const float s = d.roar_g * 6.f * st.y2 + d.hiss_g * 1.5f * (st.yh - st.y1)
                  + d.tone_g * float(std::sin(st.phase));
    return s * fl * level * d.gain;
}

} // namespace audio
