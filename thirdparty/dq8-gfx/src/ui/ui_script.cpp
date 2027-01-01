// RG_UI_SCRIPT drives the menu as RG_INPUT drives the pad: a file or text of
// "<guest-frame> <command> [arguments]", '#' comments, ';' between entries.
// "<seconds>s" times an entry by the wall clock, which pauses do not stop.
// The commands are the names runStep() matches below.
#include "ui/ui_overlay.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <vector>

namespace dq8::ui {
namespace {
std::string joined(const std::vector<std::string> &words) {
    std::string text;
    for (const auto &word : words)
        text += (text.empty() ? "" : " ") + word;
    return text;
}

template <typename T, size_t N>
bool pick(const std::string &name, const char *const (&names)[N], const T (&values)[N], T &out) {
    for (size_t index = 0; index < N; ++index)
        if (name == names[index]) {
            out = values[index];
            return true;
        }
    return false;
}
} // namespace

void Overlay::loadScript() {
    const char *value = std::getenv("RG_UI_SCRIPT");
    if (!value || !*value)
        return;
    std::string text = value;
    if (std::ifstream file(value); file) {
        std::ostringstream contents;
        contents << file.rdbuf();
        text = contents.str();
    }
    std::replace(text.begin(), text.end(), ';', '\n');
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);) {
        line = line.substr(0, line.find('#'));
        std::istringstream words(line);
        std::string when;
        ScriptStep step;
        if (!(words >> when >> step.command))
            continue;
        if (when.back() == 's')
            step.seconds = std::atof(when.c_str());
        else
            step.frame = std::strtoull(when.c_str(), nullptr, 10);
        for (std::string word; words >> word;)
            step.arguments.push_back(word);
        m_script.push_back(std::move(step));
    }
    m_scriptStart = now();
    std::fprintf(stderr, "[ui] RG_UI_SCRIPT: %zu steps\n", m_script.size());
}

void Overlay::runScript() {
    if (m_script.empty())
        return;
    const uint64_t frame = m_host.guestFrame ? m_host.guestFrame() : m_presents;
    const double seconds = now() - m_scriptStart;
    // In written order among those due, so a script reads top to bottom.
    for (ScriptStep &step : m_script) {
        if (step.done || (step.seconds >= 0.0 ? step.seconds > seconds : step.frame > frame))
            continue;
        step.done = true;
        runStep(step, frame);
    }
}

