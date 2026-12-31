#include "file_trace.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <unordered_map>

#include "ps2_runtime.h"
#include "return_hook.h"
#include "runtime/ee_scheduler.h"
#include "scene_timing.h"

namespace rg::filetrace
{
namespace
{

// FileSlotOpenPath(slot, type, path, flags): fills the slot (+0x8 the size,
// +0xC the first sector) and returns 0, or -1 when the file is not found.
constexpr uint32_t kFileSlotOpenPath = 0x001810A0u;
// Its frame is 0xF0 bytes; the index entry it passes to DirTableFindFile is
// at 0xD0 in it, so 0x20 under the stack pointer it is called with.
constexpr uint32_t kEntryBelowSp = 0x20u;
// Its one caller, FileSlotOpen, keeps its own return address at 0x40 in its
// frame, which is where the stack pointer is when it calls FileSlotOpenPath:
// who asked for the file.
constexpr uint32_t kCallerRaAt = 0x40u;
constexpr uint32_t kSlotSize = 0x8u;
constexpr uint32_t kSlotSector = 0xCu;
// Its second argument, the device's kind (the device table at 0x44A610):
// a name in the DATA archives' indexes, or a file of the disc's own file
// system, both with a size and a first sector; the PC's folder (host0:),
// others.
constexpr uint32_t kTypeHost = 0u;
constexpr uint32_t kTypeDirTable = 1u;
constexpr uint32_t kTypeDisc = 4u;
// The DATA archives open (CdDatArchivesOpenOnLayer 0x182DC0): how many, and
// 12 bytes each, +0 the .DAT's first sector, +4 its index (the .HD6) in
// memory. CdDatArchiveOpen(archive, name, size) opens one: the name is
// DATA<layer>_<n> (CdDataSetNamesInit 0x1C31A0), or JA/DATA<layer>_1 for
// the Japanese voices (src/voice_language.cpp).
constexpr uint32_t kArchiveCount = 0x004811CCu;
constexpr uint32_t kArchives = 0x00495FB0u;
constexpr uint32_t kArchiveBytes = 12u;
constexpr uint32_t kMaxArchives = 2u;
constexpr uint32_t kCdDatArchiveOpen = 0x00183110u;

struct Caller
{
    uint32_t returnAddress;
    const char *how;
};
// The return addresses of FileSlotOpen's four callers.
constexpr Caller kCallers[] = {
    {0x00181F38u, "size"},   // FileGetSizeByPath
    {0x00181FF4u, "read"},   // FileReadByPath
    {0x001828ECu, "queue"},  // FileReqSubmit, the async loader
    {0x001C0980u, "stream"}, // SoundStreamProcessCmds
};
constexpr size_t kKept = 4096;
constexpr size_t kPathBytes = 0x100;

// An open between its start and its return, by its guest thread and stack.
struct Pending
{
    Open open;
    uint32_t type = 0;
    uint32_t slot = 0;
    uint32_t pathAddress = 0;
};

// A file served by a hook: its name and its first sector.
struct Served
{
    const char *source = nullptr;
    uint32_t firstSector = 0;
};

PS2Runtime::RecompiledFunction g_original = nullptr;
PS2Runtime::RecompiledFunction g_archiveOpen = nullptr;
bool g_logLines = false;
const std::chrono::steady_clock::time_point g_start = std::chrono::steady_clock::now();

std::mutex g_mutex;
std::unordered_map<uint64_t, Pending> g_pending;
std::unordered_map<uint32_t, Served> g_served; // by index entry address
std::unordered_map<std::string, uint32_t> g_times;
std::array<std::string, kMaxArchives> g_archiveNames; // as last opened, with ".DAT"
std::deque<Open> g_kept;
uint64_t g_version = 1;
uint64_t g_opened = 0; // the opens so far, for Open::number

uint32_t readWord(const uint8_t *rdram, uint32_t address)
{
    uint32_t value = 0;
    std::memcpy(&value, rdram + (address & 0x01FFFFFCu), sizeof(value));
    return value;
}

std::string guestString(const uint8_t *rdram, uint32_t address)
{
    std::string text;
    for (size_t i = 0; i < kPathBytes; ++i)
    {
        const char c = static_cast<char>(rdram[(address + i) & 0x01FFFFFFu]);
        if (c == '\0')
        {
            break;
        }
        text.push_back(c);
    }
    return text;
}

uint64_t pendingKey(PS2Runtime *runtime, R5900Context *ctx)
{
    const auto thread = static_cast<uint32_t>(runtime->eeScheduler().currentThreadId());
    return (static_cast<uint64_t>(thread) << 32) | getRegU32(ctx, 29);
}

// The open DATA archive a file found in their indexes starts in: the one
// that starts last at or before it.
void placeInArchive(const uint8_t *rdram, Open &open)
{
    const uint32_t count = readWord(rdram, kArchiveCount);
    int best = -1;
    uint32_t bestStart = 0;
    for (uint32_t i = 0; i < count && i < kMaxArchives; ++i)
    {
        const uint32_t start = readWord(rdram, kArchives + i * kArchiveBytes);
        if (start <= open.sector && (best < 0 || start > bestStart))
        {
            best = static_cast<int>(i);
            bestStart = start;
        }
    }
    if (best < 0)
    {
        open.source = "DATA";
        return;
    }
    const std::string &name = g_archiveNames[static_cast<size_t>(best)];
    open.source = name.empty() ? std::string("DATA") : name;
    open.inArchive = true;
    open.sector -= bestStart;
}

// One write a line: other threads' lines would cut into one written in parts.
void logLine(const Open &open)
{
    char line[768];
    if (open.size < 0)
    {
        std::snprintf(line, sizeof(line), "[rg] file: %.2f %s %s:%s %s\n", open.seconds, open.how,
                      open.device.c_str(), open.path.c_str(), open.source.c_str());
    }
    else
    {
        char where[64] = "";
        if (open.inArchive)
        {
            std::snprintf(where, sizeof(where), " sector %u", open.sector);
        }
        std::snprintf(line, sizeof(line), "[rg] file: %.2f %s %s:%s%s%s %lld bytes, %s%s\n", open.seconds,
                      open.how, open.device.c_str(), open.path.c_str(), open.renamed.empty() ? "" : " as ",
                      open.renamed.c_str(), static_cast<long long>(open.size), open.source.c_str(), where);
    }
    std::fputs(line, stderr);
}

void afterOpen(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t)
{
    const int32_t result = static_cast<int32_t>(getRegU32(ctx, 2));
    const uint32_t entry = getRegU32(ctx, 29) - kEntryBelowSp;
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto pending = g_pending.find(pendingKey(runtime, ctx));
    if (pending == g_pending.end())
    {
        return;
    }
    Open open = std::move(pending->second.open);
    const uint32_t type = pending->second.type;
    const uint32_t slot = pending->second.slot;
    const uint32_t pathAddress = pending->second.pathAddress;
    g_pending.erase(pending);
    Served served;
    const auto found = g_served.find(entry);
    if (found != g_served.end())
    {
        served = found->second;
        g_served.erase(found);
    }
    if (result < 0)
    {
        open.source = "missing";
    }
    else
    {
        if (type == kTypeDirTable || type == kTypeDisc)
        {
            open.size = static_cast<int32_t>(readWord(rdram, slot + kSlotSize));
            open.sector = readWord(rdram, slot + kSlotSector);
        }
        if (type == kTypeDirTable)
        {
            // The European text's English fallback renames an archive's file
            // in place. (A disc file's name the game itself puts in capitals
            // with backslashes, in place, before it looks it up: not a
            // rename.)
            std::string now = guestString(rdram, pathAddress);
            const size_t colon = now.find(':');
            if (colon != std::string::npos)
            {
                now.erase(0, colon + 1);
            }
            if (now != open.path)
            {
                open.renamed = now;
            }
            if (served.source && open.sector >= served.firstSector)
            {
                open.source = served.source;
                open.inArchive = true;
                open.sector -= served.firstSector;
            }
            else
            {
                placeInArchive(rdram, open);
            }
        }
        else
        {
            open.source = type == kTypeDisc ? "disc" : type == kTypeHost ? "host" : "other";
        }
    }
    if (std::strcmp(open.how, "size") != 0)
    {
        open.times = ++g_times[open.path];
    }
    if (g_logLines)
    {
        logLine(open);
    }
    open.number = ++g_opened;
    g_kept.push_back(std::move(open));
    while (g_kept.size() > kKept)
    {
        g_kept.pop_front();
    }
    ++g_version;
}

void fileSlotOpenPath(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t sp = getRegU32(ctx, 29);
    const uint32_t pathAddress = getRegU32(ctx, 6);
    Pending pending;
    pending.type = getRegU32(ctx, 5) & 0xFFu;
    pending.slot = getRegU32(ctx, 4);
    pending.pathAddress = pathAddress;
    pending.open.seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - g_start).count();
    const std::string full = guestString(rdram, pathAddress);
    const size_t colon = full.find(':');
    if (colon != std::string::npos)
    {
        pending.open.device = full.substr(0, colon);
        pending.open.path = full.substr(colon + 1);
    }
    else
    {
        pending.open.path = full;
    }
    pending.open.how = "open";
    const uint32_t callerRa = readWord(rdram, sp + kCallerRaAt);
    for (const Caller &caller : kCallers)
    {
        if (caller.returnAddress == callerRa)
        {
            pending.open.how = caller.how;
        }
    }
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_served.erase(sp - kEntryBelowSp);
        g_pending[pendingKey(runtime, ctx)] = std::move(pending);
    }
    rg::hooks::callThen(g_original, rdram, ctx, runtime, &afterOpen, 0u);
}

