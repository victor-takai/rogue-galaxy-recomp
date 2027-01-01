// The menu's pages and its other windows.
#include "ui/ui_overlay.h"

#include "gfx/backends/sdlgpu/sdlgpu_input.h"
#include "gfx/native/native_pipeline.h"
#include "ui/ui_style.h"
#include "ui/ui_widgets.h"

#include <SDL3/SDL_mouse.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace dq8::ui {
namespace {
using gfx::PadInput;

constexpr const char *kTimes = "\xC3\x97"; // U+00D7, spelled out for compilers without /utf-8
constexpr const char *kProjectUrl = "https://github.com/victor-takai/rogue-galaxy-recomp";
constexpr const char *kIssuesUrl = "https://github.com/victor-takai/rogue-galaxy-recomp/issues";
#if defined(__APPLE__)
constexpr const char *kQuitShortcut = "Cmd+Q";
#else
constexpr const char *kQuitShortcut = "Alt+F4";
#endif

constexpr ImGuiWindowFlags kDialogFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                                          ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                                          ImGuiWindowFlags_AlwaysAutoResize;

ImVec4 color(ImU32 packed) { return ImGui::ColorConvertU32ToFloat4(packed); }

// A round "x" in a window's corner, for the mouse: keyboard and controller
// close with Back, and the cursor would otherwise start on it.
bool closeButton(const char *id) {
    const float size = ImGui::GetFrameHeight();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(size, size));
    // Where drawIcon puts the cross, so the hover disc stays around it.
    const ImVec2 center = pixelCentre(ImVec2(pos.x + size * 0.5f, pos.y + size * 0.5f));
    ImDrawList *list = ImGui::GetWindowDrawList();
    if (ImGui::IsItemHovered())
        list->AddCircleFilled(center, size * 0.5f, palette::kHover);
    drawIcon(list, Icon::Close, center, size * 0.62f,
             ImGui::IsItemHovered() ? palette::kText : palette::kTextMuted);
    return pressed;
}

// closeButton at the right end of the line that starts at `lineTop`, centred
// on `middle` (its title's): the button is a frame of the smaller font, so at
// the line's top it sat above a bigger title's middle.
bool closeButtonBeside(const char *id, float lineTop, float middle) {
    const float frame = ImGui::GetFrameHeight();
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - frame);
    ImGui::SetCursorScreenPos(
        ImVec2(ImGui::GetCursorScreenPos().x, std::floor(std::max(lineTop, middle - frame * 0.5f))));
    return closeButton(id);
}

// A window's title row: icon, title, and a close button at the right end.
void dialogHeader(Icon kind, const char *title, bool *open) {
    const IconRoom room = iconRoom(em(1.4f));
    ImGui::SameLine(0.0f, em(0.6f));
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.3f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    drawIconBeside(room, kind, palette::kGold);
    if (open && closeButtonBeside("##close", room.pos.y, lastItemMiddle()))
        *open = false;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(at.x, at.y + em(0.15f)),
                                        ImVec2(at.x + ImGui::GetContentRegionAvail().x, at.y + em(0.15f)),
                                        withAlpha(palette::kGold, 0.35f), 1.0f);
    ImGui::Dummy(ImVec2(0.0f, em(0.5f)));
}

void centerNextWindow() {
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                   viewport->WorkPos.y + viewport->WorkSize.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
}

// `joiner` sits between the keys: "+" for a chord, "/" for either of them.
void shortcutRow(const char *const *keys, int count, const char *what, const char *joiner = "+") {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    for (int key = 0; key < count; ++key) {
        if (key != 0) {
            ImGui::SameLine(0.0f, em(0.3f));
            ImGui::AlignTextToFramePadding();
            mutedText("%s", joiner);
            ImGui::SameLine(0.0f, em(0.3f));
        }
        keycap(keys[key]);
    }
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(what);
}

std::string conflictWith(const gfx::PadConfig &config, PadInput input, bool keyboard,
                         const gfx::PadBinding &binding) {
    if (!binding.bound())
        return {};
    for (size_t other = 0; other < gfx::kPadInputCount; ++other) {
        if (static_cast<PadInput>(other) == input)
            continue;
        for (const auto &candidate : config.slots(static_cast<PadInput>(other), keyboard))
            if (candidate == binding)
                return gfx::padInputName(static_cast<PadInput>(other));
    }
    return {};
}

const Settings &defaults() {
    static const Settings settings;
    return settings;
}

std::string percent(int value) { return std::to_string(value) + "%"; }
} // namespace

namespace {
void openFolder(const std::filesystem::path &folder) {
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    const auto name = folder.u8string();
    SDL_OpenURL(("file://" + std::string(name.begin(), name.end())).c_str());
}
} // namespace

void Overlay::drawPage() {
    m_drawnSections.clear();
    switch (m_page) {
    case SettingsPage::Display: drawDisplayPage(); break;
    case SettingsPage::Graphics: drawGraphicsPage(); break;
    case SettingsPage::Camera: drawCameraPage(); break;
    case SettingsPage::Gameplay: drawGameplayPage(); break;
    case SettingsPage::Controls: drawControlsPage(); break;
    case SettingsPage::Sound: drawSoundPage(); break;
    case SettingsPage::System: drawSystemPage(); break;
    default: break;
    }
    // Then the sections that are the host's alone.
    for (const HostServices::Section &section : m_host.gameSections) {
        if (section.page != m_page || m_drawnSections.count(section.title) != 0u)
            continue;
        m_rows.section(section.title.c_str());
        drawGameSection(section);
    }
    if (m_page == SettingsPage::Graphics && !m_host.texturePackFolder.empty()) {
        // Under the packs' switches, the page's last section.
        const bool none = std::none_of(
            m_host.gameOptions.begin(), m_host.gameOptions.end(),
            [](const GameOption &option) { return option.key.rfind("texture_pack_", 0) == 0; });
        if (none)
            m_rows.section("Texture packs");
        if (m_rows.action({"Open the texture packs folder",
                           "Put a pack there, a folder or a .zip, and restart the game. None are included "
                           "(docs\\TEXTURE_PACKS.md)."},
                          none ? "None found" : ""))
            openFolder(m_host.texturePackFolder);
    }

    // The whole page back to its defaults, asked first (drawPrompts).
    int changed = m_rows.changed();
    if (m_page == SettingsPage::Graphics && gfx::native::enabled() &&
        m_settings.display.removeLineBlend != defaults().display.removeLineBlend)
        ++changed;
    if (m_page == SettingsPage::Controls) {
        const gfx::PadConfig byDefault = gfx::PadConfig::defaults();
        for (size_t input = 0; input < gfx::kPadInputCount; ++input)
            changed += (m_settings.pad.controller[input] != byDefault.controller[input] ? 1 : 0) +
                       (m_settings.pad.keyboard[input] != byDefault.keyboard[input] ? 1 : 0);
    }
    m_rows.gap();
    if (m_rows.action({"Restore this page",
                       changed == 0 ? "Everything here is at its default."
                                    : "Every option of this page goes back to its default. Asks first.",
                       changed == 0 ? "" : nullptr},
                      changed == 0 ? "" : (std::to_string(changed) + " changed").c_str()))
        m_restoreAsk = true;
}

