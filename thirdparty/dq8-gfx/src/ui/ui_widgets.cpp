#include "ui/ui_widgets.h"

#include "ui/ui_style.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdarg>
#include <string>

namespace dq8::ui {
namespace {
ImU32 mix(ImU32 a, ImU32 b, float t) {
    const ImVec4 x = ImGui::ColorConvertU32ToFloat4(a), y = ImGui::ColorConvertU32ToFloat4(b);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(x.x + (y.x - x.x) * t, x.y + (y.y - x.y) * t,
                                                 x.z + (y.z - x.z) * t, x.w + (y.w - x.w) * t));
}

// Eases a per-item value toward its target, for small animations.
float animate(ImGuiID id, float target, float speed = 14.0f) {
    float &value = *ImGui::GetStateStorage()->GetFloatRef(id, target);
    value += (target - value) * std::min(1.0f, ImGui::GetIO().DeltaTime * speed);
    if (std::fabs(target - value) < 0.002f)
        value = target;
    return value;
}

void centeredText(ImDrawList *list, ImVec2 min, ImVec2 max, ImU32 color, const char *text) {
    const ImVec2 size = ImGui::CalcTextSize(text);
    list->AddText(ImVec2(std::floor((min.x + max.x - size.x) * 0.5f), std::floor((min.y + max.y - size.y) * 0.5f)),
                  color, text);
}
} // namespace

bool beginWindow(const char *name, bool *open, ImGuiWindowFlags flags) {
    const bool visible = ImGui::Begin(name, open, flags);
    if (visible)
        decorateWindow();
    return visible;
}

bool toggle(const char *id, bool *value) {
    const float frame = ImGui::GetFrameHeight();
    const float height = std::floor(frame * 0.8f);
    const float width = std::floor(height * 1.9f);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    // InvisibleButton leaves keyboard and gamepad navigation out unless asked.
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(width, frame), ImGuiButtonFlags_EnableNav);
    if (pressed)
        *value = !*value;
    const float t = animate(ImGui::GetItemID(), *value ? 1.0f : 0.0f);
    const bool hovered = ImGui::IsItemHovered();

    // Faded with the style's alpha, as ImGui's own items are under
    // BeginDisabled() (Rogue Galaxy: added).
    ImDrawList *list = ImGui::GetWindowDrawList();
    const ImVec2 min(pos.x, pos.y + (frame - height) * 0.5f);
    const ImVec2 max(min.x + width, min.y + height);
    const ImU32 off = IM_COL32(255, 255, 255, hovered ? 48 : 34);
    list->AddRectFilled(min, max, ImGui::GetColorU32(mix(off, withAlpha(palette::kGold, 0.92f), t)), height * 0.5f);
    list->AddRect(min, max, ImGui::GetColorU32(IM_COL32(255, 255, 255, 70)), height * 0.5f, 1.0f);
    const float radius = height * 0.5f - 3.0f;
    const ImVec2 knob(min.x + height * 0.5f + (width - height) * t, min.y + height * 0.5f);
    list->AddCircleFilled(ImVec2(knob.x, knob.y + 1.0f), radius, ImGui::GetColorU32(IM_COL32(0, 0, 10, 90)));
    list->AddCircleFilled(knob, radius,
                          ImGui::GetColorU32(mix(IM_COL32(205, 210, 230, 255), IM_COL32(255, 255, 255, 255), t)));
    return pressed;
}

