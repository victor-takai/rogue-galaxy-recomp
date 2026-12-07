#include "graphics.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_set>
#include <utility>

#include "debug/gs_census.h"
#include "debug/gs_timing.h"
#include "debug/sampler.h"
#include "debug/stall_watch.h"
#include "depth_reads.h"
#include "flip_pacing.h"
#include "gs_tripwire.h"
#include "battle_rates.h"
#include "button_glyphs.h"
#include "update_check.h"
#include "camera_view.h"
#include "dc_balance.h"
#include "dev_tools.h"
#include "draw_distance.h"
#include "free_camera.h"
#include "mouse_camera.h"
#include "instant_text.h"
#include "text_language.h"
#include "voice_language.h"
#include "map_chests.h"
#include "native_renderer.h"
#include "loading_screen.h"
#include "opening.h"
#include "quick_scenes.h"
// RG_REVISION, written by the build (src/CMakeLists.txt).
#include "rg_revision.h"
#include "scene_timing.h"
#include "settings_pages.h"
#include "shop_prices.h"
#include "texture_pack.h"
#include "typeface_letters.h"
#include "vif1_thread.h"
#include "hud_size.h"
#include "inventory.h"
#include "widescreen.h"
#include "ps2_runtime.h"
#include "stick_response.h"
#include "runtime/gs/gs_cpu_backend.h"
#include "Stubs/Pad.h"
#include "runtime/gs/gs_frontend.h"
#include "runtime/gs/gs_threaded_backend.h"

#if defined(RG_HAS_SDLGPU)
#include <SDL3/SDL.h>

#include "gfx/backends/sdlgpu/sdlgpu_backend.h"
#include "gfx/native/native_pipeline.h"
#include "ps2_host_present.h"
#include "runtime/ee_scheduler.h"
#include "runtime/ps2_native_iop.h"
#include "runtime/ps2_pad_host.h"
#include "ui/ui_overlay.h"

#include <cctype>
#include <cmath>
#include <filesystem>
#include <vector>

// stb_image, as the runtime's raylib builds it.
extern "C" unsigned char *stbi_load(const char *filename, int *x, int *y, int *comp, int req_comp);
extern "C" void stbi_image_free(void *retval_from_stbi_load);
#endif

