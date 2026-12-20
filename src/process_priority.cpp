#include "process_priority.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace rg::priority
{
#if defined(_WIN32)
namespace
{

// Under the native pipeline the presenting thread records each frame and
// waits for the GPU to draw it before it takes the next one. With other
// programs keeping every processor busy at the same priority as the game's
// (normal), each of its wake-ups on that way waits behind them. Salgin's
// square with 17 such programs on an 8-core PC (2026-12-15): 22 frames shown
// a second while the game made 47 (the GS path, 37); with the game a step
// above them, 60 (the GS path, 52). Out of focus the player is using another
// program, which comes first again.
enum class Mode
{
    ByFocus,
    Above,
    Untouched,
};

Mode mode()
{
    static const Mode value = [] {
        const char *env = std::getenv("RG_PRIORITY");
        if (!env || !*env)
        {
            return Mode::ByFocus;
        }
        if (std::strcmp(env, "above") == 0)
        {
            return Mode::Above;
        }
        if (std::strcmp(env, "normal") == 0 || std::strcmp(env, "0") == 0)
        {
            return Mode::Untouched;
        }
        std::fprintf(stderr, "[rg] RG_PRIORITY=%s: not above or normal; the priority follows the window's focus\n",
                     env);
        return Mode::ByFocus;
    }();
    return value;
}

} // namespace
#endif

void update(bool focused)
{
#if defined(_WIN32)
    if (mode() == Mode::Untouched)
    {
        return;
    }
    const HANDLE process = GetCurrentProcess();
    // The class this function set last, at first the one the game started
    // with. A start at another class than Normal, or a change by anyone else
    // since (Task Manager, a launcher), is the player's choice: left alone
    // from then on.
    static DWORD expected = GetPriorityClass(process);
    static bool managing = expected == NORMAL_PRIORITY_CLASS;
    if (!managing)
    {
        return;
    }
    const DWORD wanted =
        (mode() == Mode::Above || focused) ? ABOVE_NORMAL_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS;
    if (wanted == expected)
    {
        return;
    }
    if (GetPriorityClass(process) != expected)
    {
        managing = false;
        std::fprintf(stderr, "[rg] priority: changed outside the game, left as it is\n");
        return;
    }
    if (!SetPriorityClass(process, wanted))
    {
        managing = false;
        std::fprintf(stderr, "[rg] priority: SetPriorityClass failed (%lu), left as it is\n",
                     static_cast<unsigned long>(GetLastError()));
        return;
    }
    expected = wanted;
    std::fprintf(stderr, "[rg] priority: %s\n",
                 wanted == NORMAL_PRIORITY_CLASS ? "normal, the window out of focus"
                 : mode() == Mode::Above         ? "above normal (RG_PRIORITY=above)"
                                                 : "above normal, the window in focus");
#else
    (void)focused;
#endif
}

} // namespace rg::priority