// The host's options of one section, under rows of the menu's own; once a
// page, as drawPage() leaves out what was drawn here.
void Overlay::drawGameSection(const char *title) {
    for (const HostServices::Section &section : m_host.gameSections)
        if (section.page == m_page && section.title == title)
            drawGameSection(section);
    m_drawnSections.insert(title);
}

void Overlay::drawGameSection(const HostServices::Section &section) {
    for (const std::string &key : section.keys)
        for (const GameOption &option : m_host.gameOptions)
            if (option.key == key)
                drawGameOption(option);
}

void Overlay::drawGameOption(const GameOption &option) {
    RowText text;
    text.label = option.label.c_str();
    text.help = option.help.c_str();
    // Greyed out, with the line that says what would make it work, while it
    // does nothing.
    text.blocked = m_host.gameOptionBlocked ? m_host.gameOptionBlocked(option.key) : nullptr;
    text.restart = waitsForRestart(option);
    text.id = option.key.c_str();
    if (option.number()) {
        const int value = gameNumber(option);
        int next = value;
        if (!option.choices.empty()) {
            std::vector<const char *> labels;
            for (const std::string &choice : option.choices)
                labels.push_back(choice.c_str());
            // The values that would do nothing greyed out.
            const auto usable = std::make_unique<bool[]>(labels.size());
            for (size_t choice = 0; choice < labels.size(); ++choice)
                usable[choice] = !m_host.gameChoiceBlocked ||
                                 !m_host.gameChoiceBlocked(option.key, option.minimum + static_cast<int>(choice));
            int index = value - option.minimum;
            m_rows.choice(text, &index, labels.data(), static_cast<int>(labels.size()),
                          option.defaultNumber - option.minimum, usable.get());
            next = option.minimum + index;
        } else {
            RowList::Range range;
            range.minimum = option.minimum;
            range.maximum = option.maximum;
            range.step = option.step;
            // On whole steps, the step the default falls on.
            range.byDefault = option.fit(option.defaultNumber);
            range.text = [&option](int number) {
                char words[32];
                if (option.format == kMultiplierFormat)
                    multiplierText(number, words, sizeof(words));
                else
                    std::snprintf(words, sizeof(words), option.format.empty() ? "%d" : option.format.c_str(), number);
                return std::string(words);
            };
            m_rows.number(text, &next, range);
        }
        next = option.fit(next);
        if (next != value)
            setGameNumberValue(option.key, next);
        return;
    }
    bool on = gameOption(option);
    if (!m_rows.toggle(text, &on, option.remembered ? option.defaultValue : -1))
        return;
    if (option.remembered)
        setGameOptionValue(option.key, on);
    else if (m_host.setGameOption)
        m_host.setGameOption(option.key, on);
}

