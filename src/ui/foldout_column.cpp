#include "foldout_column.hpp"
#include "audio/ui_cues.hpp"

#include "header_panel.hpp"  // header_panel_height
#include "nav_pane.hpp"      // nav_pane_width
#include "profile_panel.hpp" // profile_panel_height
#include "selection_card.hpp" // selection_band_height

#include "ui_scale.hpp"     // px: the column scales with the UI (BL-1495)

#include "chrome_frame.hpp" // frame_current_window: the column takes the chrome frame (BL-1781)
#include "fonts.hpp"        // font_label: tab labels (STYLE.md § 4)
#include "style.hpp"        // the chrome tokens (STYLE.md § 3, § 5)

#include <imgui.h>
#include <imgui_internal.h> // the window's scrollbar geometry, to repaint it over the frame

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

namespace ui {

float shell_column_width(float disp_x)
{
    // Narrowed back down (BL-213, 2026-07-28): the BL-124 widening to
    // ~1.6x/[480,576] was explicitly so this column could host the Selection
    // element as a sidebar. Selection moved out to its own fixed bottom band
    // (BL-213) and no longer lives here at all, so that justification is gone —
    // Ben asked to widen the band, and the column no longer needs the extra
    // width the ledgers alone were re-tuned for at a narrower size (LAYOUT.md's
    // BL-081/111/117 legibility passes were themselves tuned against a ~244px
    // effective content width, well inside this new range). The floor binds across
    // the whole common range: 380 @1280..1900, 384 @1920, ~410 @2048 (BL-216 — the
    // "~410 @1920" this comment used to claim was arithmetically wrong; 0.20*1920
    // is 384).
    // BL-1495: the rule is authored at a scale of 1, so read the display in authored
    // pixels and scale the answer back: at 0.75 the column is the 1.0 column, shrunk.
    // The panel scale, not the font's, so the column keeps its share of the window
    // below the 12 px font floor (Ben, 2026-11-11).
    const float s = panel_scale();
    float w = 0.20f * (disp_x / s);
    if (w < 380.0f) w = 380.0f;
    if (w > 460.0f) w = 460.0f;
    w *= s;
    // Round to a whole pixel so the column edge (and everything anchored to it) lands
    // on a pixel boundary rather than blurring across two.
    return static_cast<float>(static_cast<int>(w + 0.5f));
}

float minimap_width(float disp_x, float disp_y)
{
    // BL-1495: authored at a scale of 1; the display read in authored px, the answer scaled.
    // The panel scale, so the Selection band (minimap + margin) keeps its share too.
    const float s = panel_scale();
    const float by_display = 0.28f * ((disp_x < disp_y) ? disp_x : disp_y) / s;
    // `+ 27` (BL-1314): ~20 px more bottom strip at the same 4:3 aspect.
    return (((by_display > 336.0f) ? by_display : 336.0f) + 27.0f) * s;
}

float minimap_height(float disp_x, float disp_y)
{
    return minimap_width(disp_x, disp_y) * 0.75f;
}

float selection_band_height(float disp_x, float disp_y)
{
    // Top edge flush with the minimap's: the minimap floats `chrome_margin` off
    // the bottom, the strip does not, so the strip is exactly that much taller.
    // Rounded to a whole pixel (Ben, 2026-11-22): ImGui truncates a window's size, so a
    // fractional height left the screen's last row of canvas showing under the band.
    return std::round(minimap_height(disp_x, disp_y) + chrome_margin);
}

foldout_rect foldout_column_rect()
{
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    const float  W    = shell_column_width(disp.x);
    return {
        nav_pane_width,                       // x: right of the icon rail
        profile_panel_height,                 // y: below the identity tile
        W - nav_pane_width,                   // w: rail edge -> column edge
        // h: to the SCREEN'S BOTTOM EDGE (Ben, 2026-11-19). The comms dock that
        //    held the bottom-left tile retired; the bottom strip now starts at
        //    this column's right edge, so a ledger loses no height to it.
        std::max(0.0f, disp.y - profile_panel_height),
    };
}

foldout_rect canvas_rect()
{
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    const float  x    = shell_column_width(disp.x);
    return {
        x,                                                                        // x: right of the shell column
        header_panel_height,                                                     // y: below the header strip
        std::max(0.0f, disp.x - x),                                              // w: to the screen edge (minimap floats inside)
        std::max(0.0f, disp.y - header_panel_height - selection_band_height(disp.x, disp.y)), // h: above the bottom strip
    };
}

namespace {
// The single pending verify scroll request (see foldout_request_scroll). File-static
// rather than a ui_state field: it is a harness affordance owned by the window host,
// and no game code reads or writes it.
std::string g_scroll_window;
float       g_scroll_fraction = 0.0f;
// NR-719: whether any scroller has CLAIMED the pending request since it was made.
// A request that no window and no child ever matches used to be indistinguishable
// from one that worked — which is precisely how the Market ledger's price list was
// captured at its head for its whole life while the script believed it had asked
// for the foot. The verify layer reads this to fail loudly instead.
bool g_scroll_claimed = false;
} // namespace

void foldout_request_scroll(const char* window_name, float fraction)
{
    g_scroll_window   = (window_name != nullptr) ? window_name : "";
    g_scroll_fraction = (fraction < 0.0f) ? 0.0f : ((fraction > 1.0f) ? 1.0f : fraction);
    g_scroll_claimed  = false;
}

bool foldout_scroll_was_claimed()
{
    // An empty request is the documented "clear the parking" call, which nothing
    // is meant to claim — so it is vacuously satisfied rather than a failure.
    return g_scroll_window.empty() || g_scroll_claimed;
}

void foldout_scroll_child(const char* key)
{
    // The other half of NR-719. `foldout_request_scroll` reaches the ledger
    // WINDOW, and a ledger that nests its content in a BeginChild scroller — as
    // the Market ledger's price list did — leaves the window itself with no
    // scrollable extent at all: `GetScrollMaxY()` is 0, `SetScrollY` is a no-op,
    // and the "foot" capture comes back byte-identical to the head. This is the
    // hook the old comment on `foldout_request_scroll` said was needed and did
    // not claim; call it immediately after a successful BeginChild.
    if (key == nullptr || g_scroll_window.empty() || g_scroll_window != key)
        return;
    ImGui::SetScrollY(g_scroll_fraction * ImGui::GetScrollMaxY());
    g_scroll_claimed = true;
}

namespace {

/// The column's wear seed: one id for every ledger, because the column is one surface
/// in one rect (STYLE.md § 2.4) - switching ledgers must not reshuffle its scratches.
ImGuiID column_frame_id()
{
    static const ImGuiID id = ImHashStr("foldout_column");
    return id;
}

/// Repaint the window's vertical scrollbar grab over the frame. ImGui draws the
/// scrollbar inside Begin(), and the frame drawn right after it paints the well over
/// it; the hit area is untouched, so only the paint is restored - the grab geometry
/// ImGui::ScrollbarEx computes, kept inside the well.
void repaint_scrollbar(const ImRect& well)
{
    ImGuiWindow* win = ImGui::GetCurrentWindow();
    if (!win->ScrollbarY) return;
    const ImGuiStyle& st = ImGui::GetStyle();
    ImRect bb = ImGui::GetWindowScrollbarRect(win, ImGuiAxis_Y);
    bb.Min.y = std::max(bb.Min.y, well.Min.y);
    bb.Max.y = std::min(bb.Max.y, well.Max.y);
    bb.Max.x = std::min(bb.Max.x, well.Max.x);
    const float inset_x = std::clamp(std::floor((bb.GetWidth() - 2.0f) * 0.5f), 0.0f, 3.0f);
    const float inset_y = std::clamp(std::floor((bb.GetHeight() - 2.0f) * 0.5f), 0.0f, 3.0f);
    bb.Expand(ImVec2(-inset_x, -inset_y));
    const float track = bb.GetHeight();
    if (track <= 0.0f || bb.GetWidth() <= 0.0f) return;
    const float visible  = win->InnerRect.GetHeight();
    const float contents = std::max({win->ContentSize.y + win->WindowPadding.y * 2.0f, visible, 1.0f});
    const float grab     = std::clamp(track * (visible / contents), st.GrabMinSize, track);
    const float max_s    = std::max(1.0f, contents - visible);
    const float ratio    = std::clamp(win->Scroll.y / max_s, 0.0f, 1.0f);
    const float y0       = bb.Min.y + ratio * (track - grab);

    const ImGuiID sid = ImGui::GetWindowScrollbarID(win, ImGuiAxis_Y);
    const ImGuiContext& g = *GImGui;
    const ImU32 col = (g.ActiveId == sid) ? style::amber
                    : (g.HoveredId == sid) ? style::bezel_hi : style::bezel;
    win->DrawList->AddRectFilled({bb.Min.x, y0}, {bb.Max.x, y0 + grab}, col);
}

} // namespace

bool foldout_begin(const char* name)
{
    const foldout_rect r = foldout_column_rect();
    ImGui::SetNextWindowPos({r.x, r.y}, ImGuiCond_Always);
    ImGui::SetNextWindowSize({r.w, r.h}, ImGuiCond_Always);

    // BL-1781 (STYLE.md § 1): the column takes the chrome frame. ImGui draws no
    // background; the frame draws the bezel and the well. The window border is sized
    // to the bezel but drawn transparent: ImGui insets the scrollbar by the border
    // size, which keeps the scrollbar inside the well instead of over the ring.
    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar          |
        ImGuiWindowFlags_NoResize            |
        ImGuiWindowFlags_NoMove              |
        ImGuiWindowFlags_NoCollapse          |
        ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoSavedSettings     |
        ImGuiWindowFlags_NoBackground;

    const float  bezel = style::frame_bezel;
    const ImVec2 pad0  = ImGui::GetStyle().WindowPadding;
    const ImVec2 pad   = {std::max(pad0.x, bezel + px(4.0f)), std::max(pad0.y, bezel + px(4.0f))};
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, bezel);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad);
    ImGui::PushStyleColor(ImGuiCol_Border, style::alpha(style::rule, 0.0f));
    const bool open = ImGui::Begin(name, nullptr, flags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);

    if (open)
        repaint_scrollbar(frame_current_window(column_frame_id()));
    // A child scroller's own background would cover the well's scanlines; let the
    // column show through. Popped in foldout_end, which every caller reaches.
    ImGui::PushStyleColor(ImGuiCol_ChildBg, style::alpha(style::well, 0.0f));

    // Apply a pending verify scroll. GetScrollMaxY() here is derived from the
    // PREVIOUS frame's content size, which is why the request is sticky — the first
    // frame after a view change still reports the old extent (often 0).
    if (open && !g_scroll_window.empty() && g_scroll_window == name)
    {
        ImGui::SetScrollY(g_scroll_fraction * ImGui::GetScrollMaxY());
        g_scroll_claimed = true;
    }

    return open;
}

