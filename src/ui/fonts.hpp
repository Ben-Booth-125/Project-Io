#pragma once

struct ImFont;

namespace ui {

/// Load the UI font atlas with sub-pixel oversampling.
///
/// Loads the first available system TTF at @p size_px with horizontal
/// oversampling and pixel-snapping disabled, so on-canvas labels stay crisp at
/// the fractional screen positions that moving bodies produce — the durable fix
/// for the label-shimmer bug (an oversampled atlas has the sub-pixel glyph
/// variants a bitmap font lacks). Falls back to the built-in ProggyClean font
/// (also oversampled) when no candidate file is present.
///
/// The candidate list tries a bundled assets/fonts/*.ttf first (copied next to
/// the executable at build time, loaded cwd-relative like scripts/) so text
/// renders identically across OSes and machines, then Linux and Windows system
/// fonts as fallbacks. Cross-platform per BACKLOG BL-057 / TECH_FOUNDATIONS.
///
/// Call once after the ImGui context and renderer backend are initialised and
/// before the first frame; the renderer backend uploads the atlas texture on
/// the next NewFrame.
///
/// @param size_px Font size in UI pixels: what layout measures.
/// @param density Rasterisation density: the UI draw scale (app.hpp, BL-1495), so a
///                glyph is rasterised at the size it lands on screen.
/// @return        The loaded font (also set as ImGui's default font).
ImFont* load_ui_font(float size_px = 16.0f, float density = 1.0f);

/// Re-load the UI font atlas at a new @p size_px (BL-063 discrete UI-scale
/// steps — 1.0 / 1.25 / 1.5 — re-render crisper than ImGui's FontGlobalScale).
/// Clears the existing atlas and calls load_ui_font(size_px); the caller is
/// responsible for destroying the renderer backend's fonts texture afterwards
/// so it is rebuilt from the new atlas on the next frame.
///
/// @param size_px Font size in UI pixels.
/// @param density Rasterisation density (see load_ui_font).
/// @return        The loaded font.
ImFont* reload_ui_font(float size_px, float density = 1.0f);

/// **The three faces (BL-1779; docs/ui/STYLE.md § 4).** One atlas holds all three, at
/// their ratios of the base size the last load_ui_font took:
///   - font_body():   IBM Plex Sans at 1.0 B — the default font.
///   - font_title():  Chakra Petch Medium at the panel-title size (panel_title_px()).
///   - font_figure(): IBM Plex Mono at 0.96 B, tabular digits.
/// Each face missing from assets/fonts/ falls back to the body font (Plex Sans, else
/// DejaVuSans or a system face) at its own size, logged once. Every face carries the
/// body's glyph ranges, the symbol blocks merged in from the DejaVu chain. Valid until
/// the next reload_ui_font; push them per frame, never cache them.
ImFont* font_body();
ImFont* font_title();
ImFont* font_figure();
/// Chakra Petch at the section-title (1.0 B) and label (0.8 B) steps of STYLE.md § 4;
/// set them in capitals (ImGui has no letter-spacing, so tracking is not drawn).
ImFont* font_section();
ImFont* font_label();

/// The panel-title size in UI px: 1.23 x the base size (STYLE.md § 4).
float panel_title_px();

} // namespace ui