bool segmented(const char *id, int *value, const char *const *labels, int count, const bool *enabled) {
    ImGui::PushID(id);
    const float width = ImGui::GetContentRegionAvail().x;
    const float height = ImGui::GetFrameHeight();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float rounding = ImGui::GetStyle().FrameRounding;
    ImDrawList *list = ImGui::GetWindowDrawList();
    // Its colors faded with the style's alpha, under BeginDisabled() too.
    list->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + height), ImGui::GetColorU32(IM_COL32(255, 255, 255, 16)),
                        rounding);

    const float segment = width / static_cast<float>(count);
    bool changed = false;
    for (int index = 0; index < count; ++index) {
        const bool chosen = *value == index;
        const bool usable = !enabled || enabled[index];
        const ImVec2 at(pos.x + segment * index, pos.y);
        ImGui::SetCursorScreenPos(at);
        ImGui::PushID(index);
        ImGui::BeginDisabled(!usable);
        if (ImGui::InvisibleButton("##choice", ImVec2(segment, height), ImGuiButtonFlags_EnableNav) && !chosen) {
            *value = index;
            changed = true;
        }
        const bool hovered = ImGui::IsItemHovered();
        ImGui::EndDisabled();
        ImGui::PopID();

        const ImVec2 min(at.x + 2.0f, at.y + 2.0f), max(at.x + segment - 2.0f, at.y + height - 2.0f);
        if (chosen) {
            list->AddRectFilled(min, max, ImGui::GetColorU32(IM_COL32(244, 203, 82, 50)), rounding - 1.0f);
            list->AddRect(min, max, ImGui::GetColorU32(palette::kGold), rounding - 1.0f, 1.5f);
        } else if (hovered && usable) {
            list->AddRectFilled(min, max, palette::kHover, rounding - 1.0f);
        }
        const ImU32 color = chosen ? palette::kGold : usable ? palette::kText : withAlpha(palette::kTextMuted, 0.6f);
        list->PushClipRect(min, max, true);
        centeredText(list, min, max, ImGui::GetColorU32(color), labels[index]);
        list->PopClipRect();
    }
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy(ImVec2(width, height));
    ImGui::PopID();
    return changed;
}

void sectionHeader(const char *title) {
    std::string upper(title);
    std::transform(upper.begin(), upper.end(), upper.begin(),
                   [](unsigned char letter) { return static_cast<char>(std::toupper(letter)); });
    ImGui::Dummy(ImVec2(0.0f, em(0.3f)));
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.82f);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(palette::kGold));
    ImGui::TextUnformatted(upper.c_str());
    ImGui::PopStyleColor();
    ImGui::PopFont();
    const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    const float y = std::floor((min.y + max.y) * 0.5f) + 0.5f;
    if (max.x + em(0.6f) < right)
        ImGui::GetWindowDrawList()->AddLine(ImVec2(max.x + em(0.6f), y), ImVec2(right, y),
                                            withAlpha(palette::kGold, 0.28f), 1.0f);
}

// The settings table's right edge on the screen: a row's help text runs to
// it, under the row's control. And whether the last row has a help text, and
// where it ended: its left, and the line under it (on the screen: above 0
// once the row has scrolled past the window's top).
static float s_settingsRight = 0.0f;
static bool s_helpShown = false;
static ImVec2 s_helpEnd(0.0f, 0.0f);
static float s_rowTop = 0.0f;
static bool s_rowOpen = false;

// The row just drawn, once its control and notes are in: when the keyboard
// or the pad has its control picked and its help ends under the pane's
// bottom, the pane scrolls until the help shows. The menu's own scrolling
// stops at the control, and the help is under it (Developer tools, the last
// row of its page, hid the six lines that say its buttons).
static void showPickedRow() {
    if (!s_rowOpen)
        return;
    s_rowOpen = false;
    ImGuiContext &g = *GImGui;
    ImGuiWindow *window = g.CurrentWindow;
    if (!s_helpShown || !g.NavCursorVisible || g.NavId == 0 || g.NavWindow != window)
        return;
    const ImRect picked = ImGui::WindowRectRelToAbs(window, window->NavRectRel[g.NavLayer]);
    if (picked.Min.y < s_rowTop || picked.Min.y >= s_helpEnd.y)
        return;
    const float under = s_helpEnd.y + em(0.3f) - window->InnerClipRect.Max.y;
    // Never so far that the control itself leaves by the top.
    if (under > 0.0f && picked.Min.y - under >= window->InnerClipRect.Min.y)
        ImGui::SetScrollY(window->Scroll.y + under);
}

// A text that leaves its column: drawn on the table's background channel,
// whose clip is the whole table's, so the columns keep their own for
// everything else (a label wider than its column is still cut at it).
static void acrossTable(ImU32 colour, const char *text) {
    ImGui::PushTextWrapPos(s_settingsRight - ImGui::GetWindowPos().x + ImGui::GetScrollX());
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(colour));
    ImGui::TablePushBackgroundChannel();
    ImGui::TextUnformatted(text);
    ImGui::TablePopBackgroundChannel();
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
}

