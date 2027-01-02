#include "texture_pack.h"

#include "scene_pages.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "dds.h"
#include "gfx/backends/sdlgpu/sdlgpu_backend.h"
#include "mini_json.h"
#include "zip_reader.h"

// raylib's stb_image and stb_image_write, which the runtime links in.
extern "C" int stbi_write_png(const char *filename, int w, int h, int comp, const void *data, int stride_in_bytes);
extern "C" unsigned char *stbi_load_from_memory(const unsigned char *buffer, int len, int *x, int *y,
                                                int *channels_in_file, int desired_channels);
extern "C" void stbi_image_free(void *retval_from_stbi_load);
// raylib's qoi.h, linked in too (its pixels are malloc's).
struct QoiHeader
{
    unsigned int width, height;
    unsigned char channels, colorspace;
};
extern "C" void *qoi_decode(const void *data, int size, QoiHeader *header, int channels);

namespace rg::texturePack
{
namespace
{

dq8::gfx::SdlGpuBackend *g_backend = nullptr;

// A region as the collected files name it.
uint64_t regionKey(uint64_t texels, uint64_t clut, uint32_t width, uint32_t height)
{
    uint64_t key = 1469598103934665603ull;
    for (const uint64_t value : {texels, clut, uint64_t(width) << 32u | height})
    {
        key ^= value;
        key *= 1099511628211ull;
    }
    return key;
}

std::string collectedName(const dq8::gfx::RegionRequest &request)
{
    char name[64];
    std::snprintf(name, sizeof name, "%016llX_%016llX_%ux%u.png", static_cast<unsigned long long>(request.texels),
                  static_cast<unsigned long long>(request.clut), request.width, request.height);
    return name;
}

std::string lowerCase(std::string text)
{
    for (char &c : text)
    {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

// The packs (docs/TEXTURE_PACKS.md): each region's larger version, by the
// collected file's name, TEXELS_CLUT_WxH.png (.qoi, .dds). CLUT may be "any",
// which answers for every palette the content shows with (a palette's own
// file wins). A pack is a folder or a zip. Read on a thread of its own, so a
// picture seen for the first time costs the GS thread nothing; it draws the
// region as it is until the picture is ready, and the native renderer
// nothing (src/native_regions.cpp; the item menu reloads one icon
// slot icon after icon, and reading each from disk there held its frames up).
constexpr int kFormat = 1;
constexpr uint32_t kLargestPicture = 8192u;

struct Entry
{
    // A file's path, or the entry's name inside `zip`.
    std::string path;
    std::shared_ptr<zip::Archive> zip;
    // The file's alpha is the GS's already (0x80 opaque), not a PNG's 0 to 255.
    bool rawAlpha = false;
    // Drawn from its own texels, not filtered across them (pack.json's "filter").
    bool nearest = false;
    // Its pack's place in the order read (rebuild()).
    uint32_t pack = 0u;
};

// A sheet's picture and the size of the game's own.
struct Sheet
{
    Entry entry;
    uint32_t width = 0u, height = 0u;
};

struct Pack
{
    std::string id;   // the folder's or zip's name
    std::string key;  // id as a settings key: letters, digits, _ and -
    std::string name; // pack.json's, or the id
    bool enabled = true;
    bool ours = false; // textures/hd-art.zip
    std::unordered_map<uint64_t, Entry> exact;    // by regionKey
    std::unordered_map<uint64_t, Entry> wildcard; // by regionKey, clut 0
    std::unordered_map<uint64_t, Sheet> sheets;   // by palette
    // pack.json's "game_files": the palette of the sheet that stands for a
    // file of the game's, by its name (no folder, in small letters).
    std::map<std::string, uint64_t> gameFiles;
    std::unordered_set<uint64_t> ignore;          // regionKeys left as the game draws them
    std::unordered_set<uint64_t> ignoreWildcard;
    std::unordered_set<uint64_t> ignoreSheets; // by palette
    size_t regions = 0u;
    size_t wholes = 0u; // of the regions, a PCSX2 pack's whole textures
};

// What the enabled packs make together: a later pack over an earlier one, its
// ignored regions taking the earlier ones' away.
struct Merged
{
    std::unordered_map<uint64_t, Entry> exact, wildcard;
    std::unordered_map<uint64_t, Sheet> sheets;
    std::map<std::string, uint64_t> gameFiles;
    std::unordered_set<uint64_t> ignored;
    // The last pack to ignore each region, and each region with any palette:
    // a sheet of a pack read later goes over it.
    std::unordered_map<uint64_t, uint32_t> ignoredBy, ignoredWildcardBy;
};

struct Image
{
    uint32_t width = 0u, height = 0u;
    // RGBA8, or a DDS's blocks as they are (`blocks` is their kRegionBc*).
    std::vector<uint8_t> rgba;
    int blocks = 0;
    bool nearest = false;
};
struct Pending
{
    uint64_t key;
    uint64_t generation;
    Entry entry;
    // The block formats the GPU samples itself, for a whole texture.
    int blockFormats = 0;
    // For a sheet, the size of the game's own.
    uint32_t sheetWidth = 0u, sheetHeight = 0u;
    bool lasting = false; // for g_sheetsLasting
};

// RG_TEXTURE_PACK_DECODE=1: every picture goes to the GPU decoded, as RGBA8
// (to compare with its blocks).
bool g_decodeAll = false;

std::vector<Pack> g_packs; // after scan(), read-only except `enabled`, under g_mutex
bool g_scanned = false;
std::mutex g_mutex;
std::condition_variable g_wake;
std::shared_ptr<const Merged> g_merged = std::make_shared<Merged>();
std::atomic<bool> g_anyPicture{false}, g_anyWhole{false};
std::atomic<uint64_t> g_generation{0u}; // rebuild()'s count
std::deque<Pending> g_queue;
// Those no draw has asked for yet (rebuild), read when nothing else waits, up
// to kAheadAtMost decoded: a pack of large pictures would fill the memory.
std::unordered_map<uint64_t, Pending> g_ahead;
constexpr uint64_t kAheadAtMost = 64u << 20;
uint64_t g_aheadBytes = 0u;
std::unordered_set<uint64_t> g_asked;
std::unordered_map<uint64_t, Image> g_ready;
// The sheets last cut from or read, the latest first: the GS path asks for
// each part shown on its own, a new one every frame of a slide.
constexpr size_t kSheetsKept = 4u;
std::deque<std::pair<uint64_t, Image>> g_sheetsKept;
// The ones sheetReady was asked about, all kept: what is drawn on its answer
// must find the picture there after, whatever else was read since.
std::unordered_map<uint64_t, Image> g_sheetsLasting;

// "TEXELS_CLUT_WxH", CLUT being 16 hex digits or "any"; no extension.
bool parseRegionName(const std::string &name, uint64_t &key, bool &wildcard)
{
    unsigned long long texels = 0u, clut = 0u;
    unsigned width = 0u, height = 0u;
    char tail = 0;
    wildcard = name.size() > 20u && name.compare(17u, 3u, "any") == 0;
    if (wildcard)
    {
        if (std::sscanf(name.c_str(), "%16llx_any_%ux%u%c", &texels, &width, &height, &tail) != 3)
        {
            return false;
        }
    }
    else if (std::sscanf(name.c_str(), "%16llx_%16llx_%ux%u%c", &texels, &clut, &width, &height, &tail) != 4)
    {
        return false;
    }
    key = regionKey(texels, clut, width, height);
    return true;
}

// A sheet, "any_CLUT_WxH": a whole picture the game alone draws with that
// palette, whatever part of it a sprite shows (a help card sliding in).
bool parseSheetName(const std::string &name, uint64_t &clut, uint32_t &width, uint32_t &height)
{
    unsigned long long palette = 0u;
    unsigned w = 0u, h = 0u;
    char tail = 0;
    if (std::sscanf(name.c_str(), "any_%16llx_%ux%u%c", &palette, &w, &h, &tail) != 3 || w == 0u || h == 0u ||
        w > 1024u || h > 1024u)
    {
        return false;
    }
    clut = palette;
    width = w;
    height = h;
    return true;
}

// A whole texture as PCSX2 names it, "TEX0HASH-CLUTHASH-BITS" (BITS: the
// format in its low 6 bits, then log2 of the width and of the height in 4 bits
// each), no extension. The picture of the palette's own hash wins; else any one
// of the texels' (a wildcard).
bool parseWholeName(const std::string &name, uint64_t &key, uint64_t &anyKey)
{
    unsigned long long texels = 0u, clut = 0u;
    unsigned bits = 0u;
    char tail = 0;
    // PCSX2 writes the hashes without leading zeros.
    if (std::count(name.begin(), name.end(), '-') != 2 ||
        name.find_first_not_of("0123456789abcdefABCDEF-") != std::string::npos ||
        std::sscanf(name.c_str(), "%16llx-%16llx-%8x%c", &texels, &clut, &bits, &tail) != 3)
    {
        return false;
    }
    const uint32_t width = 1u << ((bits >> 6u) & 15u), height = 1u << ((bits >> 10u) & 15u);
    key = regionKey(texels, clut, width, height);
    anyKey = regionKey(texels, 0u, width, height);
    return true;
}

bool hasExtension(const std::string &name, const char *extension)
{
    const std::string lower = lowerCase(name);
    const size_t length = std::char_traits<char>::length(extension);
    return lower.size() > length && lower.compare(lower.size() - length, length, extension) == 0;
}

bool isPicture(const std::string &name)
{
    return hasExtension(name, ".png") || hasExtension(name, ".dds") || hasExtension(name, ".qoi");
}

// A whole file, in one read.
bool readFile(const std::string &path, std::vector<uint8_t> &bytes)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file)
    {
        return false;
    }
    const auto size = static_cast<std::streamoff>(file.tellg());
    if (size < 0)
    {
        return false;
    }
    bytes.resize(static_cast<size_t>(size));
    file.seekg(0);
    file.read(reinterpret_cast<char *>(bytes.data()), size);
    return file.gcount() == size;
}

// Where a pack's files are read from: a folder, or a zip (its files at the
// root, or all under one folder, as a zipped folder is).
struct Source
{
    std::filesystem::path directory;
    std::shared_ptr<zip::Archive> archive;
    std::string prefix;

