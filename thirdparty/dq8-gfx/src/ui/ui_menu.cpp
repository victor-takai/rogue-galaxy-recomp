// The menu itself (Rogue Galaxy: added): over the whole window, the pages'
// tabs along the top, the open page's rows on the left, what the selected row
// does on the right, and the buttons along the bottom. In a narrow window the right side goes under the rows.
#include "ui/ui_overlay.h"

#include "ui/ui_style.h"
#include "ui/ui_widgets.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace dq8::ui {
namespace {
constexpr const char *kPageNames[] = {"Display",          "Graphics",        "Camera",
                                      "HUD & menus",      "Gameplay",        "Battles & rewards",
                                      "Controls",         "Sound & language", "System"};
static_assert(std::size(kPageNames) == static_cast<size_t>(SettingsPage::Count));

// The panel is beside the rows from this width of the menu on, in em.
constexpr float kWideMenu = 50.0f;
} // namespace

const char *Overlay::pageName() const { return kPageNames[static_cast<size_t>(m_page)]; }

void Overlay::turnPage(int by) {
    const int count = static_cast<int>(SettingsPage::Count);
    m_page = static_cast<SettingsPage>((static_cast<int>(m_page) + by + count) % count);
    m_focusPage = true;
}

void Overlay::drawMenu() {
    ImGuiContext &g = *ImGui::GetCurrentContext();
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->Pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(viewport->Size, ImGuiCond_Always);
    const bool roomy = viewport->Size.x >= em(56.0f);
    const float wideGap = roomy ? em(0.35f) : 0.0f;
    const ImVec2 margin(roomy ? em(2.8f) : em(1.0f), roomy ? em(1.6f) : em(0.7f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, margin);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, palette::kBackdrop);
    const bool visible = ImGui::Begin("##menu", nullptr,
                                      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                          ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse |
                                          ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavInputs);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
    if (!visible) {
        ImGui::End();
        return;
    }

    // Whether the rows have the keys: nothing open over them.
    const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    const bool over = popup || m_aboutOpen || m_shortcutsOpen || m_quitAsk || m_restoreAsk || m_capture.active;
    // L1 and R1 turn the pages, as in the game's own menus, Q and E on the
    // keyboard; not while a value is held.
    if (!over && !m_gamepadNavHeld && !ImGui::IsAnyItemActive()) {
        const bool typing = ImGui::GetIO().WantTextInput;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) || (!typing && ImGui::IsKeyPressed(ImGuiKey_Q, false)))
            turnPage(-1);
        else if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) || (!typing && ImGui::IsKeyPressed(ImGuiKey_E, false)))
            turnPage(1);
    }
    drawTabs();
    ImGui::Dummy(ImVec2(0.0f, wideGap));

    const ImVec2 area = ImGui::GetContentRegionAvail();
    const float hints = std::floor(em(2.3f));
    const bool wide = area.x >= em(kWideMenu);
    const float gap = em(2.0f);
    const float side = wide ? std::floor(std::min(em(21.9f), area.x * 0.36f)) : area.x;
    // Under the rows: what the selected one says, as high as it needs while
    // two rows still fit.
    const float under =
        wide ? 0.0f : std::clamp(m_sideHeight, em(5.6f), std::max(em(5.6f), area.y - hints - em(6.4f)));
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float height = std::max(area.y - hints - em(0.6f) - (wide ? 0.0f : under + em(0.6f)), em(4.0f));

    // One window a page, so each keeps its own scroll and cursor.
    ImGui::PushID(static_cast<int>(m_page));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::BeginChild("##page", ImVec2(wide ? area.x - side - gap : area.x, height), ImGuiChildFlags_None);
    ImGui::PopStyleVar();
    m_pagePane = ImGui::GetCurrentWindow();
    // The cursor is always in the page: put back there after a click beside
    // it, or when a window over the menu closes.
    ImGuiWindow *files = ImGui::FindWindowByName("##files");
    const bool inFiles = files && g.NavWindow && g.NavWindow->RootWindow == files;
    if (m_focusPage || (!over && !inFiles && g.NavWindow != m_pagePane)) {
        ImGui::FocusWindow(m_pagePane);
        ImGui::NavInitWindow(m_pagePane, false);
        ImGui::SetNavCursorVisible(true);
        m_focusPage = false;
    }
    m_rows.begin(!over && !m_gamepadNavHeld);
    drawPage();
    m_rows.end();
    ImGui::Dummy(ImVec2(0.0f, em(0.3f)));
    ImGui::EndChild();
    ImGui::PopID();

    ImGui::SetCursorScreenPos(wide ? ImVec2(at.x + area.x - side, at.y + em(0.4f))
                                   : ImVec2(at.x, at.y + height + em(0.6f)));
    drawSide(wide, side, wide ? area.y - hints - em(1.0f) : under);

    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + area.y - hints));
    drawHints(hints);

    ImGui::End();
}

