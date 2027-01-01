#include "loading_screen.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ps2_runtime.h"
#include "return_hook.h"
#include "scene_timing.h"

namespace rg::loading
{
namespace
{

constexpr uint32_t kLoadingScreenStart = 0x00343240u;
constexpr uint32_t kLoadingScreenStop = 0x003431E0u;
constexpr uint32_t kLoadingScreenFrame = 0x003435D0u;
// LoadingScreenFrame's fade-in (0x3445B4..0x344628): while the lines shown
// (0x4E8990) are fewer than the recap's (0x4E8D84), the next line's alpha
// (floats at 0x4E8D14, one a line, at most 14: LoadingScreenResetEntries)
// gains a constant a frame, and at 1.0 the next line starts.
// LoadingScreenTryFinish lets the screen go to "Press X" once every line
// is shown.
constexpr uint32_t kLinesShown = 0x004E8990u;
constexpr uint32_t kLineCount = 0x004E8D84u;
constexpr uint32_t kLineAlpha = 0x004E8D14u;
constexpr int32_t kMaxLines = 14;

// What else LoadingScreenFrame moves a constant amount a frame, up or down to
// a limit where it stays. A value at its limit is kept: the screen's state
// (0x482D78) goes on by it. The heading and the recap's lines start at -1, a
// wait before they show.
constexpr float kNoLimit = 1.0e30f;
struct Ramp
{
    uint32_t address;
    float low;
    float high;
};
constexpr uint32_t kBarEnd = 0x004E8980u;
constexpr Ramp kRamps[] = {
    {0x004E8988u, 0.0f, 1.0f}, // the picture's fade
    {0x004E8978u, -kNoLimit, 0.5f}, // the backdrop's level
    {0x00482D88u, 0.0f, 1.0f}, // the bar's fade
    {0x00482D84u, -kNoLimit, 1.0f}, // the heading's
    {0x00482D80u, -kNoLimit, 1.0f}, // "Press X"'s
    {0x004E8D94u, -kNoLimit, kNoLimit}, // the seconds since the bar went
};
// The bar's length runs to kBarEnd, which the loading moves on.
constexpr uint32_t kBarLength = 0x004E897Cu;
// Angles: the backdrop's turn and the glow of "Press X", and where each
// starts over.
constexpr uint32_t kTurn = 0x0047F658u;
constexpr float kTurnEnd = 6.2831855f;
constexpr uint32_t kGlow = 0x00482D7Cu;
constexpr float kGlowEnd = 3.1415927f;
// The pad LoadingScreenFrame reads (PadUpdate), once a frame: the buttons held
// and those held the update before, whose difference is a press.
constexpr uint32_t kPadUpdate = 0x001843A0u;
constexpr uint32_t kPadReturn = 0x0034365Cu;
constexpr uint32_t kPadHeld = 0x4u;
constexpr uint32_t kPadHeldBefore = 0x5Cu;
constexpr size_t kRampCount = sizeof(kRamps) / sizeof(kRamps[0]);

PS2Runtime::RecompiledFunction g_start = nullptr;
PS2Runtime::RecompiledFunction g_stop = nullptr;
PS2Runtime::RecompiledFunction g_frame = nullptr;
PS2Runtime::RecompiledFunction g_padUpdate = nullptr;
std::atomic<bool> g_active{false};
std::atomic<bool> g_instantRecap{false};

template <typename T>
bool readGuest(const uint8_t *rdram, uint32_t address, T &out)
{
    const uint32_t physical = address & 0x1FFFFFFFu;
    if (physical + sizeof(T) > PS2_RAM_SIZE)
    {
        return false;
    }
    std::memcpy(&out, rdram + physical, sizeof(T));
    return true;
}

template <typename T>
void writeGuest(uint8_t *rdram, uint32_t address, T value)
{
    const uint32_t physical = address & 0x1FFFFFFFu;
    if (physical + sizeof(T) <= PS2_RAM_SIZE)
    {
        std::memcpy(rdram + physical, &value, sizeof(T));
    }
}

void start(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_active.store(true, std::memory_order_relaxed);
    g_start(rdram, ctx, runtime);
}

void afterStop(uint8_t *, R5900Context *, PS2Runtime *, uint32_t)
{
    g_active.store(false, std::memory_order_relaxed);
}

void stop(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    // It waits for the screen's thread to finish its last frames.
    rg::hooks::callThen(g_stop, rdram, ctx, runtime, &afterStop, 0u);
}

// The values before the frame, on the screen's own thread.
struct Before
{
    float ramps[kRampCount] = {};
    float bar = 0.0f, turn = 0.0f, glow = 0.0f, alpha = 0.0f;
    int32_t line = 0;
} g_before;
// How much of a console step this frame keeps: half at 60, all of it when a
// frame takes two vblanks.
float g_share = 0.5f;
// The vblanks since the pad was due.
float g_padTime = 0.0f;

float getFloat(const uint8_t *rdram, uint32_t address)
{
    float value = 0.0f;
    readGuest(rdram, address, value);
    return value;
}

void shareRamp(uint8_t *rdram, uint32_t address, float before, float low, float high)
{
    const float now = getFloat(rdram, address);
    if (now != before && now > low && now < high)
    {
        writeGuest(rdram, address, before + (now - before) * g_share);
    }
}

void shareAngle(uint8_t *rdram, uint32_t address, float before, float end)
{
    float now = getFloat(rdram, address);
    if (now == before)
    {
        return;
    }
    if (now < before)
    {
        now += end;
    }
    const float shown = before + (now - before) * g_share;
    writeGuest(rdram, address, shown > end ? shown - end : shown);
}

void afterFrame(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t)
{
    for (size_t i = 0u; i < kRampCount; ++i)
    {
        shareRamp(rdram, kRamps[i].address, g_before.ramps[i], kRamps[i].low, kRamps[i].high);
    }
    shareRamp(rdram, kBarLength, g_before.bar, -kNoLimit, getFloat(rdram, kBarEnd));
    shareAngle(rdram, kTurn, g_before.turn, kTurnEnd);
    shareAngle(rdram, kGlow, g_before.glow, kGlowEnd);
    if (g_before.line >= 0 && g_before.line < kMaxLines)
    {
        const uint32_t alpha = kLineAlpha + 4u * static_cast<uint32_t>(g_before.line);
        shareRamp(rdram, alpha, g_before.alpha, -kNoLimit, 1.0f);
    }
}

void frame(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    int32_t lines = 0;
    if (g_instantRecap.load(std::memory_order_relaxed) && readGuest(rdram, kLineCount, lines) && lines > 0)
    {
        lines = std::min(lines, kMaxLines);
        for (int32_t line = 0; line < lines; ++line)
        {
            writeGuest(rdram, kLineAlpha + 4u * static_cast<uint32_t>(line), 1.0f);
        }
        writeGuest(rdram, kLinesShown, lines);
    }
    if (!halfSteps())
    {
        g_frame(rdram, ctx, runtime);
        return;
    }
    const float vblanks = rg::timing::lastFrameVblanks(rdram, ctx);
    g_share = vblanks * 0.5f;
    g_padTime += vblanks;
    for (size_t i = 0u; i < kRampCount; ++i)
    {
        g_before.ramps[i] = getFloat(rdram, kRamps[i].address);
    }
    g_before.bar = getFloat(rdram, kBarLength);
    g_before.turn = getFloat(rdram, kTurn);
    g_before.glow = getFloat(rdram, kGlow);
    g_before.line = -1;
    readGuest(rdram, kLinesShown, g_before.line);
    g_before.alpha = g_before.line >= 0 && g_before.line < kMaxLines
                         ? getFloat(rdram, kLineAlpha + 4u * static_cast<uint32_t>(g_before.line))
                         : 0.0f;
    rg::hooks::callThen(g_frame, rdram, ctx, runtime, &afterFrame, 0u);
}

// At the console's rate, every two vblanks: what counts the readings finds as
// many as at 30 (the scripted inputs do).
void padUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    if (ra == kPadReturn && halfSteps())
    {
        if (g_padTime < 1.5f)
        {
            // The press of the last reading is not one again.
            const uint32_t pad = getRegU32(ctx, 4);
            uint32_t held = 0u;
            readGuest(rdram, pad + kPadHeld, held);
            writeGuest(rdram, pad + kPadHeldBefore, held);
            ctx->pc = ra;
            return;
        }
        g_padTime = std::clamp(g_padTime - 2.0f, -0.5f, 0.5f);
    }
    g_padUpdate(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    const char *instant = std::getenv("RG_INSTANT_RECAP");
    if (instant && *instant && *instant != '0')
    {
        setInstantRecap(true);
    }
    const bool complete = rg::timing::hookFunction(runtime, kLoadingScreenStart, &start, g_start) &&
                          rg::timing::hookFunction(runtime, kLoadingScreenStop, &stop, g_stop) &&
                          rg::timing::hookFunction(runtime, kLoadingScreenFrame, &frame, g_frame) &&
                          (!halfSteps() || rg::timing::hookFunction(runtime, kPadUpdate, &padUpdate, g_padUpdate));
    if (!complete)
    {
        std::fprintf(stderr, "[rg] loading screen: some hooks are missing, see above\n");
    }
}

bool active()
{
    return g_active.load(std::memory_order_relaxed);
}

bool halfSteps()
{
    return rg::timing::sixtyFps() && rg::timing::stepFix(rg::timing::StepFix::Loading);
}

void setInstantRecap(bool on)
{
    g_instantRecap.store(on, std::memory_order_relaxed);
}

} // namespace rg::loading
