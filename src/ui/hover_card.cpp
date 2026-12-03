#include "hover_card.hpp"
#include "ui_scale.hpp" // BL-1495: px, px_const

#include <imgui_internal.h>

#include "chrome_frame.hpp"
#include "icons.hpp"
#include "world/resource_names.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>
#include <string>

namespace ui {

void draw_hover_card(ImVec2 anchor,
                     const std::function<void()>& content,
                     ImVec2* out_min,
                     ImVec2* out_max,
                     float width_px)
{
    const float kWidth     = ui::px(width_px > 0.0f ? width_px : kHoverCardWidthPx);
    const float kPad       = ui::px(6.0f); // the card form's content inset (STYLE.md § 2.6)
    const float kYOffset   = ui::px(18.0f); // above the anchor point

    // Pinned to the anchor the card was summoned at, NOT the live cursor
    // (BL-228): a card that slides with the pointer cannot be read to the end of
    // a line, and offers nowhere to move the pointer TO in order to dismiss it.
    // Kept on screen: a card near the right edge shifts left rather than spilling off.
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float right = vp->WorkPos.x + vp->WorkSize.x;
    const ImVec2 pos = { std::min(anchor.x + ui::px(4.0f), right - kWidth), anchor.y - kYOffset };

    ImGui::SetNextWindowPos(pos, ImGuiCond_Always, {0.0f, 1.0f});
    ImGui::SetNextWindowSize({ kWidth, 0.0f }); // 0 height = auto

    // The card form of the chrome frame (BL-1782; STYLE.md § 2.6): ImGui draws no
    // background or border; draw_card_frame paints the chamfered well, scanlines and
    // amber hairline over the window's own rect, so what is drawn IS the reported rect.
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar
                           | ImGuiWindowFlags_NoResize
                           | ImGuiWindowFlags_NoScrollbar
                           | ImGuiWindowFlags_NoInputs
                           | ImGuiWindowFlags_NoMove
                           | ImGuiWindowFlags_NoSavedSettings
                           | ImGuiWindowFlags_NoFocusOnAppearing
                           | ImGuiWindowFlags_NoNav
                           | ImGuiWindowFlags_NoBackground
                           | ImGuiWindowFlags_AlwaysAutoResize
                           | ImGuiWindowFlags_Tooltip; // keeps it above other windows

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    { kPad, kPad });

    if (ImGui::Begin("##hover_card", nullptr, flags))
    {
        // Into the window's own draw list before any widget, so the frame sits under the
        // content; clipped to the whole window rect, which the inner clip rect would cut.
        ImGuiWindow* win = ImGui::GetCurrentWindow();
        ImDrawList*  dl  = ImGui::GetWindowDrawList();
        const ImRect r   = win->Rect();
        dl->PushClipRect(r.Min, r.Max, false);
        ui::draw_card_frame(dl, r);
        dl->PopClipRect();
        content();
    }

    // Report the rect the card actually occupied so the caller can hit-test the
    // pointer against it next frame and dismiss on exit. Read while the window is
    // still current — the auto-resized height is only known here, after the
    // content has been laid out. The frame above is drawn over this same rect.
    const ImVec2 wmin = ImGui::GetWindowPos();
    const ImVec2 wsz  = ImGui::GetWindowSize();
    if (out_min) *out_min = wmin;
    if (out_max) *out_max = { wmin.x + wsz.x, wmin.y + wsz.y };

    ImGui::End();

    ImGui::PopStyleVar(3);
}

// ---------------------------------------------------------------------------
// The freezable tooltip (TOOLTIP.md § The freezable tooltip)
// ---------------------------------------------------------------------------

namespace {

/// The one freezable tooltip showing: whose it is, how long its item has been hovered,
/// and, once frozen, where it stands and the rect it took last frame.
struct freeze_state
{
    ImGuiID owner      = 0;
    float   dwell      = 0.0f;
    bool    frozen     = false;
    ImVec2  pos        = {0.0f, 0.0f};
    int     seen_frame = -1; ///< Last frame its owner called: a row that stopped drawing drops it.
};

freeze_state g_freeze;

/// The freeze's progress wheel at the tooltip's top-right corner: a faint ring the dwell
/// fills clockwise from twelve o'clock, @p frac of the way; full once frozen. Drawn over the
/// current window, so call it inside the tooltip, after its content.
void draw_freeze_wheel(float frac)
{
    ImDrawList*  dl  = ImGui::GetWindowDrawList();
    const ImVec2 wp  = ImGui::GetWindowPos();
    const ImVec2 ws  = ImGui::GetWindowSize();
    const float  r   = ImGui::GetFontSize() * 0.32f;
    const float  pad = ImGui::GetStyle().WindowPadding.x * 0.5f;
    const ImVec2 c   = {wp.x + ws.x - pad - r, wp.y + pad + r};
    const float  th  = std::max(1.5f, r * 0.3f);
    dl->AddCircle(c, r, ImGui::GetColorU32(ImGuiCol_TextDisabled, 0.45f), 24, th);
    frac = std::clamp(frac, 0.0f, 1.0f);
    if (frac <= 0.0f)
        return;
    constexpr float kTop = -1.5707963f; // twelve o'clock
    dl->PathArcTo(c, r, kTop, kTop + frac * 6.2831853f, 24);
    dl->PathStroke(ImGui::GetColorU32(ImGuiCol_Text), ImDrawFlags_None, th);
}

} // namespace