void Overlay::drawTabs() {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float height = std::floor(em(2.5f)), chip = std::floor(em(1.45f));
    ImDrawList *list = ImGui::GetWindowDrawList();
    const int count = static_cast<int>(SettingsPage::Count);
    // The button that turns the pages, at each end.
    const auto key = [&](float x, SDL_GamepadButton button, const char *letter) {
        const float top = std::floor(at.y + (height - chip) * 0.5f);
        if (padInUse()) {
            drawBindingChip(list, gfx::PadBinding::button(button), displayedControllerType(), ImVec2(x, top), chip);
        } else {
            ImGui::SetCursorScreenPos(ImVec2(x, std::floor(at.y + (height - ImGui::GetFrameHeight()) * 0.5f)));
            keycap(letter);
        }
    };
    const float ends = em(2.5f);
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.94f);
    // As wide as the tabs need, tighter when they are too many for the
    // window; past that, the strip slides to keep the open one in sight.
    const float room = width - 2.0f * ends;
    float text = 0.0f;
    for (const char *name : kPageNames)
        text += ImGui::CalcTextSize(name).x;
    const float padding = std::clamp((room - text) / (2.0f * static_cast<float>(count)), em(0.5f), em(0.95f));
    const float total = text + 2.0f * padding * static_cast<float>(count);
    float openAt = 0.0f, openWidth = 0.0f;
    for (int page = 0; page <= static_cast<int>(m_page); ++page) {
        openAt += openWidth;
        openWidth = ImGui::CalcTextSize(kPageNames[page]).x + 2.0f * padding;
    }
    const float slide =
        total > room ? std::clamp(openAt + openWidth * 0.5f - room * 0.5f, 0.0f, total - room) : 0.0f;
    const ImVec2 stripMin(at.x + ends, at.y), stripMax(at.x + ends + room, at.y + height);
    ImGui::PushClipRect(stripMin, stripMax, true);
    float x = stripMin.x - slide;
    for (int page = 0; page < count; ++page) {
        const ImVec2 name = ImGui::CalcTextSize(kPageNames[page]);
        const ImVec2 min(std::floor(x), at.y), max(std::floor(x + name.x + 2.0f * padding), at.y + height);
        ImGui::SetCursorScreenPos(min);
        ImGui::PushID(page);
        // The mouse's alone: the cursor of the keys stays in the page.
        if (ImGui::InvisibleButton("##tab", ImVec2(max.x - min.x, max.y - min.y))) {
            m_page = static_cast<SettingsPage>(page);
            m_focusPage = true;
        }
        const bool open = static_cast<int>(m_page) == page;
        if (open)
            list->AddRectFilled(min, max, palette::kGold, em(0.55f), ImDrawFlags_RoundCornersTop);
        list->AddText(ImVec2(std::floor((min.x + max.x - name.x) * 0.5f), std::floor((min.y + max.y - name.y) * 0.5f)),
                      open                       ? palette::kInk
                      : ImGui::IsItemHovered() ? palette::kText
                                                 : palette::kTextMuted,
                      kPageNames[page]);
        ImGui::PopID();
        x += name.x + 2.0f * padding;
    }
    ImGui::PopClipRect();
    ImGui::PopFont();
    key(at.x, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "Q");
    key(std::min(stripMin.x + total + em(0.4f), stripMax.x + em(0.4f)), SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "E");
    const float rule = std::max(1.0f, std::floor(em(0.12f)));
    list->AddRectFilled(ImVec2(at.x, at.y + height), ImVec2(at.x + width, at.y + height + rule), palette::kBorder);
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy(ImVec2(width, height + rule));
    m_tabsBottom = at.y + height + rule;
}