    bool read(const std::string &relative, std::vector<uint8_t> &bytes) const
    {
        if (archive)
        {
            return archive->read(prefix + relative, bytes);
        }
        std::ifstream file(directory / relative, std::ios::binary);
        if (!file)
        {
            return false;
        }
        bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        return true;
    }

    Entry entry(const std::string &relative, bool rawAlpha) const
    {
        Entry entry;
        entry.path = archive ? prefix + relative : (directory / relative).string();
        entry.zip = archive;
        entry.rawAlpha = rawAlpha;
        return entry;
    }

    bool has(const std::string &relative) const
    {
        return archive ? archive->has(prefix + relative) : std::filesystem::is_regular_file(directory / relative);
    }

    // The pack's own files, flat, by name.
    std::vector<std::string> pictures() const
    {
        std::vector<std::string> names;
        if (archive)
        {
            for (const auto &item : archive->entries())
            {
                if (item.first.size() > prefix.size() && item.first.compare(0, prefix.size(), prefix) == 0)
                {
                    const std::string rest = item.first.substr(prefix.size());
                    if (rest.find('/') == std::string::npos && isPicture(rest))
                    {
                        names.push_back(rest);
                    }
                }
            }
        }
        else
        {
            std::error_code error;
            for (const auto &file : std::filesystem::directory_iterator(directory, error))
            {
                if (file.is_regular_file() && isPicture(file.path().filename().string()))
                {
                    names.push_back(file.path().filename().string());
                }
            }
        }
        // The .qoi ones first: another file of the same region goes over
        // them (a PNG just redrawn, beside the one made from the last).
        std::stable_partition(names.begin(), names.end(),
                              [](const std::string &name) { return hasExtension(name, ".qoi"); });
        return names;
    }
};

std::string settingsKey(const std::string &id)
{
    std::string key;
    for (const char c : id)
    {
        key.push_back(std::isalnum(static_cast<unsigned char>(c)) || c == '-' ? c : '_');
    }
    return key;
}

// One pack: its files, then its aliases (a region's name for any file inside
// the pack), then what it ignores (a region left as the game draws it,
// whatever the packs before gave). Returns false for a pack left out.
bool loadPack(const Source &source, const std::string &id, Pack &pack)
{
    pack.id = id;
    pack.name = id;
    bool rawAlpha = false;
    bool nearest = false;
    rg::json::Value index;
    if (std::vector<uint8_t> text; source.read("pack.json", text))
    {
        const std::string json(text.begin(), text.end());
        if (!rg::json::Reader(json).parse(index) || index.type != rg::json::Value::Type::Object)
        {
            std::fprintf(stderr, "[rg] texture pack %s: pack.json is not valid, the pack is left out\n",
                         id.c_str());
            return false;
        }
        if (const auto *format = index.find("format"); format && format->number > kFormat)
        {
            std::fprintf(stderr, "[rg] texture pack %s: format %g is newer than this game's %d, left out\n",
                         id.c_str(), format->number, kFormat);
            return false;
        }
        if (const auto *enabled = index.find("enabled");
            enabled && enabled->type == rg::json::Value::Type::Bool && !enabled->boolean)
        {
            pack.enabled = false;
        }
        if (const auto *title = index.find("name");
            title && title->type == rg::json::Value::Type::String && !title->string.empty())
        {
            pack.name = title->string;
        }
        if (const auto *alpha = index.find("alpha"); alpha && alpha->string == "ps2")
        {
            rawAlpha = true;
        }
        if (const auto *filter = index.find("filter");
            filter && filter->type == rg::json::Value::Type::String)
        {
            if (filter->string == "nearest")
            {
                nearest = true;
            }
            else if (filter->string != "linear")
            {
                std::fprintf(stderr, "[rg] texture pack %s: filter \"%s\" is neither \"linear\" nor \"nearest\"\n",
                             id.c_str(), filter->string.c_str());
            }
        }
    }
    auto add = [&](const std::string &region, const std::string &relative) {
        uint64_t key = 0u;
        bool wildcard = false;
        Sheet sheet;
        if (uint64_t clut = 0u; parseSheetName(region, clut, sheet.width, sheet.height))
        {
            sheet.entry = source.entry(relative, rawAlpha);
            sheet.entry.nearest = nearest;
            pack.sheets[clut] = std::move(sheet);
            ++pack.regions;
            return;
        }
        if (!parseRegionName(region, key, wildcard))
        {
            std::fprintf(stderr, "[rg] texture pack %s: %s is no region's name\n", id.c_str(), region.c_str());
            return;
        }
        Entry made = source.entry(relative, rawAlpha);
        made.nearest = nearest;
        (wildcard ? pack.wildcard : pack.exact)[key] = std::move(made);
        ++pack.regions;
    };
    for (const std::string &file : source.pictures())
    {
        const std::string stem = file.substr(0, file.rfind('.'));
        uint64_t key = 0u;
        bool wildcard = false;
        uint32_t width = 0u, height = 0u;
        if (parseRegionName(stem, key, wildcard) || parseSheetName(stem, key, width, height))
        {
            add(stem, file);
        }
        else if (uint64_t anyKey = 0u; parseWholeName(stem, key, anyKey))
        {
            // A PCSX2 pack keeps the console's alpha (0x80 opaque).
            Entry made = source.entry(file, true);
            made.nearest = nearest;
            pack.wildcard[anyKey] = made;
            pack.exact[key] = std::move(made);
            ++pack.regions;
            ++pack.wholes;
        }
    }
    if (const auto *aliases = index.find("aliases"); aliases && aliases->type == rg::json::Value::Type::Object)
    {
        for (size_t i = 0; i < aliases->names.size(); ++i)
        {
            const std::string &aliasName = aliases->names[i];
            const rg::json::Value &aliasValue = aliases->values[i];
            // A file inside the pack only: no "..", no drive or root.
            const std::filesystem::path relative(aliasValue.string);
            if (aliasValue.type != rg::json::Value::Type::String || relative.is_absolute() ||
                relative.has_root_name() || aliasValue.string.find("..") != std::string::npos ||
                !isPicture(aliasValue.string) || !source.has(aliasValue.string))
            {
                std::fprintf(stderr, "[rg] texture pack %s: alias %s left out\n", id.c_str(), aliasName.c_str());
                continue;
            }
            add(aliasName, aliasValue.string);
        }
    }
    if (const auto *files = index.find("game_files"); files && files->type == rg::json::Value::Type::Object)
    {
        for (size_t i = 0; i < files->names.size(); ++i)
        {
            uint64_t clut = 0u;
            uint32_t width = 0u, height = 0u;
            const rg::json::Value &sheet = files->values[i];
            if (sheet.type == rg::json::Value::Type::String && parseSheetName(sheet.string, clut, width, height))
            {
                pack.gameFiles[lowerCase(files->names[i])] = clut;
            }
            else
            {
                std::fprintf(stderr, "[rg] texture pack %s: game file %s left out\n", id.c_str(),
                             files->names[i].c_str());
            }
        }
    }
    if (const auto *ignore = index.find("ignore"); ignore && ignore->type == rg::json::Value::Type::Array)
    {
        for (const auto &item : ignore->items)
        {
            uint64_t key = 0u;
            bool wildcard = false;
            if (item.type == rg::json::Value::Type::String && parseRegionName(item.string, key, wildcard))
            {
                (wildcard ? pack.ignoreWildcard : pack.ignore).insert(key);
            }
            else if (uint32_t width = 0u, height = 0u; item.type == rg::json::Value::Type::String &&
                                                       parseSheetName(item.string, key, width, height))
            {
                pack.ignoreSheets.insert(key);
            }
        }
    }
    return true;
}

void loadFolder(const std::filesystem::path &directory)
{
    Pack pack;
    Source source;
    source.directory = directory;
    if (loadPack(source, directory.filename().string(), pack))
    {
        g_packs.push_back(std::move(pack));
    }
}

void loadZip(const std::filesystem::path &file)
{
    auto archive = std::make_shared<zip::Archive>();
    if (const char *error = archive->open(file.string()))
    {
        std::fprintf(stderr, "[rg] texture pack %s: %s, left out\n", file.filename().string().c_str(), error);
        return;
    }
    Source source;
    source.archive = archive;
    // Every file under one folder (a zipped folder) is that folder's pack.
    std::string first;
    bool nested = !archive->entries().empty();
    for (const auto &item : archive->entries())
    {
        const size_t slash = item.first.find('/');
        const std::string top = slash == std::string::npos ? std::string() : item.first.substr(0, slash + 1u);
        if (top.empty() || (!first.empty() && top != first))
        {
            nested = false;
            break;
        }
        first = top;
    }
    if (nested)
    {
        source.prefix = first;
    }
    Pack pack;
    if (loadPack(source, file.stem().string(), pack))
    {
        g_packs.push_back(std::move(pack));
    }
}

// The packs, once: RG_TEXTURE_PACK=DIR (or a .zip) is that one pack; else
// textures/hd-art.zip (the HD pictures that come with the game,
// tools/hd_art.py) first, then textures/hd (what make-pack.bat writes), then
// the folders and zips of textures/packs by name, a later one over an earlier.
void scan()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_scanned)
    {
        return;
    }
    g_scanned = true;
    std::error_code error;
    auto load = [](const std::filesystem::path &path) {
        if (std::filesystem::is_directory(path))
        {
            loadFolder(path);
        }
        else if (lowerCase(path.extension().string()) == ".zip")
        {
            loadZip(path);
        }
    };
    if (const char *one = std::getenv("RG_TEXTURE_PACK"); one && *one)
    {
        load(one);
    }
    else
    {
        if (std::filesystem::is_regular_file("textures/hd-art.zip", error))
        {
            loadZip("textures/hd-art.zip");
            for (Pack &pack : g_packs)
            {
                pack.ours = true;
            }
        }
        if (std::filesystem::is_directory("textures/hd", error))
        {
            loadFolder("textures/hd");
        }
        std::vector<std::filesystem::path> items;
        for (const auto &item : std::filesystem::directory_iterator("textures/packs", error))
        {
            items.push_back(item.path());
        }
        std::sort(items.begin(), items.end());
        for (const auto &item : items)
        {
            load(item);
        }
    }
    // A key of its own for each, for the settings file.
    std::unordered_set<std::string> used;
    for (Pack &pack : g_packs)
    {
        const std::string base = settingsKey(pack.id);
        pack.key = base;
        for (int n = 2; !used.insert(pack.key).second; ++n)
        {
            pack.key = base + "_" + std::to_string(n);
        }
    }
}

