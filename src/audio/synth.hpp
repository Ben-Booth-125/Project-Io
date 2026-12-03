#pragma once
// The cue synthesiser (docs/ui/SOUND.md § 2). Pure: no SDL, no world, no I/O beyond the cue
// table loader. Every sound in the game is rendered here from scripts/sounds.lua.
//
// The rendering mirrors tools/session/sound_page.html (the listening page); change both
// together, so what Ben hears on the page is what the game plays.

#include <cstdint>
#include <string>
#include <vector>

namespace audio
{

inline constexpr int k_sample_rate = 48000;

enum class wave : std::uint8_t { sine, tri, square, noise };

struct note
{
    wave  shape   = wave::sine;
    float f       = 440.f;  ///< start pitch, Hz
    float f1      = 440.f;  ///< end pitch, Hz (exponential glide)
    float at      = 0.f;    ///< start offset inside the cue, s
    float a       = 0.005f; ///< attack, s
    float h       = 0.f;    ///< hold, s
    float r       = 0.1f;   ///< release to -60 dB, s
    float g       = 1.f;    ///< gain 0..1
    float lp      = 0.f;    ///< one-pole low-pass cutoff, Hz; 0 = none
    float lp1     = 0.f;    ///< end cutoff, Hz — an exponential sweep across the note; 0 = lp
};

enum class cue_group : std::uint8_t { ui, event };

struct cue_def
{
    std::string       name;
    cue_group         group    = cue_group::ui;
    int               priority = 1;
    float             gain     = 0.5f;
    std::vector<note> notes;
};

struct bed_partial { float f = 55.f, g = 0.5f, lfo = 0.03f, depth = 0.5f; };

struct bed_def
{
    float                    gain = 0.f;
    std::vector<bed_partial> partials;
    float                    noise_g  = 0.f;
    float                    noise_lp = 300.f;
    float                    duck_depth = 0.5f;
    float                    duck_a     = 0.03f;
    float                    duck_r     = 0.6f;
};

/// The battle layer (SOUND.md § 3, Ben 2026-11-27): continuous gunfire while the player's
/// battles are fought - not a clip, so nothing repeats. Generated live, shot by shot: rifle
/// cracks at random intervals, machine-gun bursts, rare artillery, a low rumble under them.
/// Every range is drawn per shot, so no two shots are the same sound.
struct battle_def
{
    float gain     = 0.f;   ///< 0 = no layer
    float fade_in  = 1.5f;  ///< s
    float fade_out = 3.0f;  ///< s
    // A rifle shot: a bright crack (noise, instant attack, band-passed) and a duller echo tail.
    float rifle_rate = 6.f;                       ///< shots per second at full intensity
    float rifle_g    = 0.5f;
    float crack_lp_lo = 2000.f, crack_lp_hi = 5500.f; ///< Hz, per shot
    float crack_hp    = 350.f;                     ///< Hz: no low thump in a crack
    float crack_r_lo  = 0.012f, crack_r_hi = 0.035f; ///< decay to -60 dB, s
    float tail_g = 0.25f, tail_lp = 900.f, tail_r_lo = 0.18f, tail_r_hi = 0.4f;
    float distance_lo = 0.2f, distance_hi = 1.f;   ///< per shot; far shots are quieter and duller
    // A machine-gun burst: rifle shots in quick succession.
    float mg_rate = 0.2f;                          ///< bursts per second at full intensity
    int   mg_shots_lo = 5, mg_shots_hi = 12;
    float mg_gap = 0.085f;                         ///< s between rounds, +-15%
    float mg_g   = 0.4f;
    // Artillery: a low noise boom and a falling sine thump.
    float art_rate = 0.06f;
    float art_g = 0.8f, art_lp = 180.f, art_r_lo = 0.8f, art_r_hi = 1.5f;
    float thump_f = 48.f, thump_r = 0.35f;
    // The rumble: low noise under the fight, slowly swelling.
    float rumble_g = 0.1f, rumble_lp = 110.f, rumble_lfo = 0.07f;
};

/// The battle layer's running state (device thread only).
struct battle_state
{
    struct shot
    {
        std::uint32_t at = 0;         ///< samples until it starts
        std::uint32_t k  = 0;         ///< samples since it started
        std::uint32_t len = 0;        ///< samples it lasts
        bool  boom = false;
        float g = 0.f;
        float crack_dec = 0.f, tail_dec = 0.f, tail_g = 0.f;  ///< per-sample decay multipliers
        float a_lp = 0.f, a_hp = 0.f, a_tail = 0.f;           ///< one-pole coefficients
        float y_lp = 0.f, y_hp = 0.f, y_tail = 0.f;
        float env_c = 1.f, env_t = 1.f;
        double phase = 0.0;
        float thump_dec = 0.f, env_th = 1.f;
    };
    std::vector<shot> shots;
    std::uint32_t     rng = 0x5EEDu;
    std::uint64_t     k = 0;
    float             rumble_y = 0.f, rumble_y2 = 0.f;
};

/// The engine bed (SOUND.md § 3, BL-1814 (space engine sound), Ben 2026-12-03): a quiet looped
/// rocket roar while a ship of the player's moves near the camera on a space rung - low noise
/// through two poles, a breath of higher hiss and a low tone, slowly unsteady. Its level is the
/// cue watcher's distance read; the def holds the sound and the distances (multiples of the
/// canvas's short edge).
struct engine_def
{
    float gain     = 0.f;   ///< 0 = no bed
    float fade_in  = 0.6f;  ///< s
    float fade_out = 1.5f;  ///< s
    float roar_g = 0.7f, roar_lp = 220.f;   ///< the body: low noise
    float hiss_g = 0.15f, hiss_lp = 1800.f; ///< the exhaust's top
    float tone_g = 0.12f, tone_f = 42.f;    ///< a low hum under it
    float flutter = 0.18f, flutter_hz = 5.5f; ///< the unsteady burn
    float near = 0.7f, far = 1.0f;          ///< camera distance (short edges over close): full at near, silent past far (BL-1824)
};

/// The engine bed's running state (device thread only).
struct engine_state
{
    std::uint32_t rng = 0xE1617u;
    std::uint64_t k = 0;
    float y1 = 0.f, y2 = 0.f, yh = 0.f;
    double phase = 0.0;
};

struct cue_table
{
    std::vector<cue_def> cues;
    bed_def              bed;
    battle_def           battle;
    engine_def           engine;
};

/// Read scripts/sounds.lua. Returns false (and an empty table) on any fault, with the reason
/// in `error`; the game then runs silent. Uses its own private Lua state.
bool load_cue_table(const std::string& path, cue_table& out, std::string& error);

/// Render one cue to mono float samples at k_sample_rate, already scaled by the cue's gain.
std::vector<float> render_cue(const cue_def& cue);

/// The bed's partials and noise at sample index `k` of a running stream. `noise_state` and
/// `noise_y` carry the noise generator between calls.
float bed_sample(const bed_def& bed, std::uint64_t k, std::uint32_t& noise_state, float& noise_y);

/// One sample of the battle layer at @p intensity (0..1: how much fighting). New shots are
/// drawn only while intensity > 0; those already sounding ring out, so the layer fades.
float battle_sample(const battle_def& def, battle_state& st, float intensity);

/// One sample of the engine bed at @p level (0..1, already faded by the mixer).
float engine_sample(const engine_def& def, engine_state& st, float level);

/// The engine bed's level for a camera distance @p d (in canvas short edges): 1 at or inside
/// `near`, 0 at or past `far`, smoothstep between. Pure.
float engine_level_for_distance(const engine_def& def, float d);

} // namespace audio
