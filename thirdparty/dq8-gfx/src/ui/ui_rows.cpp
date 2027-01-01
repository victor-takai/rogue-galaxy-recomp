#include "ui/ui_rows.h"

#include "ui/ui_style.h"
#include "ui/ui_widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace dq8::ui {
namespace {

float rowHeight() { return std::floor(em(2.35f)); }
float rowPadding() { return em(0.85f); }
// Where a row's name begins, from the row's left.
float labelStart(const RowText &text) { return rowPadding() + (text.part ? em(1.4f) : 0.0f); }
float arrowSide() { return std::floor(em(1.5f)); }
float arrowRoom() { return arrowSide() + em(0.5f); }

bool pressed(ImGuiKey key, ImGuiKey pad, bool repeat) {
    return ImGui::IsKeyPressed(key, repeat) || ImGui::IsKeyPressed(pad, repeat);
}

bool mouseIn(ImVec2 min, ImVec2 max) { return ImGui::IsMouseHoveringRect(min, max, false); }

void textAt(ImDrawList *list, float x, float top, float bottom, ImU32 colour, const char *text) {
    list->AddText(ImVec2(std::floor(x), std::floor((top + bottom - ImGui::GetTextLineHeight()) * 0.5f)), colour, text);
}
} // namespace

void RowList::begin(bool act) {
    const ImGuiContext &g = *ImGui::GetCurrentContext();
    m_act = act && g.NavWindow == g.CurrentWindow && g.ActiveId == 0;
    // The mouse hides ImGui's cursor, and hidden it takes no Enter or A: the
    // selected row's always does.
    if (m_act)
        ImGui::SetNavCursorVisible(true);
    m_waitForRelease = m_waitForRelease &&
                       (ImGui::IsKeyDown(ImGuiKey_LeftArrow) || ImGui::IsKeyDown(ImGuiKey_RightArrow) ||
                        ImGui::IsKeyDown(ImGuiKey_GamepadDpadLeft) || ImGui::IsKeyDown(ImGuiKey_GamepadDpadRight));
    if (g.NavWindow == g.CurrentWindow && g.NavId != 0)
        m_selected = g.NavId;
    m_index = m_sectionRow = m_changed = 0;
    m_restoring = std::exchange(m_restore, false);
    m_dragging = false;
    m_next = {};
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 0.0f));
}

void RowList::end() {
    ImGui::PopStyleVar();
    // Past the last row, the first, and back.
    ImGui::NavMoveRequestTryWrapping(ImGui::GetCurrentWindow(), ImGuiNavMoveFlags_LoopY);
    // Nothing is selected for a frame as a page is turned: what was said of
    // the row before stays until then.
    if (m_next.kind != RowInfo::Kind::None)
        m_silent = 0;
    if (m_next.kind != RowInfo::Kind::None || ++m_silent > 2)
        m_info = m_next;
    m_previous = m_selected;
}

void RowList::section(const char *title) {
    ImGui::Dummy(ImVec2(0.0f, m_index == 0 ? em(0.1f) : em(0.75f)));
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.9f);
    ImGui::PushStyleColor(ImGuiCol_Text, palette::kSection);
    ImGui::TextUnformatted(title);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0.0f, em(0.25f)));
    m_sectionRow = 0;
}

void RowList::gap() {
    ImGui::Dummy(ImVec2(0.0f, em(1.0f)));
    m_sectionRow = 0;
}

bool RowList::selectedItem() {
    const ImGuiIO &io = ImGui::GetIO();
    if (ImGui::IsItemHovered() &&
        (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f || io.MouseClicked[0] || io.MouseClicked[1]))
        ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
    return ImGui::GetItemID() == m_selected;
}

void RowList::describe(RowInfo info) { m_next = std::move(info); }

bool RowList::wantsDefault() const {
    return (m_act && (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false) ||
                      (!ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_R, false)))) ||
           ImGui::IsItemClicked(ImGuiMouseButton_Right);
}