// With g_mutex held. Changes what the lookups answer, so what was read is
// let go (the backend's kept answers are, through refresh()).
void rebuild()
{
    auto merged = std::make_shared<Merged>();
    bool whole = false;
    uint32_t order = 0u;
    for (const Pack &pack : g_packs)
    {
        ++order;
        if (!pack.enabled)
        {
            continue;
        }
        whole = whole || pack.wholes != 0u;
        for (const auto &item : pack.exact)
        {
            Entry &entry = merged->exact[item.first] = item.second;
            entry.pack = order;
            merged->ignored.erase(item.first);
        }
        for (const auto &item : pack.wildcard)
        {
            Entry &entry = merged->wildcard[item.first] = item.second;
            entry.pack = order;
        }
        for (const auto &item : pack.sheets)
        {
            Sheet &sheet = merged->sheets[item.first] = item.second;
            sheet.entry.pack = order;
        }
        for (const auto &item : pack.gameFiles)
        {
            merged->gameFiles[item.first] = item.second;
        }
        for (const uint64_t key : pack.ignore)
        {
            merged->exact.erase(key);
            merged->ignored.insert(key);
            merged->ignoredBy[key] = order;
        }
        for (const uint64_t key : pack.ignoreWildcard)
        {
            merged->wildcard.erase(key);
            merged->ignoredWildcardBy[key] = order;
        }
        for (const uint64_t clut : pack.ignoreSheets)
        {
            merged->sheets.erase(clut);
        }
    }
    g_anyPicture.store(!merged->exact.empty() || !merged->wildcard.empty() || !merged->sheets.empty(),
                       std::memory_order_relaxed);
    g_anyWhole.store(whole, std::memory_order_relaxed);
    g_merged = std::move(merged);
    ++g_generation;
    g_queue.clear();
    g_ahead.clear();
    g_aheadBytes = 0u;
    g_asked.clear();
    g_ready.clear();
    g_sheetsKept.clear();
    g_sheetsLasting.clear();
    // The regions' pictures of the packs with few are read now, not when a
    // menu first shows them. (A PCSX2 pack's textures are the scenery's.)
    constexpr size_t kFew = 256u;
    order = 0u;
    std::unordered_set<uint32_t> few;
    for (const Pack &pack : g_packs)
    {
        ++order;
        if (pack.enabled && pack.wholes == 0u && pack.exact.size() <= kFew)
        {
            few.insert(order);
        }
    }
    for (const auto &[key, entry] : g_merged->exact)
    {
        if (few.count(entry.pack) && g_asked.insert(key).second)
        {
            g_ahead.emplace(key, Pending{key, g_generation, entry});
        }
    }
    g_wake.notify_all();
}

