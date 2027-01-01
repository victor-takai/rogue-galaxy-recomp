// The in-game menu, drawn with Dear ImGui over the SDL GPU backend's window:
// the menu over the whole window (F1, or Guide / Back+Start on a controller),
// notifications and the frame-rate counter.
#pragma once

#include "gfx/backends/sdlgpu/sdlgpu_backend.h"
#include "ui/ui_glyphs.h"
#include "ui/ui_multiplier.h"
#include "ui/ui_pad_picture.h"
#include "ui/ui_rows.h"
#include "ui/ui_settings.h"

#include <SDL3/SDL_scancode.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

struct ImFont;
struct ImGuiContext;
struct ImGuiWindow;

namespace dq8::ui {

// Screenshots are PNG. SDL_SavePNG arrived in SDL 3.4; with SDL 3.2 they are BMP.
#if SDL_VERSION_ATLEAST(3, 4, 0)
inline constexpr const char *kImageExtension = ".png";
inline bool saveImage(SDL_Surface *surface, const char *path) { return SDL_SavePNG(surface, path); }
#else
inline constexpr const char *kImageExtension = ".bmp";
inline bool saveImage(SDL_Surface *surface, const char *path) { return SDL_SaveBMP(surface, path); }
#endif

// What the menu can ask of the game around it. A control whose function is
// empty is not shown.
// A switch of the game's own, shown in its section's page and kept in the
// settings file's [game] section under `key`, unless not `remembered`
// (Rogue Galaxy: added).
struct GameOption {
    std::string key;
    std::string label;
    std::string help;
    bool defaultValue = false;
    // A number from minimum to maximum instead of a switch, when maximum is
    // the larger, worded by `format` (printf, its %d the value, or
    // kMultiplierFormat) and moved by `step`.
    int minimum = 0;
    int maximum = 0;
    int defaultNumber = 0;
    std::string format;
    int step = 1;
    // A switch the file does not keep: it is off at every start, and the
    // menu shows what HostServices::gameOptionState says, as something
    // besides the menu (a key) can turn it on or off.
    bool remembered = true;
    // Takes effect at the next start: once it differs from what this run
    // started with, the menu says so in red.
    bool restart = false;
    // The names of a number's values, minimum first, shown instead of them
    // (Rogue Galaxy: added).
    std::vector<std::string> choices;
    // A number whose values are minimum plus whole steps: dragged, its
    // bar stops on them alone, and a value off them (read from the file,
    // kept from an older step) is taken as the nearest (Rogue Galaxy: added).
    bool wholeSteps = false;
    // One of the parts of the switch above it: its name is set in under that
    // one's (Rogue Galaxy: added).
    bool part = false;
    bool number() const { return maximum > minimum; }
    // `value` as the option takes it: within its range, and on a step when
    // wholeSteps (Rogue Galaxy: added). The nearest step, the lower on a
    // tie; and a value above 0 never becomes 0, which turns an option off
    // (0.1x goes to 0.25x).
    int fit(int value) const {
        value = std::clamp(value, minimum, maximum);
        if (wholeSteps && step > 1) {
            int fitted = minimum + (value - minimum + (step - 1) / 2) / step * step;
            if (fitted > maximum)
                fitted -= step;
            if (fitted == 0 && value > 0 && step <= maximum)
                fitted = step;
            value = fitted;
        }
        return value;
    }
};

// A file the game opened, for System > File log (Rogue Galaxy: added).
struct OpenedFile {
    double seconds = 0.0; // since the game started
    std::string device;   // "cddat", "cdrom"...
    std::string path;     // as asked, without the device
    std::string renamed;  // the name found instead, when the host changed it
    std::string how;      // who asked: read, size, queue, stream, open
    std::string source;   // where it came from; "missing" when not found
    int64_t size = -1;    // bytes; -1 when not found or not known
    bool inArchive = false; // whether `sector` is known: a file inside `source`
    uint32_t sector = 0;  // where it starts in `source`, in 2048-byte sectors
    uint32_t times = 0;   // the opens of this name so far, this one too; 0 for a size check
    uint64_t number = 0;  // its place among every open, which stays as others come: the row's key
};

// The menu's pages, in the order of its tabs (Rogue Galaxy: its own).
enum class SettingsPage : uint8_t {
    Display, Graphics, Camera, Hud, Gameplay, Battles, Controls, Sound, System,
    Count
};

struct HostServices {
    std::string version;
    // Where texture packs go, made and opened from Graphics; empty for none.
    std::filesystem::path texturePackFolder;
    // The commit it was built from, beside the version in the About window
    // (Rogue Galaxy: added).
    std::string revision;
    std::function<void(float)> setVolume; // 0 to 1
    std::function<void(bool)> setPaused;
    // The game's speed against real time; 0 runs it as fast as it can go.
    std::function<void(double)> setSpeed;
    // Frames the game has finished drawing, for the counter; presents are
    // counted instead when it is empty.
    std::function<uint64_t()> completedRenders;
    // The guest's vsync clock, which RG_UI_SCRIPT is timed against, as the
    // runtime's DQ8_PAD_SCRIPT is; presents are counted instead when it is
    // empty.
    std::function<uint64_t()> guestFrame;
    // The game's own switches, and what turns one on or off (Rogue Galaxy:
    // added).
    std::vector<GameOption> gameOptions;
    // Where the options show: a page's sections in order, with the keys of
    // each. One in none shows nowhere (initialize() says so in the log). A
    // section the menu has rows of its own in goes by its title.
    struct Section {
        SettingsPage page = SettingsPage::Gameplay;
        std::string title;
        std::vector<std::string> keys;
    };
    std::vector<Section> gameSections;
    std::function<void(const std::string &key, bool on)> setGameOption;
    std::function<void(const std::string &key, int value)> setGameNumber;
    std::function<bool(const std::string &key)> gameOptionState;
    // Why a game option does nothing now, as the one line that says what
    // would make it work (text that outlives the call), or null when it
    // works: the menu shows the option greyed out, with that line beside it
    // (Rogue Galaxy: added).
    std::function<const char *(const std::string &key)> gameOptionBlocked;
    // A value of a game option's buttons (GameOption::choices) that would do
    // nothing, such as a language whose files are missing: that button is
    // greyed out (Rogue Galaxy: added).
    std::function<bool(const std::string &key, int value)> gameChoiceBlocked;
    // The game asks for 4:3 in some screens whatever the aspect ratio
    // (sdlgpu_window.h's 2), so Borders is of use under any (Rogue Galaxy: added).
    std::function<bool()> standardScreens;
    // A newer release than this build, its version and page, empty while
    // none is known: the About window says so (Rogue Galaxy: added).
    std::function<std::pair<std::string, std::string>()> newerRelease;
    // The files the game opened, oldest first, into `files` when
    // `version` is not the current one, which it then becomes; false when
    // nothing changed. Empty: System has no File log (Rogue Galaxy:
    // added). And what forgets them (its Clear).
    std::function<bool(uint64_t &version, std::vector<OpenedFile> &files)> openedFiles;
    std::function<void()> clearOpenedFiles;
    // A Steam Deck, whose Steam button belongs to Steam: Back + Start is the
    // only way to the menu there, so it cannot be turned off, and the menu
    // names the Deck's buttons (Rogue Galaxy: added).
    bool steamDeck = false;
    // The game's own keys and what each does (Rogue Galaxy: added): never
    // bound in Controls, named in the binding prompt, and, `listed`, shown in
    // the Shortcuts window after F4 (the diagnostics keys are not).
    struct Shortcut {
        SDL_Scancode key = SDL_SCANCODE_UNKNOWN;
        std::string what;
        bool listed = true;
    };
    std::vector<Shortcut> gameShortcuts;
};

class Overlay final : public gfx::SdlGpuOverlay {
public:
    Overlay(gfx::SdlGpuBackend &backend, Settings settings, std::string settingsPath, HostServices host);
    ~Overlay() override;
    Overlay(const Overlay &) = delete;
    Overlay &operator=(const Overlay &) = delete;