// What the selected row does; on Controls, under the pad, lit by what is
// pressed.
void Overlay::drawSide(bool wide, float width, float height) {
    const RowInfo &row = m_rows.selected();
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, em(0.8f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette::kPanel);
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, height));
    ImGui::BeginChild("##side", ImVec2(width, wide ? 0.0f : height),
                      wide ? ImGuiChildFlags_AutoResizeY : ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    ImDrawList *list = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float padding = wide ? em(1.2f) : em(0.9f);
    // Beside the text where the panel is under the rows.
    float left = padding, drawn = 0.0f;
    if (m_page == SettingsPage::Controls) {
        const float drawing = wide ? width - 2.0f * padding : std::min(em(8.4f), width * 0.3f);
        const ImVec2 size(drawing, wide ? std::min(drawing * 0.674f, height * 0.45f) : drawing * 0.674f);
        // The PlayStation 2's shows what the game would read; the player's own,
        // what is pressed on it, and the buttons the selected input is bound to.
        const PadLook look = displayedPad();
        const bool own = look != PadLook::PlayStation2;
        uint32_t marked = 0u;
        if (m_hoveredInput != gfx::PadInput::Count) {
            if (!own)
                marked = padInputBit(m_hoveredInput);
            const gfx::PadConfig places = gfx::PadConfig::defaults();
            for (size_t input = 0; own && input < gfx::kPadInputCount; ++input)
                for (const auto &place : places.controller[input])
                    for (const auto &binding : m_settings.pad.slots(m_hoveredInput, false))
                        if (place.bound() && binding == place)
                            marked |= padInputBit(static_cast<gfx::PadInput>(input));
        }
        drawPadDiagram(list, m_padPicture, look, ImVec2(at.x + padding, at.y + padding), size,
                       own ? m_backend.padInput().controllerPreview() : m_backend.padInput().preview(), marked);
        if (wide) {
            ImGui::Dummy(ImVec2(width, size.y + padding));
        } else {
            left += drawing + padding;
            drawn = size.y + padding;
        }
    }

    ImGui::SetCursorPos(ImVec2(left, ImGui::GetCursorPosY() + (wide ? em(1.0f) : em(0.6f))));
    ImGui::BeginGroup();
    // Wrapped short of the panel's edge.
    ImGui::PushTextWrapPos(width - padding);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(em(0.6f), em(0.45f)));
    const auto text = [&](ImU32 colour, const char *words) {
        ImGui::PushStyleColor(ImGuiCol_Text, colour);
        ImGui::TextUnformatted(words);
        ImGui::PopStyleColor();
    };
    if (!row.label.empty()) {
        ImGui::PushFont(m_titleFont, ImGui::GetStyle().FontSizeBase * (wide ? 1.6f : 1.35f));
        text(palette::kText, row.label.c_str());
        ImGui::PopFont();
    }
    if (!row.help.empty())
        text(IM_COL32(200, 209, 227, 255), row.help.c_str());
    if (row.experimental)
        text(palette::kTextMuted, "Experimental.");
    if (!row.blocked.empty())
        text(palette::kWarn, row.blocked.c_str());
    if (row.restart)
        text(palette::kWarn, "Restart the game for this to take effect.");
    if (!row.byDefault.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, palette::kGold);
        ImGui::TextUnformatted("Default:");
        ImGui::PopStyleColor();
        ImGui::SameLine(0.0f, em(0.35f));
        text(IM_COL32(200, 209, 227, 255), row.byDefault.c_str());
    }
    ImGui::PopStyleVar();
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
    ImGui::Dummy(ImVec2(0.0f, std::max(wide ? em(0.6f) : em(0.1f), drawn - ImGui::GetCursorPosY())));
    m_sideHeight = ImGui::GetCursorPosY();
    m_sideOverflows = m_sideHeight > height + 1.0f;
    if (m_sideRow != row.label) {
        m_sideRow = row.label;
        ImGui::SetScrollY(0.0f);
    } else if (m_sideStick != 0.0f) {
        ImGui::SetScrollY(ImGui::GetScrollY() + m_sideStick * em(20.0f) * ImGui::GetIO().DeltaTime);
    }
    ImGui::EndChild();
}