namespace rg::graphics
{
namespace
{

std::string env(const char *name, const char *fallback)
{
    const char *value = std::getenv(name);
    return (value && *value) ? value : fallback;
}

// A Steam Deck: Steam sets SteamDeck=1 in Game Mode (natively and under
// Proton); desktop mode does not, but the machine says what it is.
bool onSteamDeck()
{
    if (env("SteamDeck", "0") == "1")
    {
        return true;
    }
#if defined(__linux__)
    std::FILE *file = std::fopen("/sys/class/dmi/id/product_name", "r");
    if (file)
    {
        char name[64] = {};
        std::fgets(name, sizeof name, file);
        std::fclose(file);
        return std::strncmp(name, "Jupiter", 7) == 0 || std::strncmp(name, "Galileo", 7) == 0;
    }
#endif
    return false;
}

#if defined(RG_HAS_SDLGPU)
bool g_hasMenu = false;
dq8::ui::Overlay *g_menu = nullptr;
// The menu's pause (F2, or with the window's focus lost): the mouse camera
// lets the mouse go meanwhile.
std::atomic<bool> g_hostPaused{false};
PS2Runtime *g_runtime = nullptr;

// The game's speed: the menu's (fast-forward, 0 unpaced) times a quick
// scene's (src/quick_scenes.h); the main thread's alone.
double g_menuSpeed = 1.0;
double g_sceneSpeed = 1.0;

void applySpeed()
{
    if (g_runtime)
    {
        g_runtime->eeScheduler().setHostSpeed(g_menuSpeed > 0.0 ? g_menuSpeed * g_sceneSpeed : 0.0);
    }
}

// RG_SPEED (createMenu): each speed set once its pad read comes, in order.
struct ScriptedSpeed
{
    double value;
    uint64_t from;
};
std::vector<ScriptedSpeed> g_scriptedSpeeds;
size_t g_scriptedSpeedNext = 0u;

void followQuickScenes()
{
    if (!g_runtime)
    {
        return;
    }
    // Pad reads, the clock RG_INPUT_CLOCK=pad scripts count, not vsyncs; read
    // only while a step is left, since the snapshot takes the pad's locks.
    // Checked once a present, so unpaced a step lands a few reads late.
    if (g_scriptedSpeedNext < g_scriptedSpeeds.size())
    {
        const uint64_t reads = ps2_stubs::getPadDebugSnapshot().ports[0][0].readCount;
        while (g_scriptedSpeedNext < g_scriptedSpeeds.size() && reads >= g_scriptedSpeeds[g_scriptedSpeedNext].from)
        {
            g_menuSpeed = g_scriptedSpeeds[g_scriptedSpeedNext++].value;
            applySpeed();
        }
    }
    const double scene = rg::quickscenes::speed(g_runtime->memory().getRDRAM());
    if (scene != g_sceneSpeed)
    {
        g_sceneSpeed = scene;
        applySpeed();
    }
}

// The game's text shows the buttons of the controller driving it (the menu's
// "Buttons in the game's text").
std::atomic<bool> g_controllerButtons{true};

// What a controller calls the button a PlayStation button is bound to, as a
// picture the game's text can show: an Xbox pad's (or a pad SDL does not
// know, taken as one); a PlayStation or Nintendo pad keeps the game's.
rg::buttons::Glyph glyphFor(const dq8::gfx::PadBinding &binding, SDL_GamepadType type)
{
    using rg::buttons::Glyph;
    if (binding.kind == dq8::gfx::PadBinding::Kind::Axis)
    {
        if (binding.code == SDL_GAMEPAD_AXIS_LEFT_TRIGGER)
            return Glyph::LT;
        if (binding.code == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)
            return Glyph::RT;
        return Glyph::PlayStation;
    }
    if (binding.kind != dq8::gfx::PadBinding::Kind::Button)
        return Glyph::PlayStation;
    const auto button = static_cast<SDL_GamepadButton>(binding.code);
    switch (button)
    {
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
        return Glyph::LB;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
        return Glyph::RB;
    case SDL_GAMEPAD_BUTTON_SOUTH:
        return Glyph::A;
    case SDL_GAMEPAD_BUTTON_EAST:
        return Glyph::B;
    case SDL_GAMEPAD_BUTTON_WEST:
        return Glyph::X;
    case SDL_GAMEPAD_BUTTON_NORTH:
        return Glyph::Y;
    default:
        return Glyph::PlayStation;
    }
}

// What the game's text shows for a key or mouse button: a letter or digit,
// a short name (TAB, ESC...), or a picture (the mouse's buttons, the space
// bar, the arrows).
rg::buttons::KeyLabel keyLabelFor(const dq8::gfx::PadBinding &binding)
{
    using dq8::gfx::PadBinding;
    using rg::buttons::KeyIcon;
    rg::buttons::KeyLabel label;
    const auto text = [&](const char *value) { std::snprintf(label.text, sizeof(label.text), "%s", value); };
    if (binding.kind == PadBinding::Kind::Mouse)
    {
        switch (binding.code)
        {
        case SDL_BUTTON_LEFT:
            label.icon = KeyIcon::MouseLeft;
            break;
        case SDL_BUTTON_RIGHT:
            label.icon = KeyIcon::MouseRight;
            break;
        case SDL_BUTTON_MIDDLE:
            label.icon = KeyIcon::MouseMiddle;
            break;
        default:
            text(binding.code == SDL_BUTTON_X1 ? "M4" : "M5");
            break;
        }
        return label;
    }
    if (binding.kind == PadBinding::Kind::Wheel)
    {
        text("WHL");
        return label;
    }
    if (binding.kind != PadBinding::Kind::Key)
    {
        text("?");
        return label;
    }
    const auto scancode = static_cast<SDL_Scancode>(binding.code);
    switch (scancode)
    {
    case SDL_SCANCODE_SPACE:
        label.icon = KeyIcon::Space;
        return label;
    case SDL_SCANCODE_UP:
        label.icon = KeyIcon::Up;
        return label;
    case SDL_SCANCODE_DOWN:
        label.icon = KeyIcon::Down;
        return label;
    case SDL_SCANCODE_LEFT:
        label.icon = KeyIcon::Left;
        return label;
    case SDL_SCANCODE_RIGHT:
        label.icon = KeyIcon::Right;
        return label;
    case SDL_SCANCODE_TAB:
        text("TAB");
        return label;
    case SDL_SCANCODE_ESCAPE:
        text("ESC");
        return label;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
        text("ENT");
        return label;
    case SDL_SCANCODE_BACKSPACE:
        text("BSP");
        return label;
    case SDL_SCANCODE_LSHIFT:
    case SDL_SCANCODE_RSHIFT:
        text("SHF");
        return label;
    case SDL_SCANCODE_LCTRL:
    case SDL_SCANCODE_RCTRL:
        text("CTL");
        return label;
    case SDL_SCANCODE_LALT:
    case SDL_SCANCODE_RALT:
        text("ALT");
        return label;
    case SDL_SCANCODE_CAPSLOCK:
        text("CAP");
        return label;
    default:
        break;
    }
    // Otherwise the first letters and digits of what the player's keyboard
    // prints on the key (an AZERTY's A where a QWERTY has Q), or of its US
    // name when that has none (the AZERTY's &, whose key also says 1):
    // "Keypad 7" is 7, F10 is F10, up to three.
    const auto take = [&](std::string name) {
        if (name.rfind("Keypad ", 0) == 0)
            name = name.substr(7);
        size_t length = 0;
        for (const char c : name)
        {
            if (length < 3 && std::isalnum(static_cast<unsigned char>(c)))
                label.text[length++] = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        label.text[length] = '\0';
        return length > 0;
    };
    if (!take(SDL_GetKeyName(SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false))) &&
        !take(SDL_GetScancodeName(scancode)))
        text("?");
    return label;
}

bool xboxLike(SDL_GamepadType type)
{
    switch (type)
    {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return false;
    default:
        return true;
    }
}

// Twice a second, the pictures for Cross, Circle, Square, Triangle, L1, R1,
// L2 and R2: each one's first binding on what the player last pressed, the
// keyboard and mouse or the controller driving the game, as that controller
// names it (a PlayStation or Nintendo pad keeps the game's). Before any
// press, the game's own: scripted runs with no controller keep their frames.
void updateButtonGlyphs(dq8::gfx::SdlGpuBackend &backend)
{
    static auto last = std::chrono::steady_clock::time_point{};
    const auto now = std::chrono::steady_clock::now();
    if (now - last < std::chrono::milliseconds(500))
        return;
    last = now;
    rg::buttons::Glyphs glyphs{};
    rg::buttons::KeyLabels labels{};
    if (g_controllerButtons.load(std::memory_order_relaxed))
    {
        using dq8::gfx::PadInput;
        constexpr PadInput kInputs[rg::buttons::kButtons] = {PadInput::Cross, PadInput::Circle, PadInput::Square,
                                                             PadInput::Triangle, PadInput::L1, PadInput::R1,
                                                             PadInput::L2, PadInput::R2};
        dq8::gfx::SdlPadInput &pad = backend.padInput();
        bool active = false;
        SDL_GamepadType type = SDL_GAMEPAD_TYPE_UNKNOWN;
        for (const dq8::gfx::ControllerInfo &controller : pad.controllers())
        {
            if (controller.active)
            {
                active = true;
                type = controller.type;
                break;
            }
        }
        const bool keyboard = pad.config().keyboardEnabled && pad.keyboardMouseAt() > pad.controllerAt();
        if (keyboard)
        {
            for (size_t i = 0; i < rg::buttons::kButtons; ++i)
            {
                for (const dq8::gfx::PadBinding &binding : pad.config().slots(kInputs[i], true))
                {
                    if (binding.bound())
                    {
                        glyphs[i] = rg::buttons::Glyph::Key;
                        labels[i] = keyLabelFor(binding);
                        break;
                    }
                }
            }
        }
        else if (active && xboxLike(type))
        {
            for (size_t i = 0; i < rg::buttons::kButtons; ++i)
            {
                for (const dq8::gfx::PadBinding &binding : pad.config().slots(kInputs[i], false))
                {
                    if (binding.bound())
                    {
                        glyphs[i] = glyphFor(binding, type);
                        break;
                    }
                }
            }
        }
    }
    rg::buttons::setGlyphs(glyphs, labels);
}

// What the menu's game options switch, and the game's Settings screen's
// pages of them too.
void applyGameOption(const std::string &key, bool on)
{
    rg::settingspages::noteOption(key, on);
    if (key == "sixty_fps")
        rg::timing::setSixtyFpsPreferred(on);
    else if (key == "widescreen")
        rg::widescreen::setEnabled(on);
    else if (key == "controller_buttons")
        g_controllerButtons.store(on, std::memory_order_relaxed);
    else if (key == "check_updates")
        rg::updates::setEnabled(on);
    else if (key == "skip_opening")
        rg::opening::setSkip(on);
    else if (key == "instant_loading_recap")
        rg::loading::setInstantRecap(on);
    else if (key == "instant_text")
        rg::instanttext::setEnabled(on);
    else if (key == "typeface_letters")
        rg::typeface::setEnabled(on);
    else if (key.rfind("texture_pack_", 0) == 0)
        rg::texturePack::setPackEnabled(key.substr(13), on);
    else if (key == "japanese_voices")
        rg::voicelanguage::setEnabled(on);
    else if (key == "director_cut_balance")
        rg::dcbalance::setBalance(on);
    else if (key == "director_cut_enemies")
        rg::dcbalance::setEnemyBehavior(on);
    else if (key == "director_cut_party_ai")
        rg::dcbalance::setPartyAi(on);
    else if (key == "full_bag_to_storage")
        rg::inventory::setFullBagToStorage(on);
    else if (key == "stack_limit_99")
        rg::inventory::setStackLimit99(on);
    else if (key == "bigger_bag")
        rg::inventory::setBiggerBag(on);
    else if (key == "map_chests")
        rg::mapchests::setEnabled(on);
    else if (key == "dev_tools")
        rg::devtools::setEnabled(on);
    else if (key == "native_renderer")
        rg::nativerenderer::setPreferred(on);
    else if (key == "free_camera")
        rg::freecamera::setEnabled(on);
    else if (key == "faster_camera")
        rg::cameraview::setFasterTurn(on);
    else if (key == "mouse_camera")
        rg::mousecamera::setEnabled(on);
    else if (key == "mouse_invert_vertical")
        rg::mousecamera::setInvertVertical(on);
    else if (key == "fast_transporter")
        rg::quickscenes::setFastTransporter(on);
    else if (key == "challenges_any_level")
        rg::battlerates::setChallengesAnyLevel(on);
    else if (key == "insects_never_escape")
        rg::battlerates::setInsectsNeverEscape(on);
}

void applyGameNumber(const std::string &key, int value)
{
    rg::settingspages::noteNumber(key, value);
    if (key == "field_of_view")
        rg::cameraview::setFieldOfView(value);
    else if (key == "camera_distance")
        rg::cameraview::setDistance(value);
    else if (key == "mouse_sensitivity")
        rg::mousecamera::setSensitivity(value);
    else if (key == "draw_distance")
        rg::drawdistance::setPercent(value);
    else if (key == "minimap_size")
        rg::hudsize::setMinimapSize(value);
    else if (key == "compass_size")
        rg::hudsize::setCompassSize(value);
    else if (key == "encounter_rate")
        rg::battlerates::setEncounterRate(value);
    else if (key == "challenge_chance")
        rg::battlerates::setChallengeChance(value);
    else if (key == "battle_experience")
        rg::battlerates::setExperience(value);
    else if (key == "battle_money")
        rg::battlerates::setMoney(value);
    else if (key == "item_drops")
        rg::battlerates::setItemDrops(value);
    else if (key == "weapon_growth")
        rg::battlerates::setWeaponGrowth(value);
    else if (key == "shop_prices")
        rg::shopprices::setPercent(value);
    else if (key == "action_gauge")
        rg::battlerates::setActionGauge(value);
    else if (key == "text_language")
        rg::textlanguage::setPreferred(value);
}

// The text's languages, numbered as Language > Text's choices.
constexpr int kTextLanguages = 5;

// What the discs' install scripts left in the disc folder. Looked at again
// when the menu asks after a second without asking (a page shown again),
// not on each of its frames: a disc installed while the game runs counts
// the next time its page is opened.
struct Installed
{
    bool balance = false;                  // Director's Cut balance
    bool files = false;                    // Director's Cut enemy behavior and party AI
    bool japanese = false;                 // Undub
    bool languages[kTextLanguages] = {};   // Text (English always)
    bool european = false;                 // any of those but English
};

const Installed &installed()
{
    static Installed known;
    static std::chrono::steady_clock::time_point asked;
    static bool ever = false;
    const auto now = std::chrono::steady_clock::now();
    if (!ever || now - asked >= std::chrono::seconds(1))
    {
        known.balance = rg::dcbalance::balanceInstalled();
        known.files = rg::dcbalance::filesInstalled();
        known.japanese = rg::voicelanguage::installed();
        known.european = false;
        for (int language = 0; language < kTextLanguages; ++language)
        {
            known.languages[language] = rg::textlanguage::installed(language);
            known.european = known.european || (language != 0 && known.languages[language]);
        }
        ever = true;
    }
    asked = now;
    return known;
}

// A game option that does nothing now, as the line the menu shows under it
// greyed out (HostServices::gameOptionBlocked): what would make it work.
// `aspect` is Display > Aspect ratio as the presenter has it, the one
// rg::widescreen::shownWide() comes from. The window's thread, the menu's.
const char *gameOptionBlocked(const std::string &key, dq8::gfx::SdlGpuAspect aspect)
{
    if ((key == "mouse_sensitivity" || key == "mouse_invert_vertical") && !rg::mousecamera::enabled())
        return "Turn on Mouse camera for this.";
    if (key == "widescreen" && !rg::widescreen::shownWide())
    {
        // Under Auto or Stretch the window is no wider than 4:3 (a 4:3
        // screen, or a tall window).
        return aspect == dq8::gfx::SdlGpuAspect::Standard || aspect == dq8::gfx::SdlGpuAspect::Native
                   ? "Set Display > Aspect ratio to Auto for this."
                   : "Needs a window wider than 4:3, or Display > Aspect ratio on 16:9.";
    }
    const bool balance = key == "director_cut_balance";
    if (balance || key == "director_cut_enemies" || key == "director_cut_party_ai" || key == "japanese_voices")
    {
        const Installed &have = installed();
        const bool there = balance ? have.balance : key == "japanese_voices" ? have.japanese : have.files;
        if (!there)
            return have.japanese ? "Run Install-Undub.bat again for this: it adds these files."
                                 : "Needs your Japanese disc: run Install-Undub.bat.";
    }
    if (key == "text_language" && !installed().european)
        return "Needs your European disc: run Install-European.bat.";
    return nullptr;
}

// A button of a game option that would do nothing
// (HostServices::gameChoiceBlocked): a language Install-European.bat did not
// make (its --languages can leave some out).
bool gameChoiceBlocked(const std::string &key, int value)
{
    return key == "text_language" && value >= 0 && value < kTextLanguages && !installed().languages[value];
}

// F9 and F10 presses, counted as SDL queues their key-down events. pump()
// read the keyboard state once a presented frame, and a quick tap between two
// of them went unseen, most of all in a drop, when frames are long: the
// player's marks of 2026-10-20 never reached the log.
std::atomic<unsigned> g_f9Presses{0u};
std::atomic<unsigned> g_f10Presses{0u};
std::atomic<unsigned> g_f7Presses{0u};
// F6 turns the free camera on or off.
std::atomic<unsigned> g_f6Presses{0u};
// F8 turns the typeface letters on or off, while their switch is shown.
std::atomic<unsigned> g_f8Presses{0u};
// Typeface letters held back until its work is finished (2026-12-05): no
// switch in F1, F8 does nothing and is not listed among the shortcuts, and a
// switch saved on is not applied (the menu applies the switches it shows
// alone). RG_TYPEFACE_LETTERS=1 still turns them on, for tests.
constexpr bool kTypefaceLettersShown = false;
// The longest gap between two pump() calls since the stats line last printed
// it. The presenter loop calls pump several times a frame, so this is not the
// frame time (the backend's "longest frame" is) but the longest the main
// thread was held up: by a wait for the GS, a present, a load.
std::atomic<int64_t> g_longestPumpGapNanos{0};

std::string mainStallReport()
{
    const int64_t longest = g_longestPumpGapNanos.exchange(0, std::memory_order_relaxed);
    char text[48];
    std::snprintf(text, sizeof(text), " | main stall %.1f ms", static_cast<double>(longest) / 1e6);
    return text;
}

bool SDLCALL countMarkKeys(void *, SDL_Event *event)
{
    if (event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat)
    {
        if (event->key.scancode == SDL_SCANCODE_F9)
        {
            g_f9Presses.fetch_add(1u, std::memory_order_relaxed);
        }
        else if (event->key.scancode == SDL_SCANCODE_F10)
        {
            g_f10Presses.fetch_add(1u, std::memory_order_relaxed);
        }
        else if (event->key.scancode == SDL_SCANCODE_F7)
        {
            g_f7Presses.fetch_add(1u, std::memory_order_relaxed);
        }
        else if (event->key.scancode == SDL_SCANCODE_F6 && !(g_menu && g_menu->capturingBinding()))
        {
            // Not while the menu waits for a key to bind, which F6 is not
            // (ui_overlay.cpp's reservedKey).
            g_f6Presses.fetch_add(1u, std::memory_order_relaxed);
        }
        else if (event->key.scancode == SDL_SCANCODE_F8 && !(g_menu && g_menu->capturingBinding()))
        {
            g_f8Presses.fetch_add(1u, std::memory_order_relaxed);
        }
    }
    return true;
}

// A key bound to the pad before it became a shortcut (Controls took F6 and
// F8 until then, and a saved binding stays) is left the player's: the
// shortcut does nothing, rather than both acting at each press.
bool boundToPad(const dq8::gfx::PadConfig &config, SDL_Scancode key)
{
    if (!config.keyboardEnabled)
    {
        return false;
    }
    for (const dq8::gfx::PadBindingSlots &slots : config.keyboard)
    {
        for (const dq8::gfx::PadBinding &binding : slots)
        {
            if (binding.kind == dq8::gfx::PadBinding::Kind::Key && binding.code == key)
            {
                return true;
            }
        }
    }
    return false;
}

// F8: the menu's Typeface letters switch flipped, so F1 shows the same and
// it is saved. At 1x, where the switch is greyed out, a toast says why and
// it stays as it is.
void toggleTypefaceLetters()
{
    if (!g_menu)
    {
        rg::typeface::setEnabled(!rg::typeface::enabled());
        return;
    }
    if (g_menu->shownResolutionScale() <= 1u)
    {
        g_menu->notify("Typeface letters show above 1\xC3\x97: raise Display > Internal resolution for them",
                       dq8::ui::Icon::Info);
        return;
    }
    if (rg::typeface::forced())
    {
        g_menu->notify(rg::typeface::enabled() ? "Typeface letters are held on by RG_TYPEFACE_LETTERS"
                                               : "Typeface letters are held off by RG_TYPEFACE_LETTERS",
                       dq8::ui::Icon::Info);
        return;
    }
    // Off by default, as its switch (createMenu).
    const auto &options = g_menu->settings().gameOptions;
    const auto found = options.find("typeface_letters");
    const bool on = !(found != options.end() && found->second);
    g_menu->setGameOptionValue("typeface_letters", on);
    g_menu->notify(on ? "Typeface letters on" : "Typeface letters off", dq8::ui::Icon::Interface);
}

// "Walk (hold)" (Controls): the left stick at 70% of its push each way, after
// the squaring (src/stick_response.cpp). The game drops the first 50 of an
// axis's 128 steps and runs from a length of 0.9, so a key's full push
// walks, at 0.51 straight and 0.72 on a diagonal.
uint32_t walkSticks(uint32_t sticks)
{
    constexpr float kWalkPush = 0.7f;
    const auto scaled = [](uint32_t byte) {
        const long value = std::lround(128.0f + (static_cast<float>(byte) - 128.0f) * kWalkPush);
        return static_cast<uint32_t>(std::clamp(value, 0L, 255L));
    };
    const uint32_t lx = scaled((sticks >> 8u) & 0xFFu);
    const uint32_t ly = scaled(sticks & 0xFFu);
    return (sticks & 0xFFFF0000u) | (lx << 8u) | ly;
}

// DQ8_GFX_SCREENSHOT_DIR/_EVERY for the native present, as the GS's latch
// writes them: frame_<guest vsync>.ppm.
void writeNativeScreenshot(const PresentationFrame &frame)
{
    static const char *directory = std::getenv("DQ8_GFX_SCREENSHOT_DIR");
    static const uint64_t every = [] {
        const char *value = std::getenv("DQ8_GFX_SCREENSHOT_EVERY");
        const long long parsed = value ? std::atoll(value) : 0;
        return parsed > 0 ? static_cast<uint64_t>(parsed) : 60ull;
    }();
    if (!directory || !*directory || frame.width == 0u || frame.height == 0u)
        return;
    const uint32_t pitch = frame.rowPitchBytes ? frame.rowPitchBytes : frame.width * 4u;
    if (frame.pixels.size() < static_cast<size_t>(pitch) * frame.height)
        return;
    const uint64_t tick = ps2PadCurrentGuestFrame();
    static uint64_t lastWritten = UINT64_MAX;
    if (lastWritten != UINT64_MAX && tick < lastWritten + every)
        return;
    lastWritten = tick;
    char path[512];
    std::snprintf(path, sizeof(path), "%s/frame_%06llu.ppm", directory, static_cast<unsigned long long>(tick));
    FILE *out = std::fopen(path, "wb");
    if (!out)
        return;
    std::fprintf(out, "P6\n%u %u\n255\n", frame.width, frame.height);
    std::vector<uint8_t> rgb(static_cast<size_t>(frame.width) * 3u);
    for (uint32_t y = 0; y < frame.height; ++y)
    {
        const uint8_t *row = frame.pixels.data() + static_cast<size_t>(y) * pitch;
        for (uint32_t x = 0; x < frame.width; ++x)
            std::memcpy(rgb.data() + x * 3u, row + x * 4u, 3u);
        std::fwrite(rgb.data(), 1, rgb.size(), out);
    }
    std::fclose(out);
}

// The runtime's host present hook (ps2_host_present.h), on every pass of the
// presenter loop; newTick at a new guest vsync.
//
// On the GS display (the default), a flip that landed after the presenter's
// look at a tick is shown at once instead of at the next tick
// (flip_pacing.h, showLateFlip); at a tick the runtime's latch shows it.
//
// Under the native pipeline, step 7d of docs/NATIVE-PIPELINE.md: the
// presenting thread shows the frame each flip closed (flip_pacing.cpp
// pushes its Present record) through the backend's native present, in place
// of the GS's display (PMODE/DISPFB). It also answers the game's colour
// reads, which wait on the game's thread beside it. Without a flip for
// 200 ms (the game is not drawing frames of its own) the last frame is shown
// at every vsync, so the window and the menu keep up.
bool presentHook(void *userData, bool newTick)
{
    if (!dq8::gfx::native::enabled())
        return rg::graphics::showLateFlip(newTick);
    auto *backend = static_cast<dq8::gfx::SdlGpuBackend *>(userData);
    backend->serveNativeReads();
    // A flip returns from its vsync wait at the same tick this thread sees,
    // so looking only at the tick loses the race about one frame in nine on
    // the Steam Deck: the flip lands a moment later, waits for the next tick
    // and is replaced there, unseen. A flip is shown as soon as it lands, on
    // any pass of the presenter loop. RG_NATIVE_PRESENT_TICK=1 goes back to
    // the tick.
    static const bool onlyAtTick = [] {
        const char *value = std::getenv("RG_NATIVE_PRESENT_TICK");
        return value && *value && *value != '0';
    }();
    if (onlyAtTick && !newTick)
        return true;
    using Clock = std::chrono::steady_clock;
    static uint64_t shownFlip = 0u;
    static Clock::time_point flipAt{};
    const uint64_t flips = rg::graphics::guestFlips();
    const Clock::time_point now = Clock::now();
    if (flips != shownFlip)
    {
        shownFlip = flips;
        flipAt = now;
        dq8::gfx::notePresentationFlip(rg::graphics::lastFlipTime(), now);
    }
    // Between ticks only a new flip is shown; at a tick, a paused game's
    // last frame is shown again after 200 ms, as before.
    else if (!newTick || now - flipAt < std::chrono::milliseconds(200))
        return true;
    const PresentationFrame frame = backend->presentNativeFrame();
    if (frame.mode == GSPresentationMode::HostPixels)
        writeNativeScreenshot(frame);
    return true;
}

// Called once per frame by the runtime when the backend owns the window:
// services SDL events (the menu takes its own first) and hands the host pad
// to the runtime.
bool pump(void *userData)
{
    auto *backend = static_cast<dq8::gfx::SdlGpuBackend *>(userData);
    debug::notePresenterLoop();
    static const bool watching = SDL_AddEventWatch(&countMarkKeys, nullptr);
    (void)watching;
    {
        static auto previous = std::chrono::steady_clock::now();
        const auto now = std::chrono::steady_clock::now();
        const int64_t gap = std::chrono::duration_cast<std::chrono::nanoseconds>(now - previous).count();
        previous = now;
        int64_t longest = g_longestPumpGapNanos.load(std::memory_order_relaxed);
        while (gap > longest &&
               !g_longestPumpGapNanos.compare_exchange_weak(longest, gap, std::memory_order_relaxed))
        {
        }
    }
    // In the game's menus the right click and Esc (on Triangle) go back and
    // the wheel moves up and down; in play Esc opens the menu. Before the
    // events are read.
    backend->padInput().setInMenus(g_runtime != nullptr &&
                                     rg::mousecamera::inGameMenu(g_runtime->memory().getRDRAM()));
    if (!backend->pumpEvents())
    {
        return false;
    }
    {
        const dq8::gfx::SdlPadInput &pad = backend->padInput();
        rg::mousecamera::pump(backend->window(),
                              (g_menu && g_menu->capturesInput()) || g_hostPaused.load(std::memory_order_relaxed),
                              {pad.keyboardMouseAt(), pad.mouseMotionAt(), pad.controllerAt()});
    }
    updateButtonGlyphs(*backend);
    // The shape the picture takes with Widescreen on, for the game's camera:
    // under Auto the window's.
    int windowWidth = 0, windowHeight = 0;
    if (SDL_GetWindowSizeInPixels(backend->window(), &windowWidth, &windowHeight) && windowWidth > 0 &&
        windowHeight > 0)
    {
        rg::widescreen::setAspect(static_cast<float>(dq8::gfx::sdlGpuDisplayAspect(
            backend->displayOptions(), 512u, 448u, static_cast<uint32_t>(windowWidth),
            static_cast<uint32_t>(windowHeight), 1)));
        // The shape shown now, wide or not, for the letters' "+": a frame
        // pixel's, its 2D stretched with the picture.
        rg::typeface::setPixelShape(dq8::gfx::sdlGpuDisplayAspect(backend->displayOptions(), 512u, 448u,
                                                                  static_cast<uint32_t>(windowWidth),
                                                                  static_cast<uint32_t>(windowHeight),
                                                                  rg::widescreen::wide() ? 1 : 0) *
                                    448.0 / 512.0);
    }
    // The menu has F11 and Alt+Enter; without it, F11 still toggles.
    static bool f11WasDown = false;
    const bool f11Down = !g_hasMenu && SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_F11];
    if (f11Down && !f11WasDown)
    {
        SDL_Window *window = backend->window();
        SDL_SetWindowFullscreen(window, (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) == 0);
    }
    f11WasDown = f11Down;
    // F9 writes "[mark] N s" to the log: pressed when a drop is felt, it
    // puts the moment next to the [gfx] lines of that second.
    static const auto markStart = std::chrono::steady_clock::now();
    for (unsigned n = g_f9Presses.exchange(0u, std::memory_order_relaxed); n > 0u; --n)
    {
        // On stderr with the stats lines, so a mark cannot cut one in two.
        std::fprintf(stderr, "[mark] %.1f s\n",
                     std::chrono::duration<double>(std::chrono::steady_clock::now() - markStart).count());
        // With the profile launcher, the mark also opens a profile window.
        debug::requestProfileWindow();
    }
    // F7 logs the next GS frame with RG_GS_CAPTURE (debug\RogueGalaxy-capture.bat).
    for (unsigned n = g_f7Presses.exchange(0u, std::memory_order_relaxed); n > 0u; --n)
    {
        std::fprintf(stderr, "[mark] F7: frame capture requested\n");
        debug::requestFrameCapture();
        rg::timing::requestStateReport();
    }
    // F10 writes the stall watchdog's report now (the guest threads, their
    // waits, the host stacks), for a freeze that keeps flipping.
    if (g_f10Presses.exchange(0u, std::memory_order_relaxed) != 0u)
    {
        std::fprintf(stderr, "[mark] F10: stall report requested\n");
        debug::requestStallReport();
    }
    const dq8::gfx::PadConfig &padConfig = backend->padInput().config();
    if (g_f6Presses.exchange(0u, std::memory_order_relaxed) % 2u != 0u && !boundToPad(padConfig, SDL_SCANCODE_F6))
    {
        rg::freecamera::setEnabled(!rg::freecamera::enabled());
    }
    if (g_f8Presses.exchange(0u, std::memory_order_relaxed) % 2u != 0u && kTypefaceLettersShown &&
        !boundToPad(padConfig, SDL_SCANCODE_F8))
    {
        toggleTypefaceLetters();
    }
    // Changes made on the game's Settings screen (its pages are there with
    // the menu alone), kept as the menu's own.
    for (rg::settingspages::Change change; g_menu && rg::settingspages::takeChange(change);)
    {
        if (change.number)
            g_menu->setGameNumberValue(change.key, change.value);
        else
            g_menu->setGameOptionValue(change.key, change.value != 0);
    }
    followQuickScenes();
    // The free camera turned on or off, by F6, either menu or Start: a toast.
    static bool freeCameraWas = false;
    if (const bool freeCamera = rg::freecamera::enabled(); freeCamera != freeCameraWas)
    {
        freeCameraWas = freeCamera;
        if (g_menu)
        {
            g_menu->notify(freeCamera ? "Free camera on: Start or F6 to leave" : "Free camera off",
                           dq8::ui::Icon::Camera);
        }
    }
    // Items the bag had no room for, sent to the storage.
    if (const unsigned sent = rg::inventory::takeSentToStorage(); sent != 0u && g_menu)
    {
        g_menu->notify(sent == 1u ? "The bag is full: the item went to the transporter's item storage"
                                  : "The bag is full: " + std::to_string(sent) +
                                        " items went to the transporter's item storage",
                       dq8::ui::Icon::Info);
    }
    // A newer release found by the check of this run: a toast, once.
    static bool releaseTold = false;
    static auto releaseAsked = std::chrono::steady_clock::time_point{};
    if (!releaseTold && g_menu && std::chrono::steady_clock::now() - releaseAsked > std::chrono::seconds(1))
    {
        releaseAsked = std::chrono::steady_clock::now();
        if (const rg::updates::Release newer = rg::updates::newer(); !newer.version.empty())
        {
            releaseTold = true;
            g_menu->notify("Version " + newer.version + " is out: run Update.bat, or see F1 > Rogue Galaxy > About", dq8::ui::Icon::Info,
                           10.0);
        }
    }
    uint32_t held = 0u, pressed = 0u, sticks = 0u;
    backend->hostPadState(held, pressed, sticks);
    sticks = rg::pad::shapeSticks(sticks);
    if (backend->padInput().walking())
    {
        sticks = walkSticks(sticks);
    }
    ps2PadPublishHostState(held, pressed, sticks);
    return true;
}

// The saved window size, or 80% of the display's height at 4:3, the shape
// the game is shown at, so the picture fills it.
std::pair<uint32_t, uint32_t> initialWindowSize(const dq8::ui::Settings &settings)
{
    if (settings.windowWidth >= 320 && settings.windowHeight >= 240)
    {
        return {static_cast<uint32_t>(settings.windowWidth), static_cast<uint32_t>(settings.windowHeight)};
    }
    SDL_Rect usable{0, 0, 1280, 960};
    SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable);
    const uint32_t height = static_cast<uint32_t>(std::max(448.0f, static_cast<float>(usable.h) * 0.8f));
    return {height * 4u / 3u, height};
}

