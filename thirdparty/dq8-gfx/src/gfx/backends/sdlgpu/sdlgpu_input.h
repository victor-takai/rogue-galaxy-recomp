#pragma once

#include <SDL3/SDL.h>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace dq8::gfx {

// The PS2 pad's inputs, in the order the settings list them.
enum class PadInput : uint8_t {
    Cross, Circle, Square, Triangle,
    Up, Down, Left, Right,
    L1, R1, L2, R2, L3, R3,
    Start, Select,
    LeftStickUp, LeftStickDown, LeftStickLeft, LeftStickRight,
    RightStickUp, RightStickDown, RightStickLeft, RightStickRight,
    // Not the pad's: held, the left stick is pushed only part of the way, a
    // walk (keys push it all the way).
    Walk,
    // Nor this: a press turns the host's fast-forward on or off.
    FastForward,
    Count
};
constexpr size_t kPadInputCount = static_cast<size_t>(PadInput::Count);

// One host input: a key, a gamepad button, one direction of a gamepad axis, a
// mouse button, or a turn of the mouse wheel. The mouse's go in the keyboard's
// slots; a wheel turn is a press, never held.
struct PadBinding {
    enum class Kind : uint8_t { None, Key, Button, Axis, Mouse, Wheel };
    Kind kind = Kind::None;
    // SDL_Scancode, SDL_GamepadButton, SDL_GamepadAxis or SDL's mouse button
    // (SDL_BUTTON_LEFT to SDL_BUTTON_X2); a wheel's is 0.
    int16_t code = 0;
    int8_t direction = 1; // an axis's, or the wheel's: 1 away from you (up), -1 toward

    static PadBinding key(SDL_Scancode scancode);
    static PadBinding button(SDL_GamepadButton button);
    static PadBinding axis(SDL_GamepadAxis axis, int direction);
    static PadBinding mouse(int button);
    static PadBinding wheel(int direction);
    bool bound() const { return kind != Kind::None; }
    bool operator==(const PadBinding &) const = default;
};

constexpr size_t kBindingSlots = 2u;
using PadBindingSlots = std::array<PadBinding, kBindingSlots>;

enum class ControllerSelection : uint8_t { Any, One, None };

struct PadConfig {
    std::array<PadBindingSlots, kPadInputCount> controller{};
    std::array<PadBindingSlots, kPadInputCount> keyboard{};
    bool keyboardEnabled = true;
    ControllerSelection controllers = ControllerSelection::Any;
    // ControllerSelection::One: the model, and the serial where the device
    // reports one; the name is shown while it is disconnected.
    std::string controllerGuid;
    std::string controllerSerial;
    std::string controllerName;
    // Not saved: the device picked this session, which tells identical
    // controllers without a serial apart until it disconnects.
    SDL_JoystickID controllerInstance = 0;
    float stickDeadZone = 0.125f;
    float triggerThreshold = 0.25f;
    bool invertCameraX = false;
    bool invertCameraY = false;

    // Which keyboard defaults a settings file was written with: before 2 (no
    // `layout` in [keyboard]), the emulator-like keys (X, C, Z, V...), and a
    // file whose keys are still all those gets the new ones; 2, Esc with
    // Space on Circle, which moves to Triangle (3: Esc opens the menu and
    // goes back in it, never jumps); 3, Esc with Tab on Triangle and Enter on
    // Start, which Esc takes (4).
    static constexpr int kKeyboardLayout = 4;
    int keyboardLayout = kKeyboardLayout;

    static PadConfig defaults();
    // The keyboard's defaults of layout 1, Walk unbound.
    static std::array<PadBindingSlots, kPadInputCount> firstKeyboardLayout();
    PadBindingSlots &slots(PadInput input, bool keyboardSlots) {
        return (keyboardSlots ? keyboard : controller)[static_cast<size_t>(input)];
    }
    const PadBindingSlots &slots(PadInput input, bool keyboardSlots) const {
        return (keyboardSlots ? keyboard : controller)[static_cast<size_t>(input)];
    }
};

struct ControllerInfo {
    SDL_JoystickID id = 0;
    std::string name;
    std::string guid;
    std::string serial; // empty when the device reports none
    SDL_GamepadType type = SDL_GAMEPAD_TYPE_UNKNOWN;
    bool active = false; // drives the game under the current selection
    SDL_PowerState power = SDL_POWERSTATE_UNKNOWN;
    int batteryPercent = -1;
    bool inHand = false; // of the active ones, the one the player uses (noteUse)
};

// The pad as the game last saw it.
struct PadSnapshot {
    uint32_t held = 0u;
    uint32_t sticks = 0x80808080u;
    bool walking = false; // PadInput::Walk held
};

// The pad report's bit for a button; 0 for a stick direction.
uint32_t padButtonMask(PadInput input);
const char *padInputName(PadInput input);
// Stable lower-case names for settings files.
const char *padInputKey(PadInput input);
std::string padBindingToString(const PadBinding &binding);
// "none" is the empty binding; text that names no input gives nothing.
std::optional<PadBinding> padBindingFromString(const std::string &text);

// Main-thread SDL input, published in the PS2 pad report's button/axis encoding.
class SdlPadInput {
public:
    SdlPadInput() = default;
    SdlPadInput(const SdlPadInput &) = delete;
    SdlPadInput &operator=(const SdlPadInput &) = delete;
    ~SdlPadInput();
    bool initialize(std::string &error);
    // Every event, the menu open too: which controller the player uses.
    // Another takes over once the one in hand has been idle for a second and
    // stays so a moment after: one device that shows up as two controllers
    // (DS4Windows) presses both at once, and would switch back and forth.
    void noteUse(const SDL_Event &event);
    void handleEvent(const SDL_Event &event);
    void poll(const bool *keys, bool focused);
    void read(uint32_t &held, uint32_t &pressed, uint32_t &sticks);

