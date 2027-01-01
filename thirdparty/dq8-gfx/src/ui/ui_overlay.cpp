#include "ui/ui_overlay.h"

#include "gfx/backends/sdlgpu/sdlgpu_input.h"
#include "ui/ui_style.h"
#include "ui/ui_widgets.h"

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlgpu3.h>
#include <imgui_internal.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>

namespace dq8::ui {
namespace {
constexpr double kCaptureSeconds = 6.0;
// Function keys the menu owns; with the game's own (HostServices::
// gameShortcuts: Rogue Galaxy's F6, the free camera), never bound: binding
// one would fight the shortcut.
constexpr SDL_Scancode kMenuKeys[] = {SDL_SCANCODE_F1, SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_F11,
                                      SDL_SCANCODE_F12};

bool reservedKey(SDL_Scancode scancode, const std::vector<HostServices::Shortcut> &game) {
    return std::find(std::begin(kMenuKeys), std::end(kMenuKeys), scancode) != std::end(kMenuKeys) ||
           std::any_of(game.begin(), game.end(),
                       [&](const HostServices::Shortcut &shortcut) { return shortcut.key == scancode; });
}

// The reserved keys as the binding prompt names them, runs of function keys
// shortened: "F1 to F3, F6, F11 and F12".
std::string reservedKeysText(const std::vector<HostServices::Shortcut> &game) {
    std::vector<int> functions;
    std::vector<std::string> others;
    const auto add = [&](SDL_Scancode key) {
        if (key >= SDL_SCANCODE_F1 && key <= SDL_SCANCODE_F12)
            functions.push_back(static_cast<int>(key - SDL_SCANCODE_F1) + 1);
        else
            others.push_back(SDL_GetScancodeName(key));
    };
    for (const SDL_Scancode key : kMenuKeys)
        add(key);
    for (const HostServices::Shortcut &shortcut : game)
        add(shortcut.key);
    std::sort(functions.begin(), functions.end());
    functions.erase(std::unique(functions.begin(), functions.end()), functions.end());
    std::vector<std::string> parts;
    for (size_t first = 0; first < functions.size();) {
        size_t last = first;
        while (last + 1 < functions.size() && functions[last + 1] == functions[last] + 1)
            ++last;
        if (last - first >= 2) {
            parts.push_back("F" + std::to_string(functions[first]) + " to F" + std::to_string(functions[last]));
        } else {
            for (size_t index = first; index <= last; ++index)
                parts.push_back("F" + std::to_string(functions[index]));
        }
        first = last + 1;
    }
    parts.insert(parts.end(), others.begin(), others.end());
    std::string text;
    for (size_t index = 0; index < parts.size(); ++index)
        text += (index == 0 ? "" : index + 1 == parts.size() ? " and " : ", ") + parts[index];
    return text;
}

std::string timestamp() {
    const std::time_t time = std::time(nullptr);
    char text[32] = {};
    std::strftime(text, sizeof(text), "%Y-%m-%d_%H-%M-%S", std::localtime(&time));
    return text;
}

float easeOut(float t) { return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t); }
} // namespace

Overlay::Overlay(gfx::SdlGpuBackend &backend, Settings settings, std::string settingsPath, HostServices host)
    : m_backend(backend), m_settings(std::move(settings)), m_settingsPath(std::move(settingsPath)),
      m_host(std::move(host)) {}

Overlay::~Overlay() {
    for (auto &saver : m_savers)
        saver.thread.join();
    saveIfDirty(true);
    if (!m_context)
        return;
    ImGui::SetCurrentContext(m_context);
    if (m_rendererReady)
        ImGui_ImplSDLGPU3_Shutdown();
    if (m_platformReady)
        ImGui_ImplSDL3_Shutdown();
    m_padPicture.release();
    ImGui::DestroyContext(m_context);
}

double Overlay::now() const {
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

bool Overlay::initialize(SDL_Window *window, SDL_GPUTextureFormat format, std::string &error) {
    m_window = window;
    IMGUI_CHECKVERSION();
    m_context = ImGui::CreateContext();
    ImGui::SetCurrentContext(m_context);
    ImGuiIO &io = ImGui::GetIO();
    // Settings are ours; ImGui keeps no files.
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    // Back never leaves the cursor nowhere: a controller has no mouse to
    // find it again with.
    io.ConfigNavEscapeClearFocusItem = false;
    // Holding X would bring up ImGui's window switcher.
    m_context->ConfigNavWindowingWithGamepad = false;
    m_titleFont = loadFonts();
    if (!ImGui_ImplSDL3_InitForSDLGPU(window)) {
        error = "Dear ImGui could not attach to the window";
        return false;
    }
    m_platformReady = true;
    // No controllers for the backend: feedGamepad() reads them instead.
    ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual, nullptr, 0);
    ImGui_ImplSDLGPU3_InitInfo info;
    info.Device = m_backend.gpuDevice();
    info.ColorTargetFormat = format;
    info.MSAASamples = SDL_GPU_SAMPLECOUNT_1;
    if (!ImGui_ImplSDLGPU3_Init(&info)) {
        error = "Dear ImGui could not create its GPU resources";
        return false;
    }
    m_rendererReady = true;
    updateScale();
    loadScript();
    for (const GameOption &option : m_host.gameOptions)
        if (std::none_of(m_host.gameSections.begin(), m_host.gameSections.end(), [&](const auto &section) {
                return std::find(section.keys.begin(), section.keys.end(), option.key) != section.keys.end();
            }))
            std::fprintf(stderr, "[ui] the option %s is in no section of the menu\n", option.key.c_str());
    // Guide is often the system's (Steam, the Xbox Game Bar), so Back + Start
    // is named first.
    if (m_host.steamDeck)
        notify("Press View + Menu for the menu", Icon::Info, 6.0);
    else if (m_settings.backStartOpensMenu)
        notify("Press F1, or Back + Start on a controller, for the menu", Icon::Info, 6.0);
    else
        notify("Press F1, or Guide on a controller, for the menu", Icon::Info, 6.0);
    return true;
}

void Overlay::applySettings() {
    m_backend.setDisplayOptions(m_settings.display);
    m_backend.padInput().setConfig(m_settings.pad);
    if (m_window && m_window == m_backend.window() && m_settings.fullscreen)
        SDL_SetWindowFullscreen(m_window, true);
    applyVolume();
    applyPause();
    for (const GameOption &option : m_host.gameOptions) {
        if (option.number()) {
            if (m_host.setGameNumber)
                m_host.setGameNumber(option.key, gameNumber(option));
        } else if (m_host.setGameOption && option.remembered) {
            m_host.setGameOption(option.key, gameOption(option));
        }
        if (!m_startCaptured && !option.number())
            m_startOptions[option.key] = gameOption(option);
        if (!m_startCaptured && option.number())
            m_startNumbers[option.key] = gameNumber(option);
    }
    m_startCaptured = true;
}

bool Overlay::waitsForRestart(const GameOption &option) const {
    if (option.number()) {
        const auto found = m_startNumbers.find(option.key);
        return option.restart && found != m_startNumbers.end() && found->second != gameNumber(option);
    }
    const auto found = m_startOptions.find(option.key);
    return option.restart && found != m_startOptions.end() && found->second != gameOption(option);
}