RowList::Item RowList::item(const RowText &text, RowInfo::Kind kind, std::string byDefault, bool atDefault) {
    Item item;
    const float width = std::max(ImGui::GetContentRegionAvail().x, 1.0f);
    item.min = ImGui::GetCursorScreenPos();
    item.max = ImVec2(item.min.x + width, item.min.y + rowHeight());
    // The row's fill is the cursor.
    ImGui::PushStyleColor(ImGuiCol_NavCursor, IM_COL32_BLACK_TRANS);
    item.pressed = ImGui::InvisibleButton("##row", ImVec2(width, rowHeight()), ImGuiButtonFlags_EnableNav);
    ImGui::PopStyleColor();
    item.byMouse = item.pressed && ImGui::IsMouseReleased(ImGuiMouseButton_Left);
    item.selected = selectedItem();
    const bool blocked = text.blocked != nullptr;
    const bool restored = m_restoring && !byDefault.empty();
    m_changed += atDefault ? 0 : 1;

    if (item.selected) {
        // The title over the first row, which the cursor alone leaves above
        // the page's top.
        if (m_index == 0 && m_previous != m_selected && m_act)
            ImGui::SetScrollY(0.0f);
        // The page grows by some pixels as it scrolls to rows not drawn
        // before, which left the last one cut: its scroll is seen through.
        if (m_previous != m_selected) {
            const ImGuiIO &io = ImGui::GetIO();
            const bool mouse = io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f || io.MouseDown[0] || io.MouseDown[1];
            m_follow = m_act && !mouse && m_index != 0 ? 4 : 0;
        }
        if (m_follow > 0) {
            --m_follow;
            ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);
        }
        if (m_act) {
            item.turn = m_waitForRelease                                                ? 0
                        : pressed(ImGuiKey_LeftArrow, ImGuiKey_GamepadDpadLeft, true)   ? -1
                        : pressed(ImGuiKey_RightArrow, ImGuiKey_GamepadDpadRight, true) ? 1
                                                                                        : 0;
            // Nothing lies beside a row for the cursor to go to.
            if (item.turn != 0)
                ImGui::NavMoveRequestCancel();
        }
        item.reset = !byDefault.empty() && wantsDefault();
        m_next = {blocked && !*text.blocked ? RowInfo::Kind::None : kind,
                  text.label,
                  text.help ? text.help : "",
                  blocked ? text.blocked : "",
                  std::move(byDefault),
                  text.restart && !blocked,
                  atDefault};
    }
    if (blocked) {
        item.pressed = item.byMouse = item.reset = false;
        item.turn = 0;
    }
    if (restored) {
        item.pressed = item.byMouse = false;
        item.turn = 0;
        item.reset = true;
    }

    ImDrawList *list = ImGui::GetWindowDrawList();
    if (item.selected)
        list->AddRectFilled(item.min, item.max, withAlpha(palette::kGold, blocked ? 0.72f : 1.0f), em(0.42f));
    else if (m_sectionRow % 2 == 1)
        list->AddRectFilled(item.min, item.max, palette::kRow, em(0.42f));
    item.ink = withAlpha(item.selected ? palette::kInk : palette::kText, blocked ? (item.selected ? 0.9f : 0.42f) : 1.0f);
    textAt(list, item.min.x + labelStart(text), item.min.y, item.max.y, item.ink, text.label);
    if (text.restart && !blocked) {
        const float after = item.min.x + labelStart(text) + ImGui::CalcTextSize(text.label).x + em(0.7f);
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.82f);
        textAt(list, after, item.min.y, item.max.y, item.selected ? withAlpha(palette::kInk, 0.75f) : palette::kWarn,
               "next start");
        ImGui::PopFont();
    }
    ++m_index;
    ++m_sectionRow;
    return item;
}

