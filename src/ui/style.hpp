#pragma once

#include "ui_scale.hpp" // px_const

#include <imgui.h>

/// **The chrome style tokens (BL-1779; docs/ui/STYLE.md).**
///
/// Every value docs/ui/STYLE.md fixes lives here and nowhere else: the chrome palette,
/// the frame metrics, the type ratios and the control states. A shell surface that needs
/// a chrome colour or size reads it from this header; a literal colour in a panel is a
/// defect (STYLE.md § 8). Data colours on the canvas - goods, fronts, orders, lenses -
/// are not chrome and stay in presentation.hpp.
namespace ui::style {

// --- § 3 Palette ------------------------------------------------------------------------

inline constexpr ImU32 ground   = IM_COL32( 15,  15,  20, 255); ///< #0F0F14, the clear colour.
inline constexpr ImU32 bezel    = IM_COL32( 42,  45,  51, 255); ///< #2A2D33, the frame ring.
inline constexpr ImU32 bezel_hi = IM_COL32( 74,  79,  88, 255); ///< #4A4F58, lit edge, light wear, control hover border.
inline constexpr ImU32 bezel_lo = IM_COL32( 21,  23,  27, 255); ///< #15171B, step-down edge, dark wear, notch slots, pressed fill.
inline constexpr ImU32 well     = IM_COL32( 20,  22,  27, 255); ///< #14161B, panel body.
inline constexpr ImU32 well_alt = IM_COL32( 26,  29,  35, 255); ///< #1A1D23, controls and insets inside a panel.
inline constexpr ImU32 rule     = IM_COL32( 44,  48,  56, 255); ///< #2C3038, dividers, table rules, control borders.
inline constexpr ImU32 ink      = IM_COL32(230, 226, 216, 255); ///< #E6E2D8, primary text (bone).
inline constexpr ImU32 mute     = IM_COL32(143, 148, 158, 255); ///< #8F949E, labels and secondary text.
inline constexpr ImU32 faint    = IM_COL32( 92,  97, 107, 255); ///< #5C616B, disabled text, placeholders.
inline constexpr ImU32 amber    = IM_COL32(232, 163,  61, 255); ///< #E8A33D, the active, the chosen, the earned.
inline constexpr ImU32 cyan     = IM_COL32( 63, 201, 232, 255); ///< #3FC9E8, the live data channel and the locked tech.
inline constexpr ImU32 positive = IM_COL32(110, 200, 120, 255); ///< #6EC878, gain (semantic, not an accent).
inline constexpr ImU32 negative = IM_COL32(216, 100,  96, 255); ///< #D86460, loss (semantic, not an accent).

/// An ImU32 token as an ImVec4, for ImGui style slots and PushStyleColor.
inline ImVec4 vec(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

/// @p c with its alpha multiplied by @p a (0..1).
inline ImU32 alpha(ImU32 c, float a)
{
    const ImU32 al = static_cast<ImU32>(static_cast<float>((c >> IM_COL32_A_SHIFT) & 0xFF) * a + 0.5f);
    return (c & ~IM_COL32_A_MASK) | (al << IM_COL32_A_SHIFT);
}

/// @p a moved @p t (0..1) of the way toward @p b, alpha from @p a.
inline ImU32 mix(ImU32 a, ImU32 b, float t)
{
    auto ch = [&](int shift) {
        const float x = static_cast<float>((a >> shift) & 0xFF), y = static_cast<float>((b >> shift) & 0xFF);
        return static_cast<ImU32>(x + (y - x) * t + 0.5f) << shift;
    };
    return ch(IM_COL32_R_SHIFT) | ch(IM_COL32_G_SHIFT) | ch(IM_COL32_B_SHIFT) | (a & IM_COL32_A_MASK);
}

// --- § 2 The frame ----------------------------------------------------------------------

inline constexpr px_const frame_chamfer {8.0f};   ///< § 2.1 corner cut, clamped to half the shorter side.
inline constexpr px_const frame_bezel   {4.0f};   ///< § 2.2 bezel ring width.
inline constexpr float    well_chamfer_cut = 0.6f; ///< § 2.2 well chamfer = chamfer - this x bezel.
inline constexpr float    edge_hi_px       = 1.0f; ///< § 2.2 outer lit lip.
inline constexpr float    edge_lo_px       = 1.5f; ///< § 2.2 step-down at the well edge.
inline constexpr float    well_rim_inset   = 1.5f; ///< § 2.2 the well's own rule line, this far inside it.

inline constexpr px_const notch_len       {28.0f};  ///< § 2.3 slot length.
inline constexpr float    notch_depth_k   = 0.38f;  ///< § 2.3 depth = max(2, k x bezel).
inline constexpr px_const notch_min_edge  {160.0f}; ///< § 2.3 edges shorter than this carry none.
inline constexpr float    notch_h_at[2]   = {0.22f, 0.78f}; ///< § 2.3 along horizontal edges.
inline constexpr float    notch_v_at[2]   = {0.30f, 0.70f}; ///< § 2.3 along vertical edges.
inline constexpr float    notch_edge_alpha = 0.35f; ///< § 2.3 the slot's bezel_hi hairline.

inline constexpr float wear_px2_per_speck = 120.0f; ///< § 2.4 wear 50: one speck per this many px^2 of bezel.
inline constexpr float wear_speck_r_min   = 0.4f;   ///< § 2.4 speck radius range (px, scaled).
inline constexpr float wear_speck_r_max   = 1.7f;
inline constexpr float wear_speck_a_min   = 0.35f;  ///< § 2.4 speck opacity range.
inline constexpr float wear_speck_a_max   = 0.85f;
inline constexpr int   wear_specks_per_scratch = 9; ///< § 2.4 one scratch per this many specks.
inline constexpr float wear_scratch_len_min = 3.0f; ///< § 2.4 scratch length range (px, scaled).
inline constexpr float wear_scratch_len_max = 17.0f;
inline constexpr float wear_scratch_w     = 0.7f;   ///< § 2.4 scratch width (px).
inline constexpr float wear_scratch_a     = 0.55f;  ///< § 2.4 scratch opacity.

inline constexpr float scanline_pitch_px = 3.0f;  ///< § 2.5 one 1 px line every this many px.
inline constexpr float scanline_alpha    = 0.44f; ///< § 2.5 black at this opacity over the well.

inline constexpr float card_chamfer_k   = 0.7f;   ///< § 2.6 card chamfer = k x frame_chamfer.
inline constexpr float card_well_alpha  = 0.96f;  ///< § 2.6 card well opacity.
inline constexpr float card_edge_px     = 1.2f;   ///< § 2.6 amber hairline.
inline constexpr float card_tick_px     = 2.0f;   ///< § 2.6 amber top tick thickness.
inline constexpr px_const card_tick_max {90.0f};  ///< § 2.6 tick length cap ...
inline constexpr float card_tick_frac   = 0.40f;  ///< ... or this share of the width, the smaller.
inline constexpr float card_scan_k      = 0.5f;   ///< § 2.6 scanlines at half the panel strength.

// --- § 4 Type ---------------------------------------------------------------------------
// Sizes are ratios of the UI base size B (the size the UI-scale setting resolves to).

inline constexpr float type_panel_title   = 1.23f; ///< Chakra Petch, caps.
inline constexpr float type_section_title = 1.00f; ///< Chakra Petch, caps.
inline constexpr float type_label         = 0.90f; ///< Chakra Petch, caps, mute (Ben, 2026-12-03: up from 0.8).
inline constexpr float type_body          = 1.00f; ///< IBM Plex Sans.
inline constexpr float type_figure        = 0.96f; ///< IBM Plex Mono, tabular.
/// The Plex faces draw a smaller letter than the DejaVu the UI was laid out against, so
/// both load at this multiple of their step (Ben, 2026-12-03). Not applied to a fallback.
inline constexpr float plex_optical = 1.06f;
/// Every face loads at this multiple of its step, so text reads larger against the panels
/// without the panels growing - the UI scale and px() are unchanged (Ben, 2026-12-03).
inline constexpr float type_optical = 1.12f;
inline constexpr float track_title = 0.16f; ///< Letter-spacing, em, titles.
inline constexpr float track_label = 0.14f; ///< Letter-spacing, em, labels.

// --- § 5 Controls -----------------------------------------------------------------------

inline constexpr px_const button_cut {6.0f};   ///< Top-left and bottom-right corner cut.
inline constexpr float hover_lift      = 0.09f; ///< Hover fill: well_alt moved this far toward ink.
inline constexpr float disabled_border = 0.60f; ///< Disabled border alpha.
inline constexpr float disabled_glyph  = 0.38f; ///< Disabled glyph alpha.
inline constexpr float row_hover_lift  = 0.06f; ///< Hovered table row, toward ink.
inline constexpr float row_select_tint = 0.12f; ///< Selected table row, amber.
inline constexpr float row_rule_alpha  = 0.60f; ///< Row dividers, rule at this alpha.

} // namespace ui::style

namespace ui {

/// **The ImGui theme from the chrome tokens (STYLE.md § 8).** Fills every ImGui colour
/// slot from the palette above and zeroes rounding (the chrome is chamfered, never
/// rounded), with 1 px window and frame borders. Takes the place of StyleColorsDark;
/// apply_ui_scale() builds a fresh style with it, then scales the sizes.
void apply_chrome_theme(ImGuiStyle& style);

} // namespace ui