bool Overlay::gameOption(const GameOption &option) const {
    if (!option.remembered)
        return m_host.gameOptionState ? m_host.gameOptionState(option.key) : option.defaultValue;
    const auto found = m_settings.gameOptions.find(option.key);
    return found != m_settings.gameOptions.end() ? found->second : option.defaultValue;
}

void Overlay::setGameOptionValue(const std::string &key, bool on) {
    for (const GameOption &option : m_host.gameOptions) {
        if (option.key != key || option.number())
            continue;
        if (option.remembered) {
            m_settings.gameOptions[key] = on;
            m_settings.gameNumbers.erase(key);
            // The menu's own changes wait for the last of a drag; the others
            // are saved now.
            markDirty();
            saveIfDirty(!m_menuOpen);
        }
        if (m_host.setGameOption)
            m_host.setGameOption(key, on);
    }
}

void Overlay::setGameNumberValue(const std::string &key, int value) {
    for (const GameOption &option : m_host.gameOptions) {
        if (option.key != key || !option.number())
            continue;
        value = option.fit(value);
        m_settings.gameNumbers[key] = value;
        m_settings.gameOptions.erase(key);
        markDirty();
        saveIfDirty(!m_menuOpen);
        if (m_host.setGameNumber)
            m_host.setGameNumber(key, value);
    }
}

int Overlay::gameNumber(const GameOption &option) const {
    const auto found = m_settings.gameNumbers.find(option.key);
    return option.fit(found != m_settings.gameNumbers.end() ? found->second : option.defaultNumber);
}

bool Overlay::capturesInput() const { return m_menuOpen || m_capture.active; }

// Not while the mouse camera holds the mouse, which may have begun since the
// last frame (Rogue Galaxy: added).
bool Overlay::holdsMouse() const {
    return !m_menuOpen && m_filesHovered && !(m_window && SDL_GetWindowRelativeMouseMode(m_window));
}

bool Overlay::wantsFrames() {
    if (!m_context)
        return false;
    // Queued input has to be consumed by a frame, or it replays later.
    const bool scriptWaiting = std::any_of(m_script.begin(), m_script.end(),
                                           [](const ScriptStep &step) { return !step.done && step.seconds >= 0.0; });
    return m_menuOpen || m_capture.active || !m_toasts.empty() || m_settings.showFps ||
           (m_filesOpen && m_host.openedFiles) ||
           m_iconSheet || pausing() || scriptWaiting || !m_context->InputEventsQueue.empty();
}

void Overlay::setMenuOpen(bool open) {
    if (m_menuOpen == open)
        return;
    m_menuOpen = open;
    if (!open) {
        m_aboutOpen = m_shortcutsOpen = false;
        m_capture.active = false;
        m_closePopups = true;
        // Closed, no frame may come to save in.
        saveIfDirty(true);
    } else {
        m_focusPage = true;
        m_rows.waitForRelease();
    }
    applyPause();
}

void Overlay::openSettings(SettingsPage page) {
    setMenuOpen(true);
    m_page = page;
    m_focusPage = true;
}

void Overlay::openAbout() {
    setMenuOpen(true);
    m_aboutOpen = true;
}

void Overlay::openShortcuts() {
    setMenuOpen(true);
    m_shortcutsOpen = true;
}

void Overlay::showBindings(bool keyboard) {
    m_keyboardBindings = keyboard;
    m_bindingsPicked = true;
}

void Overlay::toggleMenu(bool fromController) {
    if (m_menuOpen) {
        setMenuOpen(false);
        return;
    }
    setMenuOpen(true);
    if (fromController)
        m_gamepadNavHeld = true;
}

void Overlay::notify(std::string text, Icon kind, double seconds, std::string detail) {
    if (!m_settings.notifications)
        return;
    for (Toast &toast : m_toasts)
        if ((toast.text == text && toast.detail == detail) || (!detail.empty() && toast.detail == detail)) {
            toast.text = std::move(text);
            toast.icon = kind;
            toast.startedAt = std::max(toast.startedAt, now() - 0.2);
            toast.duration = seconds;
            return;
        }
    if (m_toasts.size() >= 4u)
        m_toasts.erase(m_toasts.begin());
    m_toasts.push_back({std::move(text), std::move(detail), kind, now(), seconds});
}

void Overlay::beginBindingCapture(gfx::PadInput input, bool keyboard, int slot) {
    m_capture = {true, input, keyboard, slot, now()};
}

void Overlay::setUserPaused(bool paused) {
    if (!canPause())
        return;
    m_userPaused = paused;
    applyPause();
}

std::string Overlay::speedLabel(float speed) const {
    if (speed <= 0.0f)
        return "Unlimited";
    char text[16];
    std::snprintf(text, sizeof(text), "%gx", static_cast<double>(speed));
    return text;
}

void Overlay::setFastForward(bool on) {
    if (!canChangeSpeed() || m_fastForward == on)
        return;
    m_fastForward = on;
    m_host.setSpeed(on ? m_settings.fastForwardSpeed : 1.0);
    notify(on ? "Fast-forward: " + speedLabel(m_settings.fastForwardSpeed) : std::string("Normal speed"),
           on ? Icon::Speed : Icon::Play, 1.5);
}

void Overlay::takePadShortcuts() {
    if (m_backend.padInput().takeFastForwards() % 2u != 0u)
        setFastForward(!m_fastForward);
}

std::string Overlay::fastForwardKey() const {
    for (const gfx::PadBinding &binding : m_settings.pad.slots(gfx::PadInput::FastForward, true))
        if (binding.bound())
            return " (" + bindingLabel(binding, SDL_GAMEPAD_TYPE_UNKNOWN) + ")";
    return {};
}