bool beginSettings(const char *id) {
    s_settingsRight = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_None))
        return false;
    const float available = ImGui::GetContentRegionAvail().x;
    ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthFixed,
                            std::clamp(available * 0.38f, em(8.0f), em(15.0f)));
    ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
    return true;
}

void settingRow(const char *label, const char *help, const char *chipText) {
    showPickedRow();
    ImGui::TableNextRow(ImGuiTableRowFlags_None, ImGui::GetFrameHeight() + em(0.35f));
    ImGui::TableNextColumn();
    s_rowTop = ImGui::GetCursorScreenPos().y;
    s_rowOpen = true;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    if (chipText) {
        ImGui::SameLine(0.0f, em(0.5f));
        chip(chipText, palette::kWarn);
    }
    if (help) {
        // The label's size, muted: short texts read at a glance (they were
        // long and at 0.84 of it). Under the label and the control, across
        // the table's whole width (in the label's column alone a sentence
        // broke every three words; the user, 2026-12-07).
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase);
        acrossTable(palette::kTextMuted, help);
        ImGui::PopFont();
        s_helpShown = true;
        s_helpEnd = ImVec2(ImGui::GetItemRectMin().x, ImGui::GetCursorScreenPos().y);
        // Room under the help, before the next setting: the help read as
        // close to the label under it as to its own (the user, 2026-12-07).
        ImGui::Dummy(ImVec2(0.0f, em(0.6f)));
    } else {
        s_helpShown = false;
    }
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-FLT_MIN);
}

void settingNote(ImU32 colour, const char *text) {
    if (s_helpShown) {
        ImGui::SetCursorScreenPos(ImVec2(s_helpEnd.x, std::max(s_helpEnd.y, ImGui::GetCursorScreenPos().y)));
        acrossTable(colour, text);
        s_helpEnd.y = ImGui::GetCursorScreenPos().y;
    } else {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(colour));
        ImGui::TextUnformatted(text);
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
    }
    // Room before the next setting, as under a help text.
    ImGui::Dummy(ImVec2(0.0f, em(0.6f)));
}

void endSettings() {
    showPickedRow();
    ImGui::EndTable();
}

bool navItem(const char *label, Icon kind, bool selected) {
    const float height = em(2.3f);
    const float width = ImGui::GetContentRegionAvail().x;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::PushID(label);
    const bool pressed = ImGui::InvisibleButton("##page", ImVec2(width, height), ImGuiButtonFlags_EnableNav);
    ImGui::PopID();
    const bool hovered = ImGui::IsItemHovered();
    const float y = pos.y + height * 0.5f;

    ImDrawList *list = ImGui::GetWindowDrawList();
    const ImVec2 max(pos.x + width, pos.y + height);
    const float rounding = ImGui::GetStyle().FrameRounding;
    if (selected)
        list->AddRectFilled(pos, max, IM_COL32(255, 255, 255, 20), rounding);
    else if (hovered)
        list->AddRectFilled(pos, max, palette::kHover, rounding);
    if (selected)
        drawCursor(list, ImVec2(pos.x + em(1.05f), y), em(0.62f));
    const ImU32 color = selected || hovered ? palette::kText : palette::kTextMuted;
    drawIcon(list, kind, ImVec2(pos.x + em(2.05f), y), em(1.1f), selected ? palette::kGold : color);
    const ImVec2 text = ImGui::CalcTextSize(label);
    list->AddText(ImVec2(pos.x + em(3.0f), std::floor(y - text.y * 0.5f)), color, label);
    return pressed;
}

namespace {
// The cursor beside the item just submitted, in the menu window `list` draws to.
// Menu entries reach half the item spacing left of their text; the cursor
// goes by the text, clear of the window's edge.
void menuCursor(ImDrawList *list, ImVec2 windowMin, ImVec2 windowSize) {
    const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    const float text = min.x + std::floor(ImGui::GetStyle().ItemSpacing.x * 0.5f);
    list->PushClipRect(windowMin, ImVec2(windowMin.x + windowSize.x, windowMin.y + windowSize.y), false);
    drawCursor(list, ImVec2(text - em(0.4f), (min.y + max.y) * 0.5f), em(0.55f));
    list->PopClipRect();
}
} // namespace