    // `format` is the texture format render() draws into.
    bool initialize(SDL_Window *window, SDL_GPUTextureFormat format, std::string &error);
    // Pushes every setting to the backend, the window and the host (a game
    // switch not `remembered` is the host's own and is not pushed), and the
    // first time notes the switches this run starts with.
    void applySettings();

    bool handleEvent(const SDL_Event &event) override;
    void render(SDL_GPUCommandBuffer *commands, SDL_GPUTexture *target, uint32_t width,
                uint32_t height) override;
    bool wantsFrames() override;
    bool capturesInput() const override;
    // The mouse is over a window of the menu's that takes it with the menu
    // closed (System > File log), so the game's menus should not follow it
    // (Rogue Galaxy: added). The window's thread.
    bool holdsMouse() const;
    // The cursor the host shows over the game, or null for the system's, or
    // for none with `hidden` (Rogue Galaxy: added). The host's, kept until the
    // next call; the window's thread.
    void setHostCursor(SDL_Cursor *cursor, bool hidden) {
        m_hostCursor = cursor;
        m_hostHidesCursor = hidden;
    }

    const Settings &settings() const { return m_settings; }
    // The internal resolution as Display shows it: the one asked for until
    // it applies (a paused game applies it when it resumes), then the one
    // in use (Rogue Galaxy: added).
    uint32_t shownResolutionScale() const {
        return m_pendingScale != 0u ? m_pendingScale : m_backend.activeResolutionScale();
    }
    // A game option changed elsewhere, such as the game's own settings
    // screen (Rogue Galaxy: added): passed to the host and kept as the
    // menu's own changes are.
    void setGameOptionValue(const std::string &key, bool on);
    void setGameNumberValue(const std::string &key, int value);
    void setMenuOpen(bool open);
    void openSettings(SettingsPage page);
    void openAbout();
    void openShortcuts();
    // Which bindings the Controls page shows.
    void showBindings(bool keyboard);
    // `detail` is a second line, fainter. A message shown
    // already, or one with the same detail (a controller that comes and goes),
    // takes the old one's place instead of a place of its own (Rogue Galaxy: added).
    void notify(std::string text, Icon icon = Icon::Info, double seconds = 3.0, std::string detail = {});
    void setUserPaused(bool paused);
    void setFastForward(bool on);
    // The key it is on, in brackets after its name; empty for none.
    std::string fastForwardKey() const;
    // Waits for the next key or controller input and binds it.
    void beginBindingCapture(gfx::PadInput input, bool keyboard, int slot);
    // Waiting for one, so a key of the host's own is not taken for it too
    // (Rogue Galaxy: added).
    bool capturingBinding() const { return m_capture.active; }
    // What a mouse button, the wheel or the controller bound to Fast-forward
    // did; after the events.
    void takePadShortcuts();
    void takeScreenshot(bool withMenu);
    std::string screenshotFolder() const;

private:
    struct Toast {
        std::string text;
        std::string detail;
        Icon icon = Icon::Info;
        double startedAt = 0.0;
        double duration = 3.0;
    };
    struct Capture {
        bool active = false;
        gfx::PadInput input = gfx::PadInput::Count;
        bool keyboard = false;
        int slot = 0;
        double startedAt = 0.0;
        // B on a controller binds B when tapped and cancels when held: the
        // pad has no Esc.
        double backDownAt = -1.0;
    };
    // Where keyboard and controller navigation stood before this frame's
    // input, which Back (B, Esc) is judged by: ImGui's own handling of it
    // has already moved things by the time the frame is drawn.
    struct NavBefore {
        bool itemActive = false;
        bool popupOpen = false;
        bool modalOpen = false;
    };
    struct ScriptStep {
        uint64_t frame = 0u;
        double seconds = -1.0; // wall time instead, for steps a pause would hold back
        std::string command;
        std::vector<std::string> arguments;
        bool done = false;
    };