bool Overlay::handleEvent(const SDL_Event &event) {
    if (!m_context)
        return false;
    ImGui::SetCurrentContext(m_context);
    if (m_capture.active && captureEvent(event))
        return true;
    if (m_captureKeyDown != SDL_SCANCODE_UNKNOWN &&
        (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) &&
        event.key.scancode == m_captureKeyDown) {
        if (event.type == SDL_EVENT_KEY_DOWN && event.key.repeat)
            return true;
        m_captureKeyDown = SDL_SCANCODE_UNKNOWN;
        if (event.type == SDL_EVENT_KEY_UP)
            return true;
    }
    if (m_captureMouseDown != 0u) {
        if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == m_captureMouseDown) {
            m_captureMouseDown = 0u;
            return true;
        }
        // Its release went elsewhere (the window lost the focus): nothing
        // to keep from the menu any more.
        if ((SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_MASK(m_captureMouseDown)) == 0u)
            m_captureMouseDown = 0u;
    }
    switch (event.type) {
    case SDL_EVENT_GAMEPAD_ADDED: {
        const char *name = SDL_GetGamepadNameForID(event.gdevice.which);
        m_controllerNames.emplace_back(event.gdevice.which, name ? name : "Controller");
        notify("Controller connected", Icon::Controls, 3.0, m_controllerNames.back().second);
        break;
    }
    case SDL_EVENT_GAMEPAD_REMOVED: {
        const auto it = std::find_if(m_controllerNames.begin(), m_controllerNames.end(),
                                     [&](const auto &entry) { return entry.first == event.gdevice.which; });
        if (it != m_controllerNames.end()) {
            notify("Controller disconnected", Icon::Warning, 3.0, it->second);
            m_controllerNames.erase(it);
        }
        break;
    }
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        m_windowFocused = event.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
        applyVolume();
        applyPause();
        break;
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_MOVED:
    case SDL_EVENT_WINDOW_MAXIMIZED:
    case SDL_EVENT_WINDOW_RESTORED:
        if (m_window && event.window.windowID == SDL_GetWindowID(m_window))
            rememberWindow(event.window);
        break;
    case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
    case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN: {
        const bool fullscreen = event.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN;
        if (m_settings.fullscreen != fullscreen) {
            m_settings.fullscreen = fullscreen;
            markDirty();
        }
        break;
    }
    case SDL_EVENT_MOUSE_MOTION:
        m_lastMouseMotion = now();
        m_lastInputPad = false;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        m_lastInputPad = false;
        break;
    // Back (Esc, B) reaches ImGui like any key, and drawFrame() takes it
    // from there, knowing where the cursor was.
    case SDL_EVENT_KEY_DOWN:
        m_lastInputPad = false;
        if (!event.key.repeat && hotkey(event.key))
            return true;
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        m_lastInputPad = true;
        if (gamepadShortcut(event.gbutton))
            return true;
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (std::abs(static_cast<int>(event.gaxis.value)) > 16000)
            m_lastInputPad = true;
        break;
    default:
        break;
    }
    // Over System > File log with the menu closed, a click or the wheel is
    // the window's alone: the game's menus would take it as a press
    // (Rogue Galaxy: added).
    const bool files =
        holdsMouse() && (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_WHEEL);
    ImGui_ImplSDL3_ProcessEvent(&event);
    return files;
}

bool Overlay::hotkey(const SDL_KeyboardEvent &key) {
    const bool shift = (key.mod & SDL_KMOD_SHIFT) != 0;
    const bool alt = (key.mod & SDL_KMOD_ALT) != 0;
    // Fast-forward's keys, bound in Controls. Over the menu, where the others
    // move and choose, a function key alone. Never Alt+F4 or Alt+Enter, which
    // are the window's; Alt itself may be the key.
    const bool windows = alt && (key.scancode == SDL_SCANCODE_F4 || key.scancode == SDL_SCANCODE_RETURN);
    const gfx::PadBindingSlots &fast = m_settings.pad.slots(gfx::PadInput::FastForward, true);
    if (!windows && canChangeSpeed() &&
        std::find(fast.begin(), fast.end(), gfx::PadBinding::key(key.scancode)) != fast.end() &&
        (!m_menuOpen || (key.scancode >= SDL_SCANCODE_F1 && key.scancode <= SDL_SCANCODE_F12))) {
        setFastForward(!m_fastForward);
        return m_menuOpen;
    }
    switch (key.scancode) {
    case SDL_SCANCODE_F1:
        toggleMenu(false);
        return true;
    case SDL_SCANCODE_F2:
        if (!canPause())
            return false;
        setUserPaused(!m_userPaused);
        return true;
    case SDL_SCANCODE_F3:
        m_settings.showFps = !m_settings.showFps;
        markDirty();
        return true;
    case SDL_SCANCODE_F11:
        setFullscreen(!m_settings.fullscreen);
        return true;
    case SDL_SCANCODE_F12:
        takeScreenshot(shift);
        return true;
    case SDL_SCANCODE_RETURN:
        if (!alt)
            return false;
        // Enter may be bound to the pad; keep the held key from reaching it.
        m_backend.padInput().suppressHeld();
        setFullscreen(!m_settings.fullscreen);
        return true;
    default:
        return false;
    }
}

bool Overlay::gamepadShortcut(const SDL_GamepadButtonEvent &event) {
    const auto button = static_cast<SDL_GamepadButton>(event.button);
    if (button == SDL_GAMEPAD_BUTTON_GUIDE) {
        toggleMenu(true);
        return true;
    }
    if (!m_settings.backStartOpensMenu ||
        (button != SDL_GAMEPAD_BUTTON_BACK && button != SDL_GAMEPAD_BUTTON_START))
        return false;
    SDL_Gamepad *gamepad = SDL_GetGamepadFromID(event.which);
    const SDL_GamepadButton other = button == SDL_GAMEPAD_BUTTON_BACK ? SDL_GAMEPAD_BUTTON_START
                                                                      : SDL_GAMEPAD_BUTTON_BACK;
    if (!gamepad || !SDL_GetGamepadButton(gamepad, other))
        return false;
    toggleMenu(true);
    return true;
}

bool Overlay::captureEvent(const SDL_Event &event) {
    const auto finish = [&](gfx::PadBinding binding) {
        gfx::PadConfig config = m_settings.pad;
        config.slots(m_capture.input, m_capture.keyboard)[m_capture.slot] = binding;
        setPadConfig(config);
        m_capture.active = false;
        m_gamepadNavHeld = true;
    };
    if (m_capture.keyboard) {
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
            if (reservedKey(event.key.scancode, m_host.gameShortcuts)) {
                notify(std::string(SDL_GetScancodeName(event.key.scancode)) + " is kept for a shortcut",
                       Icon::Warning);
                return true;
            }
            m_captureKeyDown = event.key.scancode;
            finish(gfx::PadBinding::key(event.key.scancode));
            return true;
        }
        // A mouse button (the five the pad reads), outside the prompt (its
        // own buttons take theirs), not a touch; or a whole notch of the
        // wheel, which only presses a button (a stick or Walk is held).
        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && !m_capturePromptHovered &&
            event.button.which != SDL_TOUCH_MOUSEID && event.button.button >= SDL_BUTTON_LEFT &&
            event.button.button <= SDL_BUTTON_X2) {
            m_captureMouseDown = event.button.button;
            finish(gfx::PadBinding::mouse(event.button.button));
            return true;
        }
        if (event.type == SDL_EVENT_MOUSE_WHEEL && event.wheel.integer_y != 0) {
            if (gfx::padButtonMask(m_capture.input) == 0u && m_capture.input != gfx::PadInput::FastForward) {
                notify("The wheel can only press a button", Icon::Warning);
                return true;
            }
            const bool flipped = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED;
            finish(gfx::PadBinding::wheel((event.wheel.integer_y > 0) != flipped ? 1 : -1));
            return true;
        }
        return event.type == SDL_EVENT_KEY_UP;
    }
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        if (event.key.scancode == SDL_SCANCODE_ESCAPE) {
            // Held on, its repeats do not close the menu too.
            m_captureKeyDown = event.key.scancode;
            m_capture.active = false;
        }
        return true;
    case SDL_EVENT_KEY_UP:
        return true;
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        // A tap of B binds it; a hold cancels (drawCapturePrompt()).
        if (event.gbutton.button == SDL_GAMEPAD_BUTTON_EAST && m_capture.backDownAt >= 0.0) {
            m_capture.backDownAt = -1.0;
            finish(gfx::PadBinding::button(SDL_GAMEPAD_BUTTON_EAST));
        }
        return true;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (event.gbutton.button == SDL_GAMEPAD_BUTTON_EAST)
            m_capture.backDownAt = now();
        else if (event.gbutton.button != SDL_GAMEPAD_BUTTON_GUIDE)
            finish(gfx::PadBinding::button(static_cast<SDL_GamepadButton>(event.gbutton.button)));
        return true;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        const auto axis = static_cast<SDL_GamepadAxis>(event.gaxis.axis);
        const bool trigger = axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
        // A deliberate push, well past drift and resting triggers.
        if (std::abs(static_cast<int>(event.gaxis.value)) > (trigger ? 16000 : 22000))
            finish(gfx::PadBinding::axis(axis, event.gaxis.value < 0 ? -1 : 1));
        return true;
    }
    default:
        return false;
    }
}