void Overlay::drawDisplayPage() {
    const auto apply = [&] {
        m_backend.setDisplayOptions(m_settings.display);
        markDirty();
    };
    m_rows.section("Window");
    {
        int mode = m_settings.fullscreen ? 1 : 0;
        static constexpr const char *kModes[] = {"Windowed", "Fullscreen"};
        if (m_rows.choice({"Window mode", "In a window, or over the whole screen. F11 or Alt+Enter changes it too."}, &mode, kModes, 2, 0))
            setFullscreen(mode == 1);

        static constexpr SDL_GPUPresentMode kPresent[] = {SDL_GPU_PRESENTMODE_VSYNC, SDL_GPU_PRESENTMODE_MAILBOX,
                                                         SDL_GPU_PRESENTMODE_IMMEDIATE};
        static constexpr const char *kSync[] = {"On", "Fast", "Off"};
        const bool supported[3] = {true, m_backend.supportsPresentMode(kPresent[1]),
                                   m_backend.supportsPresentMode(kPresent[2])};
        int sync = 0;
        for (int index = 0; index < 3; ++index)
            if (m_settings.display.presentMode == kPresent[index])
                sync = index;
        // What runs in place of one this system does not offer.
        if (!supported[sync])
            sync = 0;
        if (m_rows.choice({"Vertical sync", "On waits for the screen. Fast avoids tearing with less delay, where the "
                                            "system offers it. Off shows each frame at once and can tear."},
                          &sync, kSync, 3, supported[1] ? 1 : 0, supported)) {
            m_settings.display.presentMode = kPresent[sync];
            apply();
        }
    }

    m_rows.section("Frame rate");
    drawGameSection("Frame rate");
    if (m_rows.toggle({"Show the frame rate (F3)", "Frames the game draws each second, in a corner of the screen."},
                      &m_settings.showFps, defaults().showFps))
        markDirty();
    {
        static constexpr const char *kCorners[] = {"Top left", "Top right", "Bottom left", "Bottom right"};
        int corner = static_cast<int>(m_settings.fpsCorner);
        if (m_rows.choice({"Frame rate corner", "Where the frame rate shows.",
                           m_settings.showFps ? nullptr : "Turn on Show the frame rate for this."},
                          &corner, kCorners, 4, static_cast<int>(defaults().fpsCorner))) {
            m_settings.fpsCorner = static_cast<Corner>(corner);
            markDirty();
        }
    }

    m_rows.section("Picture");
    drawGameSection("Picture");
    {
        const char *help = "";
        const int wide = m_backend.gameWidescreen();
        switch (m_settings.display.aspect) {
        case gfx::SdlGpuAspect::Auto:
            help = wide == 1   ? "Fills the window, because Widescreen is on."
                   : wide == 0 ? "4:3, because Widescreen is off."
                   : wide == 2 ? "This screen is kept at 4:3 (HUD & menus > Menu aspect ratio)."
                               : "4:3, the shape the game draws for; it has no wide-screen option.";
            break;
        case gfx::SdlGpuAspect::Standard: help = "The shape a television gave the game."; break;
        case gfx::SdlGpuAspect::Wide:
            help = wide >= 1 ? "16:9 whatever the window; the game draws for it."
                             : "Stretches the 4:3 picture to 16:9. For a wider view, turn on Widescreen.";
            break;
        case gfx::SdlGpuAspect::Native: help = "Square pixels, as drawn; narrower than on a television."; break;
        case gfx::SdlGpuAspect::Stretch: help = "Fills the window, whatever its shape."; break;
        }
        static constexpr const char *kAspects[] = {"Auto", "4:3", "16:9", "Native", "Stretch"};
        int aspect = static_cast<int>(m_settings.display.aspect);
        if (m_rows.choice({"Aspect ratio", help}, &aspect, kAspects, 5, static_cast<int>(defaults().display.aspect))) {
            m_settings.display.aspect = static_cast<gfx::SdlGpuAspect>(aspect);
            apply();
        }
    }

    m_rows.section("Scaling to the window");
    {
        static constexpr const char *kFilterHelp[] = {"Crisp pixels with no uneven columns, at any size.",
                                                      "Soft, smooth scaling.",
                                                      "Raw pixels; uneven unless the size is a whole multiple.",
                                                      "AMD FSR 1: edge-aware upscaling with sharpening, when the "
                                                      "picture is enlarged. Best with a lower internal resolution."};
        static constexpr const char *kFilters[] = {"Sharp", "Smooth", "Nearest", "FSR 1"};
        int filter = static_cast<int>(m_settings.display.filter);
        if (m_rows.choice({"Scaling filter", kFilterHelp[filter]}, &filter, kFilters, 4,
                          static_cast<int>(defaults().display.filter))) {
            m_settings.display.filter = static_cast<gfx::SdlGpuFilter>(filter);
            apply();
        }

        const gfx::SdlGpuFsrState state = m_backend.fsrState();
        const char *idle = m_settings.display.filter != gfx::SdlGpuFilter::Fsr
                               ? "Set Scaling filter to FSR 1 for this."
                           : state == gfx::SdlGpuFsrState::NotEnlarged
                               ? "FSR 1 is not acting, Smooth draws instead: the picture isn't enlarged in this "
                                 "window. Lower Graphics > Internal resolution for this."
                           : state == gfx::SdlGpuFsrState::Unsupported
                               ? "FSR 1 is not acting, Smooth draws instead: it isn't available with Metal."
                           : state == gfx::SdlGpuFsrState::Failed
                               ? "FSR 1 failed, Smooth draws instead (the log says why). Pick another filter and "
                                 "FSR 1 again to retry."
                               : nullptr;
        if (m_rows.number({"FSR sharpness", "How much FSR 1 sharpens the enlarged picture; 0% none.", idle},
                          &m_settings.display.fsrSharpness,
                          {0, 100, 5, defaults().display.fsrSharpness, percent}))
            apply();
    }
    if (m_rows.toggle({"Integer scaling", "Whole multiples of the picture's height: even lines, with borders."},
                      &m_settings.display.integerScale, defaults().display.integerScale))
        apply();
    {
        static constexpr const char *kSidesHelp[] = {
            "What fills the window beside a 4:3 picture: black bars.",
            "What fills the window beside a 4:3 picture: the picture itself, softly blurred and a little darker.",
            "What fills the window beside a 4:3 picture: your image, the first PNG or JPG in the game's "
            "\"borders\" folder (the blurred picture without one)."};
        // Greyed out while the picture covers the whole window at both of
        // the game's shapes (under Auto the loading screens and the title
        // stay 4:3 with Widescreen on), as well as in the last frame shown:
        // there is never anything beside it. Nor while the game keeps some
        // of its screens at 4:3 whatever the option (standardScreens).
        const gfx::SdlGpuRect picture = m_backend.displayRect();
        bool bars = picture.width == 0u || picture.width < m_targetWidth || picture.height < m_targetHeight;
        for (const int wide : {0, 1, 2}) {
            if (wide == 2 && !(m_host.standardScreens && m_host.standardScreens()))
                continue;
            const gfx::SdlGpuRect rect =
                gfx::sdlGpuDisplayRect(m_settings.display, 512u, 448u, m_targetWidth, m_targetHeight, wide);
            bars = bars || rect.width < m_targetWidth || rect.height < m_targetHeight;
        }
        static constexpr const char *kSides[] = {"Black", "Blurred", "Image"};
        int sides = static_cast<int>(m_settings.display.sides);
        if (m_rows.choice({"Borders", kSidesHelp[sides],
                           bars ? nullptr
                           : m_settings.display.aspect == gfx::SdlGpuAspect::Stretch
                               ? "Stretch fills the window: pick another Aspect ratio for this."
                               : "The picture fills the window: change Aspect ratio or turn on Integer scaling for "
                                 "this."},
                          &sides, kSides, 3, static_cast<int>(defaults().display.sides))) {
            m_settings.display.sides = static_cast<gfx::SdlGpuSides>(sides);
            apply();
        }
    }
}

void Overlay::drawGraphicsPage() {
    m_rows.section("Picture");
    {
        const uint32_t shown = shownResolutionScale();
        char help[256];
        std::snprintf(help, sizeof(help),
                      "Draws the game at a multiple of the PS2's own resolution, now %u %s %u: sharper, and more work "
                      "for the graphics card.%s",
                      512u * shown, kTimes, 448u * shown,
                      m_pendingScale == 0u ? "" : pausing() ? " Applies when the game resumes." : " Applying...");
        int scale = static_cast<int>(std::clamp(shown, 1u, 8u)) - 1;
        // The list says what each comes to; the row, the multiple alone.
        std::array<std::string, 8> names;
        std::array<const char *, 8> labels;
        for (unsigned times = 1u; times <= names.size(); ++times) {
            names[times - 1u] = std::to_string(times) + "x (" + std::to_string(512u * times) + " " + kTimes + " " +
                                std::to_string(448u * times) + ")";
            labels[times - 1u] = names[times - 1u].c_str();
        }
        const std::string multiple = std::to_string(scale + 1) + "x";
        if (m_rows.choice({"Internal resolution", help}, &scale, labels.data(), static_cast<int>(labels.size()),
                          static_cast<int>(defaults().resolutionScale) - 1, nullptr, multiple.c_str()))
            requestScale(static_cast<uint32_t>(scale) + 1u);
    }
    drawGameSection("Picture");
    // The native pipeline shows its own frame, never two display circuits
    // blended.
    const bool native = gfx::native::enabled();
    bool &removed = m_settings.display.removeLineBlend;
    bool blur = !native && !removed;
    if (m_rows.toggle({"PS2 blur",
                       "The PS2's line blending, which steadied the picture on a television and only blurs it on a "
                       "monitor.",
                       native ? "The Native renderer's picture never has it." : nullptr},
                      &blur, native ? -1 : defaults().display.removeLineBlend ? 0 : 1)) {
        removed = !blur;
        m_backend.setDisplayOptions(m_settings.display);
        markDirty();
    }
    // The row shows Off then, not what is saved, which the page's defaults
    // cover all the same (drawPage() counts it).
    if (native && m_rows.restoring() && removed != defaults().display.removeLineBlend) {
        removed = defaults().display.removeLineBlend;
        m_backend.setDisplayOptions(m_settings.display);
        markDirty();
    }
}