// The image the menu's Display > Borders > Image shows beside a 4:3 picture:
// the first PNG, JPG, BMP or TGA by name in borders\ (beside the disc
// folder, in the game's working directory). It is read each time that
// choice is made, so an image put there while the game runs is taken by
// choosing it again.
bool loadBorderImage(uint32_t &width, uint32_t &height, std::vector<uint8_t> &rgba)
{
    std::vector<std::filesystem::path> images;
    std::error_code error;
    for (const auto &entry : std::filesystem::directory_iterator("borders", error))
    {
        std::string extension = entry.path().extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (entry.is_regular_file(error) && (extension == ".png" || extension == ".jpg" || extension == ".jpeg" ||
                                             extension == ".bmp" || extension == ".tga"))
        {
            images.push_back(entry.path());
        }
    }
    std::sort(images.begin(), images.end());
    for (const std::filesystem::path &path : images)
    {
        int w = 0, h = 0, channels = 0;
        if (unsigned char *pixels = stbi_load(path.string().c_str(), &w, &h, &channels, 4))
        {
            width = static_cast<uint32_t>(w);
            height = static_cast<uint32_t>(h);
            rgba.assign(pixels, pixels + static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
            stbi_image_free(pixels);
            std::printf("[rg] sides: %s, %dx%d\n", path.string().c_str(), w, h);
            return true;
        }
        std::fprintf(stderr, "[rg] sides: could not read %s\n", path.string().c_str());
    }
    std::fprintf(stderr, "[rg] sides: no image in borders\\, the blurred picture instead\n");
    return false;
}

// The saved place and maximized state. A place whose top edge is on no
// display now (one unplugged since) opens centred instead.
dq8::gfx::SdlGpuWindowPlacement initialWindowPlacement(const dq8::ui::Settings &settings)
{
    dq8::gfx::SdlGpuWindowPlacement placement;
    placement.maximized = settings.maximized;
    if (!settings.windowPlaced)
    {
        return placement;
    }
    const SDL_Point titleBar{settings.windowX + 64, settings.windowY};
    int count = 0;
    if (SDL_DisplayID *displays = SDL_GetDisplays(&count))
    {
        for (int index = 0; index < count && !placement.placed; ++index)
        {
            SDL_Rect bounds{};
            placement.placed = SDL_GetDisplayBounds(displays[index], &bounds) && SDL_PointInRect(&titleBar, &bounds);
        }
        SDL_free(displays);
    }
    placement.x = settings.windowX;
    placement.y = settings.windowY;
    return placement;
}

// DQ8-Recompiled's in-game menu over the window: display, sound, controls
// and the frame-rate counter (thirdparty/dq8-gfx/src/ui). What it asks of
// the game goes through HostServices.
std::unique_ptr<dq8::ui::Overlay> createMenu(PS2Runtime &runtime, dq8::gfx::SdlGpuBackend &backend,
                                             dq8::ui::Settings settings, const std::string &settingsPath)
{
    dq8::ui::HostServices host;
    host.version = RG_APP_VERSION;
    host.revision = RG_REVISION;
    host.steamDeck = onSteamDeck();
    // The game's own keys (countMarkKeys), kept out of Controls: F6, and F8
    // while the typeface letters' switch is shown, listed beside the menu's
    // in the Shortcuts window; the diagnostics keys, which act in every run,
    // not. F8 stays kept while held back, so no binding made meanwhile takes
    // it from the shortcut when it comes back (boundToPad).
    host.gameShortcuts = {{SDL_SCANCODE_F6, "Free camera"},
                          {SDL_SCANCODE_F8, "Typeface letters", kTypefaceLettersShown},
                          {SDL_SCANCODE_F7, "Frame capture and state report", false},
                          {SDL_SCANCODE_F9, "A mark in the log", false},
                          {SDL_SCANCODE_F10, "Stall report", false}};
    // RG_MUTE=1 keeps the game silent whatever the menu's volume says.
    const bool mute = env("RG_MUTE", "0") != "0";
    host.setVolume = [mute](float volume) { ps2_native_iop::setVolume(mute ? 0.0f : volume); };
    // The sound driver runs in step with the audio device, so stopping the
    // device stops the IOP along with the EE's clock.
    host.setPaused = [&runtime](bool paused) {
        g_hostPaused.store(paused, std::memory_order_relaxed);
        runtime.eeScheduler().setHostPaused(paused);
        ps2_native_iop::setPaused(paused);
    };
    g_runtime = &runtime;
    host.setSpeed = [](double speed) {
        g_menuSpeed = speed;
        applySpeed();
    };
    // RG_SPEED=N[@READ][,N@READ...]: the game's speed, as the menu's
    // fast-forward (0 unpaced), from the start or from that pad read on, for
    // scripted runs whose window is hidden and so never runs the menu; a list
    // changes it again at later reads (0@8600,1@54000: unpaced through a long
    // stretch of scenes, then back to normal for what is measured). A
    // scripted walk keeps to its timing only at the speed it was written for:
    // start it once the input is done. A list that does not parse, or whose
    // reads do not grow, is refused whole, not taken as unpaced.
    if (const std::string speed = env("RG_SPEED", ""); !speed.empty())
    {
        std::vector<ScriptedSpeed> steps;
        const char *text = speed.c_str();
        bool ok = true;
        for (;;)
        {
            char *end = nullptr;
            const double value = std::strtod(text, &end);
            // Finite: "inf" or an overflow such as 1e999 would run unpaced.
            ok = end != text && std::isfinite(value) && value >= 0.0;
            uint64_t from = 0u;
            if (ok && *end == '@')
            {
                const char *digits = end + 1;
                ok = *digits >= '0' && *digits <= '9';
                errno = 0;
                from = std::strtoull(digits, &end, 10);
                // A read past 2^64 would come back as the largest one.
                ok = ok && errno != ERANGE;
            }
            ok = ok && (*end == '\0' || *end == ',') && (steps.empty() || from > steps.back().from);
            if (!ok)
                break;
            steps.push_back({value, from});
            if (*end == '\0')
                break;
            text = end + 1;
        }
        if (ok)
        {
            g_scriptedSpeeds = std::move(steps);
            for (const ScriptedSpeed &step : g_scriptedSpeeds)
                std::fprintf(stderr, "[speed] RG_SPEED: %g%s from pad read %llu\n", step.value,
                             step.value == 0.0 ? " (unpaced)" : "", (unsigned long long)step.from);
        }
        else
            std::fprintf(stderr,
                         "[speed] RG_SPEED=\"%s\" ignored: N or N@READ, or a list of them by growing reads, "
                         "N >= 0 (0 unpaced)\n",
                         speed.c_str());
    }
    // The game's flips: frames it finished, not presents, which go on while
    // it is paused.
    host.completedRenders = [] { return guestFlips(); };
    host.guestFrame = [] { return ps2PadCurrentGuestFrame(); };
    // The game's own switches, on the menu's Game page, in its sections.
    // Numbers against the game's own (100) show as multipliers, 1.0x.
    constexpr const char *kTimes = dq8::ui::kMultiplierFormat;
    host.gameOptions = {
        {"sixty_fps", "60 frames per second",
         "The game runs at 60 frames a second instead of its own 30, its logic still at the PS2's pace; movies, "
         "the loading screen and the Factory keep 30. Takes effect the next time the game starts.",
         true, 0, 0, 0, "", 1, true, true},
        {"widescreen", "Widescreen",
         "The game draws a wider view, and the HUD over the scene and the movies fit it; with Display > Aspect "
         "ratio on Auto the picture fills the window, whatever its shape, once a game is loaded.",
         false},
        {"minimap_size", "Minimap size",
         "The map in the corner while exploring, against the game's size (1.0x); made smaller, it keeps to its "
         "corner. The transporter menu's map stays as it is.",
         false, 50, 100, 100, kTimes, 5},
        {"compass_size", "Compass size",
         "The compass in the corner while exploring, against the game's size (1.0x); made smaller, it keeps to "
         "its corner.",
         false, 50, 100, 100, kTimes, 5},
        {"field_of_view", "Field of view",
         "How wide the camera sees while exploring and in battle, in degrees across a 4:3 picture (the game's is "
         "52); a wide picture adds to it. Scenes keep their own camera.",
         false, 40, 90, 52, "%d degrees", 2},
        {"camera_distance", "Camera distance",
         "How far the camera stays from the party, against the game's (1.0x).",
         false, 70, 160, 100, kTimes, 5},
        {"faster_camera", "Faster camera rotation",
         "The stick turns the camera twice as fast, exploring, in battle and in the first-person view. Otherwise "
         "it turns at the game's speed, at 60 frames a second as at 30.",
         false},
        {"mouse_camera", "Mouse camera",
         "The mouse turns and tilts the camera, exploring, in battle and in the first-person view: to the right "
         "looks right and up looks up, whatever the game's camera options. Locked on a target in battle, it only "
         "turns, as with the stick. Once you press one of the game's keys or click, the mouse stays in the window "
         "with the cursor hidden; F1, the pause (F2), Alt+Tab or five seconds on the controller alone let it go.",
         true},
        {"mouse_sensitivity", "Mouse sensitivity",
         "How far the mouse turns the camera: at 1.0x, an inch at 1,600 dpi turns it about 100 degrees.", false,
         25, 400, 100, kTimes, 25},
        {"mouse_invert_vertical", "Invert mouse up and down", "Moving the mouse up looks down.", false},
        {"draw_distance", "Draw distance",
         "How far away the scenery and the objects are still drawn, against the game's (1.0x), the fog thinned "
         "in step. Most of Salgin has no limit to raise; the open areas gain more. Takes effect from the next map loaded.",
         false, 100, 400, 100, kTimes, 25},
        {"free_camera", "Free camera (F6)",
         "The camera leaves the party, which stands still, and the controller moves it: the left stick moves the "
         "point it looks at (Square held, faster; L2 held, up and down), the right stick turns it around that "
         "point and tilts it (R2 held, nearer and farther). Start or F6 turns it off, as this switch does, to "
         "play again. Off at every start.",
         false, 0, 0, 0, "", 1, false},
        {"controller_buttons", "Buttons in the game's text",
         "The buttons shown in the game's text follow what you play with: an Xbox controller's A, B, X, Y, LB, "
         "RB, LT and RT, or the keys and mouse buttons, as each button is bound in Controls. Off, or with a "
         "PlayStation or Nintendo controller, the game's PlayStation buttons.",
         true},
        {"typeface_letters", "Typeface letters (F8)",
         "Above 1x, the game's Latin letters are drawn from typefaces made to look like them (Rogue Letters for "
         "the dialogue and menus, Rogue Letters Names for the names, Rogue Letters Title for the "
         "title screen, Rogue Letters Digits for the numbers, TeX Gyre Heros and fonts made from it and from TeX "
         "Gyre Termes for words of the menus' pictures; SIL Open Font License and GUST Font "
         "License) at the internal resolution, in their own places and widths, instead of enlarged as blocks: "
         "the dialogue's, the menus' and the names', and the menus' grey letters with a dark edge, their numbers "
         "and the words of their pictures. With the text in French, German, Spanish or Italian too, accents "
         "included, except the words of the menus' pictures. Each new letter shows in a frame or two. F8 turns "
         "them on or off, as this switch does.",
         false},
        {"skip_opening", "Skip the opening",
         "At boot, the Sony and Level-5 logos and the opening movie give way to the title screen at once.", false},
        {"instant_loading_recap", "Quick loading recap",
         "When a game loads, the story so far appears whole instead of line by line, and Press X comes as soon as "
         "it has loaded.",
         false},
        {"instant_text", "Instant text",
         "Dialogue and messages appear a page at a time instead of letter by letter, as the game itself does "
         "where a scene asks for it; the pauses written into the text stay.",
         false},
        {"map_chests", "Chests on the map",
         "The chests not yet opened show on the maps in the parts you have explored, as the game shows them once "
         "every save point of a planet is activated. Only the map changes: nothing goes into your save, and "
         "activating every save point still counts as before.",
         false},
        {"fast_transporter", "Fast transporters",
         "A transporter's warp plays at up to twice the speed. The music and the sounds keep their pace.", false},
        {"check_updates", "Check for new versions",
         "At each start the game asks GitHub for this project's releases (nothing is sent but the request) and, "
         "when a newer one is out, says so and links to it from the menu's About window.",
         true},
        {"full_bag_to_storage", "Full bag to storage",
         "An item found when the bag has no room for it (no free space, or as many of that item as the bag "
         "holds) goes to the transporter's item storage, instead of the overflow the game makes you sort out in "
         "the item menu, or losing it when that is full too. Shops and the Factory still ask for room in the "
         "bag.",
         false},
        {"stack_limit_99", "Item limit 99",
         "Every item that stacks can be carried up to 99 in the bag. The game holds some to 20, 30 or 50, healing "
         "items and boosts among them. Off again, nothing carried is lost; more just cannot be added.",
         false},
        {"bigger_bag", "Seventh bag page",
         "The bag gets a seventh page: 280 spaces instead of 240. The transporter's storage keeps its 320. A save "
         "made with it still loads without it: the seventh page's items are kept, hidden, until it is on again. "
         "Takes effect the next time the game starts.",
         false, 0, 0, 0, "", 1, true, true},
        {"encounter_rate", "Encounter rate",
         "How often random battles come, against the game's (1.0x); 0.0x turns them off. The story's battles stay.",
         false, 0, 500, 100, kTimes, 25},
        {"challenge_chance", "Challenge chance",
         "How often a random battle comes with a Challenge, against the game's (1.0x). Each area has a chance of "
         "its own, from 0 to 100%: 10.0x makes 1% into 10% and 10% into 100%; 0.0x for none. As in the game, none "
         "come before the story has shown them, nor while the party's level is above the area's, unless "
         "Challenges at any level is on.",
         false, 0, 1000, 100, kTimes, 25},
        {"challenges_any_level", "Challenges at any level",
         "Random battles keep coming with Challenges once the party's average level is above the area's, where "
         "the game stops them. They still wait for the story to show them.",
         false},
        {"battle_experience", "Experience from battles",
         "The experience a won battle gives, against the game's (1.0x), up to the game's 9999 a battle.",
         false, 0, 500, 100, kTimes, 25},
        {"battle_money", "Money from battles",
         "The money defeated enemies leave, against the game's (1.0x). Selling, chests and rewards stay as they are.",
         false, 0, 500, 100, kTimes, 25},
        {"item_drops", "Item drops",
         "How likely defeated enemies are to leave each of their items, against the game's (1.0x): most have a 2 "
         "to 10% chance, which 10.0x makes 20 to 100%; 0.0x for none. A battle still gives three kinds of items "
         "at most, as the game does.",
         false, 0, 1000, 100, kTimes, 25},
        {"weapon_growth", "Weapon growth",
         "How fast weapons grow in won battles, against the game's (1.0x): each battle fills a weapon's gauge by "
         "1 (15 to full), then raises one of its attributes by 1, which 3.0x makes 3.",
         false, 100, 1000, 100, kTimes, 100},
        {"shop_prices", "Shop prices",
         "What shops ask for their items, against the game's (1.0x), never more than 32,767 an item. Below 1.0x "
         "nothing sells for more than it costs, so buying and selling back makes no money.",
         false, 25, 500, 100, kTimes, 25},
        {"action_gauge", "Action gauge speed",
         "How fast the party's action gauge fills again in battle, against the game's (1.0x).",
         false, 25, 500, 100, kTimes, 25},
        {"insects_never_escape", "Insects never escape",
         "Every insect that comes to a trap is caught. In the game one can get away and leave the trap empty, "
         "more often from a weaker trap or with a bait it does not like. For traps set while it is on; an insect "
         "a trap cannot catch at all still never comes to it.",
         false},
        {"director_cut_balance", "Director's Cut balance",
         "Battles with the numbers of the Japanese Director's Cut: smaller enemy groups, more money, some enemies "
         "weaker and the Area Masters stronger, bosses never knocked down. Needs your Japanese disc "
         "(Install-Undub.bat). Takes effect the next time the game starts.",
         false, 0, 0, 0, "", 1, true, true},
        {"director_cut_enemies", "Director's Cut enemy behavior",
         "The enemy attacks and AI of the Japanese Director's Cut: enemies face you before they attack, some attack "
         "from farther away. Needs your Japanese disc (Install-Undub.bat). Takes effect the next time the game "
         "starts.",
         false, 0, 0, 0, "", 1, true, true},
        {"director_cut_party_ai", "Director's Cut party AI",
         "The ally AI of the Japanese Director's Cut: an ally low on health sometimes falls back to the leader and "
         "guards. Needs your Japanese disc (Install-Undub.bat). Takes effect the next time the game starts.",
         false, 0, 0, 0, "", 1, true, true},
        {"text_language", "Text",
         "The game's text, menus and scenes, in one of the European release's languages. Needs your European disc "
         "(SCES-54552, Install-European.bat); without it the text stays English. The voices stay as they are. "
         "Takes effect the next time the game starts.",
         false, 0, 4, 0, "", 1, true, true, "language",
         {"English", "Fran\xC3\xA7" "ais", "Deutsch", "Espa\xC3\xB1" "ol", "Italiano"}},
        {"japanese_voices", "Undub (Japanese voices)",
         "The voices in scenes and the movies come from your Japanese Director's Cut disc instead of the English "
         "ones; the text stays as it is. Needs your Japanese disc (Install-Undub.bat); without it the voices "
         "stay English. A few lines have no Japanese voice and play silent. Takes effect the next time the game "
         "starts.",
         false, 0, 0, 0, "", 1, true, true, "language"},
        {"native_renderer", "Native renderer",
         "Experimental, for development: the work on drawing the game with the PC's renderer, instead of through "
         "the emulation of the PS2's graphics chip, goes behind it. For now, most of the work the PS2's vector "
         "unit did on the models is done on the PC and its graphics card; the models are still drawn through the "
         "emulation. Takes effect the next time the game starts.",
         false, 0, 0, 0, "", 1, true, true},
        {"dev_tools", "Developer tools",
         "The tools the developers left in the game, switched off for release. Main menu: R3 shows every item's "
         "icon, R1 + R3 a list of them, and Cross gives you one of the item picked. Help pages and info list: R1 "
         "+ Select unlocks every entry. Bestiary: Select fills it. Revelation Flow: R2 + Triangle gives one of "
         "each item the picked cell asks for. Paused in a scene: Triangle + R1 + R2 ends it, even one the game "
         "does not let you skip; this can leave the story out of order.",
         false},
    };
    // One switch for each pack found, on a page of their own in the menu (F1 > Settings > Textures).
    // A pack of 2D art alone does nothing at 1x.
    std::unordered_set<std::string> flatPacks;
    for (const rg::texturePack::PackInfo &pack : rg::texturePack::packs())
    {
        if (pack.wholes == 0u)
            flatPacks.insert("texture_pack_" + pack.key);
        dq8::ui::GameOption option{"texture_pack_" + pack.key, "Pack: " + pack.name,
                                   "The game's art is drawn from this pack's " + std::to_string(pack.regions) +
                                       (pack.regions == 1u ? " picture" : " pictures") +
                                       ", where it has them: 2D art above 1\xC3\x97, a PCSX2 pack's 3D at any "
                                       "scale. Where packs share a picture, the one lower in this list wins.",
                                   pack.enabled};
        option.page = "textures";
        host.gameOptions.push_back(std::move(option));
    }
    if (!kTypefaceLettersShown)
    {
        std::erase_if(host.gameOptions,
                      [](const dq8::ui::GameOption &option) { return option.key == "typeface_letters"; });
    }
    host.gameSections = {
        {"sixty_fps", "Camera and view"},
        // The buttons in the game's text open it: they are no camera option.
        {"controller_buttons", "Convenience"},
        {"encounter_rate", "Battles and rewards"},
        {"native_renderer", "Rendering"},
        {"dev_tools", "Developers"},
    };
    // The numbers of Battles and rewards stop on their steps alone, dragged
    // too: 0.25x for all, Weapon growth's whole steps aside. A value saved
    // off them (0.3x, from the step of before) is taken as the nearest.
    const std::unordered_set<std::string> stepped = {"encounter_rate", "challenge_chance", "battle_experience",
                                                     "battle_money",   "item_drops",       "weapon_growth",
                                                     "shop_prices",    "action_gauge"};
    for (dq8::ui::GameOption &option : host.gameOptions)
    {
        option.wholeSteps = stepped.count(option.key) != 0u;
    }
    // The game's own Settings screen shows them on pages of its own.
    for (const dq8::ui::GameOption &option : host.gameOptions)
    {
        if (option.number())
        {
            rg::settingspages::setRange(option.key, option.minimum, option.maximum, option.step,
                                        option.defaultNumber,
                                        option.format == kTimes ? &dq8::ui::multiplierText : nullptr);
        }
    }
    host.setGameOption = &applyGameOption;
    host.gameOptionState = [](const std::string &key) { return key == "free_camera" && rg::freecamera::enabled(); };
    host.setGameNumber = &applyGameNumber;
    host.gameOptionBlocked = [&backend, flatPacks = std::move(flatPacks)](const std::string &key) -> const char * {
        // The scale as Display shows it: one picked while paused counts.
        const uint32_t scale = g_menu ? g_menu->shownResolutionScale() : backend.activeResolutionScale();
        if (flatPacks.count(key) != 0u && scale <= 1u)
            return "Its 2D art shows above 1\xC3\x97: raise Display > Internal resolution for this.";
        if (key == "typeface_letters" && scale <= 1u)
            return "It shows above 1\xC3\x97: raise Display > Internal resolution for this.";
        return gameOptionBlocked(key, backend.displayOptions().aspect);
    };
    host.gameChoiceBlocked = &gameChoiceBlocked;
    host.newerRelease = [] {
        rg::updates::Release newer = rg::updates::newer();
        return std::make_pair(std::move(newer.version), std::move(newer.url));
    };
    auto menu = std::make_unique<dq8::ui::Overlay>(backend, std::move(settings), settingsPath, std::move(host));
    std::string error;
    if (!menu->initialize(backend.window(), backend.windowTextureFormat(), error))
    {
        std::fprintf(stderr, "[rg] in-game menu unavailable: %s\n", error.c_str());
        return nullptr;
    }
    menu->applySettings();
    backend.setOverlay(menu.get());
    // Not in a scripted run: the benchmarks ask nothing of GitHub.
    if (env("RG_INPUT", "").empty())
    {
        rg::updates::start(RG_APP_VERSION);
    }
    return menu;
}
#endif

} // namespace