    // RG_UI_SCRIPT (ui_script.cpp): menu actions on the guest frame clock,
    // for tests and screenshots of the menu over the running game.
    void loadScript();
    void runScript();
    void runStep(const ScriptStep &step, uint64_t frame);

    // Event side.
    bool hotkey(const SDL_KeyboardEvent &key);
    bool gamepadShortcut(const SDL_GamepadButtonEvent &button);
    bool captureEvent(const SDL_Event &event);
    // Back (B, Esc), one level at a time.
    void backOut();
    void toggleMenu(bool fromController);
    // The controllers' state for ImGui, read here instead of by its SDL
    // backend: the left stick moves the cursor as the D-pad does, and the
    // right stick scrolls.
    void feedGamepad();
    void rememberNavigation();
    bool padInUse() const { return m_lastInputPad; }
    // A controller button as the controller in use labels it ("B", "Circle").
    std::string padButtonName(SDL_GamepadButton button) const;
    void drawPrompts();

    // Frame side.
    void updateScale();
    void updateNavigation();
    void drawFrame();
    // The menu (ui_menu.cpp): the window, and its parts.
    void drawMenu();
    void drawTabs();
    void drawSide(bool wide, float width, float height);
    void drawHints(float height);
    void turnPage(int by);
    const char *pageName() const;
    // The open page's rows (ui_pages.cpp), and those of the pages the menu
    // has options of its own in.
    void drawPage();
    void drawDisplayPage();
    void drawGraphicsPage();
    void drawCameraPage();
    void drawGameplayPage();
    void drawControlsPage();
    void drawBindingTable(bool keyboard);
    void drawSoundPage();
    void drawSystemPage();
    void drawGameSection(const char *title);
    void drawGameSection(const HostServices::Section &section);
    void drawGameOption(const GameOption &option);
    void drawCapturePrompt();
    void drawAbout();
    void drawShortcuts();
    void drawFiles();
    void windowBounds(ImVec2 &min, ImVec2 &max) const;
    void drawFps();
    void drawSpeedBadge();
    void drawPauseBanner();
    void drawToasts();
    void drawIconSheet();
    void updateCursor();
    void applyHostCursor();
    void sampleFrameRate();
    void collectSavedScreenshots();