float RowList::drawValue(Item &item, const char *value, float room, bool blocked, bool less, bool more) {
    ImDrawList *list = ImGui::GetWindowDrawList();
    const float width = ImGui::CalcTextSize(value).x;
    const float right = item.max.x - rowPadding();
    room = std::max({room, width, em(1.6f)});
    const float left = right - room - 2.0f * arrowRoom();
    if (!item.selected || blocked) {
        textAt(list, right - width, item.min.y, item.max.y, item.ink, value);
        return left;
    }
    // A button at each side, faint at the end of the values.
    const float side = arrowSide(), y = std::floor((item.min.y + item.max.y - side) * 0.5f);
    const auto arrow = [&](float x, float way, bool usable) {
        const ImVec2 min(std::floor(x), y), max(min.x + side, y + side);
        if (usable)
            list->AddRectFilled(min, max, withAlpha(palette::kInk, mouseIn(min, max) ? 0.3f : 0.14f), em(0.35f));
        arrowHead(list, ImVec2((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f), side * 0.19f, way,
                  withAlpha(palette::kInk, usable ? 1.0f : 0.28f));
    };
    arrow(left, -1.0f, less);
    arrow(right - side, 1.0f, more);
    textAt(list, left + arrowRoom() + (room - width) * 0.5f, item.min.y, item.max.y, item.ink, value);
    if (item.byMouse) {
        // Pressed and let go on the same arrow: a bar dragged past its end
        // comes out over the left one.
        const ImVec2 from = ImGui::GetIO().MouseClickedPos[0];
        const auto clicked = [&](ImVec2 min, ImVec2 max) { return mouseIn(min, max) && ImRect(min, max).Contains(from); };
        if (clicked(ImVec2(left - em(0.35f), item.min.y), ImVec2(left + arrowRoom(), item.max.y)))
            item.turn = -1;
        else if (clicked(ImVec2(right - arrowRoom(), item.min.y), item.max))
            item.turn = 1;
        if (item.turn != 0)
            item.pressed = false;
    }
    return left;
}

bool RowList::toggle(const RowText &text, bool *value, int byDefault) {
    ImGui::PushID(text.id ? text.id : text.label);
    Item row = item(text, RowInfo::Kind::Switch, byDefault < 0 ? "" : byDefault ? "On" : "Off",
                    byDefault < 0 || *value == (byDefault != 0));
    const bool before = *value;
    if (row.pressed)
        *value = !*value;
    else if (row.turn != 0)
        *value = row.turn > 0;
    else if (row.reset)
        *value = byDefault != 0;
    const float height = std::floor(em(1.4f)), width = std::floor(em(2.7f));
    const float top = std::floor((row.min.y + row.max.y - height) * 0.5f);
    drawSwitch(ImVec2(row.max.x - rowPadding() - width, top), ImVec2(width, height), *value, row.selected,
               text.blocked ? 0.45f : 1.0f);
    ImGui::PopID();
    return *value != before;
}

bool RowList::choice(const RowText &text, int *index, const char *const *labels, int count, int byDefault,
                     const bool *enabled, const char *shown) {
    ImGui::PushID(text.id ? text.id : text.label);
    const auto usable = [&](int which) { return which >= 0 && which < count && (!enabled || enabled[which]); };
    Item row = item(text, RowInfo::Kind::Choice, usable(byDefault) ? labels[byDefault] : "",
                    !usable(byDefault) || *index == byDefault);
    const int before = *index;
    float room = 0.0f;
    for (int which = 0; which < count; ++which)
        room = std::max(room, ImGui::CalcTextSize(labels[which]).x);
    const char *value = shown ? shown : *index >= 0 && *index < count ? labels[*index] : "";
    // A long list of names would push the arrows across the row.
    bool less = false, more = false;
    for (int which = 0; which < count; ++which) {
        less |= which < *index && usable(which);
        more |= which > *index && usable(which);
    }
    drawValue(row, value, shown ? 0.0f : std::min(room, em(9.0f)), text.blocked != nullptr, less, more);

    if (row.turn != 0) {
        for (int next = *index + row.turn; next >= 0 && next < count; next += row.turn) {
            if (usable(next)) {
                *index = next;
                break;
            }
        }
    } else if (row.reset) {
        *index = byDefault;
    } else if (row.pressed) {
        // With no value of the two shown (a controller unplugged), the list.
        if (count == 2 && *index >= 0 && *index < count) {
            if (usable(1 - *index))
                *index = 1 - *index;
        } else {
            ImGui::OpenPopup("##values");
        }
    }

    // Every value, under the row (over it near the window's bottom).
    const float line = ImGui::GetTextLineHeight() + em(0.6f);
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    const bool above = row.max.y + line * static_cast<float>(count) + em(1.2f) > viewport->Pos.y + viewport->Size.y;
    if (ImGui::IsPopupOpen("##values")) {
        ImGui::SetNextWindowPos(ImVec2(row.max.x, above ? row.min.y : row.max.y), ImGuiCond_Always,
                                ImVec2(1.0f, above ? 1.0f : 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em(0.7f), em(0.6f)));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(em(0.6f), em(0.6f)));
        const ImU32 chosen = withAlpha(palette::kGold, 0.38f);
        ImGui::PushStyleColor(ImGuiCol_Header, withAlpha(palette::kGold, 0.16f));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, chosen);
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, chosen);
        if (ImGui::BeginPopup("##values")) {
            for (int which = 0; which < count; ++which) {
                ImGui::PushID(which);
                ImGui::BeginDisabled(!usable(which));
                if (ImGui::Selectable(labels[which], which == *index, ImGuiSelectableFlags_None,
                                      ImVec2(std::max(room, em(9.0f)), 0.0f)))
                    *index = which;
                if (which == *index && ImGui::IsWindowAppearing())
                    ImGui::SetItemDefaultFocus();
                ImGui::EndDisabled();
                ImGui::PopID();
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar(2);
    }
    ImGui::PopID();
    return *index != before;
}