Setup::Setup(PS2Runtime &runtime)
{
#if defined(RG_HAS_SDLGPU)
    if (env("RG_GS", "sdlgpu") == "sdlgpu")
    {
        const bool noWindow = env("RG_GS_NO_WINDOW", "0") != "0";
        // RG_SHOW_FPS=1 turns the menu's counter on; without a window of
        // ours the backend's readout in the title stands in, which it reads
        // under its DQ8-Recompiled name.
        const bool showFps = env("RG_SHOW_FPS", "0") != "0";
        if (showFps && noWindow)
        {
#if defined(_WIN32)
            _putenv("DQ8_GFX_SHOW_FPS=1");
#else
            setenv("DQ8_GFX_SHOW_FPS", "1", 1);
#endif
        }
        std::string error;
        std::unique_ptr<dq8::gfx::SdlGpuBackend> sdl = dq8::gfx::createSdlGpuBackend(error);
        if (!sdl)
        {
            std::fprintf(stderr, "[rg] SDL GPU backend unavailable (%s); using the software rasterizer\n",
                         error.c_str());
            return;
        }
        // The menu's settings, then the variables on top for this run only:
        // they go to the backend, not into the settings the menu saves, so a
        // test run's scale does not become the player's.
        dq8::ui::Settings settings;
        const std::string settingsPath = dq8::ui::defaultSettingsPath();
        if (!dq8::ui::loadSettings(settingsPath, settings))
        {
            std::fprintf(stderr, "[rg] could not read %s; using default settings\n", settingsPath.c_str());
        }
        // A Steam Deck starts in fullscreen (its Game Mode shows a window
        // letterboxed, and a window of another shape turns the widescreen
        // off), whatever an earlier run saved; RG_WINDOWED=1 keeps the
        // saved window. Its first run also starts at the native scale: the
        // 1280x800 screen shows nothing of a 2x one, and the APU is the
        // limit in battle.
        if (onSteamDeck())
        {
            std::error_code none;
            if (!std::filesystem::exists(settingsPath, none))
            {
                settings.resolutionScale = 1u;
            }
            if (env("RG_WINDOWED", "0") != "1")
            {
                settings.fullscreen = true;
            }
        }
        // Steam keeps the Deck's Steam button: View + Menu is the only way to
        // the game's menu there, so it cannot be left off.
        if (onSteamDeck())
        {
            settings.backStartOpensMenu = true;
        }
        uint32_t runScale = settings.resolutionScale;
        if (const std::string scale = env("RG_GS_SCALE", ""); !scale.empty())
        {
            runScale = std::clamp(static_cast<uint32_t>(std::strtoul(scale.c_str(), nullptr, 10)), 1u, 8u);
        }
        // The game leaves a border of its frame black or half drawn (a column
        // each side, the top row and the last two), which the television's
        // overscan hid, and at a raised scale its half-pixel effects leave a
        // sliver beyond it: two GS pixels off each edge. RG_CROP=0 shows it.
        settings.display.crop = static_cast<uint32_t>(std::strtoul(env("RG_CROP", "2").c_str(), nullptr, 10));
        dq8::gfx::SdlGpuDisplayOptions runDisplay = settings.display;
        if (const std::string mode = env("RG_PRESENT_MODE", ""); !mode.empty())
        {
            runDisplay.presentMode = mode == "vsync"       ? SDL_GPU_PRESENTMODE_VSYNC
                                     : mode == "immediate" ? SDL_GPU_PRESENTMODE_IMMEDIATE
                                                           : SDL_GPU_PRESENTMODE_MAILBOX;
        }
        if (showFps)
        {
            settings.showFps = true;
        }
        sdl->setResolutionScale(runScale);
        // The VIF1 thread's share of the wall on every stats line, beside the
        // worker's: an F9 mark then says which thread was saturated.
        dq8::gfx::setStatsExtraLine([] { return rg::vif1::busyReport() + mainStallReport(); });
        dq8::gfx::setPresentObserver(&debug::noteFrameTime);
        // Aspect ratio Auto follows the Widescreen option.
        sdl->setGameWidescreenQuery([] { return rg::widescreen::wide() ? 1 : 0; });
        rg::texturePack::install(*sdl);
        rg::typeface::installRenderer(*sdl);
        sdl->setSideImageLoader(&loadBorderImage);
        if (noWindow)
        {
            std::printf("[rg] GS: sdlgpu, presenting through the runtime window\n");
        }
        else
        {
            const auto [width, height] = initialWindowSize(settings);
            std::string windowError;
            if (sdl->openWindow("Rogue Galaxy Recompiled", width, height, windowError,
                                initialWindowPlacement(settings)))
            {
                runtime.setExternalPresenter(&pump, sdl.get());
                ps2SetHostPresentHook(&presentHook, sdl.get());
                if (!sdl->supportsPresentMode(settings.display.presentMode))
                {
                    settings.display.presentMode = SDL_GPU_PRESENTMODE_VSYNC;
                }
                if (!sdl->supportsPresentMode(runDisplay.presentMode))
                {
                    runDisplay.presentMode = SDL_GPU_PRESENTMODE_VSYNC;
                }
                m_menu = createMenu(runtime, *sdl, settings, settingsPath);
                g_hasMenu = m_menu != nullptr;
                g_menu = m_menu.get();
                // The game's Settings screen shows the menu's options.
                rg::settingspages::setEnabled(g_hasMenu);
                // After the menu applied the saved options: this run's.
                sdl->setDisplayOptions(runDisplay);
                m_window = sdl.get();
            }
            else
            {
                std::fprintf(stderr, "[rg] could not open the SDL window (%s); presenting through the runtime\n",
                             windowError.c_str());
            }
        }
        std::printf("[rg] GS: sdlgpu (%s), internal scale %ux%s\n", sdl->driverName().c_str(),
                    sdl->resolutionScale(), m_menu ? ", menu on F1" : "");
        m_backend = std::move(sdl);
        m_name = "sdlgpu";
    }
#else
    (void)runtime;
#endif
}