// The sheet whose image holds a region, or null. Past the image's edge by a
// texel is still its region, as a sprite's coordinates run.
const Sheet *sheetAround(const Merged &merged, uint64_t clut, uint32_t x, uint32_t y, uint32_t width, uint32_t height)
{
    const auto found = merged.sheets.find(clut);
    if (found == merged.sheets.end())
    {
        return nullptr;
    }
    const Sheet &sheet = found->second;
    return x < sheet.width && y < sheet.height && x + width <= sheet.width + 1u && y + height <= sheet.height + 1u
               ? &sheet
               : nullptr;
}

// What the packs say of a region of a sheet's image by its own name: the last
// pack to name it, from the sheet's on, decides. A file, or none of them
// (`named` false: the sheet's), or left as the game draws it.
const Entry *overSheet(const Merged &merged, const Sheet &sheet, uint64_t key, uint64_t any, bool &named)
{
    const auto by = [](const std::unordered_map<uint64_t, uint32_t> &ignored, uint64_t name) {
        const auto it = ignored.find(name);
        return it != ignored.end() ? it->second : 0u;
    };
    const auto file = [](const std::unordered_map<uint64_t, Entry> &files, uint64_t name) {
        const auto it = files.find(name);
        return it != files.end() ? &it->second : nullptr;
    };
    const uint32_t ignored = std::max(by(merged.ignoredBy, key), by(merged.ignoredWildcardBy, any));
    const Entry *exact = file(merged.exact, key), *wildcard = file(merged.wildcard, any);
    const Entry *last = exact && (!wildcard || exact->pack >= wildcard->pack) ? exact : wildcard;
    const uint32_t from = sheet.entry.pack;
    named = ignored >= from || (last && last->pack >= from);
    return last && last->pack >= from && last->pack > ignored ? last : nullptr;
}