// ImGui has already done its part of Back by now (closed a list of values);
// this is the rest, judged by where the cursor was before it.
void Overlay::backOut() {
    const NavBefore &before = m_navBefore;
    if (before.itemActive)
        return;
    if (before.modalOpen) {
        m_cancelPrompt = true; // the only modal Back reaches: the capture prompt takes its own input
        return;
    }
    if (before.popupOpen)
        return;
    if (m_aboutOpen)
        m_aboutOpen = false;
    else if (m_shortcutsOpen)
        m_shortcutsOpen = false;
    else
        setMenuOpen(false);
}

void Overlay::rememberNavigation() {
    const ImGuiContext &g = *m_context;
    m_navBefore.itemActive = g.ActiveId != 0;
    m_navBefore.popupOpen = !g.OpenPopupStack.empty();
    m_navBefore.modalOpen = false;
    for (const ImGuiPopupData &popup : g.OpenPopupStack)
        if (popup.Window && (popup.Window->Flags & ImGuiWindowFlags_Modal))
            m_navBefore.modalOpen = true;

    // Past a list of values, Back is backOut()'s alone. ImGui's own, inside a
    // child window, puts the cursor on the child as a whole. Owned keys still
    // read as pressed with IsKeyPressed(key, repeat), which asks for any
    // owner.
    if (m_menuOpen && !m_capture.active && !m_navBefore.itemActive && !m_navBefore.popupOpen) {
        static const ImGuiID kBackOwner = ImHashStr("dq8 back");
        ImGui::SetKeyOwner(ImGuiKey_Escape, kBackOwner);
        ImGui::SetKeyOwner(ImGuiKey_GamepadFaceRight, kBackOwner);
    }
}

