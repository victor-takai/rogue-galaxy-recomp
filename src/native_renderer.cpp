#include "native_renderer.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

namespace rg::nativerenderer
{

namespace
{

// Off until the menu hands its setting over, whatever the menu's default is:
// without our window there is no menu and no pipeline (RG_GS=sw, no GPU).
std::atomic<bool> g_preferred{false};
std::atomic<bool> g_refused{false};

// What records the GS emulation's work or the VU1 interpreter's misses what
// the native renderer does instead (under its pipeline there is no GS; the
// VU1 programs it computes never reach the interpreter): one of these set
// takes the GS emulation for the run, unless RG_NATIVE_RENDERER is set. The
// first one set, or null.
const char *recordingVariable()
{
    for (const char *name :
         {"RG_GS_FRAMELOG", "RG_GS_CAPTURE", "RG_GS_CENSUS", "RG_GS_SKIP", "RG_VU1_REPLAY", "RG_VU1_CAPTURE"})
    {
        const char *value = std::getenv(name);
        if (value && *value && std::strcmp(value, "0") != 0)
            return name;
    }
    return nullptr;
}

} // namespace

void setPreferred(bool on)
{
    g_preferred.store(on, std::memory_order_relaxed);
}

bool wanted()
{
    if (refused())
        return false;
    const char *value = std::getenv("RG_NATIVE_RENDERER");
    if (value && *value)
        return std::strcmp(value, "0") != 0;
    if (recordingVariable())
        return false;
    return g_preferred.load(std::memory_order_relaxed);
}

bool enabled()
{
    static const bool on = [] {
        const bool answer = wanted();
        const char *recording = recordingVariable();
        const char *asked = std::getenv("RG_NATIVE_RENDERER");
        if (recording && !answer && !(asked && *asked) && !refused() && g_preferred.load(std::memory_order_relaxed))
            std::printf("[rg] native renderer off for this run: %s records the GS emulation "
                        "(RG_NATIVE_RENDERER=1 keeps it on)\n",
                        recording);
        return answer;
    }();
    return on;
}

void refuse()
{
    g_refused.store(true, std::memory_order_relaxed);
}

bool refused()
{
    return g_refused.load(std::memory_order_relaxed);
}

} // namespace rg::nativerenderer