void Overlay::drawCameraPage() {
    m_rows.section("View");
    drawGameSection("View");
    m_rows.section("Stick");
    drawGameSection("Stick");
    gfx::PadConfig config = m_settings.pad;
    const gfx::PadConfig byDefault = gfx::PadConfig::defaults();
    bool changed = m_rows.toggle({"Invert camera left and right", "For the right stick and the keys bound to it."},
                                 &config.invertCameraX, byDefault.invertCameraX);
    changed |= m_rows.toggle({"Invert camera up and down", "For the right stick and the keys bound to it."},
                             &config.invertCameraY, byDefault.invertCameraY);
    if (changed)
        setPadConfig(config);
}

void Overlay::drawGameplayPage() {
    if (!canChangeSpeed())
        return;
    m_rows.section("Speed");
    drawGameSection("Speed");
    bool fast = m_fastForward;
    if (m_rows.toggle({"Fast-forward (F4)", "Runs the game faster until it is turned off. Music keeps its tempo."},
                      &fast, 0))
        setFastForward(fast);
    static constexpr float kSpeeds[] = {2.0f, 3.0f, 4.0f, 0.0f};
    static constexpr const char *kSpeedNames[] = {"2x", "3x", "4x", "Unlimited"};
    int speed = 0;
    for (int index = 0; index < 4; ++index)
        if (m_settings.fastForwardSpeed == kSpeeds[index])
            speed = index;
    if (m_rows.choice({"Fast-forward speed", "How fast Fast-forward runs the game."}, &speed, kSpeedNames, 4, 0)) {
        m_settings.fastForwardSpeed = kSpeeds[speed];
        if (m_fastForward)
            m_host.setSpeed(m_settings.fastForwardSpeed);
        markDirty();
    }
}

void Overlay::drawSoundPage() {
    m_rows.section("Sound");
    const char *none = m_host.setVolume ? nullptr : "Sound is not available in this build.";
    // The volume and the background's mute do nothing while Mute silences
    // the game anyway.
    const char *unmute = none ? none : m_settings.muted ? "Turn off Mute for this." : nullptr;
    bool changed = m_rows.number({"Master volume", "How loud the game is.", unmute}, &m_settings.volume,
                                 {0, 100, 5, defaults().volume, percent});
    changed |= m_rows.toggle({"Mute", "Silences the game.", none}, &m_settings.muted, defaults().muted);
    changed |= m_rows.toggle({"Mute in the background", "Silences the game while its window is not in front.", unmute},
                             &m_settings.muteInBackground, defaults().muteInBackground);
    if (changed) {
        applyVolume();
        markDirty();
    }
}

void Overlay::drawSystemPage() {
    m_rows.section("Game");
    if (canPause()) {
        bool paused = m_userPaused;
        if (m_rows.toggle({"Pause (F2)", "Stops the game, with the menu closed too, until it is turned off."}, &paused,
                          0))
            setUserPaused(paused);
        bool changed = m_rows.toggle({"Pause while the menu is open", "Off: the game goes on behind the menu."},
                                     &m_settings.pauseInMenu, defaults().pauseInMenu);
        changed |= m_rows.toggle({"Pause in the background", "Stops the game while its window is not in front."},
                                 &m_settings.pauseInBackground, defaults().pauseInBackground);
        if (changed) {
            applyPause();
            markDirty();
        }
    }
    // Asked first: a stray press would lose what was not saved.
    if (m_rows.action({"Quit the game", "Asks first. Progress since your last save is lost."}, kQuitShortcut))
        m_quitAsk = true;

    m_rows.section("This menu");
    // Applied once the bar is let go of: the menu resizing under the mouse
    // would move the bar away from it.
    if (m_uiScaleEdit == 0)
        m_uiScaleEdit = m_settings.uiScale;
    m_rows.number({"Menu size", "Scales this menu and its messages."}, &m_uiScaleEdit,
                  {75, 200, 5, defaults().uiScale, percent});
    if (!m_rows.dragging()) {
        if (m_uiScaleEdit != m_settings.uiScale) {
            m_settings.uiScale = m_uiScaleEdit;
            markDirty();
        }
        m_uiScaleEdit = 0;
    }
    if (m_rows.toggle({"Notifications", "Short messages about controllers, screenshots and changes."},
                      &m_settings.notifications, defaults().notifications))
        markDirty();
    if (m_rows.toggle({"Hide the idle mouse cursor", "The cursor goes away when the mouse rests over the game."},
                      &m_settings.hideIdleCursor, defaults().hideIdleCursor))
        markDirty();
    // Not on a Steam Deck: Steam keeps its own button, so View + Menu is the
    // only way to the menu there.
    if (!m_host.steamDeck &&
        m_rows.toggle({"Back + Start opens the menu",
                       "Back and Start are View and Menu on newer Xbox controllers, Share or Create and Options on "
                       "PlayStation ones. The Guide button (Xbox, PS, Home) always opens the menu."},
                      &m_settings.backStartOpensMenu, defaults().backStartOpensMenu))
        markDirty();

    m_rows.section("Screenshots");
    if (m_rows.action({"Take a screenshot", "The game's picture alone, as it is now, without the menu."}, "F12"))
        takeScreenshot(false);
    if (m_rows.action({"Screenshot with the menu", "The whole window, this menu too."}, "Shift+F12"))
        takeScreenshot(true);
    if (m_rows.action({"Open the screenshots folder"}))
        openFolder(screenshotFolder());

    m_rows.section("Tools");
    drawGameSection("Tools");
    if (m_host.openedFiles)
        m_rows.toggle({"File log", "A window with the files the game opens as it runs, for people who change them. It "
                                   "stays on screen with the menu closed."},
                      &m_filesOpen, 0);

    m_rows.section("Rogue Galaxy Recompiled");
    drawGameSection("Rogue Galaxy Recompiled");
    if (m_rows.action({"Shortcuts", "The keys and the controller's buttons that work anywhere."}))
        m_shortcutsOpen = true;
    if (m_rows.action({"About", "The version, what it runs on, and the project's page."}, m_host.version.c_str()))
        m_aboutOpen = true;
    if (m_rows.action({"Report a problem", "Opens the project's issues on GitHub, in your browser."}))
        SDL_OpenURL(kIssuesUrl);
}

