#include "revelation_refresh.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ps2_runtime.h"
#include "runtime/ee_scheduler.h"
#include "return_hook.h"
#include "scene_timing.h"

namespace rg::revelation
{
namespace
{

constexpr uint32_t kSkillFlowHasLearnable = 0x003E9580u;
constexpr uint32_t kRevelationBoardRefresh = 0x003EAEC0u;

PS2Runtime::RecompiledFunction g_hasLearnableOriginal = nullptr;
PS2Runtime::RecompiledFunction g_boardRefreshOriginal = nullptr;

// The charges put back once the call returns. Neither function waits, calls
// the other or itself, so one pair is enough, and no flip, which may change
// the charges (frameBudget), comes in between.
bool g_light = false;
uint64_t g_chargeCall = 0u, g_chargeBackEdge = 0u;

void chargeAgain(uint8_t *, R5900Context *, PS2Runtime *runtime, uint32_t)
{
    if (!g_light)
    {
        return;
    }
    g_light = false;
    EeSafePointState &state = runtime->eeScheduler().safePointState();
    state.m_chargeCall = g_chargeCall;
    state.m_chargeBackEdge = g_chargeBackEdge;
}

void runLight(PS2Runtime::RecompiledFunction original, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!g_light)
    {
        g_light = true;
        EeSafePointState &state = runtime->eeScheduler().safePointState();
        g_chargeCall = state.m_chargeCall;
        g_chargeBackEdge = state.m_chargeBackEdge;
        state.m_chargeCall = 1u;
        state.m_chargeBackEdge = 1u;
    }
    rg::hooks::callThen(original, rdram, ctx, runtime, &chargeAgain, 0u);
}

void hasLearnable(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    runLight(g_hasLearnableOriginal, rdram, ctx, runtime);
}

void boardRefresh(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    runLight(g_boardRefreshOriginal, rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    const char *budget = std::getenv("RG_EE_BUDGET");
    if (budget && std::strcmp(budget, "0") == 0)
    {
        return;
    }
    const bool learnable =
        rg::timing::hookFunction(runtime, kSkillFlowHasLearnable, &hasLearnable, g_hasLearnableOriginal);
    const bool refresh =
        rg::timing::hookFunction(runtime, kRevelationBoardRefresh, &boardRefresh, g_boardRefreshOriginal);
    if (!learnable || !refresh)
    {
        std::fprintf(stderr, "[rg] the main menu may pause as it opens\n");
    }
}

} // namespace rg::revelation