const Entry *findEntry(const Merged &merged, const dq8::gfx::RegionRequest &request, uint64_t key)
{
    const uint64_t anyKey = regionKey(request.texels, 0u, request.width, request.height);
    if (const Sheet *sheet = request.whole ? nullptr
                                           : sheetAround(merged, request.clut, request.x, request.y, request.width,
                                                         request.height))
    {
        bool named = false;
        return overSheet(merged, *sheet, key, anyKey, named);
    }
    if (merged.ignored.count(key))
    {
        return nullptr;
    }
    if (const auto exact = merged.exact.find(key); exact != merged.exact.end())
    {
        return &exact->second;
    }
    const auto any = merged.wildcard.find(anyKey);
    return any != merged.wildcard.end() ? &any->second : nullptr;
}

// The sheet a region is drawn from, or null: over the files and the ignored
// regions of the packs read before its own, under those of its own pack and
// of the later ones.
const Sheet *findSheet(const Merged &merged, uint64_t texels, uint64_t clut, uint32_t x, uint32_t y, uint32_t width,
                       uint32_t height)
{
    const Sheet *sheet = sheetAround(merged, clut, x, y, width, height);
    bool named = false;
    if (sheet)
    {
        overSheet(merged, *sheet, regionKey(texels, clut, width, height), regionKey(texels, 0u, width, height), named);
    }
    return named ? nullptr : sheet;
}

const Sheet *findSheet(const Merged &merged, const dq8::gfx::RegionRequest &request)
{
    return request.whole ? nullptr
                         : findSheet(merged, request.texels, request.clut, request.x, request.y, request.width,
                                     request.height);
}

uint64_t sheetKey(uint64_t clut, uint32_t width, uint32_t height)
{
    return regionKey(0u, clut, width, height);
}

// A BC file's blocks as they are, when the GPU samples that format, the
// alpha is the GS's already and the size is whole blocks.
bool keepBlocks(const std::vector<uint8_t> &bytes, int blockFormats, Image &image)
{
    dds::Header header;
    if (dds::parse(bytes.data(), bytes.size(), header))
    {
        return false;
    }
    int flag = 0;
    switch (header.kind)
    {
    case dds::Kind::Bc1: flag = dq8::gfx::kRegionBc1; break;
    case dds::Kind::Bc2: flag = dq8::gfx::kRegionBc2; break;
    case dds::Kind::Bc3: flag = dq8::gfx::kRegionBc3; break;
    case dds::Kind::Bc7: flag = dq8::gfx::kRegionBc7; break;
    default: return false;
    }
    if (!(blockFormats & flag) || header.width % 4u || header.height % 4u || header.width > kLargestPicture ||
        header.height > kLargestPicture || dds::blocks(bytes.data(), bytes.size(), header, image.rgba))
    {
        return false;
    }
    image.width = header.width;
    image.height = header.height;
    image.blocks = flag;
    return true;
}

bool decodePicture(const Entry &entry, Image &image, int blockFormats)
{
    std::vector<uint8_t> bytes;
    if (entry.zip)
    {
        if (!entry.zip->read(entry.path, bytes))
        {
            return false;
        }
    }
    else
    {
        if (!readFile(entry.path, bytes))
        {
            return false;
        }
    }
    if (hasExtension(entry.path, ".dds"))
    {
        if (entry.rawAlpha && blockFormats && !g_decodeAll && keepBlocks(bytes, blockFormats, image))
        {
            return true;
        }
        if (const char *error = dds::decode(bytes.data(), bytes.size(), image.width, image.height, image.rgba))
        {
            std::fprintf(stderr, "[rg] texture pack: %s: %s\n", entry.path.c_str(), error);
            return false;
        }
    }
    else if (hasExtension(entry.path, ".qoi"))
    {
        // Without loss, as PNG, and read in a third of the time.
        const auto big = [&](size_t at) {
            return uint32_t(bytes[at]) << 24 | uint32_t(bytes[at + 1u]) << 16 | uint32_t(bytes[at + 2u]) << 8 |
                   bytes[at + 3u];
        };
        if (bytes.size() < 14u || bytes.size() > size_t(256u) << 20u || big(4u) > kLargestPicture ||
            big(8u) > kLargestPicture)
        {
            return false;
        }
        QoiHeader header{};
        void *pixels = qoi_decode(bytes.data(), static_cast<int>(bytes.size()), &header, 4);
        if (!pixels)
        {
            return false;
        }
        image.width = header.width;
        image.height = header.height;
        const auto *first = static_cast<const uint8_t *>(pixels);
        image.rgba.assign(first, first + size_t(header.width) * header.height * 4u);
        std::free(pixels);
    }
    else
    {
        int w = 0, h = 0, channels = 0;
        unsigned char *pixels =
            stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &channels, 4);
        if (!pixels)
        {
            return false;
        }
        image.width = static_cast<uint32_t>(w);
        image.height = static_cast<uint32_t>(h);
        image.rgba.assign(pixels, pixels + size_t(w) * h * 4u);
        stbi_image_free(pixels);
    }
    if (image.width > kLargestPicture || image.height > kLargestPicture)
    {
        return false;
    }
    // A picture's alpha is 0 to 255, the GS's opaque is 0x80 (the collected
    // files were written doubled, so a pack made from them comes back right);
    // a pack that says "alpha": "ps2" has the GS's already.
    if (!entry.rawAlpha)
    {
        for (size_t index = 3u; index < image.rgba.size(); index += 4u)
        {
            image.rgba[index] = static_cast<uint8_t>((image.rgba[index] + 1u) / 2u);
        }
    }
    return true;
}