// The same buttons as ImGui's SDL backend gives it, from every controller,
// with the left stick pressing the D-pad (past half way, let go under a
// third) and the right stick in the left stick's place, which ImGui scrolls
// with.
void Overlay::feedGamepad() {
    ImGuiIO &io = ImGui::GetIO();
    std::vector<SDL_Gamepad *> gamepads;
    for (const auto &controller : m_backend.padInput().controllers())
        if (SDL_Gamepad *gamepad = SDL_GetGamepadFromID(controller.id))
            gamepads.push_back(gamepad);
    std::erase_if(m_scriptButtons, [&](const auto &held) { return held.second < m_presents; });
    if (gamepads.empty() && m_scriptButtons.empty()) {
        io.BackendFlags &= ~ImGuiBackendFlags_HasGamepad;
        m_stickHeld = {};
        return;
    }
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    const auto button = [&](SDL_GamepadButton which) {
        return std::any_of(gamepads.begin(), gamepads.end(),
                           [&](SDL_Gamepad *gamepad) { return SDL_GetGamepadButton(gamepad, which); }) ||
               std::any_of(m_scriptButtons.begin(), m_scriptButtons.end(),
                           [&](const auto &held) { return held.first == which; });
    };
    const auto axis = [&](SDL_GamepadAxis which) {
        // The one pushed furthest.
        float value = 0.0f;
        for (SDL_Gamepad *gamepad : gamepads) {
            const float v = static_cast<float>(SDL_GetGamepadAxis(gamepad, which)) / 32767.0f;
            if (std::fabs(v) > std::fabs(value))
                value = v;
        }
        return std::clamp(value, -1.0f, 1.0f);
    };
    static constexpr std::pair<ImGuiKey, SDL_GamepadButton> kButtons[] = {
        {ImGuiKey_GamepadStart, SDL_GAMEPAD_BUTTON_START},
        {ImGuiKey_GamepadBack, SDL_GAMEPAD_BUTTON_BACK},
        {ImGuiKey_GamepadFaceLeft, SDL_GAMEPAD_BUTTON_WEST},
        {ImGuiKey_GamepadFaceRight, SDL_GAMEPAD_BUTTON_EAST},
        {ImGuiKey_GamepadFaceUp, SDL_GAMEPAD_BUTTON_NORTH},
        {ImGuiKey_GamepadFaceDown, SDL_GAMEPAD_BUTTON_SOUTH},
        {ImGuiKey_GamepadL1, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
        {ImGuiKey_GamepadR1, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
        {ImGuiKey_GamepadL3, SDL_GAMEPAD_BUTTON_LEFT_STICK},
        {ImGuiKey_GamepadR3, SDL_GAMEPAD_BUTTON_RIGHT_STICK},
    };
    for (const auto &[key, which] : kButtons)
        io.AddKeyEvent(key, button(which));

    // The left stick by its larger axis, so a diagonal push moves one way.
    const float x = axis(SDL_GAMEPAD_AXIS_LEFTX), y = axis(SDL_GAMEPAD_AXIS_LEFTY);
    const bool horizontal = std::fabs(x) >= std::fabs(y);
    const float push[4] = {horizontal ? -x : 0.0f, horizontal ? x : 0.0f, horizontal ? 0.0f : -y,
                           horizontal ? 0.0f : y};
    for (size_t direction = 0; direction < 4; ++direction)
        m_stickHeld[direction] = push[direction] > (m_stickHeld[direction] ? 0.33f : 0.5f);
    static constexpr std::pair<ImGuiKey, SDL_GamepadButton> kDpad[] = {
        {ImGuiKey_GamepadDpadLeft, SDL_GAMEPAD_BUTTON_DPAD_LEFT},
        {ImGuiKey_GamepadDpadRight, SDL_GAMEPAD_BUTTON_DPAD_RIGHT},
        {ImGuiKey_GamepadDpadUp, SDL_GAMEPAD_BUTTON_DPAD_UP},
        {ImGuiKey_GamepadDpadDown, SDL_GAMEPAD_BUTTON_DPAD_DOWN},
    };
    for (size_t direction = 0; direction < 4; ++direction)
        io.AddKeyEvent(kDpad[direction].first, button(kDpad[direction].second) || m_stickHeld[direction]);

    const auto analog = [&](ImGuiKey key, float value) {
        constexpr float kDeadZone = 0.25f;
        const float past = std::max(0.0f, value - kDeadZone) / (1.0f - kDeadZone);
        io.AddKeyAnalogEvent(key, past > 0.0f, past);
    };
    analog(ImGuiKey_GamepadL2, axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
    analog(ImGuiKey_GamepadR2, axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
    const float rx = axis(SDL_GAMEPAD_AXIS_RIGHTX), ry = axis(SDL_GAMEPAD_AXIS_RIGHTY);
    analog(ImGuiKey_GamepadLStickLeft, -rx);
    analog(ImGuiKey_GamepadLStickRight, rx);
    m_sideStick = m_sideOverflows && std::fabs(ry) > 0.25f ? ry : 0.0f;
    analog(ImGuiKey_GamepadLStickUp, m_sideOverflows ? 0.0f : -ry);
    analog(ImGuiKey_GamepadLStickDown, m_sideOverflows ? 0.0f : ry);
}

std::string Overlay::padButtonName(SDL_GamepadButton button) const {
    return bindingLabel(gfx::PadBinding::button(button), displayedControllerType());
}

void Overlay::render(SDL_GPUCommandBuffer *commands, SDL_GPUTexture *target, uint32_t width, uint32_t height) {
    if (!m_rendererReady)
        return;
    m_targetWidth = width;
    m_targetHeight = height;
    ImGui::SetCurrentContext(m_context);
    ++m_presents;
    runScript();
    updateScale();
    updateNavigation();
    rememberNavigation();
    ImGui_ImplSDLGPU3_NewFrame();
    applyHostCursor();
    ImGui_ImplSDL3_NewFrame();
    feedGamepad();
    ImGui::NewFrame();
    drawFrame();
    ImGui::Render();
    ImDrawData *data = ImGui::GetDrawData();
    // Always: this is also where the font atlas reaches the GPU.
    ImGui_ImplSDLGPU3_PrepareDrawData(data, commands);
    if (data->TotalVtxCount == 0)
        return;
    SDL_GPUColorTargetInfo info{};
    info.texture = target;
    info.load_op = SDL_GPU_LOADOP_LOAD;
    info.store_op = SDL_GPU_STOREOP_STORE;
    if (SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(commands, &info, 1u, nullptr)) {
        ImGui_ImplSDLGPU3_RenderDrawData(data, commands, pass);
        SDL_EndGPURenderPass(pass);
    }
}

void Overlay::updateScale() {
    float display = 1.0f;
    if (m_window) {
        // Points already carry a Retina display's density; a scaled Windows or
        // Linux desktop shows up as the display scale instead.
        const float density = SDL_GetWindowPixelDensity(m_window);
        const float scale = SDL_GetWindowDisplayScale(m_window);
        if (density > 0.0f && scale > 0.0f)
            display = scale / density;
    }
    const float chosen = static_cast<float>(m_settings.uiScale) / 100.0f;
    m_messageScale = std::clamp(display * chosen, 0.5f, 6.0f);
    // The menu covers the window, so it grows with it, as the game's own do:
    // laid out for 1280x720, a little smaller than in proportion past that.
    if (m_menuOpen && m_targetWidth != 0u && m_targetHeight != 0u) {
        const float density = m_window ? std::max(SDL_GetWindowPixelDensity(m_window), 0.1f) : 1.0f;
        const float fit = std::min(static_cast<float>(m_targetWidth) / 1280.0f,
                                   static_cast<float>(m_targetHeight) / 720.0f);
        display = std::max(display, 0.85f * fit / density);
    }
    const float scale = std::clamp(display * chosen, 0.5f, 6.0f);
    if (std::fabs(scale - m_appliedScale) < 0.001f)
        return;
    applyStyle(scale);
    m_appliedScale = scale;
}

void Overlay::updateNavigation() {
    ImGuiIO &io = ImGui::GetIO();
    if (m_gamepadNavHeld) {
        // The button that opened the menu or ended a capture is still down;
        // navigation waits for its release so it does not activate anything.
        bool down = false;
        for (const auto &controller : m_backend.padInput().controllers())
            if (SDL_Gamepad *gamepad = SDL_GetGamepadFromID(controller.id))
                for (int button = 0; button < SDL_GAMEPAD_BUTTON_COUNT && !down; ++button)
                    down = SDL_GetGamepadButton(gamepad, static_cast<SDL_GamepadButton>(button));
        m_gamepadNavHeld = down;
    }
    io.ConfigFlags &= ~(ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad);
    if (m_menuOpen && !m_capture.active) {
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        if (!m_gamepadNavHeld)
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    }
}

void Overlay::drawFrame() {
    if (m_closePopups) {
        // All of them: a Quit question left open would stay on ImGui's
        // popup stack and take Back's next press.
        if (!ImGui::GetCurrentContext()->OpenPopupStack.empty())
            ImGui::ClosePopupToLevel(0, false);
        m_closePopups = false;
    }
    const ImGuiIO &io = ImGui::GetIO();
    if (m_menuOpen && !m_capture.active) {
        const bool padBack = (io.ConfigFlags & ImGuiConfigFlags_NavEnableGamepad) &&
                             ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
        const bool keyBack = (io.ConfigFlags & ImGuiConfigFlags_NavEnableKeyboard) &&
                             ImGui::IsKeyPressed(ImGuiKey_Escape, false);
        if (padBack || keyBack)
            backOut();
        const bool padList = (io.ConfigFlags & ImGuiConfigFlags_NavEnableGamepad) &&
                             ImGui::IsKeyPressed(ImGuiKey_GamepadL3, false);
        if ((padList || (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_H, false))) && !m_aboutOpen &&
            !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
            m_shortcutsOpen = !m_shortcutsOpen;
    }
    collectSavedScreenshots();
    sampleFrameRate();
    if (m_pendingScale != 0u) {
        // A new scale is applied as a frame is prepared, and a paused game
        // prepares none, so the wait only counts while it runs.
        if (pausing())
            m_pendingScaleSince = now();
        if (m_backend.activeResolutionScale() == m_pendingScale) {
            m_pendingScale = 0u;
        } else if (now() - m_pendingScaleSince > 3.0) {
            notify("The internal resolution could not be changed", Icon::Warning);
            m_pendingScale = 0u;
        }
    }
    if (m_menuOpen)
        drawMenu();
    if (m_closeMenu) {
        m_closeMenu = false;
        setMenuOpen(false);
    }
    if (m_aboutOpen)
        drawAbout();
    if (m_shortcutsOpen)
        drawShortcuts();
    m_filesHovered = false;
    if (m_filesOpen && m_host.openedFiles)
        drawFiles();
    drawPrompts();
    drawCapturePrompt();
    drawFps();
    drawSpeedBadge();
    drawPauseBanner();
    drawToasts();
    drawIconSheet();
    updateCursor();
    saveIfDirty(false);
}

// What is asked first: Quit, from the System page (a stray press would lose
// what was not saved), and the defaults of a page or of the bindings. B or
// Esc answers no.
void Overlay::drawPrompts() {
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    const auto prompt = [&](const char *name, bool &ask, const char *title, const char *what, const char *yes) {
        if (ask) {
            ImGui::OpenPopup(name);
            ask = false;
        }
        ImGui::SetNextWindowPos(
            ImVec2(viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y * 0.5f),
            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em(1.6f), em(1.2f)));
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                       ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove;
        bool agreed = false;
        if (ImGui::BeginPopupModal(name, nullptr, flags)) {
            decorateWindow();
            ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.2f);
            ImGui::TextUnformatted(title);
            ImGui::PopFont();
            mutedText("%s", what);
            ImGui::Dummy(ImVec2(0.0f, em(0.6f)));
            // Cancel first: it is where the cursor starts.
            const ImVec2 buttonSize(em(7.0f), 0.0f);
            if (ImGui::Button("Cancel", buttonSize) || m_cancelPrompt)
                ImGui::CloseCurrentPopup();
            ImGui::SetItemDefaultFocus();
            ImGui::SameLine();
            if (ImGui::Button(yes, buttonSize)) {
                agreed = true;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
        return agreed;
    };
    if (prompt("Quit?##quit", m_quitAsk, "Quit Rogue Galaxy?", "Progress since your last save is lost.", "Quit")) {
        SDL_Event quit{};
        quit.type = SDL_EVENT_QUIT;
        SDL_PushEvent(&quit);
    }
    const std::string title = std::string("Restore ") + pageName() + "?";
    if (prompt("Restore?##restore", m_restoreAsk, title.c_str(), "Every option of the page goes back to its default.",
               "Restore")) {
        m_rows.restore();
        notify(std::string(pageName()) + " restored", Icon::Check);
    }
    if (prompt("Restore?##bindings", m_bindingsAsk,
               m_keyboardBindings ? "Restore the default keys?" : "Restore the default buttons?",
               "Your own bindings are lost.", "Restore")) {
        const gfx::PadConfig byDefault = gfx::PadConfig::defaults();
        gfx::PadConfig restored = m_settings.pad;
        (m_keyboardBindings ? restored.keyboard : restored.controller) =
            m_keyboardBindings ? byDefault.keyboard : byDefault.controller;
        setPadConfig(restored);
        notify(m_keyboardBindings ? "Keys restored" : "Buttons restored", Icon::Check);
    }
    m_cancelPrompt = false;
}

void Overlay::drawCapturePrompt() {
    constexpr const char *kName = "##capture";
    if (m_capture.active && now() - m_capture.startedAt > kCaptureSeconds)
        m_capture.active = false;
    // B held on a controller cancels; a tap binds it (captureEvent()).
    if (m_capture.active && m_capture.backDownAt >= 0.0 && now() - m_capture.backDownAt > 0.6) {
        m_capture.active = false;
        m_capture.backDownAt = -1.0;
        m_gamepadNavHeld = true;
    }
    if (m_capture.active && !ImGui::IsPopupOpen(kName))
        ImGui::OpenPopup(kName);
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em(1.6f), em(1.2f)));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove;
    m_capturePromptHovered = false;
    if (ImGui::BeginPopupModal(kName, nullptr, flags)) {
        if (!m_capture.active) {
            ImGui::CloseCurrentPopup();
        } else {
            m_capturePromptHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows);
            decorateWindow();
            ImDrawList *list = ImGui::GetWindowDrawList();
            const float glyph = em(2.4f);
            const ImVec2 at = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(glyph, glyph));
            drawPadGlyph(list, m_capture.input, ImVec2(at.x + glyph * 0.5f, at.y + glyph * 0.5f), glyph);
            ImGui::SameLine(0.0f, em(1.0f));
            ImGui::BeginGroup();
            ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.2f);
            ImGui::Text("Press %s for %s", m_capture.keyboard ? "a key" : "a button",
                        gfx::padInputName(m_capture.input));
            ImGui::PopFont();
            if (m_capture.keyboard) {
                // Wrapped, so the prompt keeps a reading width at any menu size.
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + em(32.0f));
                mutedText("Any key, Esc included, but %s; a mouse button outside this box, or the wheel.",
                          reservedKeysText(m_host.gameShortcuts).c_str());
                ImGui::PopTextWrapPos();
            } else
                mutedText("On the controller. Hold %s or press Esc to cancel.",
                          padButtonName(SDL_GAMEPAD_BUTTON_EAST).c_str());
            ImGui::EndGroup();

            // Time left, as a gold line draining away.
            const float left = 1.0f - static_cast<float>((now() - m_capture.startedAt) / kCaptureSeconds);
            ImGui::Dummy(ImVec2(0.0f, em(0.4f)));
            const ImVec2 bar = ImGui::GetCursorScreenPos();
            const float width = ImGui::GetContentRegionAvail().x;
            list->AddRectFilled(bar, ImVec2(bar.x + width, bar.y + 3.0f), IM_COL32(255, 255, 255, 30), 2.0f);
            list->AddRectFilled(bar, ImVec2(bar.x + width * std::max(left, 0.0f), bar.y + 3.0f), palette::kGold, 2.0f);
            ImGui::Dummy(ImVec2(width, em(0.6f)));
            if (iconButton("Clear", Icon::Close)) {
                gfx::PadConfig config = m_settings.pad;
                config.slots(m_capture.input, m_capture.keyboard)[m_capture.slot] = {};
                setPadConfig(config);
                m_capture.active = false;
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel"))
                m_capture.active = false;
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

void Overlay::sampleFrameRate() {
    const double time = now();
    const uint64_t renders = m_host.completedRenders ? m_host.completedRenders() : m_presents;
    // A paused game draws nothing; its rate is not zero, it is not running.
    if (m_rateStart == 0.0 || pausing()) {
        m_rateStart = time;
        m_rateRenders = renders;
        return;
    }
    const double elapsed = time - m_rateStart;
    if (elapsed < 0.5)
        return;
    m_fps = static_cast<float>(static_cast<double>(renders - m_rateRenders) / elapsed);
    m_rateStart = time;
    m_rateRenders = renders;
}

// The window in points, below the menu bar. The frame-rate counter and the
// speed badge sit in its corners, as the notifications do, rather than in
// the picture's: with bars at the sides (4:3 in a wide window) they moved
// in with the picture (Rogue Galaxy: changed).
void Overlay::windowBounds(ImVec2 &min, ImVec2 &max) const {
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    min = viewport->WorkPos;
    max = ImVec2(viewport->WorkPos.x + viewport->WorkSize.x, viewport->WorkPos.y + viewport->WorkSize.y);
}

void Overlay::drawFps() {
    m_toastTop = 0.0f;
    m_fpsLeftBottom = 0.0f;
    if (m_menuOpen) {
        // The messages go under the tabs.
        m_toastTop = m_tabsBottom;
        return;
    }
    if (!m_settings.showFps)
        return;
    ImVec2 min, max;
    windowBounds(min, max);
    const float margin = em(0.6f);
    const bool right = m_settings.fpsCorner == Corner::TopRight || m_settings.fpsCorner == Corner::BottomRight;
    const bool bottom = m_settings.fpsCorner == Corner::BottomLeft || m_settings.fpsCorner == Corner::BottomRight;
    // The digits alone over the picture, with a dark edge to be read on any.
    const bool paused = pausing();
    const ImU32 color = paused           ? palette::kTextMuted
                        : m_fps >= 29.0f ? palette::kGood
                        : m_fps >= 20.0f ? palette::kWarn
                                         : palette::kBad;
    char number[16] = "-";
    if (!paused)
        std::snprintf(number, sizeof(number), "%.0f", m_fps);
    ImFont *font = ImGui::GetFont();
    const float large = std::floor(em(1.3f)), small = std::floor(em(0.85f));
    const ImVec2 digits = font->CalcTextSizeA(large, FLT_MAX, 0.0f, number);
    const ImVec2 unit = font->CalcTextSizeA(small, FLT_MAX, 0.0f, "FPS");
    const float gap = em(0.3f);
    const ImVec2 at(std::floor(right ? max.x - margin - digits.x - gap - unit.x : min.x + margin),
                    std::floor(bottom ? max.y - margin - digits.y : min.y + margin));
    ImDrawList *list = ImGui::GetBackgroundDrawList();
    const float edge = std::max(1.0f, std::floor(em(0.08f)));
    const auto edged = [&](float size, ImVec2 place, ImU32 ink, const char *text) {
        for (const float x : {-edge, 0.0f, edge})
            for (const float y : {-edge, 0.0f, edge})
                if (x != 0.0f || y != 0.0f)
                    list->AddText(font, size, ImVec2(place.x + x, place.y + y), IM_COL32(0, 0, 0, 170), text);
        list->AddText(font, size, place, ink, text);
    };
    edged(large, at, color, number);
    // On the digits' line.
    edged(small, ImVec2(at.x + digits.x + gap, std::floor(at.y + (large - small) * 0.8f)), palette::kText, "FPS");
    if (m_settings.fpsCorner == Corner::TopRight)
        m_toastTop = at.y + digits.y;
    if (m_settings.fpsCorner == Corner::TopLeft)
        m_fpsLeftBottom = at.y + digits.y;
}

void Overlay::drawSpeedBadge() {
    if (!m_fastForward || m_menuOpen)
        return;
    ImVec2 min, max;
    windowBounds(min, max);
    const float margin = em(0.6f);
    ImGui::SetNextWindowPos(ImVec2(min.x + margin, std::max(min.y, m_fpsLeftBottom) + margin), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em(0.7f), em(0.35f)));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                                   ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
    if (beginWindow("##speed", nullptr, flags)) {
        ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        const IconRoom room = iconRoom(em(1.0f));
        ImGui::SameLine(0.0f, em(0.45f));
        ImGui::TextUnformatted(speedLabel(m_settings.fastForwardSpeed).c_str());
        drawIconBeside(room, Icon::Speed, palette::kGold);
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void Overlay::drawPauseBanner() {
    if (!canPause() || m_menuOpen)
        return;
    const bool background = m_settings.pauseInBackground && !m_windowFocused;
    if (!m_userPaused && !background)
        return;
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em(1.6f), em(1.0f)));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                                   ImGuiWindowFlags_NoNav | ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;
    if (beginWindow("##paused", nullptr, flags)) {
        const IconRoom room = iconRoom(em(1.6f));
        ImGui::SameLine(0.0f, em(0.8f));
        ImGui::BeginGroup();
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.35f);
        ImGui::TextUnformatted("Paused");
        ImGui::PopFont();
        mutedText("%s", background && !m_userPaused ? "Until the game's window is active again"
                        : padInUse()                ? "Open the menu: System > Pause resumes"
                                                    : "Press F2 to resume");
        ImGui::EndGroup();
        drawIconBeside(room, Icon::Pause, palette::kGold);
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void Overlay::drawToasts() {
    const double time = now();
    m_toasts.erase(std::remove_if(m_toasts.begin(), m_toasts.end(),
                                  [&](const Toast &toast) { return time - toast.startedAt > toast.duration; }),
                   m_toasts.end());
    if (m_toasts.empty())
        return;
    // As large with the menu open as without it, whose own scale is larger.
    const ImGuiStyle menuStyle = ImGui::GetStyle();
    applyStyle(m_messageScale);
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase);
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    // At the top of the picture; over the menu, above its line of keys, where
    // no option nor its explanation is, unless the explanation is there (a
    // narrow window's).
    const bool up = m_menuOpen && m_sideBeside && m_hintsTop > 0.0f;
    float y = up ? m_hintsTop - em(0.8f) : std::max(viewport->WorkPos.y, m_toastTop) + em(0.8f);
    const float widest = std::min(em(24.0f), viewport->WorkSize.x - em(6.0f));
    const float rounding = em(0.6f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                                   ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
    for (size_t slot = 0; slot < m_toasts.size(); ++slot) {
        const Toast &toast = m_toasts[slot];
        const float age = static_cast<float>(time - toast.startedAt);
        const float remaining = static_cast<float>(toast.duration) - age;
        const float alpha = std::clamp(std::min(age / 0.18f, remaining / 0.4f), 0.0f, 1.0f);
        const float slide = (1.0f - easeOut(std::min(age / 0.3f, 1.0f))) * em(2.5f);
        ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - em(0.8f) + slide, y),
                                ImGuiCond_Always, ImVec2(1.0f, up ? 1.0f : 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em(0.9f), em(0.6f)));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, rounding);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(em(0.6f), em(0.15f)));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, withAlpha(palette::kPanel, 0.95f));
        char name[16];
        std::snprintf(name, sizeof(name), "##toast%zu", slot);
        if (ImGui::Begin(name, nullptr, flags)) {
            // Messages stay above the windows they may be talking about.
            ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
            ImDrawList *list = ImGui::GetWindowDrawList();
            const ImVec2 min = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
            list->PushClipRectFullScreen();
            drawShadow(list, min, ImVec2(min.x + size.x, min.y + size.y), rounding, alpha);
            list->PopClipRect();
            const IconRoom room = iconRoom(em(1.25f));
            ImGui::SameLine(0.0f, em(0.7f));
            // One line alone stands at the icon's middle.
            if (toast.detail.empty())
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() +
                                     std::max(0.0f, (room.size - ImGui::GetTextLineHeight()) * 0.5f));
            ImGui::BeginGroup();
            ImGui::PushTextWrapPos(widest);
            ImGui::TextUnformatted(toast.text.c_str());
            if (!toast.detail.empty()) {
                ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.88f);
                ImGui::PushStyleColor(ImGuiCol_Text, palette::kTextMuted);
                ImGui::TextUnformatted(toast.detail.c_str());
                ImGui::PopStyleColor();
                ImGui::PopFont();
            }
            ImGui::PopTextWrapPos();
            ImGui::EndGroup();
            drawIconBeside(room, toast.icon,
                           withAlpha(toast.icon == Icon::Warning ? palette::kWarn : palette::kGold, alpha));
            y += (ImGui::GetWindowHeight() + em(0.5f)) * (up ? -1.0f : 1.0f);
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(5);
    }
    ImGui::GetStyle() = menuStyle;
    ImGui::PopFont();
}