void Overlay::runStep(const ScriptStep &step, uint64_t frame) {
    const std::string &command = step.command;
    const std::string first = step.arguments.empty() ? std::string() : step.arguments.front();
    const bool on = first != "off";
    std::fprintf(stderr, "[ui] script frame %llu, %.1f s: %s %s\n", static_cast<unsigned long long>(frame),
                 now() - m_scriptStart, command.c_str(), joined(step.arguments).c_str());
    static constexpr const char *kPages[] = {"display", "graphics", "camera", "hud", "gameplay",
                                             "battles", "controls", "sound",  "system"};
    static constexpr SettingsPage kPageValues[] = {
        SettingsPage::Display, SettingsPage::Graphics, SettingsPage::Camera,   SettingsPage::Hud,   SettingsPage::Gameplay,
        SettingsPage::Battles, SettingsPage::Controls, SettingsPage::Sound,    SettingsPage::System};
    static constexpr const char *kAspects[] = {"auto", "4:3", "16:9", "native", "stretch"};
    static constexpr gfx::SdlGpuAspect kAspectValues[] = {gfx::SdlGpuAspect::Auto, gfx::SdlGpuAspect::Standard,
                                                          gfx::SdlGpuAspect::Wide, gfx::SdlGpuAspect::Native,
                                                          gfx::SdlGpuAspect::Stretch};
    static constexpr const char *kFilters[] = {"sharp", "smooth", "nearest", "fsr"};
    static constexpr gfx::SdlGpuFilter kFilterValues[] = {gfx::SdlGpuFilter::Sharp, gfx::SdlGpuFilter::Smooth,
                                                          gfx::SdlGpuFilter::Nearest, gfx::SdlGpuFilter::Fsr};
    static constexpr const char *kSides[] = {"black", "blurred", "image"};
    static constexpr gfx::SdlGpuSides kSidesValues[] = {gfx::SdlGpuSides::Black, gfx::SdlGpuSides::Blurred,
                                                        gfx::SdlGpuSides::Image};
    SettingsPage page{};
    // Settings the script changes are saved as the menu's own changes are.
    static constexpr const char *kSaved[] = {"aspect", "filter", "sides", "integer", "scale", "fps", "speed"};
    if (std::find(std::begin(kSaved), std::end(kSaved), command) != std::end(kSaved))
        markDirty();
    if (command == "menu") {
        setMenuOpen(on);
    } else if (command == "settings" && pick(first, kPages, kPageValues, page)) {
        openSettings(page);
    } else if (command == "bindings") {
        showBindings(first == "keyboard");
    } else if (command == "about") {
        openAbout();
    } else if (command == "shortcuts") {
        openShortcuts();
    } else if (command == "files") {
        // "files byname" opens it with one row a name.
        m_filesOpen = on;
        m_filesByName = first == "byname";
    } else if (command == "pad") {
        // The menu as a controller player sees it, hints and all.
        m_lastInputPad = on;
    } else if (command == "press") {
        // "press a": the menu's cursor as a controller moves it,
        // SDL's names (dpdown, leftshoulder, a...), let go after two frames,
        // or after the number of frames given ("press dpleft 60").
        const SDL_GamepadButton button = SDL_GetGamepadButtonFromString(first.c_str());
        m_lastInputPad = true;
        const int frames = step.arguments.size() > 1 ? std::atoi(step.arguments[1].c_str()) : 2;
        m_scriptButtons.emplace_back(button, m_presents + static_cast<uint64_t>(std::max(frames, 1)));
    } else if (command == "mouse") {
        // "mouse X Y [click|right|down|up]", in the window's pixels.
        const auto number = [&](size_t at) {
            return step.arguments.size() > at ? static_cast<float>(std::atof(step.arguments[at].c_str())) : 0.0f;
        };
        const std::string what = step.arguments.size() > 2 ? step.arguments[2] : "";
        SDL_Event event{};
        event.type = SDL_EVENT_MOUSE_MOTION;
        event.motion.windowID = m_window ? SDL_GetWindowID(m_window) : 0;
        event.motion.x = number(0);
        event.motion.y = number(1);
        SDL_PushEvent(&event);
        const auto button = [&](bool down) {
            SDL_Event press{};
            press.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
            press.button.windowID = event.motion.windowID;
            press.button.button = what == "right" ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
            press.button.down = down;
            press.button.x = event.motion.x;
            press.button.y = event.motion.y;
            SDL_PushEvent(&press);
        };
        if (what == "click" || what == "right" || what == "down")
            button(true);
        if (what == "click" || what == "right" || what == "up")
            button(false);
    } else if (command == "capture") {
        for (size_t input = 0; input < gfx::kPadInputCount; ++input)
            if (first == gfx::padInputKey(static_cast<gfx::PadInput>(input)))
                beginBindingCapture(static_cast<gfx::PadInput>(input),
                                    step.arguments.size() > 1 && step.arguments[1] == "keyboard", 0);
    } else if (command == "aspect" && pick(first, kAspects, kAspectValues, m_settings.display.aspect)) {
        m_backend.setDisplayOptions(m_settings.display);
    } else if (command == "filter" && pick(first, kFilters, kFilterValues, m_settings.display.filter)) {
        m_backend.setDisplayOptions(m_settings.display);
    } else if (command == "sides" && pick(first, kSides, kSidesValues, m_settings.display.sides)) {
        m_backend.setDisplayOptions(m_settings.display);
    } else if (command == "integer") {
        m_settings.display.integerScale = on;
        m_backend.setDisplayOptions(m_settings.display);
    } else if (command == "scale") {
        requestScale(static_cast<uint32_t>(std::clamp(std::atoi(first.c_str()), 1, 8)));
    } else if (command == "fps") {
        m_settings.showFps = on;
    } else if (command == "pause") {
        setUserPaused(on);
    } else if (command == "fastforward") {
        setFastForward(on);
    } else if (command == "speed") {
        m_settings.fastForwardSpeed = static_cast<float>(std::atof(first.c_str()));
        if (m_fastForward && m_host.setSpeed)
            m_host.setSpeed(m_settings.fastForwardSpeed);
    } else if (command == "fullscreen") {
        setFullscreen(on);
    } else if (command == "key") {
        // "key held NAME" repeats before it is let go, as a key held does.
        std::vector<std::string> name = step.arguments;
        const bool held = first == "held" && name.size() > 1;
        if (held)
            name.erase(name.begin());
        const SDL_Scancode scancode = SDL_GetScancodeFromName(joined(name).c_str());
        for (int part = held ? 0 : 2; part < 4; ++part) {
            // The first press, two repeats (or the one press), the release.
            const bool down = part < 3;
            SDL_Event event{};
            event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            event.key.windowID = m_window ? SDL_GetWindowID(m_window) : 0;
            event.key.scancode = scancode;
            event.key.key = SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false);
            event.key.down = down;
            event.key.repeat = held && (part == 1 || part == 2);
            SDL_PushEvent(&event);
        }
    } else if (command == "screenshot") {
        takeScreenshot(first == "menu");
    } else if (command == "notify") {
        // "notify [icon=NAME] text", NAME as iconName() gives it (controls,
        // camera, warning...): the notices the menu shows with those icons,
        // without the device.
        std::vector<std::string> words = step.arguments;
        Icon kind = Icon::Info;
        if (!words.empty() && words.front().rfind("icon=", 0) == 0) {
            const std::string name = words.front().substr(5);
            int index = 0;
            while (index < kIconCount && name != iconName(static_cast<Icon>(index)))
                ++index;
            if (index < kIconCount)
                kind = static_cast<Icon>(index);
            else
                std::fprintf(stderr, "[ui] RG_UI_SCRIPT: no icon '%s', the notice gets info\n", name.c_str());
            words.erase(words.begin());
        }
        // "text | detail" for the second line.
        const std::string all = joined(words);
        const size_t bar = all.find(" | ");
        if (bar == std::string::npos)
            notify(all, kind);
        else
            notify(all.substr(0, bar), kind, 3.0, all.substr(bar + 3));
    } else if (command == "icons") {
        // Every icon, for a screenshot ("icons off" closes it).
        m_iconSheet = on;
    } else if (command == "quit") {
        SDL_Event quit{};
        quit.type = SDL_EVENT_QUIT;
        SDL_PushEvent(&quit);
    } else {
        std::fprintf(stderr, "[ui] RG_UI_SCRIPT: cannot do '%s %s'\n", command.c_str(), joined(step.arguments).c_str());
    }
}

} // namespace dq8::ui