    // Settings side.
    void markDirty();
    void saveIfDirty(bool force);
    void rememberWindow(const SDL_WindowEvent &event);
    void applyVolume();
    void applyPause();
    // A game switch's value: the settings file's, or the option's default;
    // for one not `remembered`, what HostServices::gameOptionState says.
    bool gameOption(const GameOption &option) const;
    // A `restart` switch changed since this run started.
    bool waitsForRestart(const GameOption &option) const;
    // A game number's value, the same way, within the option's range.
    int gameNumber(const GameOption &option) const;
    void setFullscreen(bool fullscreen);
    void setPadConfig(const gfx::PadConfig &config);
    // Asks for an internal resolution and saves it. Asking for the active one
    // replaces a request still queued, which cancels it.
    void requestScale(uint32_t scale);
    bool pausing() const;
    bool canPause() const { return static_cast<bool>(m_host.setPaused); }
    bool canChangeSpeed() const { return static_cast<bool>(m_host.setSpeed); }
    std::string speedLabel(float speed) const;
    SDL_GamepadType displayedControllerType() const;
    // The Controls page's controller: the player's own, or the PlayStation
    // 2's for the keyboard's bindings, with none connected, and for one that
    // has no picture.
    PadLook displayedPad() const;
    double now() const;

    gfx::SdlGpuBackend &m_backend;
    Settings m_settings;
    std::string m_settingsPath;
    HostServices m_host;
    // The switches as this run started with them, for those that wait for a
    // restart (Rogue Galaxy: added).
    std::map<std::string, bool> m_startOptions;
    std::map<std::string, int> m_startNumbers;
    bool m_startCaptured = false;
    SDL_Window *m_window = nullptr;
    // The size render() last drew into, the window's in pixels: beside
    // the backend's displayRect, whether the picture leaves bars (Rogue
    // Galaxy: added).
    uint32_t m_targetWidth = 0u;
    uint32_t m_targetHeight = 0u;
    ImGuiContext *m_context = nullptr;
    bool m_platformReady = false;
    bool m_rendererReady = false;
    float m_appliedScale = 0.0f;