// Every icon at the sizes the menu draws them (a button's, a notice's, a
// window title's, the About window's), with its name: RG_UI_SCRIPT's
// "icons", for a screenshot when an icon changes.
void Overlay::drawIconSheet() {
    if (!m_iconSheet)
        return;
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em(1.2f), em(1.0f)));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                                   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoFocusOnAppearing;
    if (beginWindow("##icons", nullptr, flags)) {
        ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        constexpr int kColumns = 6;
        if (ImGui::BeginTable("##sheet", kColumns, ImGuiTableFlags_None)) {
            ImDrawList *list = ImGui::GetWindowDrawList();
            for (int index = 0; index < kIconCount; ++index) {
                ImGui::TableNextColumn();
                const Icon kind = static_cast<Icon>(index);
                const ImVec2 at = ImGui::GetCursorScreenPos();
                const float row = em(3.0f);
                float x = at.x;
                for (const float size : {em(0.95f), em(1.15f), em(1.4f), em(3.0f)}) {
                    drawIcon(list, kind, ImVec2(x + size * 0.5f, at.y + row * 0.5f), size, palette::kGold);
                    x += size + em(0.5f);
                }
                ImGui::Dummy(ImVec2(x - at.x, row));
                mutedText("%s", iconName(kind));
            }
            ImGui::EndTable();
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void Overlay::applyHostCursor() {
    ImGuiIO &io = ImGui::GetIO();
    const bool show = m_hostCursor != nullptr && !m_menuOpen && !io.WantCaptureMouse;
    if (show) {
        // ImGui leaves the cursor alone meanwhile. Set each frame: the host
        // may have drawn it anew.
        io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
        if (SDL_GetCursor() != m_hostCursor)
            SDL_SetCursor(m_hostCursor);
        SDL_ShowCursor();
    } else if (m_hostCursorShown) {
        io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
        // ImGui sets its own only when it changes.
        SDL_SetCursor(m_plainCursor);
    }
    if (!show && !m_hostCursorShown)
        m_plainCursor = SDL_GetCursor();
    m_hostCursorShown = show;
}

void Overlay::updateCursor() {
    if (m_hostHidesCursor && !m_menuOpen && !ImGui::GetIO().WantCaptureMouse) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_None);
        return;
    }
    if (m_menuOpen || !m_settings.hideIdleCursor)
        return;
    if (now() - m_lastMouseMotion > 2.5)
        ImGui::SetMouseCursor(ImGuiMouseCursor_None);
}

