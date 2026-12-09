#include "debug/burning_strike.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#include "scene_timing.h"

namespace rg::debug
{
namespace
{

// Each character's at a battle's start (GameDataBattleBegin, through
// CharaMgrPoolResetBattleVarsAll: the method at +0xC4 of its class).
constexpr uint32_t kResetBattleVars = 0x003AA9F0u;
// Empties the gauge once a Burning Strike is over (GameDataAttackChainEnd:
// the method at +0x504).
constexpr uint32_t kGaugeReset = 0x003AA180u;
// In a character: its id, the gauge's points, its level, and the byte a
// rise of the level sets, 2 for the leader and 3 for another (the allies'
// AI rolls against it).
constexpr uint32_t kId = 0x0Cu;
constexpr uint32_t kPoints = 0x4BDu;
constexpr uint32_t kLevel = 0x4BEu;
constexpr uint32_t kRise = 0x4BFu;
// The party (PartyHasMember, 0x3C1E70; CharaIsPartyLeader, 0x3AE1A0): its
// pointer, and in it the number of members fighting, their ids and the
// leader's.
constexpr uint32_t kParty = 0x00483820u;
constexpr uint32_t kPartyCount = 0x18Cu;
constexpr uint32_t kLeaderId = 0x18Eu;
constexpr uint32_t kPartyIds = 0x190u;
// The battle's parameters are *(*(*(*(0x483818) + 8) + 0x54) + 8); the
// points a level takes, a signed byte at +0xC9 + the level.
constexpr uint32_t kGame = 0x00483818u;
constexpr uint32_t kThresholds = 0xC9u;
constexpr long kLevels = 3;
constexpr int kPresses[kLevels + 1] = {0, 5, 7, 9};
// The party's eight, by character id.
constexpr const char *kNames[] = {"Jaster", "Kisala", "Simon", "Steve", "Deego", "Jupis", "Lilika", "Zegram"};
constexpr int32_t kMembers = static_cast<int32_t>(sizeof(kNames) / sizeof(kNames[0]));

PS2Runtime::RecompiledFunction g_resetBattleVars = nullptr;
PS2Runtime::RecompiledFunction g_gaugeReset = nullptr;
// Set before the game runs, then read on the game's thread only.
uint8_t g_level = 0;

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
bool writeGuest(uint8_t *rdram, uint32_t address, const T &value)
{
    const uint32_t physical = address & 0x1FFFFFFFu;
    if (physical + sizeof(T) > PS2_RAM_SIZE)
    {
        return false;
    }
    std::memcpy(rdram + physical, &value, sizeof(T));
    return true;
}

// The points the forced level takes in this battle, or -1 when its
// parameters are not there to read.
int threshold(const uint8_t *rdram)
{
    uint32_t address = kGame;
    for (const uint32_t next : {0u, 8u, 0x54u, 8u})
    {
        if (!readGuest(rdram, address + next, address) || address == 0u)
        {
            return -1;
        }
    }
    int8_t points = -1;
    return readGuest(rdram, address + kThresholds + g_level, points) ? points : -1;
}

enum class Member
{
    Fighting,
    Leading, // and fighting
    No,
};

// Whether a character id is one of the members fighting, and the leader.
Member member(const uint8_t *rdram, int32_t id)
{
    uint32_t party = 0u;
    int16_t count = 0;
    if (id < 0 || id >= kMembers || !readGuest(rdram, kParty, party) || party == 0u ||
        !readGuest(rdram, party + kPartyCount, count))
    {
        return Member::No;
    }
    for (int16_t i = 0; i < count && i < 32; ++i)
    {
        int16_t fighting = -1;
        if (readGuest(rdram, party + kPartyIds + 2u * static_cast<uint32_t>(i), fighting) && fighting == id)
        {
            int16_t leader = -1;
            return readGuest(rdram, party + kLeaderId, leader) && leader == id ? Member::Leading : Member::Fighting;
        }
    }
    return Member::No;
}

// Fills the gauge of a member fighting; false, leaving it, for anyone else
// or when the battle's parameters are not there to read.
// `emptied`: the game was emptying it, so the level rises from 0.
bool fill(uint8_t *rdram, uint32_t chara, bool emptied, const char *when)
{
    int32_t id = -1;
    uint8_t level = 0;
    if (chara == 0u || !readGuest(rdram, chara + kId, id) || !readGuest(rdram, chara + kLevel, level))
    {
        return false;
    }
    const Member who = member(rdram, id);
    if (who == Member::No)
    {
        return false;
    }
    const int points = threshold(rdram);
    if (points < 0)
    {
        std::printf("[burning] %s's gauge left as it is (no battle parameters to read), %s\n", kNames[id], when);
        return false;
    }
    writeGuest(rdram, chara + kLevel, g_level);
    writeGuest(rdram, chara + kPoints, static_cast<uint8_t>(points));
    // As CharaGaugeAddFromStatusMaybe does when the level rises.
    if (emptied || level < g_level)
    {
        writeGuest(rdram, chara + kRise, static_cast<uint8_t>(who == Member::Leading ? 2u : 3u));
    }
    std::printf("[burning] %s's gauge at level %u, %d points, %s\n", kNames[id], static_cast<unsigned>(g_level),
                points, when);
    return true;
}

void resetBattleVars(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    fill(rdram, getRegU32(ctx, 4), false, "at the battle's start");
    g_resetBattleVars(rdram, ctx, runtime);
}

void gaugeReset(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!fill(rdram, getRegU32(ctx, 4), true, "again after a Burning Strike"))
    {
        g_gaugeReset(rdram, ctx, runtime);
        return;
    }
    setReturnS32(ctx, 1);
    // A host function stands in for the guest's `jr ra` too.
    ctx->pc = getRegU32(ctx, 31);
}

} // namespace

void installForcedBurningStrike(PS2Runtime &runtime)
{
    const char *spec = std::getenv("RG_FORCE_BURNING_STRIKE");
    if (!spec || !*spec || std::strcmp(spec, "0") == 0)
    {
        return;
    }
    if (spec[0] < '1' || spec[0] > '0' + kLevels || spec[1] != '\0')
    {
        std::fprintf(stderr,
                     "[burning] RG_FORCE_BURNING_STRIKE=\"%s\" is not a level 1 to %ld: no Burning Strike gauge "
                     "filled\n",
                     spec, kLevels);
        return;
    }
    // Both or neither: one alone would fill the gauges and let the first
    // strike empty them, or never fill them.
    if (!runtime.hasFunction(kResetBattleVars) || !runtime.hasFunction(kGaugeReset))
    {
        std::fprintf(stderr, "[burning] the gauge's functions are not in the function table: no Burning Strike "
                             "gauge filled\n");
        return;
    }
    if (!rg::timing::hookFunction(runtime, kResetBattleVars, &resetBattleVars, g_resetBattleVars))
    {
        return;
    }
    if (!rg::timing::hookFunction(runtime, kGaugeReset, &gaugeReset, g_gaugeReset))
    {
        runtime.replaceFunction(kResetBattleVars, g_resetBattleVars);
        return;
    }
    g_level = static_cast<uint8_t>(spec[0] - '0');
    std::printf("[burning] the Burning Strike gauges of the members fighting at level %u, %d presses, at each "
                "battle's start and after each strike (RG_FORCE_BURNING_STRIKE)\n",
                static_cast<unsigned>(g_level), kPresses[g_level]);
}

} // namespace rg::debug