void reader()
{
    for (;;)
    {
        Pending job;
        bool ahead = false;
        {
            std::unique_lock<std::mutex> lock(g_mutex);
            g_wake.wait(lock, [] { return !g_queue.empty() || !g_ahead.empty(); });
            ahead = g_queue.empty();
            if (ahead)
            {
                job = std::move(g_ahead.begin()->second);
                g_ahead.erase(g_ahead.begin());
            }
            else
            {
                job = std::move(g_queue.front());
                g_queue.pop_front();
            }
        }
        Image image;
        if (!decodePicture(job.entry, image, job.blockFormats))
        {
            std::fprintf(stderr, "[rg] larger 2D art: cannot read %s\n", job.entry.path.c_str());
            image = Image{};
        }
        image.nearest = job.entry.nearest;
        if (job.sheetWidth != 0u && !image.rgba.empty())
        {
            const uint32_t factor = image.width / job.sheetWidth;
            if (factor < 2u || factor > 8u || image.width != job.sheetWidth * factor ||
                image.height != job.sheetHeight * factor)
            {
                std::fprintf(stderr, "[rg] larger 2D art: %s is %ux%u, not a whole 2 to 8 times %ux%u\n",
                             job.entry.path.c_str(), image.width, image.height, job.sheetWidth, job.sheetHeight);
                image = Image{};
            }
        }
        std::lock_guard<std::mutex> lock(g_mutex);
        // Not for a pack that has been switched since.
        if (job.generation != g_generation)
        {
            continue;
        }
        if (ahead && (g_aheadBytes += image.rgba.size()) > kAheadAtMost)
        {
            for (const auto &[key, left] : g_ahead)
            {
                g_asked.erase(key); // read when a draw asks for it
            }
            g_ahead.clear();
        }
        if (job.sheetWidth == 0u)
        {
            g_ready[job.key] = std::move(image);
            continue;
        }
        g_asked.erase(job.key);
        if (job.lasting)
        {
            g_sheetsLasting[job.key] = std::move(image);
            continue;
        }
        g_sheetsKept.emplace_front(job.key, std::move(image));
        if (g_sheetsKept.size() > kSheetsKept)
        {
            g_sheetsKept.pop_back();
        }
    }
}

// Collecting: each new region is written once, on a thread of its own.
std::string g_dumpDirectory;
struct Dump
{
    std::string name;
    uint32_t width, height;
    std::vector<uint8_t> rgba;
};
std::mutex g_dumpMutex;
std::condition_variable g_dumpWake;
std::deque<Dump> g_dumpQueue;
std::unordered_set<std::string> g_dumped;

void writer()
{
    for (;;)
    {
        Dump dump;
        {
            std::unique_lock<std::mutex> lock(g_dumpMutex);
            g_dumpWake.wait(lock, [] { return !g_dumpQueue.empty(); });
            dump = std::move(g_dumpQueue.front());
            g_dumpQueue.pop_front();
        }
        // Alpha doubled, so the GS's 0x80 is opaque.
        for (size_t index = 3u; index < dump.rgba.size(); index += 4u)
        {
            dump.rgba[index] = static_cast<uint8_t>(std::min(255u, dump.rgba[index] * 2u));
        }
        const std::string path = g_dumpDirectory + "/" + dump.name;
        stbi_write_png(path.c_str(), static_cast<int>(dump.width), static_cast<int>(dump.height), 4,
                       dump.rgba.data(), static_cast<int>(dump.width * 4u));
    }
}

void collect(const dq8::gfx::RegionRequest &request)
{
    std::string name = collectedName(request);
    std::lock_guard<std::mutex> lock(g_dumpMutex);
    if (!g_dumped.insert(name).second)
    {
        return;
    }
    Dump dump{std::move(name), request.width, request.height, {}};
    // The whole region: another draw of it may show the texels this one does not.
    const uint8_t *whole = request.full ? request.full : request.rgba;
    dump.rgba.assign(whole, whole + size_t(request.width) * request.height * 4u);
    g_dumpQueue.push_back(std::move(dump));
    g_dumpWake.notify_one();
}

// The makers asked before the packs, in order (addFirstSource): added before
// the game runs, read on the renderer's thread.
struct FirstSource
{
    dq8::gfx::RegionLookup lookup;
    dq8::gfx::RegionPalettes palettes;
    // A pack's picture of the region goes before this maker's.
    bool yields = false;
};
std::vector<FirstSource> g_firstSources;
std::atomic<uint64_t> g_refreshes{1u}; // refresh()'s count

// Whether the backend should hash the regions drawn with a palette at all.
bool wanted(uint64_t clut)
{
    if (!g_dumpDirectory.empty() || g_anyPicture.load(std::memory_order_relaxed))
    {
        return true;
    }
    for (const FirstSource &source : g_firstSources)
    {
        if (source.palettes && source.palettes(clut))
        {
            return true;
        }
    }
    return false;
}

// Whether a pack has a picture of the region.
bool inPack(const dq8::gfx::RegionRequest &request)
{
    const uint64_t key = regionKey(request.texels, request.clut, request.width, request.height);
    std::lock_guard<std::mutex> lock(g_mutex);
    return findEntry(*g_merged, request, key) != nullptr || findSheet(*g_merged, request) != nullptr;
}

// A region's picture queued to be read, unless it is, with g_mutex held: one
// being read ahead goes before the others of those.
void queuePicture(uint64_t key, const Entry &entry, int blockFormats = 0)
{
    if (const auto ahead = g_ahead.find(key); ahead != g_ahead.end())
    {
        g_ahead.erase(ahead);
    }
    else if (!g_asked.insert(key).second)
    {
        return;
    }
    g_queue.push_back(Pending{key, g_generation, entry, blockFormats});
    g_wake.notify_one();
}

// The sheet's picture where it is kept, the latest first from here on, with
// g_mutex held; asked for, and null, when it is not. `lasting` keeps it for
// good (g_sheetsLasting).
const Image *keptSheet(const Sheet &sheet, uint64_t key, bool lasting = false)
{
    if (const auto found = g_sheetsLasting.find(key); found != g_sheetsLasting.end())
    {
        return &found->second;
    }
    const auto kept = std::find_if(g_sheetsKept.begin(), g_sheetsKept.end(),
                                   [&](const auto &item) { return item.first == key; });
    if (kept != g_sheetsKept.end())
    {
        if (lasting)
        {
            Image &image = g_sheetsLasting[key] = std::move(kept->second);
            g_sheetsKept.erase(kept);
            return &image;
        }
        std::rotate(g_sheetsKept.begin(), kept, kept + 1);
        return &g_sheetsKept.front().second;
    }
    if (g_asked.insert(key).second)
    {
        // The sheets still waiting that newer ones have passed (cards
        // turned faster than they are read) go: one still on the screen
        // is asked for again.
        size_t waiting = 0u;
        for (size_t i = g_queue.size(); i-- > 0u;)
        {
            if (g_queue[i].sheetWidth != 0u && !g_queue[i].lasting && ++waiting >= kSheetsKept)
            {
                g_asked.erase(g_queue[i].key);
                g_queue.erase(g_queue.begin() + static_cast<std::ptrdiff_t>(i));
            }
        }
        Pending job{key, g_generation, sheet.entry};
        job.sheetWidth = sheet.width;
        job.sheetHeight = sheet.height;
        job.lasting = lasting;
        g_queue.push_back(std::move(job));
        g_wake.notify_one();
    }
    return nullptr;
}

