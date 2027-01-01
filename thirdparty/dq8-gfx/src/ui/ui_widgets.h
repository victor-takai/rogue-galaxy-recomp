// The menu's controls, in the game's style. All work with mouse, keyboard
// and gamepad navigation, since each is built on an ImGui item.
#pragma once

#include "ui/ui_glyphs.h"

#include <imgui.h>

namespace dq8::ui {

// Begin() plus the menu's window edge and shadow.
bool beginWindow(const char *name, bool *open, ImGuiWindowFlags flags);

// An on/off switch.
bool toggle(const char *id, bool *value);
// Its picture alone, for the item just submitted: `onGold` on a selected row.
void drawSwitch(ImVec2 min, ImVec2 size, bool on, bool onGold, float alpha = 1.0f);

void sectionHeader(const char *title);
// A two-column table: what, and beside it what comes next.
bool beginSettings(const char *id);
void settingRow(const char *label);
void endSettings();
// A small rounded label after the item before it, or on the next line when
// it does not fit beside it. Call after SameLine().
void chip(const char *text, ImU32 color);

// A button with an icon before its label.
bool iconButton(const char *label, Icon icon, bool primary = false);

// An arrow head about `middle`, `reach` high each way; `way` -1 points left.
void arrowHead(ImDrawList *list, ImVec2 middle, float reach, float way, ImU32 color);
// A small keycap, inline, for shortcut hints.
void keycap(const char *text);
void mutedText(const char *format, ...) IM_FMTARGS(1);

} // namespace dq8::ui