std::string Overlay::screenshotFolder() const {
    const std::filesystem::path settings(m_settingsPath);
    return (settings.has_parent_path() ? settings.parent_path() / "screenshots"
                                       : std::filesystem::path("screenshots"))
        .string();
}

void Overlay::takeScreenshot(bool withMenu) {
    m_backend.requestCapture(withMenu, [this](gfx::SdlGpuCapture capture) {
        if (capture.rgba.empty()) {
            notify("The screenshot could not be taken", Icon::Warning);
            return;
        }
        const std::string folder = screenshotFolder();
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        std::string path = folder + "/RogueGalaxy_" + timestamp() + kImageExtension;
        for (int copy = 2; std::filesystem::exists(path, error); ++copy)
            path = folder + "/RogueGalaxy_" + timestamp() + "_" + std::to_string(copy) + kImageExtension;
        // Encoding a PNG takes longer than a frame, so it happens off thread.
        auto done = std::make_shared<std::atomic<bool>>(false);
        std::thread saver([this, capture = std::move(capture), path, done]() mutable {
            for (size_t alpha = 3u; alpha < capture.rgba.size(); alpha += 4u)
                capture.rgba[alpha] = 0xFFu;
            bool saved = false;
            if (SDL_Surface *surface = SDL_CreateSurfaceFrom(static_cast<int>(capture.width),
                                                             static_cast<int>(capture.height),
                                                             SDL_PIXELFORMAT_RGBA32, capture.rgba.data(),
                                                             static_cast<int>(capture.width * 4u))) {
                saved = saveImage(surface, path.c_str());
                SDL_DestroySurface(surface);
            }
            {
                std::lock_guard lock(m_savedMutex);
                m_saved.emplace_back(saved, path);
            }
            done->store(true, std::memory_order_release);
        });
        m_savers.push_back({std::move(saver), std::move(done)});
    });
}