bool freezable_tooltip(const char* id, float dt, const std::function<void()>& content)
{
    const ImGuiID me      = ImGui::GetID(id);
    const bool    hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    const int     frame   = ImGui::GetFrameCount();
    if (g_freeze.owner != 0 && g_freeze.seen_frame < frame - 1)
        g_freeze = {}; // its item is no longer drawn (the ledger closed, the row went)

    if (g_freeze.frozen)
    {
        if (g_freeze.owner != me)
            return false;
        g_freeze.seen_frame = frame;
        // A plain window, so its items take the pointer and carry their own tooltips; held
        // at the front, where the tooltip stood when it froze.
        ImGui::SetNextWindowPos(g_freeze.pos, ImGuiCond_Always);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyleColorVec4(ImGuiCol_PopupBg));
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
                                     | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar
                                     | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing
                                     | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_AlwaysAutoResize;
        ImVec2 wmin{}, wmax{};
        if (ImGui::Begin("##freezable_tooltip", nullptr, flags))
        {
            ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
            content();
            draw_freeze_wheel(1.0f);
        }
        wmin = ImGui::GetWindowPos();
        const ImVec2 wsz = ImGui::GetWindowSize();
        wmax = {wmin.x + wsz.x, wmin.y + wsz.y};
        ImGui::End();
        ImGui::PopStyleColor();
        const ImVec2 mp  = ImGui::GetMousePos();
        const float  pad = kHoverCardExitPadPx;
        const bool inside = mp.x >= wmin.x - pad && mp.x <= wmax.x + pad
                         && mp.y >= wmin.y - pad && mp.y <= wmax.y + pad;
        if (!inside && !hovered)
            g_freeze = {};
        return g_freeze.frozen;
    }

    if (!hovered)
    {
        if (g_freeze.owner == me)
            g_freeze = {};
        return false;
    }
    if (g_freeze.owner != me)
    {
        g_freeze       = {};
        g_freeze.owner = me;
    }
    g_freeze.seen_frame = frame;
    g_freeze.dwell += dt;
    ImGui::BeginTooltip();
    content();
    draw_freeze_wheel(g_freeze.dwell / kFreezableTooltipFreezeSec);
    const ImVec2 at = ImGui::GetWindowPos();
    ImGui::EndTooltip();
    if (g_freeze.dwell >= kFreezableTooltipFreezeSec - kHoverThresholdEpsilon)
    {
        g_freeze.frozen = true;
        g_freeze.pos    = at;
    }
    return g_freeze.frozen;
}

bool freezable_tooltip_frozen(unsigned* owner)
{
    if (owner != nullptr)
        *owner = g_freeze.frozen ? g_freeze.owner : 0u;
    return g_freeze.frozen;
}

// ---------------------------------------------------------------------------
// ImGui's own tooltips in the card form (STYLE.md § 2.6)
// ---------------------------------------------------------------------------

