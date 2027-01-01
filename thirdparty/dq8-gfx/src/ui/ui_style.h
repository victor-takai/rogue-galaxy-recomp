// The menu's look: night-blue windows edged in the pale gold of the game's
// own menus, that gold for what is selected and blue for what is switched on.
#pragma once

#include <imgui.h>

namespace dq8::ui {

namespace palette {
inline constexpr ImU32 kWindow = IM_COL32(18, 26, 42, 236);
inline constexpr ImU32 kWindowSolid = IM_COL32(22, 31, 49, 255);
inline constexpr ImU32 kBorder = IM_COL32(205, 178, 124, 240);
inline constexpr ImU32 kBorderInner = IM_COL32(255, 255, 255, 18);
inline constexpr ImU32 kText = IM_COL32(243, 238, 224, 255);
inline constexpr ImU32 kTextMuted = IM_COL32(166, 180, 204, 255);
inline constexpr ImU32 kGold = IM_COL32(227, 203, 152, 255);
// Text on gold; a section's title; the alternate rows of a list; a switch
// that is on, by itself and on gold; what covers the game behind the menu,
// and the panel beside its list.
inline constexpr ImU32 kInk = IM_COL32(27, 33, 48, 255);
inline constexpr ImU32 kSection = IM_COL32(216, 189, 132, 255);
inline constexpr ImU32 kRow = IM_COL32(255, 255, 255, 9);
inline constexpr ImU32 kSwitchOn = IM_COL32(63, 134, 207, 255);
inline constexpr ImU32 kSwitchOnGold = IM_COL32(47, 115, 184, 255);
inline constexpr ImU32 kBackdrop = IM_COL32(12, 18, 30, 247);
inline constexpr ImU32 kPanel = IM_COL32(27, 37, 57, 255);
inline constexpr ImU32 kSky = IM_COL32(118, 160, 255, 255);
inline constexpr ImU32 kHover = IM_COL32(110, 140, 255, 52);
inline constexpr ImU32 kFill = IM_COL32(255, 255, 255, 16);
inline constexpr ImU32 kFillStrong = IM_COL32(255, 255, 255, 30);
inline constexpr ImU32 kGood = IM_COL32(112, 222, 142, 255);
inline constexpr ImU32 kWarn = IM_COL32(246, 182, 64, 255);
inline constexpr ImU32 kBad = IM_COL32(238, 96, 96, 255);
} // namespace palette

inline ImU32 withAlpha(ImU32 color, float alpha) {
    const auto a = static_cast<ImU32>(((color >> IM_COL32_A_SHIFT) & 0xFFu) * alpha);
    return (color & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
}

// Loads the embedded fonts into the current context's atlas; the first is
// the menu's, and gives the titles', drawn after the game's own letters.
ImFont *loadFonts();
// Rebuilds the style at a scale: the display's own times the player's choice.
void applyStyle(float scale);

// The white double edge of a menu window, drawn over a window's own
// background. Call right after Begin().
void decorateWindow(float alpha = 1.0f);
void drawFrame(ImDrawList *list, ImVec2 min, ImVec2 max, float rounding, float alpha = 1.0f);
// A soft shadow under a floating window, so it reads over a busy picture.
void drawShadow(ImDrawList *list, ImVec2 min, ImVec2 max, float rounding, float alpha = 1.0f);
// The cursor: a white triangle pointing right with its tip at `tip`, nudged
// back and forth the way the game's own cursor bobs.
void drawCursor(ImDrawList *list, ImVec2 tip, float size, float alpha = 1.0f);

// Heights scale with the font: one "unit" is the current font size.
inline float em(float units = 1.0f) { return ImGui::GetFontSize() * units; }

} // namespace dq8::ui