void Overlay::drawControlsPage() {
    const auto controllers = m_backend.padInput().controllers();
    gfx::PadConfig config = m_settings.pad;
    const gfx::PadConfig byDefault = gfx::PadConfig::defaults();
    bool changed = false;

    m_rows.section("Devices");
    changed |= m_rows.toggle({"Keyboard", "Plays alongside the controller."}, &config.keyboardEnabled,
                             byDefault.keyboardEnabled);
    {
        // Any of them, each one connected, none. Identical controllers share
        // a GUID, so the device in use is what marks the choice, and the pick
        // remembers the device.
        std::vector<std::string> names{"Any connected controller"};
        for (const auto &controller : controllers)
            names.push_back(controller.name);
        names.push_back("No controller");
        std::vector<const char *> labels;
        for (const std::string &name : names)
            labels.push_back(name.c_str());
        const int last = static_cast<int>(names.size()) - 1;
        int index = config.controllers == gfx::ControllerSelection::Any    ? 0
                    : config.controllers == gfx::ControllerSelection::None ? last
                                                                           : -1;
        if (index < 0)
            for (size_t one = 0; one < controllers.size() && index < 0; ++one)
                if (controllers[one].active)
                    index = static_cast<int>(one) + 1;
        const std::string missing = config.controllerName + " (not connected)";
        // What is plugged in, and what of it plays.
        std::string help = "Which controller plays the game.";
        for (const auto &controller : controllers) {
            help += "\n" + controller.name + ": " + (controller.active ? "in use" : "not used");
            if (controller.batteryPercent >= 0 && (controller.power == SDL_POWERSTATE_ON_BATTERY ||
                                                   controller.power == SDL_POWERSTATE_CHARGING))
                help += ", battery " + percent(controller.batteryPercent);
        }
        if (controllers.empty())
            help += "\nNone connected. Plug one in or pair it; it is picked up at once.";
        if (m_rows.choice({"Controller", help.c_str()}, &index, labels.data(), last + 1, 0, nullptr,
                          index < 0 ? missing.c_str() : nullptr)) {
            if (index == 0) {
                config.controllers = gfx::ControllerSelection::Any;
            } else if (index == last) {
                config.controllers = gfx::ControllerSelection::None;
            } else if (index > 0) {
                const auto &controller = controllers[static_cast<size_t>(index) - 1u];
                config.controllers = gfx::ControllerSelection::One;
                config.controllerGuid = controller.guid;
                config.controllerSerial = controller.serial;
                config.controllerName = controller.name;
                config.controllerInstance = controller.id;
            }
            changed = true;
        }
    }

    m_rows.section("Sticks and triggers");
    const auto share = [&](const RowText &text, float &value, RowList::Range range) {
        int now = static_cast<int>(std::lround(value * 100.0f));
        range.text = percent;
        if (m_rows.number(text, &now, range)) {
            value = static_cast<float>(now) / 100.0f;
            changed = true;
        }
    };
    share({"Stick dead zone", "Ignores the small drift of a worn stick."}, config.stickDeadZone,
          {0, 40, 1, static_cast<int>(std::lround(byDefault.stickDeadZone * 100.0f)), {}});
    share({"Trigger threshold", "How far L2 and R2 travel before they count as pressed."}, config.triggerThreshold,
          {5, 90, 1, static_cast<int>(std::lround(byDefault.triggerThreshold * 100.0f)), {}});
    if (m_rows.restoring()) {
        config.controller = byDefault.controller;
        config.keyboard = byDefault.keyboard;
        changed = true;
    }
    if (changed)
        setPadConfig(config);

    m_rows.section("Buttons");
    static constexpr const char *kDevices[] = {"Controller", "Keyboard"};
    if (!m_bindingsPicked)
        m_keyboardBindings = controllers.empty() && m_settings.pad.keyboardEnabled;
    int device = m_keyboardBindings ? 1 : 0;
    if (m_rows.choice({"Bindings of", "Whose buttons the table under this shows."}, &device, kDevices, 2, -1))
        showBindings(device == 1);
    drawBindingTable(m_keyboardBindings);
    if (m_rows.action({m_keyboardBindings ? "Restore the default keys" : "Restore the default buttons",
                       "Every binding of the table above goes back to how it came. Asks first."}))
        m_bindingsAsk = true;
}

