#include "title_sixty.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>

#include "between_steps.h"
#include "overlay/overlay_manager.h"
#include "ps2_runtime.h"
#include "return_hook.h"
#include "scene_timing.h"
#include "ui_fit.h"

namespace rg::titlesixty
{
namespace
{

using rg::between::get;

// The title's frame, which MainLoop calls through its table (0x47E238), and
// its draw, after the update in it.
constexpr uint32_t kFrameStep = 0x004F0B20u;
constexpr uint32_t kDraw = 0x004EC890u;
constexpr uint32_t kMovieDrawFrame = 0x001D5870u;
constexpr uint32_t kPadUpdate = 0x001843A0u;
// MainLoop's two updates, a pad each, after the frame's flip.
constexpr uint32_t kMainLoopPadReturns[] = {0x001C2E44u, 0x001C2E50u};

// gp-0x4D3C: not 0 while the controller is there; without it the step draws a
// message over the menu.
constexpr int32_t kPadThereOffGp = -0x4D3C;
constexpr uint32_t kMoviePlayer = 0x00484290u;
constexpr uint32_t kWidgets = 0x00484170u; // the menu's list of widgets
constexpr int32_t kSceneOffGp = -0x37D8;
constexpr uint32_t kSceneFadeLevel = 0x5980u + 0x0Cu; // ScreenFadeBlockStep

rg::overlay::Function g_frameStep = nullptr;
rg::overlay::Function g_draw = nullptr;
PS2Runtime::RecompiledFunction g_padUpdate = nullptr;
PS2Runtime::RecompiledFunction g_movieDraw = nullptr;

// The game's thread alone: a step has been made and its second frame is due.
bool g_secondDue = false;
// The frame being made is one of a step's two.
bool g_half = false;
// What the step drew: the movie's picture, and the menu over it.
bool g_drewMovie = false;
bool g_drewMenu = false;
// The vblanks the steps took past two each, and the frame just shown counted.
float g_late = 0.0f;
bool g_counted = true;
rg::between::Moving g_moving;

bool menuMovie()
{
    return rg::timing::moviePlaying() && rg::uifit::titleMovieShown();
}

// The game's function at `entry`, run to its end.
void callGame(PS2Runtime::RecompiledFunction function, uint32_t entry, uint8_t *rdram, const R5900Context *ctx,
              PS2Runtime *runtime, uint32_t a0)
{
    if (!function)
    {
        return;
    }
    R5900Context local = *ctx;
    local.r[4] = _mm_set_epi64x(0, static_cast<int32_t>(a0));
    if (!rg::hooks::runToEnd(function, entry, rdram, local, runtime))
    {
        std::fprintf(stderr, "[rg] the title: 0x%08X stopped at 0x%08X\n", entry, local.pc);
    }
}

void countFrame(const uint8_t *rdram, const R5900Context *ctx)
{
    if (!g_counted)
    {
        g_counted = true;
        g_late += rg::timing::lastFrameVblanks(rdram, ctx);
    }
}

// A second frame is due, unless the time of the step is gone already: on a
// host that misses vblanks the movie would fall behind its sound.
bool secondDue(const uint8_t *rdram, const R5900Context *ctx)
{
    countFrame(rdram, ctx);
    g_secondDue = g_secondDue && g_late < 1.5f;
    return g_secondDue;
}

void afterFrameStep(uint8_t *rdram, R5900Context *ctx, PS2Runtime *, uint32_t)
{
    // The step may have ended the movie, or the title, or drawn something
    // else than the second frame would.
    g_half = g_half && menuMovie() && g_drewMovie && g_drewMenu &&
             get<uint8_t>(rdram, getRegU32(ctx, 28) + kPadThereOffGp) != 0u;
    if (!g_half)
    {
        g_moving.restore(rdram);
        g_moving.clear();
    }
    g_secondDue = g_half;
    g_counted = !g_half;
}

void frameStep(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (secondDue(rdram, ctx))
    {
        g_secondDue = false;
        g_counted = false;
        g_moving.advance(rdram, 1.0f);
        // As in the step: the movie's picture, then the menu over it.
        callGame(runtime->lookupFunction(kMovieDrawFrame), kMovieDrawFrame, rdram, ctx, runtime,
                 get<uint32_t>(rdram, kMoviePlayer));
        callGame(g_draw, kDraw, rdram, ctx, runtime, 0u);
        setReturnU32(ctx, 0u); // the title goes on
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    // The step goes on from its own values, a second frame shown or not.
    g_moving.restore(rdram);
    g_late = g_half ? std::clamp(g_late - 2.0f, -0.5f, 1.0f) : 0.0f;
    g_half = menuMovie();
    g_drewMovie = g_drewMenu = false;
    if (!g_half)
    {
        g_moving.clear();
    }
    rg::hooks::callThen(g_frameStep, rdram, ctx, runtime, &afterFrameStep, 0u);
}

// The step's own draw: the first of its two frames.
void draw(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_drewMenu = true;
    if (g_half && g_drewMovie && menuMovie())
    {
        g_moving.begin(0.5f);
        rg::between::addWidgets(rdram, g_moving, get<uint32_t>(rdram, kWidgets));
        const uint32_t scene = get<uint32_t>(rdram, getRegU32(ctx, 28) + kSceneOffGp);
        if (scene != 0u)
        {
            g_moving.add(rdram, scene + kSceneFadeLevel, 1u);
        }
    }
    g_draw(rdram, ctx, runtime);
}

void movieDraw(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_drewMovie = true;
    g_movieDraw(rdram, ctx, runtime);
}

// Before a second frame no pad is read: the step after it sees every edge.
void padUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    if ((ra == kMainLoopPadReturns[0] || ra == kMainLoopPadReturns[1]) && secondDue(rdram, ctx))
    {
        ctx->pc = ra;
        return;
    }
    // Any other reader of the pads is out of the title's frame.
    g_padUpdate(rdram, ctx, runtime);
}

} // namespace

bool halfFrame()
{
    return g_half;
}

void install(PS2Runtime &runtime)
{
    if (!rg::timing::sixtyFps() || !rg::timing::stepFix(rg::timing::StepFix::Title))
    {
        return;
    }
    // The pads first: without them the frames must not be doubled.
    if (!rg::timing::hookFunction(runtime, kPadUpdate, &padUpdate, g_padUpdate) ||
        !rg::timing::hookFunction(runtime, kMovieDrawFrame, &movieDraw, g_movieDraw) ||
        !rg::overlay::hookFunction("title", kDraw, &draw, g_draw) ||
        !rg::overlay::hookFunction("title", kFrameStep, &frameStep, g_frameStep))
    {
        std::fprintf(stderr, "[rg] 60 fps: the title's menu stays at 30, see above\n");
    }
}

} // namespace rg::titlesixty