void foldout_end()
{
    ImGui::PopStyleColor(); // ImGuiCol_ChildBg, pushed in foldout_begin
    ImGui::End();
}

namespace {

/// A tab's on-screen text: the label before any "##" id suffix, in capitals (STYLE.md
/// § 4: labels are Chakra Petch caps). ASCII-only, so a UTF-8 name passes unharmed.
std::string tab_caps(const char* label)
{
    std::string shown(label);
    if (const size_t hash = shown.find("##"); hash != std::string::npos)
        shown.resize(hash);
    for (char& c : shown)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return shown;
}

} // namespace

void nav_button(const char* label, int id, int& view, bool* close)
{
    const bool active = (view == id);
    // The text shows in capitals; "###" keys the press on the caller's whole label.
    const std::string shown = tab_caps(label) + "###" + label;
    // SOUND.md: the press sounds on mouse down, so say now what it will do.
    audio::hint_ui(ImGui::GetID(shown.c_str()), active ? (close ? "ui_ledger_close" : "ui_press") : "ui_tab");

    // STYLE.md § 5, tabs are buttons: idle is the theme's well_alt plate and rule
    // border; active is an amber border and label with no fill; hover lifts the border
    // to bezel_hi, never blue.
    if (active)
    {
        const ImU32 none = style::alpha(style::well_alt, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, none);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, none);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, style::bezel_lo);
        ImGui::PushStyleColor(ImGuiCol_Text, style::amber);
        ImGui::PushStyleColor(ImGuiCol_Border, style::amber);
    }
    ImGui::PushFont(font_label());
    const bool pressed = ImGui::Button(shown.c_str());
    ImGui::PopFont();
    if (active)
        ImGui::PopStyleColor(5);
    else if (ImGui::IsItemHovered())
        ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                            style::bezel_hi, 0.0f, 0, px(1.0f));

    if (pressed)
    {
        // BL-126 toggle rule: re-clicking the active tab closes the hosting ledger (clears
        // its show_* flag); clicking a different tab is an ordinary view change. When no
        // close target is supplied, the active re-click stays a no-op.
        if (active && close)
            *close = false;
        else
        {
            if (view != id) audio::note_ui("ui_tab"); // SOUND.md § 3: a tab switch
            view = id;
        }
    }
}

} // namespace ui