void Overlay::drawBindingTable(bool keyboard) {
    const SDL_GamepadType type = displayedControllerType();
    const float chip = std::floor(em(1.6f));
    const gfx::PadConfig byDefault = gfx::PadConfig::defaults();
    PadInput chosen = PadInput::Count;
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(em(0.6f), em(0.3f)));
    if (ImGui::BeginTable(keyboard ? "##keys" : "##buttons", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_PadOuterX)) {
        ImGui::TableSetupColumn("PS2", ImGuiTableColumnFlags_WidthStretch, 1.25f);
        ImGui::TableSetupColumn(keyboard ? "Key" : "Button", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Alternate", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, color(palette::kTextMuted));
        ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, IM_COL32_BLACK_TRANS);
        // Titles, not items: the cursor of the keys goes past them.
        ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
        for (int column = 0; column < 3; ++column) {
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(ImGui::TableGetColumnName(column));
        }
        ImGui::PopStyleColor(2);
        for (size_t index = 0; index < gfx::kPadInputCount; ++index) {
            const auto input = static_cast<PadInput>(index);
            ImGui::TableNextRow(ImGuiTableRowFlags_None, chip + em(0.6f));
            ImGui::TableNextColumn();
            ImDrawList *list = ImGui::GetWindowDrawList();
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const ImVec2 name = ImGui::CalcTextSize(gfx::padInputName(input));
            ImGui::Dummy(ImVec2(chip + em(0.6f) + name.x, chip));
            drawPadGlyph(list, input, ImVec2(at.x + chip * 0.5f, at.y + chip * 0.5f), chip * 0.9f);
            list->AddText(ImVec2(at.x + chip + em(0.6f), std::floor(at.y + (chip - name.y) * 0.5f)), palette::kText,
                          gfx::padInputName(input));

            for (int slot = 0; slot < static_cast<int>(gfx::kBindingSlots); ++slot) {
                ImGui::TableNextColumn();
                const gfx::PadBinding binding = m_settings.pad.slots(input, keyboard)[slot];
                const gfx::PadBinding original = byDefault.slots(input, keyboard)[slot];
                ImGui::PushID(static_cast<int>(index * gfx::kBindingSlots + slot));
                const ImVec2 cell = ImGui::GetCursorScreenPos();
                const float width = ImGui::GetContentRegionAvail().x;
                ImGui::PushStyleColor(ImGuiCol_NavCursor, IM_COL32_BLACK_TRANS);
                if (ImGui::InvisibleButton("##bind", ImVec2(width, chip), ImGuiButtonFlags_EnableNav))
                    beginBindingCapture(input, keyboard, slot);
                ImGui::PopStyleColor();
                const bool selected = m_rows.selectedItem();
                const std::string clash = conflictWith(m_settings.pad, input, keyboard, binding);
                if (selected) {
                    chosen = input;
                    RowInfo info;
                    info.kind = RowInfo::Kind::Binding;
                    info.label = gfx::padInputName(input);
                    info.help = bindingLabel(binding, type) +
                                (displayedPad() == PadLook::PlayStation2
                                     ? ". Choose it to press another; the pad drawn here lights up with what the game would read."
                                     : ". Choose it to press another; the controller drawn here lights up with what you press.");
                    if (!clash.empty())
                        info.help += "\nAlso bound to " + clash + ".";
                    info.byDefault = original.bound() ? bindingLabel(original, type) : "None";
                    info.atDefault = binding == original;
                    m_rows.describe(std::move(info));
                    // X (Square) or Delete clears it; Y, R or a right-click
                    // gives it its default.
                    const bool clear = ImGui::IsItemFocused() && (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false) ||
                                                                 ImGui::IsKeyPressed(ImGuiKey_Delete, false) ||
                                                                 ImGui::IsKeyPressed(ImGuiKey_Backspace, false));
                    if (clear || m_rows.wantsDefault()) {
                        gfx::PadConfig config = m_settings.pad;
                        config.slots(input, keyboard)[slot] = clear ? gfx::PadBinding{} : original;
                        setPadConfig(config);
                    }
                    list->AddRectFilled(ImVec2(cell.x - em(0.3f), cell.y - em(0.2f)),
                                        ImVec2(cell.x + width, cell.y + chip + em(0.2f)),
                                        withAlpha(palette::kGold, 0.3f), em(0.42f));
                    list->AddRect(ImVec2(cell.x - em(0.3f), cell.y - em(0.2f)),
                                  ImVec2(cell.x + width, cell.y + chip + em(0.2f)), palette::kGold, em(0.42f),
                                  std::max(1.0f, em(0.08f)));
                }
                drawBindingChip(list, binding, type, ImVec2(cell.x + em(0.2f), cell.y), chip,
                                binding.bound() ? 1.0f : 0.7f);
                if (!clash.empty()) {
                    const float x = cell.x + em(0.2f) + bindingChipWidth(binding, type, chip) + em(0.7f);
                    drawIcon(list, Icon::Warning, ImVec2(x, cell.y + chip * 0.5f), em(0.95f), palette::kWarn);
                }
                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    }
    ImGui::PopStyleVar();
    m_hoveredInput = chosen;
    ImGui::Dummy(ImVec2(0.0f, em(0.4f)));
}

