#include "fonts.hpp"

#include "style.hpp" // the § 4 type ratios

#include <SDL3/SDL_log.h>
#include <imgui.h>

#include <array>
#include <cstring>
#include <filesystem>

namespace ui {

namespace {

// The three faces of docs/ui/STYLE.md § 4. Each is null until the first load and is
// re-pointed by every reload (one atlas holds all three).
ImFont* g_font_body   = nullptr;
ImFont* g_font_title  = nullptr;
ImFont* g_font_figure = nullptr;
ImFont* g_font_section = nullptr; // Chakra Petch at 1.0 B (STYLE.md § 4 section title)
ImFont* g_font_label   = nullptr; // Chakra Petch at 0.9 B (STYLE.md § 4 label)
float   g_base_px     = 16.0f;

// Glyph range (BL-234). Without this ImGui builds its default atlas — Basic
// Latin + Latin-1 only, U+0020..U+00FF — and every codepoint above renders as
// the not-found glyph "?". That inverts the meaning of the bare em-dash
// placeholders in entity_summary.cpp, which read as "the app does not know"
// rather than "nothing is selected".
//
// Three blocks past Latin-1 are actually used in UI string literals; a survey
// of src/ found 43 sites across 7 codepoints:
//   General Punctuation  — (U+2014, 37 sites) – …
//   Arrows               ← ↑ → ↓ (U+2190..U+2193, the nav hints in app.cpp)
//   Mathematical Ops     ≥ (U+2265) ≈ (U+2248)
// The ranges are widened to whole blocks rather than the exact seven, so the
// next em-dash sibling someone types does not silently regress this.
//
// Static storage is required: ImGui keeps the pointer and reads the array
// later, when the atlas is built — not here.
//
// The bundled DejaVuSans covers all three blocks (verified against its cmap:
// General Punctuation 107/112, Arrows 112/112, Mathematical Operators
// 256/256), so nothing here asks the font for a glyph it does not have.
constexpr ImWchar k_glyph_ranges[] = {
    0x0020, 0x00FF, // Basic Latin + Latin-1 Supplement (ImGui's default)
    0x2000, 0x206F, // General Punctuation — em/en dash, ellipsis, quotes
    0x2190, 0x21FF, // Arrows
    0x2200, 0x22FF, // Mathematical Operators
    // TOOLTIP.md § The symbols (Ben, 2026-11-19): the font characters a tooltip
    // writes - rise/fall (Geometric Shapes), warning (Misc Symbols), met/unmet
    // (Dingbats). DejaVuSans carries each one used.
    0x25A0, 0x25FF, // Geometric Shapes - the rise/fall triangles
    0x2600, 0x26FF, // Miscellaneous Symbols - the warning sign
    0x2700, 0x27BF, // Dingbats - the tick and cross
    0,
};

// The style faces (STYLE.md § 4), bundled under assets/fonts/ with their OFL
// licences, loaded cwd-relative like scripts/. Each one missing falls back to the
// body font, so the app runs, and captures hold, without them.
constexpr const char* k_title_face  = "assets/fonts/ChakraPetch-Medium.ttf";
constexpr const char* k_body_face   = "assets/fonts/IBMPlexSans-Variable.ttf";
constexpr const char* k_figure_face = "assets/fonts/IBMPlexMono-Regular.ttf";

// The fallback chain, most-preferred first.
//
// The bundled DejaVuSans (copied next to the executable from assets/ by the
// CMake POST_BUILD step, loaded cwd-relative exactly like scripts/) is tried
// first so on-screen text — and any visual golden-diff capture — renders
// identically on every OS and machine, independent of which system fonts are
// installed. System fonts follow as fallbacks (Linux then Windows) for the
// rare build without the bundled asset; ProggyClean is the final backstop.
//
// It is also the SYMBOL face: a style face is merged over it for the glyph ranges,
// so an arrow or a dingbat the style face lacks still draws (a merge never
// overwrites a glyph the face already has).
constexpr std::array<const char*, 8> k_fallbacks = {
    // Bundled — deterministic across platforms (see BACKLOG BL-057).
    "assets/fonts/DejaVuSans.ttf",
    // Linux system fonts.
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
    "/usr/share/fonts/TTF/DejaVuSans.ttf",
    // Windows system fonts.
    "C:/Windows/Fonts/segoeui.ttf",
    "C:/Windows/Fonts/tahoma.ttf",
    "C:/Windows/Fonts/arial.ttf",
    "C:/Windows/Fonts/verdana.ttf",
};

bool file_exists(const char* path)
{
    std::error_code ec;
    return std::filesystem::exists(path, ec);
}

const char* first_fallback()
{
    for (const char* path : k_fallbacks)
        if (file_exists(path))
            return path;
    return nullptr;
}

ImFontConfig base_config(float density)
{
    ImFontConfig cfg;
    cfg.OversampleH = 3;     // horizontal sub-pixel sampling — removes the label shimmer
    // Under a draw scale below 1 a line lands on a fractional screen row, so sample the
    // height too. At 1 the atlas stays exactly what every capture was taken with.
    cfg.OversampleV = density < 1.0f ? 2 : 1;
    // BL-1495: glyphs rasterised at the size they land on screen, metrics unchanged,
    // so a UI drawn smaller stays sharp rather than minifying a larger atlas.
    cfg.RasterizerDensity = density;
    cfg.PixelSnapH  = false; // allow fractional horizontal placement so motion stays fluid
    cfg.GlyphRanges = k_glyph_ranges;
    return cfg;
}

/// Add one face at @p size_px from @p path, with the @p symbols face merged under it
/// when the two differ. Null when @p path is null or fails to load.
ImFont* add_face(const char* path, const char* symbols, float size_px, float density)
{
    if (!path)
        return nullptr;
    ImGuiIO& io = ImGui::GetIO();
    ImFontConfig cfg = base_config(density);
    ImFont* f = io.Fonts->AddFontFromFileTTF(path, size_px, &cfg);
    if (f && symbols && std::strcmp(path, symbols) != 0)
    {
        ImFontConfig merge = base_config(density);
        merge.MergeMode = true;
        io.Fonts->AddFontFromFileTTF(symbols, size_px, &merge);
    }
    return f;
}

/// @p face when present, else @p fallback; logs the miss when @p log is set.
const char* pick(const char* face, const char* fallback, const char* role, bool log)
{
    if (file_exists(face))
        return face;
    if (log)
        SDL_Log("Fonts: %s face %s missing - falling back to %s", role, face,
                fallback ? fallback : "the built-in font");
    return fallback;
}

} // namespace

ImFont* load_ui_font(float size_px, float density)
{
    ImGuiIO& io = ImGui::GetIO();
    g_base_px = size_px;

    // One SDL_Log line per missing face, on the first load only: a UI-scale step
    // reloads the atlas and would otherwise repeat them.
    static bool s_logged = false;
    const bool log = !s_logged;
    s_logged = true;

    const char* symbols   = first_fallback();
    const char* body_path = pick(k_body_face, symbols, "body", log);

    // The body face first: the first font added is the atlas default.
    const float body_k = body_path == k_body_face ? style::plex_optical : 1.0f;
    g_font_body = add_face(body_path, symbols, size_px * style::type_body * body_k * style::type_optical, density);
    if (!g_font_body)
    {
        // Fallback: the built-in font, still oversampled so it benefits as far as a
        // pixel font can. SizePixels left at ProggyClean's native 13. The glyph range
        // is cleared first — ProggyClean is Latin-1 only, so asking it for the three
        // extra blocks would build atlas space for glyphs it cannot supply.
        ImFontConfig cfg = base_config(density);
        cfg.GlyphRanges = nullptr;
        cfg.SizePixels  = 13.0f;
        g_font_body   = io.Fonts->AddFontDefault(&cfg);
        g_font_title  = g_font_body;
        g_font_figure = g_font_body;
        g_font_section = g_font_label = g_font_body;
        io.FontDefault = g_font_body;
        return g_font_body;
    }

    // A missing title or figure face falls back to the body font, at its own size.
    g_font_title  = add_face(pick(k_title_face, body_path, "title", log), symbols,
                             panel_title_px() * style::type_optical, density);
    const char* figure_path = pick(k_figure_face, body_path, "figure", log);
    const float figure_k = (figure_path == k_figure_face || figure_path == k_body_face)
                               ? style::plex_optical : 1.0f;
    g_font_figure = add_face(figure_path, symbols, size_px * style::type_figure * figure_k * style::type_optical, density);
    if (!g_font_title)  g_font_title  = g_font_body;
    if (!g_font_figure) g_font_figure = g_font_body;
    // ImGui 1.91 cannot resize a face at draw time, so each title-face step of the
    // § 4 scale is its own atlas entry. A missing title face was logged above.
    g_font_section = add_face(pick(k_title_face, body_path, "section", false), symbols,
                              size_px * style::type_section_title * style::type_optical, density);
    g_font_label   = add_face(pick(k_title_face, body_path, "label", false), symbols,
                              size_px * style::type_label * style::type_optical, density);
    if (!g_font_section) g_font_section = g_font_body;
    if (!g_font_label)   g_font_label   = g_font_body;

    io.FontDefault = g_font_body;
    return g_font_body;
}

ImFont* reload_ui_font(float size_px, float density)
{
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    g_font_body = g_font_title = g_font_figure = g_font_section = g_font_label = nullptr;
    return load_ui_font(size_px, density);
}

ImFont* font_body()   { return g_font_body ? g_font_body : ImGui::GetFont(); }
ImFont* font_title()  { return g_font_title ? g_font_title : font_body(); }
ImFont* font_figure() { return g_font_figure ? g_font_figure : font_body(); }
ImFont* font_section() { return g_font_section ? g_font_section : font_body(); }
ImFont* font_label()   { return g_font_label ? g_font_label : font_body(); }

float panel_title_px() { return g_base_px * style::type_panel_title; }

} // namespace ui