bool menuItem(const char *label, const char *shortcut, bool selected, bool enabled) {
    const bool pressed = ImGui::MenuItem(label, shortcut, selected, enabled);
    if (enabled && (ImGui::IsItemHovered() || ImGui::IsItemFocused()))
        menuCursor(ImGui::GetWindowDrawList(), ImGui::GetWindowPos(), ImGui::GetWindowSize());
    return pressed;
}

bool beginSubmenu(const char *label) {
    // Taken first: once the submenu is open, it is the current window.
    ImDrawList *list = ImGui::GetWindowDrawList();
    const ImVec2 windowMin = ImGui::GetWindowPos(), windowSize = ImGui::GetWindowSize();
    const bool open = ImGui::BeginMenu(label);
    if (open || ImGui::IsItemHovered() || ImGui::IsItemFocused())
        menuCursor(list, windowMin, windowSize);
    return open;
}

bool iconButton(const char *label, Icon kind, bool primary) {
    const float iconSize = em(0.95f);
    const ImVec2 padding = ImGui::GetStyle().FramePadding;
    const ImVec2 text = ImGui::CalcTextSize(label);
    const ImVec2 size(padding.x * 2.0f + iconSize + em(0.45f) + text.x, ImGui::GetFrameHeight());
    if (primary) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.96f, 0.80f, 0.32f, 0.88f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 0.86f, 0.42f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1.0f, 0.90f, 0.55f, 1.0f));
    }
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::PushID(label);
    const bool pressed = ImGui::Button("##button", size);
    ImGui::PopID();
    if (primary)
        ImGui::PopStyleColor(3);
    const ImU32 color = primary ? IM_COL32(16, 20, 44, 255) : palette::kText;
    ImDrawList *list = ImGui::GetWindowDrawList();
    drawIcon(list, kind, ImVec2(pos.x + padding.x + iconSize * 0.5f, pos.y + size.y * 0.5f), iconSize, color);
    list->AddText(ImVec2(pos.x + padding.x + iconSize + em(0.45f), std::floor(pos.y + (size.y - text.y) * 0.5f)),
                  color, label);
    return pressed;
}

void keycap(const char *text) {
    // Laid out one frame tall, so it lines up with framed text beside it.
    const float frame = ImGui::GetFrameHeight();
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.8f);
    const ImVec2 textSize = ImGui::CalcTextSize(text);
    const float height = std::floor(frame * 0.78f);
    const float width = std::max(height, textSize.x + em(0.8f));
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(width, frame));
    const ImVec2 min(at.x, std::floor(at.y + (frame - height) * 0.5f));
    const ImVec2 max(min.x + width, min.y + height);
    ImDrawList *list = ImGui::GetWindowDrawList();
    const float rounding = height * 0.24f;
    list->AddRectFilled(ImVec2(min.x, min.y + 2.0f), ImVec2(max.x, max.y + 1.0f), IM_COL32(0, 0, 10, 120), rounding);
    list->AddRectFilled(min, max, IM_COL32(255, 255, 255, 34), rounding);
    list->AddRect(min, max, IM_COL32(255, 255, 255, 84), rounding, 1.0f);
    centeredText(list, min, max, palette::kText, text);
    ImGui::PopFont();
}

void chip(const char *text, ImU32 color) {
    // One frame tall, as keycap is, to line up with framed text beside it.
    const float frame = ImGui::GetFrameHeight();
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.72f);
    const ImVec2 textSize = ImGui::CalcTextSize(text);
    const float height = std::floor(textSize.y + em(0.5f));
    const float width = std::floor(textSize.x + em(1.2f));
    if (ImGui::GetContentRegionAvail().x < width)
        ImGui::NewLine();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(width, frame));
    const ImVec2 min(at.x, std::floor(at.y + (frame - height) * 0.5f));
    const ImVec2 max(min.x + width, min.y + height);
    ImDrawList *list = ImGui::GetWindowDrawList();
    list->AddRectFilled(min, max, ImGui::GetColorU32(withAlpha(color, 0.14f)), height * 0.5f);
    list->AddRect(min, max, ImGui::GetColorU32(withAlpha(color, 0.75f)), height * 0.5f, 1.0f);
    centeredText(list, min, max, ImGui::GetColorU32(color), text);
    ImGui::PopFont();
}

void mutedText(const char *format, ...) {
    va_list args;
    va_start(args, format);
    ImGui::TextDisabledV(format, args);
    va_end(args);
}

} // namespace dq8::ui