// A part of a sheet's picture, with g_mutex held; clear past the image's edge.
int fromSheet(const Sheet &sheet, uint64_t clut, uint32_t left, uint32_t top, uint32_t across, uint32_t down,
              uint32_t &width, uint32_t &height, std::vector<uint8_t> &rgba)
{
    const Image *kept = keptSheet(sheet, sheetKey(clut, sheet.width, sheet.height));
    if (!kept)
    {
        return dq8::gfx::kRegionPending;
    }
    const Image &image = *kept;
    if (image.rgba.empty())
    {
        return dq8::gfx::kRegionNone;
    }
    const uint32_t factor = image.width / sheet.width;
    width = across * factor;
    height = down * factor;
    const size_t row = size_t(width) * 4u;
    const size_t held = size_t(std::min(across, sheet.width - left)) * factor * 4u;
    const uint32_t rows = std::min(down, sheet.height - top) * factor;
    rgba.assign(row * height, 0u);
    for (uint32_t y = 0u; y < rows; ++y)
    {
        const size_t from = (size_t(top * factor + y) * image.width + left * factor) * 4u;
        std::memcpy(rgba.data() + y * row, image.rgba.data() + from, held);
    }
    return image.nearest ? dq8::gfx::kRegionReady | dq8::gfx::kRegionNearest : dq8::gfx::kRegionReady;
}

int lookup(const dq8::gfx::RegionRequest &request, uint32_t &width, uint32_t &height, std::vector<uint8_t> &rgba)
{
    if (request.whole)
    {
        // The texture's own palette first, else any one of its texels' pictures.
        const uint64_t key = regionKey(request.texels, request.clut, request.width, request.height);
        std::lock_guard<std::mutex> lock(g_mutex);
        const Entry *found = findEntry(*g_merged, request, key);
        if (!found)
        {
            return rg::scenepages::lookup(request, width, height, rgba);
        }
        if (const auto ready = g_ready.find(key); ready != g_ready.end())
        {
            Image image = std::move(ready->second);
            g_ready.erase(ready);
            g_asked.erase(key);
            if (image.rgba.empty())
            {
                return dq8::gfx::kRegionNone;
            }
            width = image.width;
            height = image.height;
            rgba = std::move(image.rgba);
            return dq8::gfx::kRegionReady | (image.nearest ? dq8::gfx::kRegionNearest : 0) | image.blocks;
        }
        queuePicture(key, *found, request.blockFormats);
        return dq8::gfx::kRegionPending;
    }
    if (!g_dumpDirectory.empty() && !request.ahead)
    {
        collect(request);
    }
    for (const FirstSource &source : g_firstSources)
    {
        if (source.yields && !request.border && !request.shadow && source.palettes &&
            source.palettes(request.clut) && inPack(request))
        {
            continue;
        }
        if (const int first = source.lookup(request, width, height, rgba); first != dq8::gfx::kRegionNone)
        {
            return first;
        }
    }
    // (A pack's picture is handed over once: not to an asking ahead.)
    if (request.border || request.shadow || request.ahead)
    {
        return dq8::gfx::kRegionNone;
    }
    const uint64_t key = regionKey(request.texels, request.clut, request.width, request.height);
    std::lock_guard<std::mutex> lock(g_mutex);
    if (const Sheet *sheet = findSheet(*g_merged, request))
    {
        const int reply = fromSheet(*sheet, request.clut, request.x, request.y, request.width, request.height, width,
                                    height, rgba);
        // Whole, where what is drawn beside it goes on from its last texel (the
        // menus' chart, the Revelation Flow's parchment): on a wide screen the
        // ones the draw skips there are its ends, and cleared they were black
        // lines between the pieces.
        const bool whole = (reply & dq8::gfx::kRegionReady) == dq8::gfx::kRegionReady &&
                           (repeated(request.clut) ||
                            g_sheetsLasting.contains(sheetKey(request.clut, sheet->width, sheet->height)));
        return whole ? reply | dq8::gfx::kRegionUnmasked : reply;
    }
    const Entry *entry = findEntry(*g_merged, request, key);
    if (!entry)
    {
        return dq8::gfx::kRegionNone;
    }
    if (const auto ready = g_ready.find(key); ready != g_ready.end())
    {
        Image image = std::move(ready->second);
        g_ready.erase(ready);
        // Asked again if the GPU's copy is ever let go.
        g_asked.erase(key);
        if (image.rgba.empty())
        {
            return dq8::gfx::kRegionNone;
        }
        width = image.width;
        height = image.height;
        rgba = std::move(image.rgba);
        return image.nearest ? dq8::gfx::kRegionReady | dq8::gfx::kRegionNearest : dq8::gfx::kRegionReady;
    }
    queuePicture(key, *entry);
    return dq8::gfx::kRegionPending;
}

} // namespace

bool installed()
{
    return g_backend != nullptr;
}

bool wantsPalette(uint64_t clut)
{
    return wanted(clut);
}

bool sheetSize(uint64_t clut, uint32_t &width, uint32_t &height)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto found = g_merged->sheets.find(clut);
    if (found == g_merged->sheets.end())
    {
        return false;
    }
    width = found->second.width;
    height = found->second.height;
    return true;
}

bool repeated(uint64_t clut)
{
    return clut == 0x2D5439ADCA95916Dull; // the Revelation Flow's parchment
}