void frame_imgui_tooltips()
{
    ImDrawData* dd = ImGui::GetDrawData();
    if (dd == nullptr || !dd->Valid)
        return;
    ImGuiContext& g = *GImGui;

    // One list per framed tooltip, kept between frames so the buffers are reused.
    static std::vector<std::unique_ptr<ImDrawList>> pool;
    std::size_t used = 0;

    const ImU32 bg_col     = ImGui::GetColorU32(ImGuiCol_PopupBg);
    const ImU32 border_rgb = ImGui::GetColorU32(ImGuiCol_Border) & ~IM_COL32_A_MASK;
    const ImGuiViewport* vp = ImGui::GetMainViewport();

    for (ImGuiWindow* w : g.Windows)
    {
        if (!w->Active || w->Hidden || (w->Flags & ImGuiWindowFlags_ChildWindow)
            || (w->Flags & ImGuiWindowFlags_NoBackground)) // the shared card frames itself
            continue;
        const bool tip = (w->Flags & ImGuiWindowFlags_Tooltip) != 0
                      || std::strcmp(w->Name, "##freezable_tooltip") == 0;
        if (!tip)
            continue;
        ImDrawList* wl = w->DrawList;
        ImDrawList** at = dd->CmdLists.find(wl);
        if (at == dd->CmdLists.end())
            continue;

        // ImGui drew the window's background first (a square, rounding 0: four vertices),
        // then its border. Clear both; if the first four are not the background, the layout
        // is not the one this knows, and the tooltip is left exactly as ImGui drew it.
        ImDrawVert* v = wl->VtxBuffer.Data;
        const int   n = wl->VtxBuffer.Size;
        if (n < 4 || v[0].col != bg_col || v[1].col != bg_col || v[2].col != bg_col || v[3].col != bg_col)
            continue;
        for (int i = 0; i < 4; ++i)
            v[i].col = 0;
        for (int i = 4; i < n && (v[i].col & ~IM_COL32_A_MASK) == border_rgb; ++i)
            v[i].col = 0;

        if (used == pool.size())
            pool.push_back(std::make_unique<ImDrawList>(ImGui::GetDrawListSharedData()));
        ImDrawList* fl = pool[used++].get();
        fl->_ResetForNewFrame();
        fl->Flags = wl->Flags;
        fl->PushTextureID(g.IO.Fonts->TexID);
        fl->PushClipRect(vp->Pos, {vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y}, false);
        draw_card_frame(fl, w->Rect());
        fl->PopClipRect();
        fl->PopTextureID();
        fl->_PopUnusedDrawCmd();

        dd->CmdLists.insert(at, fl); // beneath the tooltip's own list
        dd->CmdListsCount  = dd->CmdLists.Size;
        dd->TotalVtxCount += fl->VtxBuffer.Size;
        dd->TotalIdxCount += fl->IdxBuffer.Size;
    }
}

// ---------------------------------------------------------------------------
// Symbols inline (TOOLTIP.md § The symbols, BL-1703).
// ---------------------------------------------------------------------------

namespace {

/// Draw one `{token}` as its glyph in a text-height cell; false when the token is not
/// one of the symbols, so the caller prints it as written.
bool draw_glyph_token(const std::string& tok)
{
    const float h = ImGui::GetTextLineHeight();
    const ImU32 col = ImGui::GetColorU32(ImGuiCol_Text);

    resource_type good = resource_type::iron_ore;
    int kind = -1;
    if      (tok == "cr")  kind = 0;
    else if (tok == "t")   kind = 1;
    else if (tok == "lab") kind = 2;
    else if (tok == "lp")  kind = 3;
    else if (tok.rfind("good:", 0) == 0)
    {
        bool ok = false;
        good = resource_names::resource_from_name(tok.substr(5), ok);
        if (!ok) return false;
        kind = 4;
    }
    if (kind < 0) return false;

    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(h, h));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c{ p.x + h * 0.5f, p.y + h * 0.5f };
    const float r = h * 0.42f;
    switch (kind)
    {
        case 0: icons::coin(dl, c, r, col); break;
        case 1: icons::clock(dl, c, r, col); break;
        case 2: icons::population(dl, c, r, col); break;
        case 3: icons::throughput(dl, c, r, col); break;
        default: icons::item(dl, c, r, good); break;
    }
    return true;
}

/// Place the next item of a line: on the same line, flush, unless it is the line's first.
/// Spacing comes from the string's own spaces, so "{cr} 120" reads glyph, space, number.
void next_on_line(bool& first)
{
    if (!first) ImGui::SameLine(0.0f, 0.0f);
    first = false;
}

} // namespace

void glyph_text(const char* text)
{
    if (!text) return;
    const char* line = text;
    for (;;)
    {
        const char* eol = std::strchr(line, '\n');
        const char* end = eol ? eol : line + std::strlen(line);
        bool first = true;
        const char* run = line; // start of the pending plain-text run
        const char* q = line;
        while (q < end)
        {
            const char* close = (*q == '{')
                ? static_cast<const char*>(std::memchr(q, '}', static_cast<size_t>(end - q)))
                : nullptr;
            if (!close) { ++q; continue; }
            const std::string tok(q + 1, close);
            if (run < q) { next_on_line(first); ImGui::TextUnformatted(run, q); }
            next_on_line(first);
            if (!draw_glyph_token(tok))
                ImGui::TextUnformatted(q, close + 1); // unknown token: as written
            q = run = close + 1;
        }
        if (run < end || first) { next_on_line(first); ImGui::TextUnformatted(run, end); }
        if (!eol) break;
        line = eol + 1;
    }
}

namespace {
void glyph_tooltip_v(const char* fmt, va_list args)
{
    char buf[1024];
    std::vsnprintf(buf, sizeof buf, fmt, args);
    if (ImGui::BeginTooltip())
    {
        glyph_text(buf);
        ImGui::EndTooltip();
    }
}
} // namespace

void glyph_tooltip(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    glyph_tooltip_v(fmt, args);
    va_end(args);
}

void glyph_item_tooltip(const char* fmt, ...)
{
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) return;
    va_list args;
    va_start(args, fmt);
    glyph_tooltip_v(fmt, args);
    va_end(args);
}

} // namespace ui