    bool m_menuOpen = false;
    SettingsPage m_page = SettingsPage::Display;
    bool m_aboutOpen = false;
    bool m_shortcutsOpen = false;
    bool m_filesOpen = false;
    // RG_UI_SCRIPT's "icons": every icon on screen, for a screenshot.
    bool m_iconSheet = false;
    bool m_windowFocused = true;
    bool m_userPaused = false;
    bool m_hostPaused = false;
    bool m_fastForward = false;
    bool m_gamepadNavHeld = false;
    RowList m_rows;
    // The titles of the host's sections drawn so far in this frame's page.
    std::set<std::string> m_drawnSections;
    // The open page's window, and whether the cursor is to be put in it.
    ImGuiWindow *m_pagePane = nullptr;
    bool m_focusPage = false;
    bool m_closeMenu = false;
    ImFont *m_titleFont = nullptr;
    PadPicture m_padPicture;
    float m_tabsBottom = 0.0f;
    float m_hintsTop = 0.0f;
    bool m_sideBeside = false; // the explanation is beside the rows, not under them
    float m_sideHeight = 0.0f;
    // The text under the rows is longer than its room: the right stick
    // scrolls it in place of the rows.
    bool m_sideOverflows = false;
    float m_sideStick = 0.0f;
    std::string m_sideRow; // what the panel held at the last frame
    bool m_quitAsk = false;
    bool m_restoreAsk = false;
    bool m_bindingsAsk = false;
    bool m_cancelPrompt = false;
    NavBefore m_navBefore;
    // The last input was a controller's, so the hints show its buttons.
    bool m_lastInputPad = false;
    // The left stick's directions as D-pad presses: left, right, up, down.
    std::array<bool, 4> m_stickHeld{};
    // RG_UI_SCRIPT's "press": the buttons a script holds, and until when.
    std::vector<std::pair<SDL_GamepadButton, uint64_t>> m_scriptButtons;
    bool m_keyboardBindings = false;
    bool m_bindingsPicked = false; // by the player; until then, by what is connected
    gfx::PadInput m_hoveredInput = gfx::PadInput::Count;
    Capture m_capture;
    // Whether the pointer is over the capture prompt (its buttons are not a
    // binding), and the mouse button a capture took, whose release the menu
    // must not see.
    bool m_capturePromptHovered = false;
    uint8_t m_captureMouseDown = 0u;
    // The key a capture took: its repeats and release are not the menu's.
    SDL_Scancode m_captureKeyDown = SDL_SCANCODE_UNKNOWN;
    uint32_t m_pendingScale = 0u;
    double m_pendingScaleSince = 0.0;

    std::vector<Toast> m_toasts;
    std::vector<std::pair<SDL_JoystickID, std::string>> m_controllerNames;

    double m_rateStart = 0.0;
    uint64_t m_rateRenders = 0u;
    uint64_t m_presents = 0u;
    float m_fps = 0.0f;
    // Below the counter when they share a corner.
    float m_toastTop = 0.0f;
    float m_messageScale = 1.0f; // of the messages, the menu open or not
    float m_fpsLeftBottom = 0.0f;

    // System > File log: the host's list as last fetched, and the filter.
    std::vector<OpenedFile> m_files;
    uint64_t m_filesVersion = 0u;
    char m_filesFilter[128] = {};
    // Its size checks (the size asked for before a read of the same file) shown.
    bool m_filesSizes = false;
    // One row a name, its last open, instead of every open.
    bool m_filesByName = false;
    // With the menu closed, at the last frame: the mouse over the window,
    // whose clicks and wheel are then its own, not the game's.
    bool m_filesHovered = false;
    double m_lastMouseMotion = 0.0;
    SDL_Cursor *m_hostCursor = nullptr;
    bool m_hostCursorShown = false;
    bool m_hostHidesCursor = false;
    SDL_Cursor *m_plainCursor = nullptr; // the one before it
    int m_uiScaleEdit = 0;

    bool m_dirty = false;
    double m_dirtyAt = 0.0;

    bool m_closePopups = false;
    std::vector<ScriptStep> m_script;
    double m_scriptStart = 0.0;

    struct Saver {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };
    std::mutex m_savedMutex;
    std::vector<std::pair<bool, std::string>> m_saved;
    std::vector<Saver> m_savers;
};

} // namespace dq8::ui
