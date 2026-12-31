#include "picture_cache.h"

#include "drawings_stamp.h"
#include "ui/ui_settings.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace rg::pictureCache
{
namespace
{

// A record: this, then `packed` bytes.
struct Header
{
    uint32_t magic;
    uint8_t maker, scale, coverage, unused;
    uint64_t key;
    uint32_t width, height, packed, sum;
};
static_assert(sizeof(Header) == 32u);
constexpr uint32_t kMagic = 0x31504752u; // "RGP1"
constexpr uint32_t kLargest = 8192u;     // a picture's side
// The file is not added to past this.
constexpr size_t kFileBytes = size_t(256u) << 20u;
// The files kept, of the builds used last.
constexpr size_t kFiles = 3u;

struct Entry
{
    Header header;
    std::vector<uint8_t> packed;
};

std::atomic<bool> g_on{false};
std::mutex g_mutex;
std::condition_variable g_read;
bool g_loaded = false;
std::unordered_map<uint64_t, std::shared_ptr<const Entry>> g_entries[2];
size_t g_bytes = 0u;
std::mutex g_fileMutex;
std::filesystem::path g_path;
std::FILE *g_file = nullptr;

// asked.cache: this, then `packed` bytes.
struct AskedHeader
{
    uint32_t magic, sum;
    uint64_t id, texels, clut;
    uint32_t x, y, width, height, shown[4], scale, version, packed, unused;
};
static_assert(sizeof(AskedHeader) == 80u);
constexpr uint32_t kAskedMagic = 0x31414752u; // "RGA1"
constexpr uint32_t kNoteMagic = 0x314E4752u; // "RGN1": id a name, texels its value
constexpr size_t kAskedBytes = size_t(64u) << 20u;
constexpr uint32_t kAskedSide = 1024u;
std::vector<std::shared_ptr<const Asked>> g_askedList;
std::unordered_map<uint32_t, int> g_notes;
std::unordered_set<uint64_t> g_askedIds;
size_t g_askedSize = 0u;
bool g_askedLoaded = false;
std::filesystem::path g_askedPath;
std::FILE *g_askedFile = nullptr;

// What the renderer's and the game's threads have to write, done in order on
// a thread of its own: the disk is slow, and held by the drawings' threads.
std::mutex g_workMutex;
std::condition_variable g_workWake;
std::deque<std::function<void()>> g_work;
void write(std::function<void()> work)
{
    static std::once_flag started;
    std::call_once(started, [] {
        std::thread([] {
            for (;;)
            {
                std::function<void()> next;
                {
                    std::unique_lock lock(g_workMutex);
                    g_workWake.wait(lock, [] { return !g_work.empty(); });
                    next = std::move(g_work.front());
                    g_work.pop_front();
                }
                next();
            }
        }).detach();
    });
    std::lock_guard lock(g_workMutex);
    g_work.push_back(std::move(work));
    g_workWake.notify_one();
}

std::FILE *open(const std::filesystem::path &path, bool append)
{
#ifdef _WIN32
    return _wfopen(path.c_str(), append ? L"ab" : L"rb");
#else
    return std::fopen(path.c_str(), append ? "ab" : "rb");
#endif
}

// Of the record but its `sum`.
uint32_t sumOf(Header header, const uint8_t *packed)
{
    header.sum = 0u;
    uint64_t sum = 0xCBF29CE484222325ull;
    const auto step = [&](const uint8_t *bytes, size_t count) {
        for (size_t i = 0; i < count; ++i)
        {
            sum = (sum ^ bytes[i]) * 0x100000001B3ull;
        }
    };
    step(reinterpret_cast<const uint8_t *>(&header), sizeof(header));
    step(packed, header.packed);
    return uint32_t(sum ^ sum >> 32u);
}

// Texels of `size` bytes packed: a byte n under 128 and a texel shown n + 1
// times, or n from 128 and n - 127 texels as they are.
std::vector<uint8_t> pack(const std::vector<uint8_t> &bytes, size_t size)
{
    std::vector<uint8_t> out;
    const size_t count = bytes.size() / size;
    const auto same = [&](size_t a, size_t b) { return std::memcmp(&bytes[a * size], &bytes[b * size], size) == 0; };
    const auto runAt = [&](size_t at) {
        size_t run = 1u;
        while (run < 128u && at + run < count && same(at, at + run))
        {
            ++run;
        }
        return run;
    };
    for (size_t at = 0; at < count;)
    {
        if (const size_t run = runAt(at); run >= 2u)
        {
            out.push_back(uint8_t(run - 1u));
            out.insert(out.end(), &bytes[at * size], &bytes[at * size] + size);
            at += run;
            continue;
        }
        size_t end = at + 1u;
        while (end < count && end - at < 128u && (end + 1u >= count || !same(end, end + 1u)))
        {
            ++end;
        }
        out.push_back(uint8_t(127u + (end - at)));
        out.insert(out.end(), &bytes[at * size], &bytes[at * size] + (end - at) * size);
        at = end;
    }
    return out;
}

// `whole` bytes of texels of `size`, from what pack() made of them.
bool unpack(const uint8_t *from, size_t packed, size_t size, uint8_t *to, size_t whole)
{
    const uint8_t *const end = from + packed;
    uint8_t *const last = to + whole;
    while (from != end)
    {
        const uint8_t n = *from++;
        const size_t count = n < 128u ? n + 1u : n - 127u, taken = n < 128u ? size : count * size;
        if (size_t(end - from) < taken || size_t(last - to) < count * size)
        {
            return false;
        }
        if (n >= 128u)
        {
            std::memcpy(to, from, taken);
        }
        else if (size == 1u)
        {
            std::memset(to, *from, count);
        }
        else
        {
            for (size_t i = 0; i < count; ++i)
            {
                std::memcpy(to + i * 4u, from, 4u);
            }
        }
        from += taken;
        to += count * size;
    }
    return to == last;
}

bool unpack(const Entry &entry, Picture &out)
{
    const Header &h = entry.header;
    const size_t size = h.coverage ? 1u : 4u;
    out.width = h.width;
    out.height = h.height;
    out.coverage = h.coverage != 0u;
    out.bytes.resize(size_t(h.width) * h.height * size);
    return unpack(entry.packed.data(), entry.packed.size(), size, out.bytes.data(), out.bytes.size());
}

uint32_t sumOf(AskedHeader header, const uint8_t *packed)
{
    header.sum = 0u;
    uint64_t sum = 0xCBF29CE484222325ull;
    const auto step = [&](const uint8_t *bytes, size_t count) {
        for (size_t i = 0; i < count; ++i)
        {
            sum = (sum ^ bytes[i]) * 0x100000001B3ull;
        }
    };
    step(reinterpret_cast<const uint8_t *>(&header), sizeof(header));
    step(packed, header.packed);
    return uint32_t(sum ^ sum >> 32u);
}

std::vector<uint8_t> readAll(const std::filesystem::path &path, size_t most)
{
    std::vector<uint8_t> bytes;
    if (std::FILE *file = open(path, false))
    {
        std::error_code error;
        const auto size = std::filesystem::file_size(path, error);
        bytes.resize(error ? 0u : size_t(std::min<uintmax_t>(size, most)));
        bytes.resize(bytes.empty() ? 0u : std::fread(bytes.data(), 1u, bytes.size(), file));
        std::fclose(file);
    }
    return bytes;
}

void writeAsked(const void *record, size_t size)
{
    std::lock_guard lock(g_fileMutex);
    if (!g_askedFile && (g_askedFile = open(g_askedPath, true)))
    {
        std::setvbuf(g_askedFile, nullptr, _IONBF, 0u);
    }
    if (g_askedFile)
    {
        std::fwrite(record, 1u, size, g_askedFile);
    }
}

void writeAsked(const Asked &asked)
{
    const std::vector<uint8_t> packed = pack(asked.full, 4u);
    AskedHeader h = {kAskedMagic, 0u, asked.id, asked.texels, asked.clut, asked.x, asked.y, asked.width, asked.height,
                     {asked.shown[0], asked.shown[1], asked.shown[2], asked.shown[3]}, asked.scale, asked.version,
                     uint32_t(packed.size()), 0u};
    h.sum = sumOf(h, packed.data());
    std::vector<uint8_t> record(sizeof(h) + packed.size());
    std::memcpy(record.data(), &h, sizeof(h));
    std::copy(packed.begin(), packed.end(), record.begin() + sizeof(h));
    {
        std::lock_guard lock(g_mutex);
        if (g_askedSize + record.size() > kAskedBytes)
        {
            return;
        }
        g_askedSize += record.size();
    }
    writeAsked(record.data(), record.size());
}

void loadAsked()
{
    const std::vector<uint8_t> bytes = readAll(g_askedPath, kAskedBytes * 2u);
    std::vector<std::shared_ptr<const Asked>> list;
    std::unordered_set<uint64_t> ids;
    std::unordered_map<uint32_t, int> notes;
    for (size_t at = 0; at + sizeof(AskedHeader) <= bytes.size();)
    {
        AskedHeader h;
        std::memcpy(&h, &bytes[at], sizeof(h));
        const uint8_t *packed = &bytes[at] + sizeof(h);
        if (h.magic == kNoteMagic && h.packed == 0u && sumOf(h, packed) == h.sum)
        {
            notes[uint32_t(h.id)] = int(int64_t(h.texels));
            at += sizeof(h);
            continue;
        }
        if (h.magic != kAskedMagic || h.width == 0u || h.height == 0u || h.width > kAskedSide ||
            h.height > kAskedSide || h.packed > bytes.size() - at - sizeof(h) || sumOf(h, packed) != h.sum)
        {
            ++at;
            continue;
        }
        at += sizeof(h) + h.packed;
        auto asked = std::make_shared<Asked>();
        *asked = {h.id, h.texels, h.clut, h.x, h.y, h.width, h.height,
                  {h.shown[0], h.shown[1], h.shown[2], h.shown[3]}, h.scale, h.version, {}};
        asked->full.resize(size_t(h.width) * h.height * 4u);
        if (unpack(packed, h.packed, 4u, asked->full.data(), asked->full.size()) && ids.insert(h.id).second)
        {
            list.push_back(std::move(asked));
        }
    }
    std::lock_guard lock(g_mutex);
    g_askedSize += bytes.size();
    // What this run asked before the file was read, after it.
    for (auto &asked : g_askedList)
    {
        if (ids.insert(asked->id).second)
        {
            list.push_back(std::move(asked));
        }
    }
    g_askedList = std::move(list);
    g_askedIds = std::move(ids);
    g_notes.merge(notes);
    g_askedLoaded = true;
    std::printf("[rg] pictures asked for in the runs before: %zu (%.1f MB)\n", g_askedList.size(),
                double(bytes.size()) / double(1u << 20u));
}

// The other builds' files past the few used last, deleted.
void dropOld()
{
    std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> others;
    std::error_code error;
    for (const auto &file : std::filesystem::directory_iterator(g_path.parent_path(), error))
    {
        const std::string name = file.path().filename().string();
        if (name.size() == g_path.filename().string().size() && name.rfind("drawn-", 0) == 0 &&
            file.path().extension() == ".cache" && file.path().filename() != g_path.filename())
        {
            others.emplace_back(file.last_write_time(error), file.path());
        }
    }
    std::sort(others.rbegin(), others.rend());
    for (size_t i = kFiles - 1u; i < others.size(); ++i)
    {
        std::filesystem::remove(others[i].second, error);
    }
}

void load()
{
    loadAsked();
    std::vector<uint8_t> bytes;
    if (std::FILE *file = open(g_path, false))
    {
        std::error_code error;
        const auto size = std::filesystem::file_size(g_path, error);
        bytes.resize(error ? 0u : size_t(std::min<uintmax_t>(size, kFileBytes * 2u)));
        bytes.resize(bytes.empty() ? 0u : std::fread(bytes.data(), 1u, bytes.size(), file));
        std::fclose(file);
        std::filesystem::last_write_time(g_path, std::filesystem::file_time_type::clock::now(), error);
    }
    std::unordered_map<uint64_t, std::shared_ptr<const Entry>> entries[2];
    // A record cut short (the game killed as it wrote) or two games' mixed is
    // passed over, to the next that is whole.
    for (size_t at = 0; at + sizeof(Header) <= bytes.size();)
    {
        Header h;
        std::memcpy(&h, &bytes[at], sizeof(h));
        const size_t left = bytes.size() - at - sizeof(h);
        if (h.magic != kMagic || h.maker > 1u || h.width > kLargest || h.height > kLargest || h.packed > left ||
            sumOf(h, &bytes[at] + sizeof(h)) != h.sum)
        {
            ++at;
            continue;
        }
        const uint8_t *packed = &bytes[at] + sizeof(h);
        entries[h.maker][h.key] = std::make_shared<const Entry>(Entry{h, {packed, packed + h.packed}});
        at += sizeof(h) + h.packed;
    }
    dropOld();
    std::lock_guard lock(g_mutex);
    g_bytes += bytes.size();
    std::printf("[rg] drawn pictures kept: %zu of the menus' frames, %zu of the letters (%.1f MB)\n", entries[0].size(),
                entries[1].size(), double(bytes.size()) / double(1u << 20u));
    for (size_t maker = 0; maker < 2u; ++maker)
    {
        g_entries[maker].merge(entries[maker]);
    }
    g_loaded = true;
    g_read.notify_all();
}

} // namespace

void start()
{
    if (const char *on = std::getenv("RG_PICTURE_CACHE"); on && *on == '0')
    {
        return;
    }
    g_path = std::filesystem::absolute(dq8::ui::defaultSettingsPath()).parent_path() /
             (std::string("drawn-") + kDrawingsStamp + ".cache");
    g_askedPath = g_path.parent_path() / "asked.cache";
    g_on = true;
    std::thread(load).detach();
}

bool has(Maker maker, uint64_t key)
{
    std::lock_guard lock(g_mutex);
    return g_entries[size_t(maker)].count(key) != 0u;
}

bool find(Maker maker, uint64_t key, Picture &out)
{
    std::shared_ptr<const Entry> entry;
    {
        std::lock_guard lock(g_mutex);
        const auto &entries = g_entries[size_t(maker)];
        const auto found = entries.find(key);
        if (found == entries.end())
        {
            return false;
        }
        entry = found->second;
    }
    return unpack(*entry, out);
}

void keep(Maker maker, uint64_t key, uint32_t scale, const Picture &picture)
{
    const size_t size = picture.coverage ? 1u : 4u;
    if (!g_on || picture.width > kLargest || picture.height > kLargest ||
        picture.bytes.size() != size_t(picture.width) * picture.height * size)
    {
        return;
    }
    auto entry = std::make_shared<Entry>();
    entry->packed = pack(picture.bytes, size);
    Header &h = entry->header;
    h = {kMagic, uint8_t(maker), uint8_t(scale), uint8_t(picture.coverage), 0u, key, picture.width, picture.height,
         uint32_t(entry->packed.size()), 0u};
    h.sum = sumOf(h, entry->packed.data());
    // In one write, as another copy of the game may be adding to the file.
    std::vector<uint8_t> record(sizeof(h) + entry->packed.size());
    std::memcpy(record.data(), &h, sizeof(h));
    std::copy(entry->packed.begin(), entry->packed.end(), record.begin() + sizeof(h));
    {
        std::lock_guard lock(g_mutex);
        if (g_bytes + record.size() > kFileBytes || !g_entries[size_t(maker)].emplace(key, std::move(entry)).second)
        {
            return;
        }
        g_bytes += record.size();
    }
    std::lock_guard lock(g_fileMutex);
    if (!g_file)
    {
        g_file = open(g_path, true);
        if (!g_file)
        {
            std::fprintf(stderr, "[rg] drawn pictures: the file cannot be written, they are drawn again next time\n");
            g_on = false;
            return;
        }
        std::setvbuf(g_file, nullptr, _IONBF, 0u);
    }
    std::fwrite(record.data(), 1u, record.size(), g_file);
}

void remember(const Asked &asked)
{
    const size_t whole = size_t(asked.width) * asked.height * 4u;
    if (!g_on || asked.width == 0u || asked.height == 0u || asked.width > kAskedSide || asked.height > kAskedSide ||
        asked.full.size() != whole)
    {
        return;
    }
    std::shared_ptr<const Asked> kept;
    {
        std::lock_guard lock(g_mutex);
        if (!g_askedIds.insert(asked.id).second)
        {
            return;
        }
        kept = std::make_shared<const Asked>(asked);
        if (!g_askedLoaded)
        {
            g_askedList.push_back(kept);
        }
    }
    write([kept] { writeAsked(*kept); });
}

void note(uint32_t name, int value)
{
    AskedHeader h{};
    h.magic = kNoteMagic;
    h.id = name;
    h.texels = uint64_t(int64_t(value));
    h.sum = sumOf(h, nullptr);
    {
        std::lock_guard lock(g_mutex);
        const auto last = g_notes.find(name);
        if (!g_on || (last != g_notes.end() && last->second == value) || g_askedSize + sizeof(h) > kAskedBytes)
        {
            return;
        }
        g_notes[name] = value;
        g_askedSize += sizeof(h);
    }
    write([h] { writeAsked(&h, sizeof(h)); });
}

bool noted(uint32_t name, int &value)
{
    std::unique_lock lock(g_mutex);
    if (!g_on)
    {
        return false;
    }
    g_read.wait(lock, [] { return g_loaded; });
    const auto found = g_notes.find(name);
    if (found == g_notes.end())
    {
        return false;
    }
    value = found->second;
    return true;
}

// fonts.cache: the magic, the sum of what follows, then of each page its name,
// characters and picture, each after its length.
constexpr uint32_t kFontsMagic = 0x31464752u; // "RGF1"
constexpr size_t kFontsBytes = size_t(16u) << 20u;

uint32_t sumOfBytes(const uint8_t *bytes, size_t count)
{
    uint64_t sum = 0xCBF29CE484222325ull;
    for (size_t i = 0; i < count; ++i)
    {
        sum = (sum ^ bytes[i]) * 0x100000001B3ull;
    }
    return uint32_t(sum ^ sum >> 32u);
}

std::vector<FontPage> fontPages()
{
    std::vector<FontPage> pages;
    if (!g_on)
    {
        return pages;
    }
    const std::vector<uint8_t> bytes = readAll(g_path.parent_path() / "fonts.cache", kFontsBytes);
    uint32_t head[2] = {};
    if (bytes.size() < sizeof(head))
    {
        return pages;
    }
    std::memcpy(head, bytes.data(), sizeof(head));
    if (head[0] != kFontsMagic || head[1] != sumOfBytes(bytes.data() + sizeof(head), bytes.size() - sizeof(head)))
    {
        return pages;
    }
    size_t at = sizeof(head);
    const auto part = [&](std::vector<uint8_t> &out) {
        uint32_t length = 0u;
        if (bytes.size() - at < sizeof(length))
        {
            return false;
        }
        std::memcpy(&length, &bytes[at], sizeof(length));
        at += sizeof(length);
        if (bytes.size() - at < length)
        {
            return false;
        }
        out.assign(bytes.begin() + std::ptrdiff_t(at), bytes.begin() + std::ptrdiff_t(at + length));
        at += length;
        return true;
    };
    while (at < bytes.size())
    {
        FontPage page;
        std::vector<uint8_t> name;
        if (!part(name) || !part(page.characters) || !part(page.picture))
        {
            break;
        }
        page.name.assign(name.begin(), name.end());
        pages.push_back(std::move(page));
    }
    return pages;
}

static void writeFontPages(const std::vector<FontPage> &pages)
{
    std::vector<uint8_t> bytes(8u);
    const auto part = [&](const void *data, size_t count) {
        const uint32_t length = uint32_t(count);
        const auto *l = reinterpret_cast<const uint8_t *>(&length), *d = static_cast<const uint8_t *>(data);
        bytes.insert(bytes.end(), l, l + sizeof(length));
        bytes.insert(bytes.end(), d, d + count);
    };
    for (const FontPage &page : pages)
    {
        part(page.name.data(), page.name.size());
        part(page.characters.data(), page.characters.size());
        part(page.picture.data(), page.picture.size());
    }
    const uint32_t head[2] = {kFontsMagic, sumOfBytes(bytes.data() + 8u, bytes.size() - 8u)};
    std::memcpy(bytes.data(), head, sizeof(head));
    std::lock_guard lock(g_fileMutex);
    const std::filesystem::path path = g_path.parent_path() / "fonts.cache";
    std::error_code error;
    std::filesystem::remove(path, error);
    if (std::FILE *file = open(path, true))
    {
        std::fwrite(bytes.data(), 1u, bytes.size(), file);
        std::fclose(file);
    }
}

void keepFontPages(const std::vector<FontPage> &pages)
{
    if (g_on)
    {
        write([pages] { writeFontPages(pages); });
    }
}

bool remembered(uint32_t scale, std::vector<std::shared_ptr<const Asked>> &out)
{
    out.clear();
    std::lock_guard lock(g_mutex);
    if (!g_loaded) // the drawings too, or those kept would be drawn again
    {
        return false;
    }
    for (const auto &asked : g_askedList)
    {
        if (asked->scale == scale)
        {
            out.push_back(asked);
        }
    }
    return true;
}

void each(Maker maker, uint32_t scale, const std::function<void(uint64_t key, Picture &&)> &take)
{
    if (!g_on)
    {
        return;
    }
    std::vector<std::pair<uint64_t, std::shared_ptr<const Entry>>> entries;
    {
        std::unique_lock lock(g_mutex);
        g_read.wait(lock, [] { return g_loaded; });
        for (const auto &[key, entry] : g_entries[size_t(maker)])
        {
            if (entry->header.scale == scale)
            {
                entries.emplace_back(key, entry);
            }
        }
    }
    for (const auto &[key, entry] : entries)
    {
        if (Picture picture; unpack(*entry, picture))
        {
            take(key, std::move(picture));
        }
    }
}

} // namespace rg::pictureCache