    void setConfig(const PadConfig &config);
    const PadConfig &config() const { return m_config; }
    std::vector<ControllerInfo> controllers() const;
    PadSnapshot snapshot() const { return {m_held, m_sticks, m_walking}; }
    // Whether PadInput::Walk is held, as of the last poll.
    bool walking() const { return m_walking; }
    // SDL_GetTicks() of the last press of a key or mouse button bound to the
    // pad (or a wheel turn), of the last mouse motion, and of the last
    // controller button or push past half a stick: which the player uses.
    uint64_t keyboardMouseAt() const { return m_keyboardMouseAt; }
    uint64_t mouseMotionAt() const { return m_mouseMotionAt; }
    uint64_t controllerAt() const { return m_controllerAt; }
    // In the game's own menus (the host says when, before the events): the
    // right click is Circle, back, and the wheel D-pad up and down, whatever
    // they are bound to. Esc on Triangle is Circle there too; on Start it
    // presses `escape`, buttons of the pad's report, or with 0 what it is
    // bound to (the game's pause is a menu Start closes).
    // Mouse buttons and Esc held when this changes count as released until
    // they are let go, so a guard held, or the Esc that opened a menu, does
    // not close it.
    void setInMenus(bool on, uint32_t escape = 0u);
    // The host moves a pointer in those menus (it says so before the events):
    // the left click is Cross, whatever it is bound to, and with `wheel` the
    // wheel is the host's, not the D-pad's: takeWheel has its notches, down
    // positive.
    void setMenuPointer(bool on, bool wheel) {
        // Held since before, the button is neither what it was nor Cross.
        if (on != m_menuPointer)
            m_mouseSuppressed |= m_mouseButtons & SDL_BUTTON_LMASK;
        m_menuPointer = on;
        m_menuWheel = wheel;
    }
    // Presses of PadInput::FastForward since the last take, its keys aside:
    // those are the menu's, which works with the keyboard switched off.
    uint32_t takeFastForwards() { return std::exchange(m_fastForwards, 0u); }
    int takeWheel() { return std::exchange(m_wheel, 0); }
    // Left clicks since the start, those of the game's window.
    uint32_t leftClicks() const { return m_leftClicks; }
    bool leftDown() const { return (m_mouseButtons & SDL_BUTTON_LMASK) != 0u; }
    uint32_t rightClicks() const { return m_rightClicks; }
    // The pad as the bindings read the devices now, even while the menu
    // keeps it from the game; for a live preview of the bindings.
    PadSnapshot preview() const;
    // What is pressed on the controller itself, whatever it is bound to: each
    // button and stick as the input it comes bound to (its lower button is
    // Cross), the camera's inversions aside.
    PadSnapshot controllerPreview() const;
    // Buttons held now stay released for the game until they are let go, so a
    // button that closed the menu does not reach the game as a fresh press.
    void suppressHeld();

private:
    struct Gamepad {
        SDL_Gamepad *handle = nullptr;
        std::string guid;
        std::string serial;
        std::array<bool, SDL_GAMEPAD_AXIS_COUNT * 2> axisPressed{};
    };
    // `overrides`: with the game's menus' own meanings of the right click,
    // the wheel and Esc (the live game), or as Controls lists the bindings.
    PadSnapshot sample(const PadConfig &config, const bool *keys, SDL_MouseButtonFlags mouse,
                       bool overrides = true) const;
    // Whether Esc is on `input`: on Triangle or Start the game's menus give it
    // a meaning of theirs, a player's other use of it stays.
    bool escIsOn(PadInput input) const;
    // What it presses in them now, 0 for what it is bound to.
    uint32_t escapeInMenus() const;
    void press(PadInput input, uint64_t at); // `at`: the event's timestamp
    void openGamepad(SDL_JoystickID id);
    void openAll();
    void clearState();
    bool gamepadActive(const Gamepad &gamepad) const;
    // The one that plays under ControllerSelection::One, if connected.
    const Gamepad *chosenGamepad() const;
    Gamepad *findGamepad(SDL_JoystickID id);
    bool takenOver(uint64_t now) const { return m_nextInHand != 0 && now - m_nextAt >= 250u; }

    PadConfig m_config = PadConfig::defaults();
    std::vector<Gamepad> m_gamepads;
    SDL_JoystickID m_inHand = 0, m_nextInHand = 0;  // the one used, and the one taking over
    uint64_t m_inHandAt = 0u, m_nextAt = 0u;        // its last use; the other's first
    bool m_initialized = false;
    uint32_t m_held = 0u;
    uint32_t m_pressed = 0u;
    uint32_t m_suppressed = 0u;
    bool m_suppressPending = false;
    uint32_t m_sticks = 0x80808080u;
    bool m_walking = false;
    bool m_inMenus = false;
    uint32_t m_menuEscape = 0u;
    uint32_t m_fastForwards = 0u;
    uint64_t m_fastForwardAt = 0u; // the last press seen, in nanoseconds
    bool m_menuPointer = false;
    bool m_menuWheel = false;
    int m_wheel = 0;
    uint32_t m_leftClicks = 0u;
    uint32_t m_rightClicks = 0u;
    bool m_escSuppressed = false;
    SDL_MouseButtonFlags m_mouseButtons = 0u;
    SDL_MouseButtonFlags m_mouseSuppressed = 0u;
    uint64_t m_keyboardMouseAt = 0u;
    uint64_t m_mouseMotionAt = 0u;
    uint64_t m_controllerAt = 0u;
};

} // namespace dq8::gfx