bool RowList::number(const RowText &text, int *value, const Range &range) {
    ImGui::PushID(text.id ? text.id : text.label);
    const auto words = [&](int number) { return range.text ? range.text(number) : std::to_string(number); };
    Item row = item(text, RowInfo::Kind::Number, words(range.byDefault), *value == range.byDefault);
    const ImGuiID id = ImGui::GetItemID();
    const int before = *value;
    // At least one width for all, so the bars of a page line up.
    const float room = std::max({em(3.0f), ImGui::CalcTextSize(words(range.minimum).c_str()).x,
                                 ImGui::CalcTextSize(words(range.maximum).c_str()).x});
    const float left = drawValue(row, words(*value).c_str(), room, text.blocked != nullptr, *value > range.minimum,
                                 *value < range.maximum);

    // A bar beside the value, which the mouse drags.
    const float length = em(9.0f);
    const ImVec2 barMin(left - em(0.9f) - length, row.min.y), barMax(left - em(0.9f), row.max.y);
    const float span = static_cast<float>(std::max(range.maximum - range.minimum, 1));
    if (barMin.x > row.min.x + labelStart(text) + ImGui::CalcTextSize(text.label).x + em(1.0f)) {
        const ImVec2 click = ImGui::GetIO().MouseClickedPos[0];
        const float reach = em(0.5f);
        if (!text.blocked && ImGui::GetActiveID() == id && ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
            click.x >= barMin.x - reach && click.x <= barMax.x + reach) {
            m_dragging = true;
            const float at = std::clamp((ImGui::GetIO().MousePos.x - barMin.x) / length, 0.0f, 1.0f);
            const int steps = static_cast<int>(std::lround(at * span / static_cast<float>(range.step)));
            *value = std::min(range.minimum + steps * range.step, range.maximum);
        }
        ImDrawList *list = ImGui::GetWindowDrawList();
        const float y = std::floor((row.min.y + row.max.y) * 0.5f), half = std::max(1.0f, std::floor(em(0.12f)));
        const float knob = barMin.x + length * std::clamp((*value - range.minimum) / span, 0.0f, 1.0f);
        const float fade = text.blocked ? 0.42f : 1.0f;
        list->AddRectFilled(ImVec2(barMin.x, y - half), ImVec2(barMax.x, y + half),
                            withAlpha(row.selected ? palette::kInk : palette::kText, 0.22f * fade), half);
        const ImU32 filled = withAlpha(row.selected ? palette::kSwitchOnGold : palette::kSwitchOn, fade);
        list->AddRectFilled(ImVec2(barMin.x, y - half), ImVec2(knob, y + half), filled, half);
        list->AddCircleFilled(ImVec2(knob, y), em(0.36f), filled);
    }
    if (row.turn != 0)
        *value = std::clamp(*value + row.turn * range.step, range.minimum, range.maximum);
    else if (row.reset)
        *value = range.byDefault;
    ImGui::PopID();
    return *value != before;
}

bool RowList::action(const RowText &text, const char *value) {
    ImGui::PushID(text.id ? text.id : text.label);
    const Item row = item(text, RowInfo::Kind::Action, "", true);
    const ImU32 ink = row.selected ? row.ink : withAlpha(palette::kTextMuted, text.blocked ? 0.42f : 1.0f);
    textAt(ImGui::GetWindowDrawList(), row.max.x - rowPadding() - ImGui::CalcTextSize(value).x, row.min.y, row.max.y,
           ink, value);
    ImGui::PopID();
    return row.pressed;
}

} // namespace dq8::ui
