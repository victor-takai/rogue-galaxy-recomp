// The controllers of the Controls page: pictures compiled in (pictures/),
// each with a stick's top apart so the sticks can move.
#pragma once

#include <imgui.h>
#include <memory>

namespace dq8::ui {

enum class PadLook { PlayStation2, Xbox, PlayStation4, PlayStation5 };

class PadPicture {
public:
    // Every picture's own size, which every place in them is given in.
    static constexpr float kWidth = 1248.0f, kHeight = 1040.0f;

    PadPicture() = default;
    PadPicture(const PadPicture &) = delete;
    PadPicture &operator=(const PadPicture &) = delete;

    // Draws the part of `look`'s picture from `from` to `to` into the box min to
    // max; nothing when the picture could not be read.
    void draw(ImDrawList *list, PadLook look, ImVec2 min, ImVec2 max, ImVec2 from, ImVec2 to);
    // After the renderer has let go of its textures and before the context
    // goes.
    void release();

private:
    // Whole, half and quarter size: the menu shows them well under their own
    // size, where one texture alone would shimmer. Read when first drawn.
    static constexpr int kLevels = 3;
    struct Picture {
        std::unique_ptr<ImTextureData> levels[kLevels];
        bool loaded = false; // or tried
    };
    static void load(Picture &picture, PadLook look);
    Picture m_pictures[4];
};

} // namespace dq8::ui
