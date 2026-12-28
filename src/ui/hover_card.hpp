#pragma once

#include <functional>
#include "ui_scale.hpp" // BL-1495: px, px_const
#include <imgui.h>

namespace ui {

/// Seconds of stable hover before the card first APPEARS — a "glance" that
/// still tracks the live cursor (BL-230). Seconds, not frames (BL-362): the
/// frame-count form was 0.5 s at 60 Hz but 0.2 s at 144 Hz, so the dwell the
/// player felt depended on their monitor. Under `--verify` the caller advances
/// this clock by a fixed 1/60 s per presentation frame, so verify.frames(30)
/// still lands exactly on the appear threshold and captures stay deterministic.
inline constexpr float kHoverAppearDelaySec = 0.5f;

/// Total seconds of stable hover (from the SAME start as kHoverAppearDelaySec)
/// before the card STICKS — freezes in place and starts the leave-to-dismiss
/// rule below. 2.5 s total, i.e. 2 s after it appears.
inline constexpr float kHoverStickDelaySec = 2.5f;

/// The fixed presentation-frame step used in place of wall-clock delta under
/// `--verify` (ui_state::fixed_frame_clock). Golden captures are driven by
/// frame COUNT, and verify frames run on a vsynced wall clock with real jitter,
/// so accumulating io.DeltaTime there would put the thresholds inside the
/// jitter band and flake the hover goldens.
inline constexpr float kVerifyFrameSeconds = 1.0f / 60.0f;

/// Largest per-frame delta the interactive dwell clock will accept. A stall
/// (world generation, alt-tab, a hitch) otherwise contributes its whole
/// wall-clock length in one frame and snaps a card straight to stuck.
inline constexpr float kHoverMaxFrameSeconds = 1.0f / 30.0f;

/// Half a verify frame, subtracted when testing a dwell threshold.
///
/// Accumulating `1/60` in float32 does not reach the threshold on the frame the
/// integer count would: after 150 additions the sum is 2.49999833, just under
/// 2.5, so the card stuck at frame 151 where the old integer counter fired at
/// 150 — and the appear threshold cleared by barely one ulp, so any change in
/// accumulation order or FP contraction could have moved it too. Comparing
/// against `threshold - kHoverThresholdEpsilon` restores the exact frame the
/// verify scripts and their goldens were authored against, with half a frame of
/// margin on either side rather than an ulp.
inline constexpr float kHoverThresholdEpsilon = kVerifyFrameSeconds * 0.5f;

/// How far outside the card's own rect the pointer may stray before the STUCK
/// card is dismissed (BL-228/230). The card is drawn *above* the cursor with a
/// gap, so the cursor that froze it starts outside the rect; this pad spans
/// that gap and leaves a forgiving margin for the trip up into the card.
/// Only applies once the card is stuck — see kHoverStickDelaySec.
inline constexpr px_const kHoverCardExitPadPx {26.0f};

/// The shared hover card's width in UI px, unscaled.
inline constexpr float kHoverCardWidthPx = 200.0f;

/// Render the floating hover card at `anchor` and report the rect it occupied.
///
/// The card takes the card form of the chrome frame (STYLE.md § 2.6, drawn by
/// `draw_card_frame` over the window's own rect): no title bar, `kHoverCardWidthPx`
/// wide unless @p width_px says otherwise, positioned just above `anchor`.
/// `content` is called inside the window to render the body.
///
/// **Two phases (BL-230).** Between `kHoverAppearDelaySec` and `kHoverStickDelaySec`
/// the card is a GLANCE: the caller re-passes the live cursor position each
/// frame, so it tracks the pointer like an ordinary tooltip and does not yet
/// block dismissal-by-distance. Past `kHoverStickDelaySec` the caller freezes
/// `anchor` at the position it stuck at and the card becomes read-stable —
/// it stops tracking the cursor and is dismissed only once the pointer leaves
/// the reported rect inflated by `kHoverCardExitPadPx`, so a long line can be
/// read to its end without the card sliding away.
///
/// **Z-order stays constant across both phases.** The window always carries
/// `ImGuiWindowFlags_NoInputs` and the `Tooltip` flag: it draws above every
/// other window (rendering pov) but never captures the pointer (cursor pov),
/// so canvas hover/click always resolves to whatever tile or marker is
/// beneath it, in either phase. Hovering never opens the Selection band —
/// that is the click's job alone. This retires BL-200's dwell-to-open and the
/// dwell progress bar that advertised it.
///
/// @param anchor   Screen position the card is drawn at — the live cursor
///                 during the glance phase, frozen once stuck (BL-230).
/// @param content  Caller-supplied content renderer (ImGui calls only).
/// @param out_min  Receives the card's top-left in screen pixels, if non-null.
/// @param out_max  Receives the card's bottom-right in screen pixels, if non-null.
/// @param width_px Card width in UI px (scaled by the UI scale); 0 = kHoverCardWidthPx.
///                 Wider cards (the tech card, STYLE.md § 7) pass their own.
void draw_hover_card(ImVec2 anchor,
                     const std::function<void()>& content,
                     ImVec2* out_min = nullptr,
                     ImVec2* out_max = nullptr,
                     float width_px = 0.0f);

/// Seconds an item is hovered before its freezable tooltip freezes (TOOLTIP.md § The
/// freezable tooltip). The tooltip shows at once; the freeze is 2 s after it appears, as
/// the hover card's stick is 2 s after it appears.
inline constexpr float kFreezableTooltipFreezeSec = 2.0f;

/// A TOOLTIP THAT FREEZES (TOOLTIP.md § The freezable tooltip). Call right after the item
/// it belongs to, every frame. While the item is hovered it is an ordinary tooltip that
/// tracks the pointer. After `kFreezableTooltipFreezeSec` of hover it FREEZES where it
/// stands and, unlike the hover card, TAKES the pointer: its content's own items are
/// hoverable, so each carries its own tooltip (a nested one). A frozen tooltip closes once
/// the pointer leaves its rect inflated by `kHoverCardExitPadPx` and is off the item.
/// One freezes at a time. @p id names it within the current ID stack; @p dt is the frame's
/// dwell step (the fixed verify step under `--verify`). Returns true while it is frozen.
bool freezable_tooltip(const char* id, float dt, const std::function<void()>& content);

/// The freeze's progress wheel at the current window's top right, @p frac of the way round.
/// Call inside the card, after its content (TOOLTIP.md § The freezable tooltip).
void draw_freeze_wheel(float frac);

/// Is a freezable tooltip frozen now, and whose (`ImGui::GetID` of its @p id)? For the
/// verify reads.
bool freezable_tooltip_frozen(unsigned* owner = nullptr);

/// Draw tooltip text with its SYMBOLS inline (TOOLTIP.md § The symbols, Ben 2026-11-19).
/// `{cr}` money, `{t}` time, `{lab}` labour, `{lp}` Logistic Points and `{good:<name>}` a
/// good are drawn as their icon glyphs at text height - the first four in the text colour,
/// a good in its own. Everything else, the font symbols ▲ ▼ ⚠ ✓ ✗ included, is text. A
/// newline starts a new line. An unknown token prints as written, so a typo shows.
void glyph_text(const char* text);

/// The drop-in for `ImGui::SetTooltip` that draws symbols: printf-formats @p fmt, then
/// draws it with `glyph_text` inside a tooltip. Call where `SetTooltip` was called.
void glyph_tooltip(const char* fmt, ...) IM_FMTARGS(1);

/// `glyph_tooltip` gated on the last item being hovered for a tooltip - the drop-in for
/// `ImGui::SetItemTooltip`.
void glyph_item_tooltip(const char* fmt, ...) IM_FMTARGS(1);

/// Every floating card takes the card form (STYLE.md § 2.6), ImGui's own tooltips too
/// (Ben, 2026-12-03: "all tooltips having an outline"). Call once a frame, right after
/// ImGui::Render(): for each tooltip window drawn this frame it removes ImGui's square
/// background and border and slots the card frame in beneath the tooltip's content.
/// The shared hover card draws its own frame and is left alone.
void frame_imgui_tooltips();

} // namespace ui
