#include "ui/ui_pad_picture.h"

#include <imgui_internal.h> // RegisterUserTexture

#include <cstddef>
#include <cstring>

// pictures/*.png, compiled in (CMakeLists.txt).
extern const unsigned char kUiPadPs2Data[];
extern const unsigned int kUiPadPs2Data_size;
extern const unsigned char kUiPadXboxData[];
extern const unsigned int kUiPadXboxData_size;
extern const unsigned char kUiPadPs4Data[];
extern const unsigned int kUiPadPs4Data_size;
extern const unsigned char kUiPadPs5Data[];
extern const unsigned int kUiPadPs5Data_size;

// stb_image, as the runtime's raylib builds it.
extern "C" unsigned char *stbi_load_from_memory(const unsigned char *buffer, int len, int *x, int *y,
                                                int *channels, int desired_channels);
extern "C" void stbi_image_free(void *pixels);

namespace dq8::ui {
namespace {
// Half of `from` each way: four pixels to one, each counted by how opaque it
// is, so the clear outside does not bleed into the edge.
void halve(const ImTextureData &from, ImTextureData &to) {
    const auto *source = static_cast<const unsigned char *>(from.Pixels);
    unsigned char *target = to.Pixels;
    for (int y = 0; y < to.Height; ++y) {
        for (int x = 0; x < to.Width; ++x, target += 4) {
            const unsigned char *top = source + (static_cast<std::size_t>(y) * 2u * from.Width + x * 2u) * 4u;
            const unsigned char *bottom = top + static_cast<std::size_t>(from.Width) * 4u;
            const unsigned char *four[] = {top, top + 4, bottom, bottom + 4};
            unsigned int alpha = 0u, colour[3] = {};
            for (const unsigned char *pixel : four) {
                alpha += pixel[3];
                for (int channel = 0; channel < 3; ++channel)
                    colour[channel] += pixel[channel] * pixel[3];
            }
            for (int channel = 0; channel < 3; ++channel)
                target[channel] = static_cast<unsigned char>(
                    alpha != 0u ? (colour[channel] + alpha / 2u) / alpha : top[channel]);
            target[3] = static_cast<unsigned char>((alpha + 2u) / 4u);
        }
    }
}
} // namespace

void PadPicture::load(Picture &picture, PadLook look) {
    picture.loaded = true;
    const unsigned char *data = kUiPadPs2Data;
    unsigned int size = kUiPadPs2Data_size;
    switch (look) {
    case PadLook::Xbox: data = kUiPadXboxData, size = kUiPadXboxData_size; break;
    case PadLook::PlayStation4: data = kUiPadPs4Data, size = kUiPadPs4Data_size; break;
    case PadLook::PlayStation5: data = kUiPadPs5Data, size = kUiPadPs5Data_size; break;
    case PadLook::PlayStation2: break;
    }
    auto &levels = picture.levels;
    int width = 0, height = 0, channels = 0;
    unsigned char *pixels = stbi_load_from_memory(data, static_cast<int>(size), &width, &height, &channels, 4);
    if (!pixels)
        return;
    if (width == static_cast<int>(kWidth) && height == static_cast<int>(kHeight)) {
        for (int level = 0; level < kLevels; ++level) {
            levels[level] = std::make_unique<ImTextureData>();
            levels[level]->Create(ImTextureFormat_RGBA32, width >> level, height >> level);
            if (level == 0)
                std::memcpy(levels[0]->Pixels, pixels, static_cast<std::size_t>(width) * height * 4u);
            else
                halve(*levels[level - 1], *levels[level]);
            ImGui::RegisterUserTexture(levels[level].get());
        }
    }
    stbi_image_free(pixels);
}

void PadPicture::draw(ImDrawList *list, PadLook look, ImVec2 min, ImVec2 max, ImVec2 from, ImVec2 to) {
    Picture &picture = m_pictures[static_cast<int>(look)];
    if (!picture.loaded)
        load(picture, look);
    if (!picture.levels[0])
        return;
    // The smallest one that still has a pixel for each of the screen's.
    const float shown = (max.x - min.x) * ImGui::GetIO().DisplayFramebufferScale.x;
    int level = 0;
    while (level + 1 < kLevels && (to.x - from.x) / static_cast<float>(2 << level) >= shown)
        ++level;
    list->AddImage(picture.levels[level]->GetTexRef(), min, max, ImVec2(from.x / kWidth, from.y / kHeight),
                   ImVec2(to.x / kWidth, to.y / kHeight));
}

void PadPicture::release() {
    for (Picture &picture : m_pictures) {
        for (auto &level : picture.levels) {
            if (level)
                ImGui::UnregisterUserTexture(level.get());
            level.reset();
        }
    }
}

} // namespace dq8::ui