void Overlay::drawHints(float height) {
    const SDL_GamepadType type = displayedControllerType();
    const bool pad = padInUse();
    constexpr SDL_GamepadButton kNone = SDL_GAMEPAD_BUTTON_INVALID;
    struct Hint {
        SDL_GamepadButton first, second; // kNone for no second
        const char *key, *other;         // the keyboard's, null for no other
        const char *text;
        bool back = false;
    };
    std::vector<Hint> hints;
    const RowInfo &row = m_rows.selected();
    if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
        hints = {{SDL_GAMEPAD_BUTTON_SOUTH, kNone, "Enter", nullptr, "Choose"},
                 {SDL_GAMEPAD_BUTTON_EAST, kNone, "Esc", nullptr, "Close"}};
    } else if (m_aboutOpen || m_shortcutsOpen) {
        hints = {{SDL_GAMEPAD_BUTTON_EAST, kNone, "Esc", nullptr, "Close"}};
    } else {
        const bool usable = row.blocked.empty();
        const bool turns = row.kind == RowInfo::Kind::Choice || row.kind == RowInfo::Kind::Number;
        if (usable && row.kind != RowInfo::Kind::None && row.kind != RowInfo::Kind::Number)
            hints.push_back({SDL_GAMEPAD_BUTTON_SOUTH, kNone, "Enter", nullptr,
                             row.kind == RowInfo::Kind::Switch ? "On or off" : "Choose"});
        if (usable && turns)
            hints.push_back({SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, "\xE2\x80\xB9",
                             "\xE2\x80\xBA", "Change"});
        if (row.kind == RowInfo::Kind::Binding)
            hints.push_back({SDL_GAMEPAD_BUTTON_WEST, kNone, "Del", nullptr, "Clear"});
        if (usable && !row.byDefault.empty() && !row.atDefault)
            hints.push_back({SDL_GAMEPAD_BUTTON_NORTH, kNone, "R", nullptr, pad ? "Default" : "Default (or right-click)"});
        hints.push_back({SDL_GAMEPAD_BUTTON_EAST, kNone, "Esc", nullptr, "Back to the game", true});
    }

    ImDrawList *list = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float right = at.x + ImGui::GetContentRegionAvail().x;
    const float chip = std::floor(em(1.45f));
    const float top = std::floor(at.y + (height - chip) * 0.5f);
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.94f);
    float x = at.x;
    for (const Hint &hint : hints) {
        const float begin = x;
        const ImVec2 text = ImGui::CalcTextSize(hint.text);
        if (x + text.x + em(3.0f) > right)
            break;
        if (pad) {
            for (const SDL_GamepadButton button : {hint.first, hint.second}) {
                if (button == kNone)
                    continue;
                const gfx::PadBinding binding = gfx::PadBinding::button(button);
                drawBindingChip(list, binding, type, ImVec2(x, top), chip);
                x += bindingChipWidth(binding, type, chip) + em(0.25f);
            }
        } else {
            for (const char *key : {hint.key, hint.other}) {
                if (!key)
                    continue;
                ImGui::SetCursorScreenPos(ImVec2(x, std::floor(at.y + (height - ImGui::GetFrameHeight()) * 0.5f)));
                keycap(key);
                x = ImGui::GetItemRectMax().x + em(0.25f);
            }
        }
        x += em(0.2f);
        const ImVec2 words(std::floor(x), std::floor(at.y + (height - text.y) * 0.5f));
        x += text.x;
        bool over = false;
        if (hint.back) {
            // The way out with the mouse.
            ImGui::SetCursorScreenPos(ImVec2(begin, at.y));
            if (ImGui::InvisibleButton("##back", ImVec2(x - begin, height)))
                m_closeMenu = true;
            over = ImGui::IsItemHovered();
        }
        list->AddText(words, over ? palette::kText : palette::kTextMuted, hint.text);
        x += em(1.5f);
    }
    ImGui::PopFont();

    // At the other end: the state of the game, where there is room for it.
    std::string state = pausing() ? "Paused" : "";
    if (!pausing()) {
        char fps[32];
        std::snprintf(fps, sizeof(fps), "%.0f FPS", m_fps);
        state = fps;
    }
    if (m_fastForward)
        state += "   Fast-forward " + speedLabel(m_settings.fastForwardSpeed);
    state += "   Rogue Galaxy Recompiled " + m_host.version;
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.82f);
    const ImVec2 size = ImGui::CalcTextSize(state.c_str());
    if (right - size.x > x)
        list->AddText(ImVec2(std::floor(right - size.x), std::floor(at.y + (height - size.y) * 0.5f)),
                      withAlpha(palette::kTextMuted, 0.8f), state.c_str());
    ImGui::PopFont();
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy(ImVec2(0.0f, height));
}

} // namespace dq8::ui