bool sheetAnswers(uint64_t texels, uint64_t clut, uint32_t x, uint32_t y, uint32_t width, uint32_t height)
{
    if (!g_dumpDirectory.empty())
    {
        return false; // each region is collected
    }
    for (const FirstSource &source : g_firstSources)
    {
        if (!source.yields && source.palettes && source.palettes(clut))
        {
            return false;
        }
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    return findSheet(*g_merged, texels, clut, x, y, width, height) != nullptr;
}

bool sheetReady(uint64_t clut)
{
    if (!g_dumpDirectory.empty())
    {
        return false;
    }
    for (const FirstSource &source : g_firstSources)
    {
        if (!source.yields && source.palettes && source.palettes(clut))
        {
            return false;
        }
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto found = g_merged->sheets.find(clut);
    if (found == g_merged->sheets.end())
    {
        return false;
    }
    const Image *image = keptSheet(found->second, sheetKey(clut, found->second.width, found->second.height), true);
    return image && !image->rgba.empty();
}

int sheetPicture(uint64_t clut, uint32_t &width, uint32_t &height, std::vector<uint8_t> &rgba)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto found = g_merged->sheets.find(clut);
    if (found == g_merged->sheets.end())
    {
        return dq8::gfx::kRegionNone;
    }
    const Sheet &sheet = found->second;
    return fromSheet(sheet, clut, 0u, 0u, sheet.width, sheet.height, width, height, rgba);
}

std::vector<uint64_t> sheetsToMakeAhead()
{
    // In the game's texels: at 4x, 64 bytes each. A help card, as large as the
    // screen, is not one of them, and does not count against its pack: the
    // game's own HD pictures are one pack, the cards in it too.
    constexpr uint64_t kAtMost = 3u * 1024u * 1024u;
    const auto isCard = [](const Sheet &sheet) { return sheet.width == 512u && sheet.height == 448u; };
    std::lock_guard<std::mutex> lock(g_mutex);
    std::unordered_map<uint32_t, uint64_t> packs; // each one's texels, by its place
    std::vector<std::pair<uint64_t, uint64_t>> sheets;
    for (const auto &[clut, sheet] : g_merged->sheets)
    {
        packs[sheet.entry.pack] += isCard(sheet) ? 0u : uint64_t(sheet.width) * sheet.height;
    }
    for (const auto &[clut, sheet] : g_merged->sheets)
    {
        if (!isCard(sheet) && packs[sheet.entry.pack] <= kAtMost)
        {
            sheets.emplace_back(uint64_t(sheet.width) * sheet.height, clut);
        }
    }
    std::sort(sheets.begin(), sheets.end());
    std::vector<uint64_t> cluts;
    uint64_t texels = 0u;
    for (const auto &[size, clut] : sheets)
    {
        if ((texels += size) > kAtMost)
        {
            break;
        }
        cluts.push_back(clut);
    }
    return cluts;
}

void gameFileRequested(const std::string &name)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    const Merged &merged = *g_merged;
    if (merged.gameFiles.empty())
    {
        return;
    }
    // The file's own, then the next one's by name: a card's next page.
    auto file = merged.gameFiles.find(lowerCase(name));
    for (int n = 0; n < 2 && file != merged.gameFiles.end(); ++n, ++file)
    {
        const auto sheet = merged.sheets.find(file->second);
        if (sheet == merged.sheets.end())
        {
            continue;
        }
        keptSheet(sheet->second, sheetKey(file->second, sheet->second.width, sheet->second.height));
    }
}

bool anyWhole()
{
    return g_anyWhole.load(std::memory_order_relaxed);
}

uint64_t packsGeneration()
{
    return g_generation.load(std::memory_order_acquire);
}

int lookupRegion(const dq8::gfx::RegionRequest &request, uint32_t &width, uint32_t &height,
                 std::vector<uint8_t> &rgba)
{
    return lookup(request, width, height, rgba);
}

uint64_t generation()
{
    return g_refreshes.load(std::memory_order_relaxed);
}

void refresh()
{
    g_refreshes.fetch_add(1u, std::memory_order_relaxed);
    if (g_backend)
    {
        g_backend->invalidateRegionReplacements();
    }
}

std::vector<PackInfo> packs()
{
    scan();
    std::lock_guard<std::mutex> lock(g_mutex);
    std::vector<PackInfo> list;
    for (const Pack &pack : g_packs)
    {
        list.push_back({pack.key, pack.name, pack.regions, pack.enabled, pack.wholes, pack.ours});
    }
    return list;
}

void setPackEnabled(const std::string &key, bool on)
{
    scan();
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (Pack &pack : g_packs)
        {
            if (pack.key == key && pack.enabled != on)
            {
                pack.enabled = on;
                rebuild();
                break;
            }
        }
    }
    refresh();
}

void install(dq8::gfx::SdlGpuBackend &backend)
{
    std::error_code error;
    if (const char *decode = std::getenv("RG_TEXTURE_PACK_DECODE"); decode && *decode == '1')
    {
        g_decodeAll = true;
    }
    if (const char *dump = std::getenv("RG_TEXTURE_DUMP"); dump && *dump)
    {
        g_dumpDirectory = dump;
        std::filesystem::create_directories(g_dumpDirectory, error);
        // Files already there count as written.
        for (const auto &file : std::filesystem::directory_iterator(g_dumpDirectory, error))
        {
            g_dumped.insert(file.path().filename().string());
        }
        std::thread(writer).detach();
        std::printf("[rg] texture regions collected into %s\n", dump);
    }

    scan();
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        rebuild();
        for (const Pack &pack : g_packs)
        {
            std::printf("[rg] texture pack %s (%zu regions)%s\n", pack.name.c_str(), pack.regions,
                        pack.enabled ? "" : ", off");
        }
    }
    // Two: a card asked for does not wait for the one read ahead before it.
    std::thread(reader).detach();
    std::thread(reader).detach();
    g_backend = &backend;
    backend.setRegionReplacements(&lookup, &wanted);
    backend.setRegionReplacementsEnabled(true);
}

bool hasPicture(const dq8::gfx::RegionRequest &request)
{
    return inPack(request);
}

void addFirstSource(dq8::gfx::RegionLookup lookup, dq8::gfx::RegionPalettes palettes, bool ahead, bool yields)
{
    g_firstSources.insert(ahead ? g_firstSources.begin() : g_firstSources.end(),
                          FirstSource{std::move(lookup), std::move(palettes), yields});
    refresh();
}

} // namespace rg::texturePack
