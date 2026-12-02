#pragma once

#include "fonts.hpp" // font_title / font_section / font_label / font_figure
#include "style.hpp" // style::mute, style::vec

#include <imgui.h>
#include <imgui_internal.h> // TableGetHeaderRowHeight

#include <cctype>
#include <string>

/// **The chrome type helpers (BL-1781; docs/ui/STYLE.md § 4, § 5).**
///
/// The ledgers and Selection cards set their titles, section titles, table headers and
/// figure cells through these, so the faces and the capitals are applied the same way
/// everywhere. ImGui has no letter-spacing, so tracking is not drawn.
namespace ui::chrome {

/// @p s in capitals (ASCII only; UTF-8 bytes above 127 pass through unchanged).
inline std::string caps(const char* s)
{
    std::string out(s ? s : "");
    for (char& c : out)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

/// A ledger or card title: the panel-title face, capitals, in @p colour.
inline void title(const char* text, ImU32 colour)
{
    ImGui::PushFont(font_title());
    ImGui::TextColored(style::vec(colour), "%s", caps(text).c_str());
    ImGui::PopFont();
}

/// Where a card title sat, so text following it on the same line can share its baseline
/// (the Selection header's idiom, selection_panel.cpp).
struct title_line
{
    float y  = 0.0f; ///< Cursor Y the title drew at.
    float px = 0.0f; ///< The title face's size.
    float at(float size) const { return y + (px - size) * 0.8f; }
};

/// A Selection card's title: the panel-title face, capitals, in @p colour.
inline title_line card_title(const char* text, ImU32 colour)
{
    title_line t;
    t.y = ImGui::GetCursorPosY();
    ImGui::PushFont(font_title());
    t.px = ImGui::GetFontSize();
    ImGui::TextColored(style::vec(colour), "%s", caps(text).c_str());
    ImGui::PopFont();
    return t;
}

/// SameLine after a card title, on its baseline, for text in the current font.
inline void same_line(const title_line& t)
{
    ImGui::SameLine();
    ImGui::SetCursorPosY(t.at(ImGui::GetFontSize()));
}

/// The muted trailing kind after a card title: the label face, capitals, `mute`.
inline void card_kind(const title_line& t, const char* kind)
{
    ImGui::SameLine();
    ImGui::PushFont(font_label());
    ImGui::SetCursorPosY(t.at(ImGui::GetFontSize()));
    ImGui::TextColored(style::vec(style::mute), "%s", caps(kind).c_str());
    ImGui::PopFont();
}

/// A section heading in place of SeparatorText: the section face, capitals.
inline void section(const char* text)
{
    ImGui::PushFont(font_section());
    ImGui::SeparatorText(caps(text).c_str());
    ImGui::PopFont();
}

/// A field label: the label face, capitals, `mute`.
inline void label(const char* text)
{
    ImGui::PushFont(font_label());
    ImGui::TextColored(style::vec(style::mute), "%s", caps(text).c_str());
    ImGui::PopFont();
}

/// TableHeadersRow in the label face, capitals, `mute` (STYLE.md § 5 table rows).
inline void headers_row()
{
    ImGui::PushFont(font_label());
    ImGui::PushStyleColor(ImGuiCol_Text, style::vec(style::mute));
    ImGui::TableNextRow(ImGuiTableRowFlags_Headers, ImGui::TableGetHeaderRowHeight());
    const int n = ImGui::TableGetColumnCount();
    for (int c = 0; c < n; ++c)
    {
        if (!ImGui::TableSetColumnIndex(c))
            continue;
        const bool no_label = (ImGui::TableGetColumnFlags(c) & ImGuiTableColumnFlags_NoHeaderLabel) != 0;
        const std::string name = no_label ? std::string() : caps(ImGui::TableGetColumnName(c));
        ImGui::PushID(c);
        ImGui::TableHeader(name.c_str());
        ImGui::PopID();
    }
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

/// Scoped figure face for a numeric table cell.
struct figure_font
{
    figure_font()  { ImGui::PushFont(font_figure()); }
    ~figure_font() { ImGui::PopFont(); }
    figure_font(const figure_font&) = delete;
    figure_font& operator=(const figure_font&) = delete;
};

} // namespace ui::chrome
