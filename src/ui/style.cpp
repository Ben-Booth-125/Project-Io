#include "style.hpp"

namespace ui {

void apply_chrome_theme(ImGuiStyle& style)
{
    using namespace ui::style;

    // Rounding: none anywhere. The chrome's corners are cut (STYLE.md § 2), never rounded.
    style.WindowRounding    = 0.0f;
    style.ChildRounding     = 0.0f;
    style.FrameRounding     = 0.0f;
    style.PopupRounding     = 0.0f;
    style.ScrollbarRounding = 0.0f;
    style.GrabRounding      = 0.0f;
    style.TabRounding       = 0.0f;
    style.WindowBorderSize  = 1.0f;
    style.FrameBorderSize   = 1.0f;

    const ImU32 frame_hover  = mix(well_alt, ink, hover_lift);      // § 5 Hover
    const ImU32 row_hover    = mix(well, ink, row_hover_lift);      // § 5 Table rows
    const ImU32 row_selected = mix(well, amber, row_select_tint);
    const ImU32 transparent  = alpha(well, 0.0f);

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text]                  = vec(ink);
    c[ImGuiCol_TextDisabled]          = vec(faint);
    c[ImGuiCol_WindowBg]              = vec(well);
    c[ImGuiCol_ChildBg]               = vec(well);
    c[ImGuiCol_PopupBg]               = vec(well);
    c[ImGuiCol_Border]                = vec(rule);
    c[ImGuiCol_BorderShadow]          = vec(transparent);
    c[ImGuiCol_FrameBg]               = vec(well_alt);
    c[ImGuiCol_FrameBgHovered]        = vec(frame_hover);
    c[ImGuiCol_FrameBgActive]         = vec(bezel_lo);
    c[ImGuiCol_TitleBg]               = vec(bezel);
    c[ImGuiCol_TitleBgActive]         = vec(bezel);
    c[ImGuiCol_TitleBgCollapsed]      = vec(bezel);
    c[ImGuiCol_MenuBarBg]             = vec(well_alt);
    c[ImGuiCol_ScrollbarBg]           = vec(well);
    c[ImGuiCol_ScrollbarGrab]         = vec(bezel);
    c[ImGuiCol_ScrollbarGrabHovered]  = vec(bezel_hi);
    c[ImGuiCol_ScrollbarGrabActive]   = vec(bezel_hi);
    c[ImGuiCol_CheckMark]             = vec(amber);
    c[ImGuiCol_SliderGrab]            = vec(amber);
    c[ImGuiCol_SliderGrabActive]      = vec(amber);
    c[ImGuiCol_Button]                = vec(well_alt);
    c[ImGuiCol_ButtonHovered]         = vec(frame_hover);
    c[ImGuiCol_ButtonActive]          = vec(bezel_lo);
    c[ImGuiCol_Header]                = vec(row_selected);
    c[ImGuiCol_HeaderHovered]         = vec(row_hover);
    c[ImGuiCol_HeaderActive]          = vec(bezel_lo);
    c[ImGuiCol_Separator]             = vec(rule);
    c[ImGuiCol_SeparatorHovered]      = vec(bezel_hi);
    c[ImGuiCol_SeparatorActive]       = vec(amber);
    c[ImGuiCol_ResizeGrip]            = vec(alpha(bezel_hi, 0.15f));
    c[ImGuiCol_ResizeGripHovered]     = vec(alpha(bezel_hi, 0.5f));
    c[ImGuiCol_ResizeGripActive]      = vec(alpha(amber, 0.7f));
    // Tabs are buttons (§ 5): the selected tab is the well with an amber overline.
    c[ImGuiCol_Tab]                   = vec(well_alt);
    c[ImGuiCol_TabHovered]            = vec(frame_hover);
    c[ImGuiCol_TabSelected]           = vec(well);
    c[ImGuiCol_TabSelectedOverline]   = vec(amber);
    c[ImGuiCol_TabDimmed]             = vec(well_alt);
    c[ImGuiCol_TabDimmedSelected]     = vec(well);
    c[ImGuiCol_TabDimmedSelectedOverline] = vec(amber);
    c[ImGuiCol_PlotLines]             = vec(cyan);
    c[ImGuiCol_PlotLinesHovered]      = vec(ink);
    c[ImGuiCol_PlotHistogram]         = vec(amber);
    c[ImGuiCol_PlotHistogramHovered]  = vec(ink);
    c[ImGuiCol_TableHeaderBg]         = vec(well_alt);
    c[ImGuiCol_TableBorderStrong]     = vec(rule);
    c[ImGuiCol_TableBorderLight]      = vec(alpha(rule, row_rule_alpha));
    c[ImGuiCol_TableRowBg]            = vec(transparent);
    c[ImGuiCol_TableRowBgAlt]         = vec(alpha(ink, 0.03f));
    c[ImGuiCol_TextLink]              = vec(cyan);
    c[ImGuiCol_TextSelectedBg]        = vec(alpha(amber, 0.30f));
    c[ImGuiCol_DragDropTarget]        = vec(amber);
    c[ImGuiCol_NavCursor]             = vec(amber);
    c[ImGuiCol_NavWindowingHighlight] = vec(alpha(ink, 0.70f));
    c[ImGuiCol_NavWindowingDimBg]     = vec(alpha(ground, 0.60f));
    c[ImGuiCol_ModalWindowDimBg]      = vec(alpha(ground, 0.60f));
}

} // namespace ui
