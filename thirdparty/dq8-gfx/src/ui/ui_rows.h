// The menu's list of options (Rogue Galaxy: added): one full-width row an
// option, its name on the left and its value on the right. The selected row
// is the one the cursor of the keyboard or the controller is on, or the mouse
// last moved over. Left and Right change its value, A, Enter or a click
// chooses, and Y, R or a right-click puts the default back. What the row says
// of itself (selected()) is shown beside the list, by the menu.
#pragma once

#include <imgui.h>

#include <cstdint>
#include <functional>
#include <string>

namespace dq8::ui {

struct RowText {
    const char *label = "";
    const char *help = nullptr;
    // Why the option does nothing now, as the line that says what would make
    // it work: the row is greyed out and cannot be changed, only read.
    // Empty, it is only greyed out.
    const char *blocked = nullptr;
    // Changed since this run started, and waiting for the next one.
    bool restart = false;
    // A part of the row above: the name is set in.
    bool part = false;
    // What tells the row from the others of its page; the label when null.
    const char *id = nullptr;
};

struct RowInfo {
    enum class Kind : uint8_t { None, Switch, Choice, Number, Action, Binding };
    Kind kind = Kind::None;
    std::string label;
    std::string help;
    std::string blocked;
    std::string byDefault; // the default's text; empty when there is none
    bool restart = false;
    bool atDefault = true;
};

class RowList {
public:
    // Around a page's rows, inside its (child) window. `act` is false while
    // something over the menu has the keys.
    void begin(bool act);
    void end();
    // Left and Right held as the menu opens (the stick walking the party) turn
    // nothing until let go.
    void waitForRelease() { m_waitForRelease = true; }
    // Every row of the page back to its default, at its next drawing, the
    // greyed out ones too.
    void restore() { m_restore = true; }
    bool restoring() const { return m_restoring; }
    // The rows so far that are not at their default.
    int changed() const { return m_changed; }

    void section(const char *title);
    // The space above a section, for a row that is in none.
    void gap();
    // Each true when the player changed the value (or chose the action).
    // `byDefault` below 0 is no default.
    bool toggle(const RowText &text, bool *value, int byDefault);
    // `enabled` may be null; a value it holds false for cannot be picked.
    // `shown` is the value's text in the row where it is not its label.
    bool choice(const RowText &text, int *index, const char *const *labels, int count, int byDefault,
                const bool *enabled = nullptr, const char *shown = nullptr);
    struct Range {
        int minimum = 0;
        int maximum = 0;
        int step = 1;
        int byDefault = 0;
        std::function<std::string(int)> text;
    };
    bool number(const RowText &text, int *value, const Range &range);
    bool action(const RowText &text, const char *value = "");

    // For an item of the page that is no row, right after it: whether it is
    // the selected one (the mouse selects it as it does a row).
    bool selectedItem();
    void describe(RowInfo info);
    // Y, R or a right-click on the item just submitted, when selected.
    bool wantsDefault() const;

    const RowInfo &selected() const { return m_info; }
    // A number's bar is held by the mouse.
    bool dragging() const { return m_dragging; }

private:
    struct Item {
        ImVec2 min, max;
        bool selected = false;
        bool pressed = false;
        bool byMouse = false;
        bool reset = false;
        int turn = 0; // -1 or 1: Left or Right
        ImU32 ink = 0;
    };
    Item item(const RowText &text, RowInfo::Kind kind, std::string byDefault, bool atDefault);
    // The value at the row's right end, between arrows when selected; a press
    // of the mouse on an arrow turns it. `less` and `more` are whether there is
    // a value to that side. Gives where the left arrow begins.
    float drawValue(Item &item, const char *value, float room, bool blocked, bool less, bool more);

    bool m_act = false;
    int m_index = 0;       // the rows of the page so far
    int m_sectionRow = 0;  // and of the section, for the alternating fill
    ImGuiID m_selected = 0;
    ImGuiID m_previous = 0;
    bool m_waitForRelease = false;
    bool m_restore = false, m_restoring = false;
    int m_changed = 0;
    int m_follow = 0; // frames the page still scrolls to the selected row
    bool m_dragging = false;
    int m_silent = 0;
    RowInfo m_info, m_next;
};

} // namespace dq8::ui