void Overlay::drawAbout() {
    centerNextWindow();
    ImGui::SetNextWindowSize(ImVec2(std::min(ImGui::GetMainViewport()->WorkSize.x - em(2.0f), em(31.0f)), 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em(1.4f), em(1.2f)));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, palette::kWindowSolid);
    const bool visible = beginWindow("##about", nullptr, kDialogFlags & ~ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleColor();
    if (visible) {
        const IconRoom room = iconRoom(em(3.0f));
        ImGui::SameLine(0.0f, em(0.9f));
        ImGui::BeginGroup();
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.6f);
        ImGui::TextUnformatted("Rogue Galaxy Recompiled");
        const float titleMiddle = lastItemMiddle();
        ImGui::PopFont();
        if (m_host.revision.empty())
            mutedText("Version %s", m_host.version.c_str());
        else
            mutedText("Version %s (%s)", m_host.version.c_str(), m_host.revision.c_str());
        const auto newer = m_host.newerRelease ? m_host.newerRelease() : std::pair<std::string, std::string>{};
        if (!newer.first.empty())
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::kGold), "Version %s is out",
                               newer.first.c_str());
        ImGui::EndGroup();
        drawIconBeside(room, Icon::Disc, palette::kGold);
        if (closeButtonBeside("##close", room.pos.y, titleMiddle))
            m_aboutOpen = false;
        ImGui::Dummy(ImVec2(0.0f, em(0.3f)));
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted("A native PC port of Rogue Galaxy, made by statically recompiling the PlayStation 2 "
                               "game. It plays from your own copy of the game.");
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0.0f, em(0.3f)));
        if (beginSettings("about")) {
            settingRow("Renderer");
            ImGui::Text("SDL GPU (%s)", m_backend.driverName().c_str());
            settingRow("Internal resolution");
            ImGui::Text("%ux", m_backend.activeResolutionScale());
            const int sdl = SDL_GetVersion();
            settingRow("Built with");
            ImGui::Text("SDL %d.%d.%d, Dear ImGui %s", SDL_VERSIONNUM_MAJOR(sdl), SDL_VERSIONNUM_MINOR(sdl),
                        SDL_VERSIONNUM_MICRO(sdl), IMGUI_VERSION);
            settingRow("Recompiler");
            ImGui::TextUnformatted("PS2Recomp");
            endSettings();
        }
        ImGui::Dummy(ImVec2(0.0f, em(0.3f)));
        if (!newer.first.empty()) {
            if (iconButton(("Get version " + newer.first).c_str(), Icon::Link, true))
                SDL_OpenURL(newer.second.c_str());
            ImGui::SameLine();
        }
        if (iconButton("Project page", Icon::Link, newer.first.empty()))
            SDL_OpenURL(kProjectUrl);
        ImGui::SameLine();
        if (iconButton("Report a problem", Icon::Warning))
            SDL_OpenURL(kIssuesUrl);
        ImGui::Dummy(ImVec2(0.0f, em(0.2f)));
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.84f);
        ImGui::PushTextWrapPos(0.0f);
        mutedText("%s", "Rogue Galaxy is a trademark of Sony Interactive Entertainment. This project is not "
                        "affiliated with Sony or Level-5, and includes nothing from the game.");
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void Overlay::drawShortcuts() {
    centerNextWindow();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em(1.4f), em(1.2f)));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, palette::kWindowSolid);
    const bool visible = beginWindow("##shortcuts", nullptr, kDialogFlags);
    ImGui::PopStyleColor();
    if (visible) {
        dialogHeader(Icon::Keyboard, "Shortcuts", &m_shortcutsOpen);
        // Side by side where they fit: one under the other they are higher
        // than a 720-line window.
        const bool beside = ImGui::GetMainViewport()->WorkSize.x >= em(54.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(em(0.4f), em(0.12f)));
        const auto heading = [](const char *title) {
            ImGui::PushStyleColor(ImGuiCol_Text, palette::kSection);
            ImGui::TextUnformatted(title);
            ImGui::PopStyleColor();
        };
        ImGui::BeginGroup();
        heading("Keyboard");
        if (ImGui::BeginTable("##keys", 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoHostExtendX)) {
            ImGui::TableSetupColumn("keys", ImGuiTableColumnFlags_WidthFixed, em(7.5f));
            ImGui::TableSetupColumn("what", ImGuiTableColumnFlags_WidthFixed, em(15.0f));
            static constexpr const char *kF1[] = {"F1"}, *kF2[] = {"F2"}, *kF3[] = {"F3"}, *kF4[] = {"F4"},
                                        *kFullscreen[] = {"F11", "Alt+Enter"}, *kF12[] = {"F12"},
                                        *kShiftF12[] = {"Shift", "F12"}, *kEsc[] = {"Esc"},
                                        *kPages[] = {"Q", "E"}, *kReset[] = {"R"};
            shortcutRow(kF1, 1, "Open or close the menu");
            if (canPause())
                shortcutRow(kF2, 1, "Pause or resume");
            shortcutRow(kF3, 1, "Show the frame rate");
            if (canChangeSpeed())
                shortcutRow(kF4, 1, "Fast-forward");
            // The game's own keys (Rogue Galaxy: added; F6, the free camera).
            for (const HostServices::Shortcut &shortcut : m_host.gameShortcuts) {
                if (!shortcut.listed)
                    continue;
                const char *const keys[] = {SDL_GetScancodeName(shortcut.key)};
                shortcutRow(keys, 1, shortcut.what.c_str());
            }
            shortcutRow(kFullscreen, 2, "Fullscreen", "/");
            shortcutRow(kF12, 1, "Take screenshot");
            shortcutRow(kShiftF12, 2, "Screenshot with the menu");
            shortcutRow(kPages, 2, "Previous and next page", "/");
            shortcutRow(kReset, 1, "Back to the default");
            shortcutRow(kEsc, 1, "Back to the game");
            ImGui::EndTable();
        }
        ImGui::EndGroup();
        if (beside)
            ImGui::SameLine(0.0f, em(1.5f));
        ImGui::BeginGroup();
        heading("Controller");
        if (ImGui::BeginTable("##pad", 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoHostExtendX)) {
            ImGui::TableSetupColumn("keys", ImGuiTableColumnFlags_WidthFixed, em(7.5f));
            ImGui::TableSetupColumn("what", ImGuiTableColumnFlags_WidthFixed, em(15.0f));
            // As the controller in hand names them, as along the menu's edges.
            const SDL_GamepadType type = displayedControllerType();
            const float height = std::floor(em(1.45f));
            const auto row = [&](std::initializer_list<SDL_GamepadButton> buttons, const char *joiner, const char *what) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                bool first = true;
                for (const SDL_GamepadButton button : buttons) {
                    if (!std::exchange(first, false)) {
                        ImGui::SameLine(0.0f, em(0.3f));
                        ImGui::AlignTextToFramePadding();
                        mutedText("%s", joiner);
                        ImGui::SameLine(0.0f, em(0.3f));
                    }
                    const gfx::PadBinding binding = gfx::PadBinding::button(button);
                    const ImVec2 at = ImGui::GetCursorScreenPos();
                    const float frame = ImGui::GetFrameHeight();
                    drawBindingChip(ImGui::GetWindowDrawList(), binding, type,
                                    ImVec2(at.x, std::floor(at.y + (frame - height) * 0.5f)), height);
                    ImGui::Dummy(ImVec2(bindingChipWidth(binding, type, height), frame));
                }
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(what);
            };
            if (m_host.steamDeck || m_settings.backStartOpensMenu)
                row({SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_START}, "+", "Open or close the menu");
            if (!m_host.steamDeck)
                row({SDL_GAMEPAD_BUTTON_GUIDE}, "", "Open or close the menu");
            row({SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}, "/", "Previous and next page");
            row({SDL_GAMEPAD_BUTTON_EAST}, "", "Back to the game");
            row({SDL_GAMEPAD_BUTTON_NORTH}, "", "Back to the default");
            row({SDL_GAMEPAD_BUTTON_WEST}, "", "Clear a binding (Controls)");
            ImGui::EndTable();
        }
        ImGui::EndGroup();
        ImGui::PopStyleVar();
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

