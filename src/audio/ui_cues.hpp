#pragma once
// A press the UI code alone can name (docs/ui/SOUND.md § 3): a tab switch inside a ledger, a
// refused command. The UI notes the cue; the cue watcher drains the list once a frame. No SDL,
// no mixer — a UI translation unit includes only this.

#include <string>
#include <vector>

namespace audio
{

inline std::vector<std::string>& ui_cue_notes()
{
    static std::vector<std::string> notes;
    return notes;
}

/// Note a UI cue by name (scripts/sounds.lua). Cheap; harmless when sound is off.
/// Under --verify nothing drains the list, so it is kept short.
inline void note_ui(const char* cue)
{
    auto& notes = ui_cue_notes();
    if (notes.size() >= 32) notes.clear();
    notes.emplace_back(cue);
}

/// SOUND ON MOUSE DOWN (Ben, 2026-11-25: "make sound effects trigger on mouse down rather than
/// mouse up"). ImGui acts on release, so a press that will open a ledger, flip a toggle or move
/// the clock cannot be told from its result at mouse down. The control that knows says so as it
/// draws: it hints the cue its press would make against its ImGui id, and the cue watcher plays
/// that hint, or the plain press, the frame the mouse goes down on it. Hints last one frame.
struct ui_hint { unsigned id; const char* cue; };

inline std::vector<ui_hint>& ui_hints()
{
    static std::vector<ui_hint> hints;
    return hints;
}

/// @param id  The control's ImGui id (ImGui::GetID of its label, or GetItemID after it).
/// @param cue A cue name with static storage (scripts/sounds.lua).
inline void hint_ui(unsigned id, const char* cue)
{
    auto& h = ui_hints();
    if (h.size() >= 256) h.clear(); // nothing drains under --verify
    h.push_back({id, cue});
}

inline const char* hinted_cue(unsigned id)
{
    const auto& h = ui_hints();
    for (auto it = h.rbegin(); it != h.rend(); ++it)
        if (it->id == id) return it->cue;
    return nullptr;
}

} // namespace audio