Setup::~Setup()
{
#if defined(RG_HAS_SDLGPU)
    // The runtime still holds the backend (it is destroyed after this), but
    // the presenter has stopped: take the menu off it before the menu goes.
    if (m_window && m_menu)
    {
        m_window->setOverlay(nullptr);
    }
    g_menu = nullptr;
    m_menu.reset();
#endif
}

void Setup::install(PS2Runtime &runtime)
{
#if defined(RG_HAS_SDLGPU)
    // RG_NATIVE_PIPELINE counts only under the native renderer flag; decided
    // at its first use, after the menu's settings (docs/NATIVE-PIPELINE.md).
    dq8::gfx::native::setOuterSwitch(&rg::nativerenderer::enabled);
#endif
    std::unique_ptr<GSRasterBackend> backend = std::move(m_backend);
    if (!backend)
    {
        backend = std::make_unique<GSCpuBackend>();
    }
#if defined(RG_HAS_SDLGPU)
    // Step 7's structural check (docs/NATIVE-PIPELINE.md): under the native
    // pipeline nothing is meant to reach the GS backend, so there is no GS
    // around it (no worker thread or queue, census, timing, depth serving
    // or flip pacing), and any call that still gets there names itself
    // (gs_tripwire.h). The backend stays as the window and the native
    // renderer's host.
    if (dq8::gfx::native::enabled())
    {
        runtime.gs().setRasterBackend(tripOnGs(std::move(backend)));
        std::printf("[rg] GS backend: none under the native pipeline (%s as window and native renderer only)\n",
                    m_name);
        return;
    }
#endif
    // In 3D scenes the software rasterizer was more than half of the game
    // thread's time; behind the queue it runs beside the game instead.
    if (env("RG_GS_WORKER", "1") != "0")
    {
        // The queue counts an upload's bytes in full, and the game uploads
        // about 4 MB of textures a frame: at the framework's 4 MiB the VIF1
        // thread spent a sixth of its time waiting for the worker to drain.
        constexpr size_t kQueueBytes = 16u * 1024u * 1024u;
        backend = std::make_unique<GSThreadedBackend>(debug::timeGsBackend(std::move(backend), "worker"),
                                                      kQueueBytes);
    }
    backend = paceOnFlips(serveDepthReadsLocally(
        debug::censusGsBackend(debug::timeGsBackend(std::move(backend), "frontend"))));
    runtime.gs().setRasterBackend(std::move(backend));
    std::printf("[rg] GS backend: %s%s\n", m_name, env("RG_GS_WORKER", "1") != "0" ? " on its own thread" : "");
}

} // namespace rg::graphics