void Overlay::collectSavedScreenshots() {
    std::vector<std::pair<bool, std::string>> saved;
    {
        std::lock_guard lock(m_savedMutex);
        saved.swap(m_saved);
    }
    for (const auto &[ok, path] : saved) {
        if (ok)
            notify("Screenshot saved", Icon::Camera, 2.0);
        else
            notify("The screenshot could not be saved", Icon::Warning);
    }
    for (auto it = m_savers.begin(); it != m_savers.end();) {
        if (!it->done->load(std::memory_order_acquire)) {
            ++it;
            continue;
        }
        it->thread.join();
        it = m_savers.erase(it);
    }
}

void Overlay::markDirty() {
    m_dirty = true;
    m_dirtyAt = now();
}

// What the window will open as next time: whether it is maximized, and a
// plain window's size and place, a maximized one keeping those it will be
// restored to. A fullscreen, minimized or hidden window says nothing new.
void Overlay::rememberWindow(const SDL_WindowEvent &event) {
    const SDL_WindowFlags flags = SDL_GetWindowFlags(m_window);
    if (flags & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN))
        return;
    Settings &s = m_settings;
    const bool maximized = (flags & SDL_WINDOW_MAXIMIZED) != 0;
    bool changed = s.maximized != maximized;
    s.maximized = maximized;
    if (!maximized && event.type == SDL_EVENT_WINDOW_RESIZED &&
        (s.windowWidth != event.data1 || s.windowHeight != event.data2)) {
        s.windowWidth = event.data1;
        s.windowHeight = event.data2;
        changed = true;
    } else if (!maximized && event.type == SDL_EVENT_WINDOW_MOVED &&
               (!s.windowPlaced || s.windowX != event.data1 || s.windowY != event.data2)) {
        s.windowPlaced = true;
        s.windowX = event.data1;
        s.windowY = event.data2;
        changed = true;
    }
    if (changed)
        markDirty();
}

void Overlay::saveIfDirty(bool force) {
    if (!m_dirty || (!force && now() - m_dirtyAt < 0.75))
        return;
    m_dirty = false;
    if (!saveSettings(m_settingsPath, m_settings))
        std::fprintf(stderr, "[ui] could not save settings to %s\n", m_settingsPath.c_str());
}

void Overlay::applyVolume() {
    if (!m_host.setVolume)
        return;
    const bool silent = m_settings.muted || (m_settings.muteInBackground && !m_windowFocused);
    m_host.setVolume(silent ? 0.0f : static_cast<float>(m_settings.volume) / 100.0f);
}

bool Overlay::pausing() const {
    return canPause() && (m_userPaused || (m_settings.pauseInMenu && m_menuOpen) ||
                          (m_settings.pauseInBackground && !m_windowFocused));
}

void Overlay::applyPause() {
    const bool paused = pausing();
    if (!m_host.setPaused || paused == m_hostPaused)
        return;
    m_hostPaused = paused;
    m_host.setPaused(paused);
}

void Overlay::setFullscreen(bool fullscreen) {
    if (m_window && m_window == m_backend.window())
        SDL_SetWindowFullscreen(m_window, fullscreen);
    m_settings.fullscreen = fullscreen;
    markDirty();
}

void Overlay::setPadConfig(const gfx::PadConfig &config) {
    m_settings.pad = config;
    m_backend.padInput().setConfig(config);
    markDirty();
}

void Overlay::requestScale(uint32_t scale) {
    scale = std::clamp(scale, 1u, 8u);
    m_backend.requestResolutionScale(scale);
    m_pendingScale = scale != m_backend.activeResolutionScale() ? scale : 0u;
    m_pendingScaleSince = now();
    m_settings.resolutionScale = scale;
    markDirty();
}

SDL_GamepadType Overlay::displayedControllerType() const {
    const auto controllers = m_backend.padInput().controllers();
    for (const auto &controller : controllers)
        if (controller.inHand)
            return controller.type;
    return controllers.empty() ? SDL_GAMEPAD_TYPE_STANDARD : controllers.front().type;
}

PadLook Overlay::displayedPad() const {
    if (m_keyboardBindings || m_backend.padInput().controllers().empty())
        return PadLook::PlayStation2;
    return padLookOf(displayedControllerType());
}

} // namespace dq8::ui