// Notes the name of the archive it opens into that slot, then opens it.
void cdDatArchiveOpen(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t archive = getRegU32(ctx, 4);
    if (archive >= kArchives && archive < kArchives + kMaxArchives * kArchiveBytes &&
        (archive - kArchives) % kArchiveBytes == 0)
    {
        std::string name = guestString(rdram, getRegU32(ctx, 5));
        for (char &c : name)
        {
            if (c == '\\')
            {
                c = '/';
            }
        }
        std::lock_guard<std::mutex> lock(g_mutex);
        g_archiveNames[(archive - kArchives) / kArchiveBytes] = name + ".DAT";
    }
    g_archiveOpen(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_logLines = std::getenv("RG_FILE_TRACE") != nullptr;
    rg::timing::hookFunction(runtime, kCdDatArchiveOpen, &cdDatArchiveOpen, g_archiveOpen);
    rg::timing::hookFunction(runtime, kFileSlotOpenPath, &fileSlotOpenPath, g_original);
}

void served(uint32_t entryAddress, const char *source, uint32_t firstSector)
{
    if (!g_original)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    g_served[entryAddress] = Served{source, firstSector};
}

bool snapshot(uint64_t &version, std::vector<Open> &out)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (version == g_version)
    {
        return false;
    }
    version = g_version;
    out.assign(g_kept.begin(), g_kept.end());
    return true;
}

void clear()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_kept.clear();
    g_times.clear();
    ++g_version;
}

} // namespace rg::filetrace
