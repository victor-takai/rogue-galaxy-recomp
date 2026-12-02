#include "debug/challenge.h"

#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "return_hook.h"
#include "scene_timing.h"

namespace rg::debug
{
namespace
{

constexpr uint32_t kBattleSetupEncounter = 0x003A3970u;
// Where CharaSysEncounterSetupMaybe's call (the jal at 0x3A4FC8) returns.
constexpr uint32_t kRandomBattleReturn = 0x003A4FD0u;
// In the descriptor (a1), and in the battle state it is copied into (+0x238
// of the first argument): the kind, 0 for none, and kind 1's member.
constexpr uint32_t kKind = 0x2Cu;
constexpr uint32_t kMember = 0x2Eu;
constexpr uint32_t kBattleState = 0x238u;
// GameData (0x4B8B30) +0x18 is the party: the number of members fighting at
// +0x18C, the leader's character id at +0x18E, the fighters' ids from +0x190
// (PartyCountMembers 0x3C2010, PartyGetLeaderChara 0x3C2820).
constexpr uint32_t kGameData = 0x004B8B30u;
constexpr uint32_t kParty = 0x18u;
constexpr uint32_t kPartyCount = 0x18Cu;
constexpr uint32_t kLeaderId = 0x18Eu;
constexpr uint32_t kPartyIds = 0x190u;
constexpr long kKinds = 4;
// The party's eight, 0 Jaster to 7 Zegram.
constexpr long kMembers = 8;

PS2Runtime::RecompiledFunction g_setupEncounter = nullptr;
// Set before the game runs, then read on the game's thread only.
int16_t g_kind = 0;
int16_t g_member = -1; // -1: the leader
// The battle being set up, for its log line (one at a time, on the game's
// thread): what the game rolled, and the member written.
int16_t g_rolled = 0;
int16_t g_rolledMember = 0;
int16_t g_written = 0;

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

uint32_t party(const uint8_t *rdram)
{
    uint32_t address = 0u;
    return readGuest(rdram, kGameData + kParty, address) ? address : 0u;
}

// The leader's character id, or -1.
int16_t leader(const uint8_t *rdram)
{
    const uint32_t list = party(rdram);
    int16_t id = -1;
    if (list == 0u || !readGuest(rdram, list + kLeaderId, id))
    {
        return -1;
    }
    return id;
}

enum class Fighting
{
    Yes,
    No,
    Unread, // no party to read
};

// The ids of the members fighting, as "3, 0, 4", in text; whether id is one.
Fighting fighting(const uint8_t *rdram, int16_t id, char *text, size_t size)
{
    std::snprintf(text, size, "the party not read");
    const uint32_t list = party(rdram);
    int16_t count = 0;
    if (list == 0u || !readGuest(rdram, list + kPartyCount, count))
    {
        return Fighting::Unread;
    }
    std::snprintf(text, size, "none");
    bool found = false;
    size_t used = 0u;
    for (int16_t i = 0; i < count && i < 10; ++i)
    {
        int16_t member = -1;
        if (!readGuest(rdram, list + kPartyIds + 2u * static_cast<uint32_t>(i), member) || member < 0)
        {
            continue;
        }
        found = found || member == id;
        const int wrote = std::snprintf(text + used, size - used, "%s%d", used ? ", " : "", member);
        if (wrote < 0 || static_cast<size_t>(wrote) >= size - used)
        {
            break;
        }
        used += static_cast<size_t>(wrote);
    }
    return found ? Fighting::Yes : Fighting::No;
}

// Writes the forced kind and member into the descriptor; false, leaving it
// as rolled, when there is no leader to read.
bool force(uint8_t *rdram, uint32_t descriptor)
{
    if (!readGuest(rdram, descriptor + kKind, g_rolled) || !readGuest(rdram, descriptor + kMember, g_rolledMember))
    {
        return false;
    }
    g_written = 0; // what the game leaves for kinds other than 1
    if (g_kind == 1)
    {
        g_written = g_member >= 0 ? g_member : leader(rdram);
        if (g_written < 0)
        {
            std::fprintf(stderr, "[challenge] no party leader to read: this battle keeps the game's roll\n");
            return false;
        }
    }
    return writeGuest(rdram, descriptor + kKind, g_kind) && writeGuest(rdram, descriptor + kMember, g_written);
}

// Once BattleSetupEncounter has returned (v0, the enemies set up): what the
// battle got, from the battle state it copied the descriptor into
// (data, its first argument, +0x238).
void afterSetup(uint8_t *rdram, R5900Context *ctx, PS2Runtime *, uint32_t system)
{
    uint32_t state = 0u;
    int16_t kind = 0;
    int16_t member = 0;
    if (getRegU32(ctx, 2) == 0u || !readGuest(rdram, system + kBattleState, state) || state == 0u ||
        !readGuest(rdram, state + kKind, kind) || !readGuest(rdram, state + kMember, member))
    {
        std::printf("[challenge] kind %d forced, but no battle was set up\n", g_kind);
        return;
    }
    char rolled[48];
    if (g_rolled == 1)
    {
        std::snprintf(rolled, sizeof(rolled), "1, member %d", g_rolledMember);
    }
    else
    {
        std::snprintf(rolled, sizeof(rolled), "%d", g_rolled);
    }
    if (kind != 1)
    {
        std::printf("[challenge] kind %d for this battle (the game rolled %s)\n", kind, rolled);
        return;
    }
    const char *which = "";
    char changed[64];
    if (member != g_written)
    {
        std::snprintf(changed, sizeof(changed), " (the game's own for these enemies, not %d)", g_written);
        which = changed;
    }
    else if (g_member < 0)
    {
        which = " (the leader)";
    }
    char members[64];
    const Fighting found = fighting(rdram, member, members, sizeof(members));
    std::printf("[challenge] kind 1, member %d%s, for this battle (the game rolled %s; members fighting: %s)\n", member,
                which, rolled, members);
    if (found == Fighting::No)
    {
        std::fprintf(stderr, "[challenge] member %d is not among the members fighting\n", member);
    }
}

void battleSetupEncounter(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t descriptor = getRegU32(ctx, 5);
    const uint32_t system = getRegU32(ctx, 4);
    if (getRegU32(ctx, 31) != kRandomBattleReturn || descriptor == 0u || !force(rdram, descriptor))
    {
        g_setupEncounter(rdram, ctx, runtime);
        return;
    }
    if (runtime->hasFunction(kRandomBattleReturn))
    {
        // A call unwound at a safe point is logged when its caller resumes
        // there (return_hook.h).
        rg::hooks::callThen(g_setupEncounter, rdram, ctx, runtime, &afterSetup, system);
        return;
    }
    // Nowhere to wait for an unwound call (callThen would log it before the
    // battle state is filled): only a call that returns at once is logged.
    g_setupEncounter(rdram, ctx, runtime);
    if (ctx->pc == kRandomBattleReturn)
    {
        afterSetup(rdram, ctx, runtime, system);
    }
}

// A decimal number from lowest to highest; p moves past it.
bool parseNumber(const char *&p, long lowest, long highest, long &out)
{
    if (!std::isdigit(static_cast<unsigned char>(*p)))
    {
        return false;
    }
    char *end = nullptr;
    errno = 0;
    out = std::strtol(p, &end, 10);
    if (errno == ERANGE || out < lowest || out > highest)
    {
        return false;
    }
    p = end;
    return true;
}

} // namespace

void installForcedChallenge(PS2Runtime &runtime)
{
    const char *spec = std::getenv("RG_FORCE_CHALLENGE");
    if (!spec || !*spec || std::strcmp(spec, "0") == 0)
    {
        return;
    }
    const char *p = spec;
    long kind = 0;
    long member = -1;
    bool valid = parseNumber(p, 1, kKinds, kind);
    if (valid && *p == ',')
    {
        ++p;
        valid = parseNumber(p, 0, kMembers - 1, member);
    }
    if (!valid || *p != '\0')
    {
        std::fprintf(stderr,
                     "[challenge] RG_FORCE_CHALLENGE=\"%s\" is not KIND[,MEMBER] (a kind 1 to %ld, a character id 0 "
                     "to %ld): no Challenge forced\n",
                     spec, kKinds, kMembers - 1);
        return;
    }
    if (member >= 0 && kind != 1)
    {
        std::fprintf(stderr, "[challenge] a member goes with kind 1 only: %ld left out\n", member);
        member = -1;
    }
    if (!rg::timing::hookFunction(runtime, kBattleSetupEncounter, &battleSetupEncounter, g_setupEncounter))
    {
        return;
    }
    g_kind = static_cast<int16_t>(kind);
    g_member = static_cast<int16_t>(member);
    if (kind == 1 && member >= 0)
    {
        std::printf("[challenge] every random battle: kind 1, member %ld (RG_FORCE_CHALLENGE)\n", member);
    }
    else if (kind == 1)
    {
        std::printf("[challenge] every random battle: kind 1, the leader (RG_FORCE_CHALLENGE)\n");
    }
    else
    {
        std::printf("[challenge] every random battle: kind %ld (RG_FORCE_CHALLENGE)\n", kind);
    }
}

} // namespace rg::debug