// What the game opened, newest first: a window for people who change its
// files (Rogue Galaxy: added). It stays on screen with the menu closed and
// works the same then with the mouse, handleEvent() keeping its clicks and
// wheel from the game; but its filter is typed into with the menu open only,
// it takes no keys or pad then (Space and Enter are the game's), and nothing
// while the mouse camera holds the mouse (an unseen cursor).
void Overlay::drawFiles() {
    m_host.openedFiles(m_filesVersion, m_files);
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    const ImVec2 size(std::min(em(54.0f), viewport->WorkSize.x - em(1.6f)),
                      std::min(em(26.0f), viewport->WorkSize.y - em(1.6f)));
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - size.x - em(0.8f),
                                   viewport->WorkPos.y + em(0.8f)),
                            ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(size, ImGuiCond_FirstUseEver);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;
    const bool mouseHeld = m_window != nullptr && SDL_GetWindowRelativeMouseMode(m_window);
    if (!m_menuOpen)
        flags |= ImGuiWindowFlags_NoNav;
    if (!m_menuOpen && mouseHeld)
        flags |= ImGuiWindowFlags_NoInputs;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em(1.0f), em(0.8f)));
    // Opaque over the menu, whose own text would show through.
    ImGui::PushStyleColor(ImGuiCol_WindowBg, m_menuOpen ? palette::kWindowSolid : palette::kWindow);
    const bool visible = beginWindow("##files", nullptr, flags);
    ImGui::PopStyleColor();
    if (visible) {
        const bool inputs = m_menuOpen || !mouseHeld;
        dialogHeader(Icon::Folder, "File log", m_menuOpen ? &m_filesOpen : nullptr);
        // The rows shown, newest first: by name, each name's last open.
        const std::string filter = m_filesFilter;
        std::vector<const OpenedFile *> rows;
        std::unordered_set<std::string> named;
        for (auto file = m_files.rbegin(); file != m_files.rend(); ++file) {
            if (!m_filesSizes && file->how == "size")
                continue;
            if (!filter.empty() && file->path.find(filter) == std::string::npos &&
                file->renamed.find(filter) == std::string::npos && file->source.find(filter) == std::string::npos &&
                file->how.find(filter) == std::string::npos)
                continue;
            if (m_filesByName && !named.insert(file->path).second)
                continue;
            rows.push_back(&*file);
        }
        const auto sizeText = [](const OpenedFile &file) {
            return file.size >= 0 ? std::to_string(file.size) : std::string();
        };
        const auto sectorText = [](const OpenedFile &file) {
            return file.inArchive ? std::to_string(file.sector) : std::string();
        };
        const auto timesText = [](const OpenedFile &file) {
            return file.times > 0 ? std::to_string(file.times) : std::string();
        };
        const auto line = [&](const OpenedFile &file) {
            char seconds[32];
            std::snprintf(seconds, sizeof(seconds), "%.2f", file.seconds);
            return std::string(seconds) + "\t" + file.how + "\t" + file.device + "\t" + file.path + "\t" +
                   file.renamed + "\t" + sizeText(file) + "\t" + file.source + "\t" + sectorText(file) + "\t" +
                   timesText(file) + "\n";
        };
        static constexpr const char *kHeader = "seconds\thow\tdevice\tpath\tfound as\tbytes\tsource\tsector\ttimes\n";
        if (inputs) {
            // Typed into with the menu open only: the game reads the keys
            // otherwise. Let go of if the menu closed while typing.
            if (!m_menuOpen && ImGui::GetActiveID() == ImGui::GetID("##filter"))
                ImGui::ClearActiveID();
            ImGui::BeginDisabled(!m_menuOpen);
            ImGui::SetNextItemWidth(em(14.0f));
            ImGui::InputTextWithHint("##filter", m_menuOpen ? "Filter (part of a name)" : "Filter: F1 to type",
                                     m_filesFilter, sizeof(m_filesFilter));
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (iconButton("Copy", Icon::Copy)) {
                std::string text = kHeader;
                for (const OpenedFile *file : rows)
                    text += line(*file);
                ImGui::SetClipboardText(text.c_str());
                notify("Copied the files shown", Icon::Copy);
            }
            ImGui::SameLine();
            if (m_host.clearOpenedFiles && iconButton("Clear", Icon::Reset))
                m_host.clearOpenedFiles();
            const auto labelledToggle = [](const char *id, const char *label, bool *value) {
                ImGui::SameLine();
                toggle(id, value);
                ImGui::SameLine();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(label);
            };
            labelledToggle("##byname", "By name", &m_filesByName);
            labelledToggle("##sizes", "Size checks", &m_filesSizes);
        }
        mutedText("%zu %s. %s", rows.size(), m_filesByName ? "files, each by its last open" : "opened, newest first",
                  inputs ? "Click a row to copy it; Copy takes the whole list." : "F1 to scroll and copy.");
        ImGuiTableFlags tableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
                                     ImGuiTableFlags_SizingFixedFit;
        if (inputs)
            tableFlags |= ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable;
        if (ImGui::BeginTable("##files", 7, tableFlags,
                              ImVec2(0.0f, inputs ? std::max(ImGui::GetContentRegionAvail().y, em(6.0f)) : 0.0f))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Seconds", ImGuiTableColumnFlags_WidthFixed, em(4.5f));
            ImGui::TableSetupColumn("File", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Bytes", ImGuiTableColumnFlags_WidthFixed, em(5.0f));
            ImGui::TableSetupColumn("From", ImGuiTableColumnFlags_WidthFixed, em(7.5f));
            ImGui::TableSetupColumn("Sector", ImGuiTableColumnFlags_WidthFixed, em(4.5f));
            ImGui::TableSetupColumn("How", ImGuiTableColumnFlags_WidthFixed, em(3.5f));
            ImGui::TableSetupColumn("Times", ImGuiTableColumnFlags_WidthFixed, em(3.0f));
            ImGui::TableHeadersRow();
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(rows.size()));
            while (clipper.Step()) {
                for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                    const OpenedFile &file = *rows[static_cast<size_t>(row)];
                    const bool missing = file.size < 0 && file.source == "missing";
                    const bool ours = !missing && file.inArchive && file.source.rfind("DATA", 0) != 0;
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    // Keyed by the open, not by the row: with the menu closed the game runs, and a
                    // new open at the top between a press and its release moves every row down.
                    ImGui::PushID(static_cast<int>(file.number));
                    char seconds[32];
                    std::snprintf(seconds, sizeof(seconds), "%.1f", file.seconds);
                    if (inputs) {
                        ImGui::PushStyleColor(ImGuiCol_Text, palette::kTextMuted);
                        if (ImGui::Selectable(seconds, false, ImGuiSelectableFlags_SpanAllColumns)) {
                            ImGui::SetClipboardText((kHeader + line(file)).c_str());
                            notify("Copied " + file.path, Icon::Copy);
                        }
                        ImGui::PopStyleColor();
                    } else {
                        mutedText("%s", seconds);
                    }
                    ImGui::PopID();
                    ImGui::TableNextColumn();
                    ImGui::TextColored(color(missing ? palette::kBad : palette::kText), "%s", file.path.c_str());
                    if (!file.renamed.empty()) {
                        ImGui::SameLine();
                        mutedText("as %s", file.renamed.c_str());
                    }
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(sizeText(file).c_str());
                    ImGui::TableNextColumn();
                    ImGui::TextColored(color(missing ? palette::kBad : ours ? palette::kSky : palette::kTextMuted), "%s",
                                       file.source.c_str());
                    ImGui::TableNextColumn();
                    mutedText("%s", sectorText(file).c_str());
                    ImGui::TableNextColumn();
                    mutedText("%s", file.how.c_str());
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(timesText(file).c_str());
                }
            }
            ImGui::EndTable();
        }
        // Also while one of its items is held or dragged (a row, the scrollbar, a column's border, its
        // edge), when IsWindowHovered() alone says no, even with the mouse outside it by then.
        const ImGuiContext &g = *ImGui::GetCurrentContext();
        const bool holding = g.ActiveId != 0 && g.ActiveIdWindow != nullptr &&
                             g.ActiveIdWindow->RootWindow == ImGui::GetCurrentWindow()->RootWindow;
        m_filesHovered = !m_menuOpen && inputs &&
                         (holding || ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows |
                                                            ImGuiHoveredFlags_AllowWhenBlockedByActiveItem));
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace dq8::ui
