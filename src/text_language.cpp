#include "text_language.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "button_glyphs.h"
#include "file_trace.h"
#include "menu_frames.h"
#include "overlay/overlay_manager.h"
#include "return_hook.h"
#include "scene_timing.h"
#include "typeface_letters.h"
#include "widescreen.h"

namespace rg::textlanguage
{
namespace
{

constexpr uint32_t kDirTableFindFile = 0x00182F70u;       // (table, entry, path), one archive's index
constexpr uint32_t kArchiveFindEntryByName = 0x00181E20u; // (archive, name), an entry of a pack
constexpr uint32_t kTextSymbolTagFind = 0x0026EFE0u;      // (str), the symbol tag at its start
constexpr uint32_t kFontGetGlyphWidth = 0x0026F420u;      // (font, code)
constexpr uint32_t kFontGetCharWidth = 0x0026F4C0u;       // (font, code), from the width table
constexpr uint32_t kFontGetLineHeight = 0x0026F3E0u;      // (font)
constexpr uint32_t kFontGetGlyphRect = 0x0026E040u;       // (out, font, code): x, y, w, h on its page
constexpr uint32_t kSceCdSearchFile = 0x00129AE0u;        // (file, path), the runtime's stub
constexpr uint32_t kTextLanguage = 0x00481528u;           // the string `?` becomes
constexpr uint32_t kLanguageTable = 0x0044AF38u;          // pointers to "EN", "ES", ...
constexpr int kLanguageTableSize = 12;
constexpr uint32_t kDiscLayer = 0x004811E0u; // set by CdDatArchivesOpenOnLayer
constexpr const char *kFolder = "EU";

// The menu's choices, in its order: 0 is the game's English.
constexpr const char *kCodes[] = {"", "FR", "DE", "ES", "IT"};
std::atomic<int> g_preferred{0};
// The one of them the text is in (another code RG_TEXT_LANG picked counts as 0).
std::atomic<int> g_language{0};

// The PAL executable gives its menus and game data more room, for the longer European
// layouts and texts. Found by pairing the two executables' functions and comparing
// their constants; sizes in 16-byte blocks.
constexpr uint32_t kMenuResStackSize = 0x00202610u;  // US 0x1600, PAL 0x1900
constexpr uint32_t kGameDataStackSize = 0x00202620u; // US 0x11A00, PAL 0x12A00
constexpr uint32_t kResGroupStackInit = 0x0042C600u; // (group, parent, index, name, size)
struct Resize
{
    uint32_t us;
    uint32_t pal;
};
// ResGroupStackInit's sizes: the menu resource group 0 (MenuResGroupStacksInit) and
// the main menu's layout (ResGroupLoadByKind, kind 0, main_menu_def5).
constexpr Resize kGroupSizes[] = {{0x1600u, 0x1900u}, {0x2D80u, 0x2F00u}};

PS2Runtime::RecompiledFunction g_original = nullptr;
PS2Runtime::RecompiledFunction g_originalFindEntry = nullptr;
PS2Runtime::RecompiledFunction g_originalSymbolFind = nullptr;
PS2Runtime::RecompiledFunction g_originalGlyphWidth = nullptr;
PS2Runtime::RecompiledFunction g_originalCharWidth = nullptr;
PS2Runtime::RecompiledFunction g_originalLineHeight = nullptr;
PS2Runtime::RecompiledFunction g_originalGlyphRect = nullptr;
PS2Runtime::RecompiledFunction g_originalMenuResSize = nullptr;
PS2Runtime::RecompiledFunction g_originalGameDataSize = nullptr;
PS2Runtime::RecompiledFunction g_originalGroupInit = nullptr;
PS2Runtime::RecompiledFunction g_originalUiLayout = nullptr;
PS2Runtime *g_runtime = nullptr;
bool g_active = false;
std::string g_code; // lower case, "fr"

struct Entry
{
    uint32_t sector = 0; // from the start of the DAT
    uint32_t size = 0;
};

// An archive's index, its names lower case with backslashes: the US disc's
// DATA<layer>_0, or the language's own <LANG>.DAT.
struct Index
{
    bool loaded = false;
    bool ok = false;
    uint32_t baseLbn = 0;
    std::unordered_map<std::string, Entry> files;
    // Its file, for the file trace: EU/<LANG>.DAT.
    std::string source;
};

Index g_us[2];
// The language's files as the US executable wants them (setup.py extract-european,
// tools/disc/european.py): disc/EU/<LANG>.DAT, each file on sectors of its own, and
// disc/EU/<LANG>.idx, a line a file: its archive path, first sector, size.
Index g_text;
std::mutex g_mutex;
int g_logged = 0;
// The Attack Chain's pictures with the language's words (european.py adds the
// pack to texts built since): the PAL places for them only then.
constexpr const char *kChainPack = "chn\\common.pac";
std::atomic<bool> g_chainPictures{false};
// The PAL map packs' minimap icons, with every language's shop letter
// (european.py's MINIMAP_ICON, in texts built since): a name the game never
// asks for, read by the minimap's hooks below.
constexpr const char *kMinimapIcon = "rg\\minimap_icon.tm2";
// The place names' font with the language's marks (european.py's CAPTION_PACK, in
// texts built since): without it a name stops at its first mark, as before.
constexpr const char *kCaptionPack = "map\\caption\\common_caption.pac";

uint32_t readWord(const uint8_t *rdram, uint32_t address)
{
    uint32_t value = 0;
    std::memcpy(&value, rdram + (address & 0x1FFFFFFFu), sizeof(value));
    return value;
}

void writeWord(uint8_t *rdram, uint32_t address, uint32_t value)
{
    std::memcpy(rdram + (address & 0x1FFFFFFFu), &value, sizeof(value));
}

std::string normalize(const char *path)
{
    std::string out;
    for (const char *p = path; *p; ++p)
    {
        if (*p == ';')
        {
            break;
        }
        out += *p == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(*p)));
    }
    while (!out.empty() && out.front() == '\\')
    {
        out.erase(out.begin());
    }
    return out;
}

std::string upperCode()
{
    std::string out;
    for (char c : g_code)
    {
        out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

std::filesystem::path languageIndex(const std::string &upper)
{
    return PS2Runtime::getIoPaths().cdRoot / kFolder / (upper + ".idx");
}

// The HD6 index: header, token pool, names as LEB128 token ids, one u64 a file
// (18 bit name offset, 22 bit sector in the DAT, 24 bit size in `unit` bytes),
// as the game reads it in DirTableFindFile.
bool parseHd6(const std::filesystem::path &file, Index &index)
{
    std::ifstream in(file, std::ios::binary);
    if (!in)
    {
        return false;
    }
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (d.size() < 0x34 || std::memcmp(d.data(), "HD6\0", 4) != 0)
    {
        return false;
    }
    auto word = [&](size_t at) {
        uint32_t v = 0;
        std::memcpy(&v, d.data() + at, 4);
        return v;
    };
    const uint32_t tokenOffset = word(4), tokenSize = word(8), tokenCount = word(0xC);
    const uint32_t nameOffset = word(0x14), unit = word(0x20), count = word(0x24), table = word(0x28);
    if (word(0x30) != d.size() || tokenOffset + tokenSize > d.size() || table + 8ull * count > d.size())
    {
        return false;
    }
    std::vector<std::string> tokens;
    size_t at = tokenOffset;
    for (uint32_t i = 0; i < tokenCount && at < tokenOffset + tokenSize; ++i)
    {
        const size_t end = std::find(d.begin() + at, d.begin() + tokenOffset + tokenSize, 0) - d.begin();
        tokens.emplace_back(reinterpret_cast<const char *>(d.data() + at), end - at);
        at = end + 1;
    }
    for (uint32_t i = 0; i < count; ++i)
    {
        uint64_t v = 0;
        std::memcpy(&v, d.data() + table + 8ull * i, 8);
        size_t p = nameOffset + (v & 0x3FFFF);
        std::string name;
        while (p < d.size() && d[p])
        {
            uint32_t id = 0;
            int shift = 0;
            while (p < d.size())
            {
                const uint8_t b = d[p++];
                id |= static_cast<uint32_t>(b & 0x7F) << shift;
                shift += 7;
                if (!(b & 0x80))
                {
                    break;
                }
            }
            if (id < tokens.size())
            {
                name += tokens[id];
            }
        }
        Entry entry;
        entry.sector = static_cast<uint32_t>((v >> 18) & 0x3FFFFF);
        entry.size = static_cast<uint32_t>((v >> 40) * unit);
        index.files[normalize(name.c_str())] = entry;
    }
    return true;
}

// The pseudo sector number the runtime gives a file of the disc folder: the
// same call the game makes to open an archive.
uint32_t discSector(uint8_t *rdram, R5900Context *caller, const std::string &path)
{
    PS2Runtime::RecompiledFunction search = g_runtime->lookupFunction(kSceCdSearchFile);
    if (!search)
    {
        return 0;
    }
    static uint32_t scratch = 0;
    if (!scratch)
    {
        scratch = g_runtime->guestMalloc(0x200u, 16u);
    }
    if (!scratch)
    {
        return 0;
    }
    std::memset(rdram + (scratch & 0x1FFFFFFFu), 0, 0x200);
    std::memcpy(rdram + ((scratch + 0x40u) & 0x1FFFFFFFu), path.c_str(), path.size() + 1);
    R5900Context local = *caller;
    local.r[4] = _mm_set_epi64x(0, scratch);
    local.r[5] = _mm_set_epi64x(0, scratch + 0x40u);
    search(rdram, &local, g_runtime);
    return readWord(rdram, scratch);
}

Index &usIndex(uint32_t layer)
{
    Index &index = g_us[layer & 1];
    if (!index.loaded)
    {
        index.loaded = true;
        index.ok = parseHd6(PS2Runtime::getIoPaths().cdRoot / ("DATA" + std::to_string(layer & 1) + "_0.HD6"), index);
    }
    return index;
}

// Read once, at the first lookup (at boot, before any stream plays: the search
// call moves the runtime's streaming position).
Index &textIndex(uint8_t *rdram, R5900Context *ctx)
{
    if (g_text.loaded)
    {
        return g_text;
    }
    g_text.loaded = true;
    const std::string upper = upperCode();
    std::ifstream in(languageIndex(upper));
    std::string line;
    while (in && std::getline(in, line))
    {
        if (line.empty() || line[0] == '#')
        {
            continue;
        }
        const size_t tab1 = line.find('\t');
        const size_t tab2 = tab1 == std::string::npos ? std::string::npos : line.find('\t', tab1 + 1);
        if (tab2 == std::string::npos)
        {
            continue;
        }
        Entry entry;
        entry.sector = static_cast<uint32_t>(std::strtoul(line.c_str() + tab1 + 1, nullptr, 10));
        entry.size = static_cast<uint32_t>(std::strtoul(line.c_str() + tab2 + 1, nullptr, 10));
        g_text.files[normalize(line.substr(0, tab1).c_str())] = entry;
    }
    if (!g_text.files.empty())
    {
        g_text.baseLbn = discSector(rdram, ctx, std::string("cdrom0:\\") + kFolder + "\\" + upper + ".DAT;1");
        g_text.source = std::string(kFolder) + "/" + upper + ".DAT";
        g_text.ok = g_text.baseLbn != 0;
    }
    g_chainPictures.store(g_text.ok && g_text.files.count(kChainPack) != 0u, std::memory_order_relaxed);
    std::fprintf(stderr, "[rg] %s.idx: %zu files%s\n", upper.c_str(), g_text.files.size(),
                 g_text.ok ? "" : " (not usable)");
    if (g_text.ok && g_text.files.count(kChainPack) == 0u)
    {
        std::fprintf(stderr, "[rg] the Attack Chain keeps its English words: this text was built before "
                             "they came in (run Install-European.bat again)\n");
    }
    if (g_text.ok && g_text.files.count(kMinimapIcon) == 0u)
    {
        std::fprintf(stderr, "[rg] the minimap's shops keep the English S: this text was built before "
                             "the European letters came in (run Install-European.bat again)\n");
    }
    if (g_text.ok && g_text.files.count(kCaptionPack) == 0u)
    {
        std::fprintf(stderr, "[rg] the place names stop at their first accent: this text was built before "
                             "their marks came in (run Install-European.bat again)\n");
    }
    return g_text;
}

// The name with the language's code as English: `_fr.`, `\fr\` and `_fr_`, each
// two letters, so the guest's path can be rewritten in place at the same offsets.
std::string englishName(const std::string &name, std::vector<size_t> &at)
{
    std::string english = name;
    for (const std::string &pattern : {"_" + g_code + ".", "\\" + g_code + "\\", "_" + g_code + "_"})
    {
        for (size_t p = english.find(pattern); p != std::string::npos; p = english.find(pattern, p + 1))
        {
            english.replace(p + 1, g_code.size(), "en");
            at.push_back(p + 1);
        }
    }
    return english;
}

// Below: the European lists' widths.
void patchItemCommands(uint8_t *rdram);
void patchItemKindIcons(uint8_t *rdram);
void patchDamagePopups(uint8_t *rdram);
void centrePartyLabel(R5900Context *ctx);

void dirTableFindFile(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t entryAddress = getRegU32(ctx, 5);
    const uint32_t pathAddress = getRegU32(ctx, 6);
    if (g_active && pathAddress != 0)
    {
        char *path = reinterpret_cast<char *>(rdram + (pathAddress & 0x1FFFFFFFu));
        const std::string name = normalize(path);
        std::lock_guard<std::mutex> lock(g_mutex);
        static const bool trace = std::getenv("RG_TEXT_TRACE") != nullptr;
        if (trace && g_logged < 600 && name.compare(0, 4, "wav\\") != 0)
        {
            ++g_logged;
            std::fprintf(stderr, "[rg] lookup: %s\n", name.c_str());
        }
        Index &text = textIndex(rdram, ctx);
        // The game's first file is found long before any menu opens; by
        // then the text's own files are known usable or not.
        patchItemCommands(rdram);
        patchItemKindIcons(rdram);
        patchDamagePopups(rdram);
        const auto found = text.ok ? text.files.find(name) : text.files.end();
        if (found != text.files.end())
        {
            writeWord(rdram, entryAddress + 0x0, 0);
            writeWord(rdram, entryAddress + 0x4, text.baseLbn + found->second.sector);
            writeWord(rdram, entryAddress + 0x8, found->second.size);
            writeWord(rdram, entryAddress + 0xC, 0);
            writeWord(rdram, entryAddress + 0x10, 0);
            rg::filetrace::served(entryAddress, text.source.c_str(), text.baseLbn);
            if (trace)
            {
                std::fprintf(stderr, "[rg] text file: %s\n", name.c_str());
            }
            setReturnU32(ctx, 1);
            ctx->pc = getRegU32(ctx, 31);
            return;
        }
        // Not in the language's files (the PAL disc has no words for it): the
        // English one, under its name rewritten in place.
        std::vector<size_t> at;
        const std::string english = englishName(name, at);
        if (!at.empty())
        {
            Index &us = usIndex(readWord(rdram, kDiscLayer));
            if (us.ok && us.files.count(name) == 0 && us.files.count(english) != 0)
            {
                size_t lead = 0;
                while (path[lead] == '\\' || path[lead] == '/')
                {
                    ++lead;
                }
                for (size_t p : at)
                {
                    std::memcpy(path + lead + p, "en", 2);
                }
                if (g_logged < 100)
                {
                    ++g_logged;
                    std::fprintf(stderr, "[rg] in English: %s\n", english.c_str());
                }
            }
        }
    }
    g_original(rdram, ctx, runtime);
}

// An entry of a font pack is asked for by the text language (fonttbl_normal_FR.bin,
// FontTex_name_FR_0.tm2); the PAL font packs, one for the five languages, name them EUR.
void archiveFindEntryByName(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t nameAddress = getRegU32(ctx, 5);
    if (g_active && nameAddress != 0)
    {
        char *name = reinterpret_cast<char *>(rdram + (nameAddress & 0x1FFFFFFFu));
        char *base = name;
        for (char *p = name; *p; ++p)
        {
            if (*p == '/')
            {
                base = p + 1;
            }
        }
        const std::string text = base;
        std::string lower;
        for (char c : text)
        {
            lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        if (lower.rfind("fonttbl_", 0) == 0 || lower.rfind("fonttex_", 0) == 0)
        {
            const size_t at = lower.find("_" + g_code);
            const size_t after = at == std::string::npos ? 0 : at + 1 + g_code.size();
            if (at != std::string::npos && (after == lower.size() || lower[after] == '_' || lower[after] == '.'))
            {
                const std::string european = text.substr(0, at + 1) + "EUR" + text.substr(after);
                if (european.size() < 0x80)
                {
                    std::memcpy(base, european.c_str(), european.size() + 1);
                }
            }
        }
    }
    g_originalFindEntry(rdram, ctx, runtime);
}

// The European texts spell accents and a few marks as tags (<'e>, <degree>). The PAL
// executable matches them in a table of 64 and gives the nth the glyph code 107 + n,
// the cell where its font page draws that mark; the US one has no such table, so the
// tag would print as it is. The names are in the PAL table's order (0x45C420).
constexpr const char *kAccentTags[] = {
    "<9>", "<6>", "<66>", "<99>", "<99G>", "<->", "<-->", "<--->", "<^!>", "<^?>", "<<<>", "<>>>",
    "<degree>", "<OE>", "<oe>", "<`A>", "<'A>", "<^A>", "<:A>", "<,C>", "<`E>", "<'E>", "<^E>", "<:E>",
    "<`I>", "<'I>", "<^I>", "<:I>", "<~N>", "<`O>", "<'O>", "<^O>", "<:O>", "<`U>", "<'U>", "<^U>",
    "<:U>", "<`a>", "<'a>", "<^a>", "<:a>", "<,c>", "<`e>", "<'e>", "<^e>", "<:e>", "<`i>", "<'i>",
    "<^i>", "<:i>", "<~n>", "<`o>", "<'o>", "<^o>", "<:o>", "<~O>", "<~o>", "<`u>", "<'u>", "<^u>",
    "<:u>", "<ss>", "<a>", "<0>",
};
constexpr int kAccentCount = static_cast<int>(sizeof(kAccentTags) / sizeof(kAccentTags[0]));
constexpr uint32_t kAccentFirstCode = 107u;
// The glyph width of each tag in the three fonts, as the PAL table has it. The US width
// table (a byte per font at 0x44E851 + 4 * code) ends at code 106: right after it lies the
// table of the button tags ((X), [r1], ...), so these widths are answered, not written there.
constexpr uint8_t kAccentWidths[kAccentCount][3] ={{6, 6, 4}, {6, 6, 4}, {6, 6, 6}, {6, 6, 6}, {6, 6, 6}, {10, 10, 8}, {14, 12, 12}, {16, 16, 14}, {6, 4, 4}, {12, 10, 8}, {12, 10, 8}, {12, 10, 8}, {6, 6, 6}, {16, 16, 12}, {16, 16, 12}, {14, 16, 12}, {14, 16, 12}, {14, 16, 12}, {14, 16, 12}, {14, 14, 10}, {12, 12, 8}, {12, 12, 8}, {12, 12, 8}, {12, 12, 8}, {10, 8, 8}, {10, 8, 8}, {12, 10, 8}, {12, 10, 8}, {12, 12, 10}, {14, 14, 10}, {14, 14, 10}, {14, 14, 10}, {14, 14, 10}, {14, 12, 10}, {14, 12, 10}, {14, 12, 10}, {14, 12, 10}, {12, 10, 8}, {12, 10, 8}, {12, 10, 8}, {12, 10, 8}, {12, 10, 8}, {12, 10, 8}, {12, 10, 8}, {12, 10, 8}, {12, 10, 8}, {10, 8, 8}, {10, 8, 8}, {12, 10, 8}, {12, 10, 8}, {12, 10, 8}, {12, 10, 8}, {12, 10, 8}, {12, 10, 8}, {12, 10, 8}, {14, 14, 10}, {12, 10, 8}, {12, 10, 8}, {12, 10, 8}, {12, 10, 8}, {12, 10, 8}, {12, 10, 8}, {10, 10, 8}, {10, 10, 8}};
uint32_t g_accentEntries = 0; // guest copy of the table: {name, length (s16), code (u16)} each

// The symbols' tags whose cell is another on the European pages: a filled circle came in at
// 98 and moved the ones after it (with the US codes, the Help list's dot, [cir-b], was that
// circle). The PAL executable's codes; the others ([star-b], [cir-w], the arrows...) have
// the same ones in both.
struct SymbolTag
{
    const char *tag;
    uint16_t code;
};
constexpr SymbolTag kSymbolTags[] = {
    {"[cir-bb]", 98u}, {"[cir-b]", 100u}, {"[box-w]", 101u}, {"[box-b]", 102u},
    {"[tri-w]", 103u}, {"[tri-b]", 104u}, {"[tri-br]", 105u}, {"[annot]", 106u},
};
constexpr int kSymbolCount = static_cast<int>(sizeof(kSymbolTags) / sizeof(kSymbolTags[0]));
// The two codes the US width table has another width for, or none: [tri-br]'s and [annot]'s.
constexpr uint32_t kSymbolWidthFirst = 105u;
constexpr uint8_t kSymbolWidths[2][3] = {{14, 16, 12}, {12, 14, 10}};
uint32_t g_symbolEntries = 0; // guest copy of the table, as g_accentEntries

// TextSymbolTagFind (str): the table entry of a tag at the start of str, or null.
void textSymbolTagFind(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t textAddress = getRegU32(ctx, 4);
    if (g_active && textAddress != 0)
    {
        const char *text = reinterpret_cast<const char *>(rdram + (textAddress & 0x1FFFFFFFu));
        if (text[0] == '<')
        {
            if (!g_accentEntries)
            {
                g_accentEntries = g_runtime->guestMalloc(8u * kAccentCount, 16u);
                for (int i = 0; g_accentEntries && i < kAccentCount; ++i)
                {
                    const uint32_t length = static_cast<uint32_t>(std::strlen(kAccentTags[i]));
                    const uint32_t entry = g_accentEntries + 8u * static_cast<uint32_t>(i);
                    writeWord(rdram, entry, 0);
                    writeWord(rdram, entry + 4u, ((kAccentFirstCode + static_cast<uint32_t>(i)) << 16) | length);
                }
            }
            for (int i = 0; g_accentEntries && i < kAccentCount; ++i)
            {
                if (std::strncmp(text, kAccentTags[i], std::strlen(kAccentTags[i])) == 0)
                {
                    setReturnU32(ctx, g_accentEntries + 8u * static_cast<uint32_t>(i));
                    ctx->pc = getRegU32(ctx, 31);
                    return;
                }
            }
        }
        else if (text[0] == '[')
        {
            if (!g_symbolEntries)
            {
                g_symbolEntries = g_runtime->guestMalloc(8u * kSymbolCount, 16u);
                for (int i = 0; g_symbolEntries && i < kSymbolCount; ++i)
                {
                    const uint32_t length = static_cast<uint32_t>(std::strlen(kSymbolTags[i].tag));
                    const uint32_t entry = g_symbolEntries + 8u * static_cast<uint32_t>(i);
                    writeWord(rdram, entry, 0);
                    writeWord(rdram, entry + 4u, (static_cast<uint32_t>(kSymbolTags[i].code) << 16) | length);
                }
            }
            for (int i = 0; g_symbolEntries && i < kSymbolCount; ++i)
            {
                if (std::strncmp(text, kSymbolTags[i].tag, std::strlen(kSymbolTags[i].tag)) == 0)
                {
                    setReturnU32(ctx, g_symbolEntries + 8u * static_cast<uint32_t>(i));
                    ctx->pc = getRegU32(ctx, 31);
                    return;
                }
            }
        }
    }
    g_originalSymbolFind(rdram, ctx, runtime);
}

// The menus draw their own font (UiGlyphTableBuild from menu_font_setting, UiGlyphFind),
// one byte or one Shift-JIS pair a glyph, with no tags. The European menu_font_setting
// lists the accents as tags; setup.py writes each as one byte, 0xA0 + its index in
// kAccentTags (Shift-JIS's one-byte range, which opens no pair: 64 codes, one a tag).
// The menu strings get the same bytes here, in a copy, before they are laid out.
constexpr uint32_t kUiLayoutStringGlyphs = 0x0028A800u; // (out, str, center, x, spacing)
constexpr uint32_t kAccentFirstByte = 0xA0u;
constexpr uint32_t kLayoutSlots = 16;
constexpr uint32_t kLayoutSlotSize = 1024;
uint32_t g_layoutBuffers = 0;
std::atomic<uint32_t> g_layoutNext{0};

// The index in kAccentTags of the tag at p (its length in *length), or -1.
int accentTagAt(const char *p, size_t *length)
{
    if (*p != '<')
    {
        return -1;
    }
    for (int i = 0; i < kAccentCount; ++i)
    {
        const size_t n = std::strlen(kAccentTags[i]);
        if (std::strncmp(p, kAccentTags[i], n) == 0)
        {
            *length = n;
            return i;
        }
    }
    return -1;
}

// text with each tag as its byte, into out (size bytes, the end included).
void accentBytes(const char *text, char *out, size_t size)
{
    size_t n = 0;
    for (const char *p = text; *p && n + 1 < size;)
    {
        size_t length = 0;
        const int tag = accentTagAt(p, &length);
        p += tag >= 0 ? length : 0;
        out[n++] = tag >= 0 ? static_cast<char>(kAccentFirstByte + static_cast<uint32_t>(tag)) : *p++;
    }
    out[n] = '\0';
}

// A guest copy of the string at a1 with each tag as its byte, put in a1; nothing
// when the string has no '<'.
void accentBytesInA1(uint8_t *rdram, R5900Context *ctx)
{
    const uint32_t textAddress = getRegU32(ctx, 5);
    if (!g_active || textAddress == 0)
    {
        return;
    }
    const char *text = reinterpret_cast<const char *>(rdram + (textAddress & 0x1FFFFFFFu));
    const void *end = std::memchr(text, 0, kLayoutSlotSize);
    if (!end || !std::memchr(text, '<', static_cast<const char *>(end) - text))
    {
        return;
    }
    if (!g_layoutBuffers)
    {
        g_layoutBuffers = g_runtime->guestMalloc(kLayoutSlots * kLayoutSlotSize, 16u);
    }
    if (!g_layoutBuffers)
    {
        return;
    }
    const uint32_t slot = g_layoutBuffers + (g_layoutNext++ % kLayoutSlots) * kLayoutSlotSize;
    accentBytes(text, reinterpret_cast<char *>(rdram + (slot & 0x1FFFFFFFu)), kLayoutSlotSize);
    ctx->r[5] = _mm_set_epi64x(0, static_cast<int64_t>(slot));
}

// With Typeface letters, the letters of a menu string a pixel closer where the
// game's fixed step leaves a wide gap ("Us ar", "Ge tta": the smooth letters read
// as two words), from tools/typeface/menu_pairs.py; and each letter's sprite a
// pixel wider. A sprite shows its texels but the last column, where the edge of a
// wide letter falls (the E, the accent of the i: cut flat on the right).
// UiLayoutStringGlyphs writes a record a character: {s16 x, pad, w, h, u, v, w, h},
// 0x20 bytes, an x of -1 past the last.
struct LetterPairs
{
    uint8_t letter;
    const uint8_t *closer;
    size_t count;
};
#include "menu_pairs.inc"
constexpr uint32_t kUiGlyphBytes = 0x20u;
constexpr uint32_t kUiGlyphWidth = 0x4u;
constexpr uint32_t kUiGlyphTexels = 0xCu;
constexpr size_t kLongestMenuText = 128;

template <size_t N>
bool pairIn(const LetterPairs (&pairs)[N], uint32_t left, uint32_t right)
{
    for (const LetterPairs &pair : pairs)
    {
        if (pair.letter == left)
        {
            return std::find(pair.closer, pair.closer + pair.count, right) != pair.closer + pair.count;
        }
    }
    return false;
}

// (At 1x the letters are the console's, and so are their places.)
bool closerLetters()
{
    return rg::typeface::enabled() && rg::menuframes::scale() > 1u;
}

bool closerPair(uint8_t left, uint8_t right)
{
    // (The European fonts' letters stand elsewhere in their cells.)
    return g_active ? pairIn(kMenuEurPairs, left, right) : pairIn(kMenuPairs, left, right);
}

void closeMenuLetters(uint8_t *rdram, uint32_t out, const std::vector<uint8_t> &text, bool centred)
{
    const auto add = [&](size_t n, uint32_t field, int by) {
        uint8_t *at = rdram + ((out + static_cast<uint32_t>(n) * kUiGlyphBytes + field) & 0x1FFFFFFFu);
        int16_t value = 0;
        std::memcpy(&value, at, sizeof(value));
        value = static_cast<int16_t>(value + by);
        // (An x of -1 ends the records: the game steps over it too.)
        value = field == 0u && value == -1 ? int16_t(0) : value;
        std::memcpy(at, &value, sizeof(value));
    };
    int closed = 0;
    for (size_t n = 1; n < text.size(); ++n)
    {
        closed += closerPair(text[n - 1], text[n]) ? 1 : 0;
    }
    int shift = centred ? closed / 2 : 0;
    for (size_t n = 0; n < text.size(); ++n)
    {
        shift -= n > 0 && closerPair(text[n - 1], text[n]) ? 1 : 0;
        add(n, 0u, shift);
        if (n + 1 < text.size())
        {
            // (The last letter's is ui_fit.cpp's, wholeLastLetter.)
            add(n, kUiGlyphWidth, 1);
            add(n, kUiGlyphTexels, 1);
        }
    }
}

void uiLayoutStringGlyphs(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    centrePartyLabel(ctx);
    accentBytesInA1(rdram, ctx);
    const uint32_t out = getRegU32(ctx, 4), from = getRegU32(ctx, 5);
    const bool centred = static_cast<int16_t>(getRegU32(ctx, 6)) == 1;
    std::vector<uint8_t> text;
    bool letters = closerLetters() && out != 0 && from != 0;
    while (letters)
    {
        const uint8_t c = rdram[(from + static_cast<uint32_t>(text.size())) & 0x1FFFFFFFu];
        if (c == 0)
        {
            break;
        }
        // A byte past ASCII is an accent in the European text, half a Japanese
        // letter otherwise: those strings stay as they are.
        letters = text.size() < kLongestMenuText &&
                  (c < 0x80u || (g_active && c >= kAccentFirstByte && c < kAccentFirstByte + kAccentCount));
        text.push_back(c);
    }
    if (!letters || text.empty())
    {
        g_originalUiLayout(rdram, ctx, runtime);
        return;
    }
    // Run to its end here: Toady's row calls this from host code (quick_combine.cpp),
    // where callThen has no return to wait for.
    R5900Context local = *ctx;
    if (!rg::hooks::runToEnd(g_originalUiLayout, kUiLayoutStringGlyphs, rdram, local, runtime))
    {
        std::fprintf(stderr, "[rg] a menu string stopped at 0x%08X\n", local.pc);
    }
    else
    {
        closeMenuLetters(rdram, out, text, centred);
    }
    ctx->pc = getRegU32(ctx, 31);
}

// The place names (and the Insectron's "4. Partie") are drawn by CaptionPanelSetText
// (panel, str) from the caption pack's glyph list, a key of one or two bytes each, and
// stop at the first character the list lacks. european.py's caption pack lists the
// language's marks, each tag as its byte; the caption gets the same bytes here.
constexpr uint32_t kCaptionPanelSetText = 0x0033DFD0u;
PS2Runtime::RecompiledFunction g_originalCaptionText = nullptr;

void captionPanelSetText(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    accentBytesInA1(rdram, ctx);
    g_originalCaptionText(rdram, ctx, runtime);
}

// MapCaptionLoadStep gives a caption a glyph spacing by strlen of its text (under 20: 0,
// under 30: 2, else 4), a rule made for the US names, and tags would count in full there.
// PAL's (MapCaptionLoadStep 0x345C70) raises it from 0 until the text is at most 448
// wide, 16 at most: func_00344990's width, the glyphs' advances less the spacing between
// each two, a character with no glyph adding nothing. Here PAL's rule, with the advances
// of the panel's glyph list (its +0x14, set by CaptionPanelSetup just before) for the text
// as CaptionPanelSetText will get it. The manager keeps the spacing (+0x3C) and
// MapCaptionUpdate gives it to the panel again, hence this setter; there s0 is the
// caption record (its text at +4) and s1 the panel.
constexpr uint32_t kMapCaptionSetGlyphSpacing = 0x0033F140u;
constexpr uint32_t kCaptionSpacingReturn = 0x0033F8C8u; // MapCaptionLoadStep+0x1C8
constexpr uint32_t kCaptionPanelGlyphs = 0x14u;         // CaptionPanelGetGlyphList
constexpr int kCaptionFitWidth = 448;
constexpr int kCaptionMostSpacing = 16;
PS2Runtime::RecompiledFunction g_originalCaptionSpacing = nullptr;

// PAL's spacing for text, its glyphs found as CaptionPanelSetText finds them in the list
// (the first node whose key, one or two bytes, matches; none: it stops there). A node:
// +0 the key, +7 the advance, +8 the next.
int captionSpacing(const uint8_t *rdram, uint32_t list, const char *text)
{
    const size_t length = std::strlen(text);
    int glyphs = 0;
    int width = 0;
    size_t pos = 0;
    for (size_t i = 0; i < length; ++i, ++glyphs)
    {
        int steps = 0;
        for (uint32_t node = list; node != 0 && text[pos] != '\n' && steps < 4096;
             node = readWord(rdram, node + 8u), ++steps)
        {
            const uint8_t *key = rdram + (readWord(rdram, node) & 0x1FFFFFFFu);
            const auto at = [&](size_t k) { return static_cast<uint8_t>(text[pos + k]); };
            if (key[1] != 0 ? key[0] == at(0) && key[1] == at(1) : key[0] == at(0))
            {
                width += static_cast<int8_t>(rdram[(node + 7u) & 0x1FFFFFFFu]);
                pos += key[1] != 0 ? 2u : 1u;
                i += key[1] != 0 ? 1u : 0u;
                break;
            }
        }
    }
    int spacing = 0;
    while (spacing < kCaptionMostSpacing && width - (glyphs - 1) * spacing > kCaptionFitWidth)
    {
        ++spacing;
    }
    return spacing;
}

void mapCaptionSetGlyphSpacing(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t record = getRegU32(ctx, 16);
    const uint32_t panel = getRegU32(ctx, 17);
    if (g_active && getRegU32(ctx, 31) == kCaptionSpacingReturn && record != 0 && panel != 0)
    {
        const uint32_t textAddress = readWord(rdram, record + 4u);
        const uint32_t list = readWord(rdram, panel + kCaptionPanelGlyphs);
        const char *text = reinterpret_cast<const char *>(rdram + (textAddress & 0x1FFFFFFFu));
        if (textAddress != 0 && list != 0 && std::memchr(text, 0, kLayoutSlotSize))
        {
            char bytes[kLayoutSlotSize];
            accentBytes(text, bytes, sizeof bytes);
            ctx->r[5] = _mm_set_epi64x(0, captionSpacing(rdram, list, bytes));
        }
    }
    g_originalCaptionSpacing(rdram, ctx, runtime);
}

// A text style's font: 0 the names, 1 the messages, 2 the system font (its byte at +1,
// TextStyleGetFontType).
int fontType(const uint8_t *rdram, uint32_t style)
{
    return static_cast<int8_t>(rdram[(style + 1u) & 0x1FFFFFFFu]);
}

// A code whose width the US table does not have: an accent's, or a moved symbol's.
bool accentCode(uint32_t code)
{
    return code >= kSymbolWidthFirst && code < kAccentFirstCode + kAccentCount;
}

// What FontGetCharWidth would read for one of them in the PAL executable's table.
void returnAccentWidth(uint8_t *rdram, R5900Context *ctx, uint32_t code)
{
    const int type = fontType(rdram, getRegU32(ctx, 4));
    const uint8_t *widths =
        code < kAccentFirstCode ? kSymbolWidths[code - kSymbolWidthFirst] : kAccentWidths[code - kAccentFirstCode];
    int width = type >= 0 && type < 3 ? widths[type] : 0;
    if (type == 0)
    {
        width -= 1;
    }
    setReturnU32(ctx, static_cast<uint32_t>(width) & 0xFFu);
    ctx->pc = getRegU32(ctx, 31);
}

// The same wide gaps in the other texts ("des tructor", "Calis to"): the items' and
// effects' names (the system font) and the messages. They are laid out a letter at a
// time by the letter's width alone, so the width of the first of a pair is answered a
// pixel less, both where a text is measured and where it is placed. The letter after it
// is found by who asks: each caller holds its place in the text in a register or on its
// stack. The names' font keeps its places (menu_pairs.py).
enum class Follows : uint8_t
{
    Letter, // the register has this letter's place
    Code,   // the register has the next code's place (the coded messages)
};
struct TextPlace
{
    uint32_t back; // the return address of the call for a width
    Follows follows;
    uint8_t reg, plus;   // the place: a register, and one more added to it (0: none)
    uint16_t at, length; // on the stack, added to it: an offset, the tag's length (0: none)
};
constexpr uint32_t kFontGetCharCellSize = 0x0026F310u; // (style, w *, h *, code)
constexpr TextPlace kCellPlaces[] = {
    {0x0026C7D4u, Follows::Letter, 17, 0, 0x10Cu, 0},      // FontDrawTextGradient
    {0x0026CA58u, Follows::Letter, 17, 0, 0x10Cu, 0x1A0u}, // its tags
    {0x0026D074u, Follows::Letter, 30, 0, 0, 0},           // FontDrawText
    {0x0026D250u, Follows::Letter, 30, 0, 0, 0xECu},
    {0x0026D9ECu, Follows::Letter, 18, 0, 0, 0}, // FontMeasureWordWidth
    {0x0026D980u, Follows::Letter, 18, 0, 0, 0x78u},
    {0x0026DC34u, Follows::Letter, 19, 16, 0, 0}, // FontMeasureString
    {0x0026DB80u, Follows::Letter, 19, 16, 0, 0xC0u},
};
constexpr TextPlace kWidthPlaces[] = {
    {0x002733C0u, Follows::Letter, 29, 0, 0x568u, 0}, // MesWinMeasureText (its text at sp + 0x220)
    {0x00273220u, Follows::Letter, 29, 0, 0x568u, 0x548u},
    {0x002755A4u, Follows::Letter, 16, 0, 0x98u, 0}, // MesWinLayoutText
    {0x00275490u, Follows::Letter, 16, 0, 0x98u, 0x78u},
    {0x00277468u, Follows::Letter, 17, 0, 0, 0}, // FontMeasureStringWidth
    {0x002739B4u, Follows::Code, 20, 0, 0, 0},   // MesWinMeasureMsg
    {0x0027417Cu, Follows::Code, 19, 0, 0, 0},   // MesWinLayoutMsg
    {0x0027438Cu, Follows::Code, 19, 0, 0, 0},   // TextCalcGapWidth
    {0x002748B4u, Follows::Code, 20, 0, 0, 0},   // MesItemNameMeasureWidth
    {0x00274C08u, Follows::Code, 20, 0, 0, 0},   // MesWinLayoutItemName
};
constexpr uint32_t kMeasuredTextReturn = 0x00273000u, kMeasuredTextEnd = 0x00273470u;
constexpr uint32_t kMeasuredText = 0x220u;
constexpr uint32_t kFontCharacters = 0x0044E850u; // {character, its three widths}, by code
PS2Runtime::RecompiledFunction g_originalCellSize = nullptr;

// The code of the letter at an address of a text, or 0.
uint32_t letterCodeAt(const uint8_t *rdram, uint32_t address)
{
    const char *text = reinterpret_cast<const char *>(rdram + (address & 0x1FFFFFFFu));
    size_t length = 0;
    if (const int tag = g_active ? accentTagAt(text, &length) : -1; tag >= 0)
    {
        return kAccentFirstCode + static_cast<uint32_t>(tag);
    }
    const uint8_t *row = rdram + kFontCharacters;
    for (uint32_t code = 1; *text > 0x20 && code < kSymbolWidthFirst; ++code)
    {
        if (row[4u * code] == static_cast<uint8_t>(*text))
        {
            return code;
        }
    }
    return 0;
}

// Whether the letter whose width is asked for stands a pixel closer to the next one.
template <size_t N>
bool closerToNext(const uint8_t *rdram, R5900Context *ctx, const TextPlace (&places)[N], uint32_t code)
{
    const uint32_t style = getRegU32(ctx, 4);
    const int type = fontType(rdram, style);
    const uint32_t back = getRegU32(ctx, 31);
    // (Fixed pitch, the style's byte at +2: each letter stands in its own column.)
    if (code >= kAccentFirstCode + kAccentCount || (type != 1 && type != 2) || rdram[(style + 2u) & 0x1FFFFFFFu] == 1u ||
        !closerLetters())
    {
        return false;
    }
    const TextPlace *place = std::find_if(places, places + N, [&](const TextPlace &p) { return p.back == back; });
    if (place == places + N)
    {
        return false;
    }
    const uint32_t stack = getRegU32(ctx, 29);
    uint32_t at = getRegU32(ctx, place->reg) + (place->plus ? getRegU32(ctx, place->plus) : 0u);
    uint32_t next = 0;
    if (place->follows == Follows::Code)
    {
        uint16_t value = 0;
        std::memcpy(&value, rdram + (at & 0x1FFFFFFFu), sizeof(value));
        next = value;
    }
    else
    {
        at += place->at ? readWord(rdram, stack + place->at) : 0u;
        at += back >= kMeasuredTextReturn && back < kMeasuredTextEnd ? kMeasuredText : 0u;
        at += place->length ? readWord(rdram, stack + place->length) : 1u;
        next = letterCodeAt(rdram, at);
    }
    if (g_active)
    {
        return type == 2 ? pairIn(kSystemEurPairs, code, next) : pairIn(kNormalEurPairs, code, next);
    }
    return type == 2 ? pairIn(kSystemPairs, code, next) : pairIn(kNormalPairs, code, next);
}

void closerWidth(uint8_t *, R5900Context *ctx, PS2Runtime *, uint32_t)
{
    setReturnU32(ctx, getRegU32(ctx, 2) - 1u);
}

// FontGetCharWidth (font, code).
void fontGetCharWidth(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t code = getRegU32(ctx, 5) & 0xFFFFu;
    const bool closer = closerToNext(rdram, ctx, kWidthPlaces, code);
    if (g_active && accentCode(code))
    {
        returnAccentWidth(rdram, ctx, code);
        if (closer)
        {
            closerWidth(rdram, ctx, runtime, 0u);
        }
        return;
    }
    if (closer)
    {
        rg::hooks::callThen(g_originalCharWidth, rdram, ctx, runtime, &closerWidth, 0u);
        return;
    }
    g_originalCharWidth(rdram, ctx, runtime);
}

// FontGetCharCellSize writes the letter's width with the style's spacing to w.
void closerCell(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t width)
{
    writeWord(rdram, width, readWord(rdram, width) - 1u);
}

void fontGetCharCellSize(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (closerToNext(rdram, ctx, kCellPlaces, getRegU32(ctx, 7) & 0xFFFFu))
    {
        rg::hooks::callThen(g_originalCellSize, rdram, ctx, runtime, &closerCell, getRegU32(ctx, 5));
        return;
    }
    g_originalCellSize(rdram, ctx, runtime);
}

// FontGetGlyphWidth (font, code): the accent codes sit in the part of the code space the US
// executable takes for full-width characters; give them their own width instead.
void fontGetGlyphWidth(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t code = getRegU32(ctx, 5) & 0xFFFFu;
    if (g_active && accentCode(code))
    {
        returnAccentWidth(rdram, ctx, code);
        return;
    }
    g_originalGlyphWidth(rdram, ctx, runtime);
}

// The names' font (floating names over people and enemies): its European page puts the
// letters on rows 22 pixels apart, where the US one has 18 (room above the capitals for
// their accents). The PAL executable's FontGetLineHeight and FontGetGlyphRect say 22 for it.
constexpr int kNameCellWidth = 16;
constexpr int kNameCellHeight = 22;
constexpr int kNameColumns = 32;
constexpr uint32_t kNameBankCodes = 476u; // below it, FontGetGlyphBankType1 says bank 0

void fontGetLineHeight(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_active && fontType(rdram, getRegU32(ctx, 4)) == 0)
    {
        setReturnU32(ctx, static_cast<uint32_t>(kNameCellHeight));
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    g_originalLineHeight(rdram, ctx, runtime);
}

// FontGetGlyphRect (out, font, code) writes the glyph's x, y, w, h on its page to out.
void fontGetGlyphRect(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t code = getRegU32(ctx, 6) & 0xFFFFu;
    if (g_active && fontType(rdram, getRegU32(ctx, 5)) == 0 && (code < kNameBankCodes || code == 0xFF02u))
    {
        const uint32_t out = getRegU32(ctx, 4);
        const int32_t rect[4] = {static_cast<int32_t>(code % kNameColumns) * kNameCellWidth,
                                 static_cast<int32_t>(code / kNameColumns) * kNameCellHeight, kNameCellWidth,
                                 kNameCellHeight};
        for (int i = 0; i < 4; ++i)
        {
            writeWord(rdram, out + 4u * static_cast<uint32_t>(i), static_cast<uint32_t>(rect[i]));
        }
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    g_originalGlyphRect(rdram, ctx, runtime);
}

// The hint on a scene's pause screen (PauseReasonDrawMaybe, 0x2F5C40) is drawn from a table
// of eight lists of pieces {name, x, y, u, v, w, h} at 0x451CD0, cut from the textures
// b_m_base and btl_st01 of battle_menu_fix_b_<LANG>.img. The European pictures are cut
// otherwise (a button icon where the US one has the words "START button"), so the PAL
// executable's lists (its table at 0x45F8A0), copied here, take the US ones' place.
constexpr uint32_t kPauseReasonDraw = 0x002F5C40u;
constexpr uint32_t kPauseLists = 0x00451CD0u;
constexpr uint32_t kPauseNameBase = 0x00451940u;   // the US list 0's first piece: b_m_base
constexpr uint32_t kPauseNameStatus = 0x0045195Cu; // its second: btl_st01
struct PausePiece
{
    uint8_t texture; // 0 b_m_base, 1 btl_st01
    int16_t x, y, u, v, w, h;
};
constexpr PausePiece kPauseList0[] = {{0, 222, 196, 188, 236, 68, 20}, {1, 298, 235, 196, 0, 32, 26},
                                      {0, 330, 240, 122, 76, 134, 20}, {1, 303, 268, 108, 44, 22, 22},
                                      {0, 330, 270, 122, 96, 134, 20}};
constexpr PausePiece kPauseList1[] = {{0, 222, 196, 188, 236, 68, 20}, {1, 298, 235, 196, 0, 32, 26},
                                      {0, 330, 240, 122, 76, 134, 20}, {1, 303, 268, 130, 44, 22, 22},
                                      {1, 330, 270, 134, 136, 86, 20}, {1, 303, 298, 108, 44, 22, 22},
                                      {0, 330, 300, 122, 96, 134, 20}};
constexpr PausePiece kPauseList2[] = {{0, 222, 164, 188, 236, 68, 20}, {1, 298, 203, 196, 0, 32, 26},
                                      {0, 330, 208, 122, 76, 134, 20}};
constexpr PausePiece kPauseList3[] = {{0, 222, 164, 188, 236, 68, 20}, {1, 298, 203, 196, 0, 32, 26},
                                      {0, 330, 208, 122, 76, 134, 20}, {1, 303, 236, 130, 44, 22, 22},
                                      {1, 330, 238, 134, 136, 86, 20}};
constexpr PausePiece kPauseList7[] = {{1, 30, 398, 130, 44, 22, 22}, {1, 54, 400, 134, 136, 86, 20}};
struct PauseList
{
    int index;
    const PausePiece *pieces;
    size_t count;
};
constexpr PauseList kPauseListsPal[] = {{0, kPauseList0, std::size(kPauseList0)},
                                        {1, kPauseList1, std::size(kPauseList1)},
                                        {2, kPauseList2, std::size(kPauseList2)},
                                        {3, kPauseList3, std::size(kPauseList3)},
                                        {7, kPauseList7, std::size(kPauseList7)}};
PS2Runtime::RecompiledFunction g_originalPauseDraw = nullptr;
bool g_pausePatched = false;

void patchPauseLists(uint8_t *rdram)
{
    g_pausePatched = true;
    const uint32_t names[2] = {readWord(rdram, kPauseNameBase), readWord(rdram, kPauseNameStatus)};
    const char *expected[2] = {"b_m_base", "btl_st01"};
    for (int i = 0; i < 2; ++i)
    {
        if (!names[i] || std::strcmp(reinterpret_cast<const char *>(rdram + (names[i] & 0x1FFFFFFFu)), expected[i]) != 0)
        {
            std::fprintf(stderr, "[rg] the pause screen keeps the US pieces (no %s)\n", expected[i]);
            return;
        }
    }
    size_t pieces = 0;
    for (const PauseList &list : kPauseListsPal)
    {
        pieces += list.count + 1; // and the end, a piece with no name
    }
    const uint32_t memory = g_runtime->guestMalloc(static_cast<uint32_t>(pieces * 28u), 16u);
    if (!memory)
    {
        return;
    }
    uint32_t at = memory;
    for (const PauseList &list : kPauseListsPal)
    {
        writeWord(rdram, kPauseLists + 4u * static_cast<uint32_t>(list.index), at);
        for (size_t i = 0; i <= list.count; ++i, at += 28u)
        {
            const bool end = i == list.count;
            const PausePiece piece = end ? PausePiece{} : list.pieces[i];
            const int32_t fields[7] = {end ? 0 : static_cast<int32_t>(names[piece.texture]), piece.x, piece.y,
                                       piece.u, piece.v, piece.w, piece.h};
            for (int k = 0; k < 7; ++k)
            {
                writeWord(rdram, at + 4u * static_cast<uint32_t>(k), static_cast<uint32_t>(fields[k]));
            }
        }
    }
}

// In the US lists a face button's picture (22x22 at u 108, Square, or 130,
// Triangle, v 44 of btl_st01) stands 24 pixels before its words (":Skip"). A
// keyboard's key there, square and lighter than the console's circle, looked
// stuck to the colon: it stands as far from it as START's key does from
// ":Continue" above, 3 pixels more (the PAL lists have those 3 already).
// Written at each draw: the player may change device with the hint up.
constexpr int32_t kPauseIconGap = 24, kPauseKeyGap = 27;

void placePauseKeys(uint8_t *rdram)
{
    for (uint32_t index = 0; index < 8u; ++index)
    {
        uint32_t piece = readWord(rdram, kPauseLists + 4u * index);
        for (int guard = 0; piece != 0u && readWord(rdram, piece) != 0u && guard < 16; ++guard, piece += 28u)
        {
            const uint32_t next = piece + 28u;
            const uint32_t u = readWord(rdram, piece + 12u);
            if ((u != 108u && u != 130u) || readWord(rdram, piece + 16u) != 44u ||
                readWord(rdram, piece + 20u) != 22u || readWord(rdram, next) == 0u)
            {
                continue;
            }
            const int32_t words = static_cast<int32_t>(readWord(rdram, next + 4u));
            const int32_t gap = words - static_cast<int32_t>(readWord(rdram, piece + 4u));
            if (gap == kPauseIconGap || gap == kPauseKeyGap)
            {
                const bool key = rg::buttons::squareKeyShown(u == 108u ? rg::buttons::kSquareButton
                                                                       : rg::buttons::kTriangleButton);
                writeWord(rdram, piece + 4u,
                          static_cast<uint32_t>(words - (key ? kPauseKeyGap : kPauseIconGap)));
            }
        }
    }
}

void pauseReasonDraw(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_active && !g_pausePatched)
    {
        patchPauseLists(rdram);
    }
    if (!g_active)
    {
        placePauseKeys(rdram);
    }
    g_originalPauseDraw(rdram, ctx, runtime);
}

// The main menu's System submenu (Settings and Help, Opciones and Ayuda): its
// highlight (widget 0x1AE) and frame (0x1AF's sprites 2 to 10) come from the
// layout, wider in a European text (european.py keeps the PAL groups' room:
// 78 for Spanish against 70), but MenuMainSubSelectLayoutCb (0x294550, the
// list's callback, after which nothing else sizes them) sets the unselected
// row's background (0x1AF's sprite 0 or 1) 70 wide, the US figure, which left
// a strip of the backdrop at its right. The PAL executable sets it to the
// highlight's width, as this does after the callback (the same 70 in
// English). The UI's widgets are a list from 0x4DB1B0; a widget's sprites
// (+0x20) are 0x20 bytes each, the width an s16 at +4; the callback's a0 has
// the selected row, an s16 at +0x12.
constexpr uint32_t kMainSubSelectLayout = 0x00294550u;
constexpr uint32_t kMainMenuUi = 0x004DB1B0u;
constexpr uint16_t kSubHighlight = 0x1AEu;
constexpr uint16_t kSubRows = 0x1AFu;
constexpr uint32_t kSelectedRow = 0x12u;
constexpr uint32_t kWidgetSprites = 0x20u;
constexpr uint32_t kSpriteBytes = 0x20u;
constexpr uint32_t kSpriteWidth = 0x4u;
PS2Runtime::RecompiledFunction g_originalSubLayout = nullptr;

// The widget `id` of the UI at `ui`, or 0.
uint32_t findWidget(const uint8_t *rdram, uint32_t ui, uint16_t id)
{
    uint32_t node = readWord(rdram, ui);
    for (int guard = 0; node != 0u && guard < 4096; ++guard)
    {
        const uint32_t widget = readWord(rdram, node);
        if (widget == 0u)
        {
            return 0u;
        }
        uint16_t widgetId = 0u;
        std::memcpy(&widgetId, rdram + (widget & 0x1FFFFFFFu), sizeof(widgetId));
        if (widgetId == id)
        {
            return widget;
        }
        node = readWord(rdram, node + 8u);
    }
    return 0u;
}

void afterSubLayout(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t list)
{
    if (europeanColumn() < 0)
    {
        return;
    }
    const uint32_t highlight = findWidget(rdram, kMainMenuUi, kSubHighlight);
    const uint32_t rows = findWidget(rdram, kMainMenuUi, kSubRows);
    const uint32_t highlightSprites = highlight ? readWord(rdram, highlight + kWidgetSprites) : 0u;
    const uint32_t rowSprites = rows ? readWord(rdram, rows + kWidgetSprites) : 0u;
    if (list == 0u || highlightSprites == 0u || rowSprites == 0u)
    {
        return;
    }
    int16_t width = 0, selected = 0;
    std::memcpy(&width, rdram + ((highlightSprites + kSpriteWidth) & 0x1FFFFFFFu), sizeof(width));
    std::memcpy(&selected, rdram + ((list + kSelectedRow) & 0x1FFFFFFFu), sizeof(selected));
    if (width <= 0)
    {
        return;
    }
    for (int16_t row = 0; row < 2; ++row)
    {
        const uint32_t at = (rowSprites + static_cast<uint32_t>(row) * kSpriteBytes + kSpriteWidth) & 0x1FFFFFFFu;
        int16_t rowWidth = 0;
        std::memcpy(&rowWidth, rdram + at, sizeof(rowWidth));
        if (row != selected && rowWidth != 0)
        {
            std::memcpy(rdram + at, &width, sizeof(width));
        }
    }
}

// These fix-ups run once the hooked original has returned to its caller
// (rg::hooks::callThen): a scheduler checkpoint may stop it at any of its
// calls, and the run loop then finishes it past the hook. In English the
// hooks only call the original.
void mainSubSelectLayout(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (europeanColumn() < 0)
    {
        g_originalSubLayout(rdram, ctx, runtime);
        return;
    }
    rg::hooks::callThen(g_originalSubLayout, rdram, ctx, runtime, &afterSubLayout, getRegU32(ctx, 4));
}

// Lists the US code sizes once, for English, and the PAL executable per
// language from tables of its own (read from SCES-54552; its columns are
// English, Spanish, French, Italian, German). In a European text they take
// the PAL widths, as that executable sets them; in English they stay.
// Indexed by our languages' order (French, German, Spanish, Italian).
int16_t readHalf(const uint8_t *rdram, uint32_t address)
{
    int16_t value = 0;
    std::memcpy(&value, rdram + (address & 0x1FFFFFFFu), sizeof(value));
    return value;
}

void writeHalf(uint8_t *rdram, uint32_t address, int16_t value)
{
    std::memcpy(rdram + (address & 0x1FFFFFFFu), &value, sizeof(value));
}

// The item commands' lists (Use, Equip, Discard...), six of them: their
// frame (MenuItemCmdFrameResize, 0x2A5750), rows and highlight
// (MenuItemCmdSetRowHighlight, 0x2A1800), labels (0x2A6060, 0x2A5BD0), the
// count panel under them (0x2A53F0) and their place (0x2A4620) all read a
// list's width from {s16 rows, s16 width} x6 at 0x450DD0, nothing else
// does, and the table is never loaded again; the PAL one (0x46E9D0) has a
// width per language. Written once, before any menu opens.
constexpr uint32_t kItemCmdTable = 0x00450DD0u;
constexpr int16_t kItemCmdUs[6] = {80, 74, 64, 78, 94, 86};
constexpr int16_t kItemCmdWidths[6][4] = {
    {82, 84, 82, 78}, {72, 88, 78, 82}, {58, 74, 78, 68}, {74, 72, 78, 70}, {100, 98, 98, 82}, {82, 90, 94, 76},
};
bool g_itemCommandsPatched = false;

void patchItemCommands(uint8_t *rdram)
{
    const int column = europeanColumn();
    if (g_itemCommandsPatched || column < 0)
    {
        return;
    }
    g_itemCommandsPatched = true;
    for (uint32_t list = 0; list < 6u; ++list)
    {
        if (readHalf(rdram, kItemCmdTable + 4u * list + 2u) != kItemCmdUs[list])
        {
            std::fprintf(stderr, "[rg] the item commands keep the US widths (not the table expected)\n");
            return;
        }
    }
    for (uint32_t list = 0; list < 6u; ++list)
    {
        writeHalf(rdram, kItemCmdTable + 4u * list + 2u, kItemCmdWidths[list][column]);
    }
}

// A party member's commands: a list of four rows (widget 0x11A) or of three
// (0x119), 124 and 84 wide in the US code, PAL's 0x48D530 and 0x48D540 per
// language. MenuPartyMemberCmdOpenState (0x2B99F0) writes the list's frame
// into its sprites (offsets from the first: the rows' width W+14, the
// middle's width W, W+12 for the right-hand pieces (the x of some, the width
// of others), the right edge's x W+17) and centres the
// labels at W/2+11 (its UiLayoutStringGlyphs calls); MenuPartyCmdListHighlight
// (0x29C440) sets the unselected rows and the highlight (widget 0x118's first
// sprite) W+14 wide. The open state's UI is the one at 0x482360, the
// highlight's its menu's (a0) at +0x4C4, as each reads it. After each, the
// language's W where the US one is.
constexpr uint32_t kMenuUi = 0x00482360u;
constexpr uint32_t kPartyCmdOpen = 0x002B99F0u;
constexpr uint32_t kPartyCmdHighlight = 0x0029C440u;
constexpr uint32_t kPartyCmdMenuUi = 0x4C4u;
constexpr uint16_t kPartyCmdHighlightWidget = 0x118u;
struct PartyList
{
    uint16_t id;
    int16_t us;
    int16_t widths[4];
    uint32_t rows[4];
    uint32_t middles[2];
    uint32_t corners[5];
    uint32_t edge;
};
constexpr PartyList kPartyLists[] = {
    {0x11Au, 124, {102, 140, 88, 100}, {0x4u, 0x24u, 0x44u, 0x64u}, {0xA4u, 0x144u},
     {0xC0u, 0x160u, 0x184u, 0x1A4u, 0x1C4u}, 0x100u},
    {0x119u, 84, {104, 140, 88, 94}, {0x4u, 0x24u, 0x44u, 0u}, {0x84u, 0x124u}, {0xA0u, 0x140u, 0x164u, 0x184u, 0u},
     0xE0u},
};
// The open state's label calls (UiLayoutStringGlyphs), by where they return.
constexpr uint32_t kPartyLabelReturns[] = {0x002B9C88u, 0x002B9CC4u, 0x002B9D00u, 0x002B9D3Cu};
PS2Runtime::RecompiledFunction g_originalPartyOpen = nullptr;
PS2Runtime::RecompiledFunction g_originalPartyHighlight = nullptr;

uint32_t widgetSprites(const uint8_t *rdram, uint32_t ui, uint16_t id)
{
    const uint32_t widget = ui ? findWidget(rdram, ui, id) : 0u;
    return widget ? readWord(rdram, widget + kWidgetSprites) : 0u;
}

// The Galaxy Map (the space menu, in the overlay NORMAL.BIN). Each of its eight
// names is a picture beside the planet's, in one widget (the word's sprite the
// second there; the first of a widget of its own for the Rose Nebula), over a
// black box of three pieces in another widget: a corner of 12, a middle 2 wide
// drawn at a scale, a corner of 12. SpaceMenuMapBuild (0x5135F0) places the word
// at an x of its own table and the box 10 to its left, the middle's scale from a
// table for the English words (0x525C00). The PAL one (0x521080) has the middle's
// width per language (0x534420), centres it on the planet's picture (its table,
// 0x534360, has the US sizes) and starts the word there, the box 12 to its left.
// The question at the left ("Where to?") is in a window of nine pieces, the
// middle ones 10 wide at a scale: 14 in SpaceMenuPanelsLayout (0x514270), per
// language in the PAL one (0x521D10, its table at 0x534340).
// SpaceMenuSelectionRefresh sizes the chosen planet's box from these sprites, so
// it follows. In a European text, after each, what the PAL code has, where the US
// values are.
constexpr uint32_t kSpaceMapBuild = 0x005135F0u;
constexpr uint32_t kSpacePanelsLayout = 0x00514270u;
constexpr uint32_t kSpriteScaleX = 0x10u;
constexpr int16_t kMapBoxCorner = 12;
struct MapName
{
    uint16_t box;       // the box's widget
    uint16_t word;      // the word's
    uint32_t sprite;    // which of its sprites
    int16_t planet;     // the planet's picture's width
    int16_t usX;        // the word's x in the US table
    int16_t usScale;    // the box's middle's scale there
    int16_t widths[4];  // the middle's width in the PAL languages
};
constexpr MapName kMapNames[] = {
    {9, 10, 1, 48, 10, 12, {30, 30, 30, 30}},
    {12, 13, 1, 60, 10, 19, {42, 42, 42, 42}},
    {15, 16, 1, 60, 8, 18, {42, 42, 42, 42}},
    {18, 19, 1, 76, 21, 16, {38, 38, 38, 38}},
    {21, 22, 1, 76, 11, 24, {52, 52, 52, 52}},
    {24, 25, 1, 100, 22, 28, {90, 68, 78, 82}},    // the Ghost Ship
    {27, 29, 0, 128, 29, 32, {100, 64, 94, 68}},   // the Rose Nebula
    {45, 46, 1, 56, 8, 17, {38, 38, 38, 38}},
};
constexpr uint16_t kMapQuestion = 0x21u;
constexpr int16_t kMapQuestionUs = 14;
constexpr int16_t kMapQuestionScales[4] = {16, 14, 17, 17};
constexpr int16_t kMapQuestionPiece = 10;
PS2Runtime::RecompiledFunction g_originalSpaceMapBuild = nullptr;
PS2Runtime::RecompiledFunction g_originalSpacePanels = nullptr;

float readFloat(const uint8_t *rdram, uint32_t address)
{
    float value = 0.0f;
    std::memcpy(&value, rdram + (address & 0x1FFFFFFFu), sizeof(value));
    return value;
}

void writeFloat(uint8_t *rdram, uint32_t address, float value)
{
    std::memcpy(rdram + (address & 0x1FFFFFFFu), &value, sizeof(value));
}

void afterSpaceMapBuild(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t ui)
{
    const int column = europeanColumn();
    if (column < 0)
    {
        return;
    }
    for (const MapName &name : kMapNames)
    {
        const uint32_t box = widgetSprites(rdram, ui, name.box);
        const uint32_t word = widgetSprites(rdram, ui, name.word);
        if (box == 0u || word == 0u)
        {
            continue;
        }
        const uint32_t middle = box + kSpriteBytes;
        const uint32_t right = middle + kSpriteBytes;
        const uint32_t wordX = word + name.sprite * kSpriteBytes;
        if (readHalf(rdram, box) != name.usX - 10 || readFloat(rdram, middle + kSpriteScaleX) != name.usScale)
        {
            continue;
        }
        const int16_t width = name.widths[column];
        const int16_t x = static_cast<int16_t>((name.planet - width) / 2);
        // The layouts' -1 is a place left to the code, so the PAL code never writes it.
        const int16_t left = x - kMapBoxCorner == -1 ? 0 : static_cast<int16_t>(x - kMapBoxCorner);
        const int16_t middleX = left + kMapBoxCorner == -1 ? -2 : static_cast<int16_t>(left + kMapBoxCorner);
        writeHalf(rdram, box, left);
        writeHalf(rdram, middle, middleX);
        writeFloat(rdram, middle + kSpriteScaleX, static_cast<float>(width / 2));
        writeHalf(rdram, right, static_cast<int16_t>(left + kMapBoxCorner + width));
        // A place not named yet has its question mark's x here instead.
        if (readHalf(rdram, wordX) == name.usX)
        {
            writeHalf(rdram, wordX, x);
        }
    }
}

void afterSpacePanels(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t ui)
{
    const int column = europeanColumn();
    const uint32_t sprites = column < 0 ? 0u : widgetSprites(rdram, ui, kMapQuestion);
    if (sprites == 0u)
    {
        return;
    }
    const int16_t scale = kMapQuestionScales[column];
    for (uint32_t row = 0; row < 3u; ++row)
    {
        const uint32_t middle = sprites + (3u + row) * kSpriteBytes;
        const uint32_t right = sprites + (6u + row) * kSpriteBytes;
        if (readFloat(rdram, middle + kSpriteScaleX) != kMapQuestionUs)
        {
            return;
        }
        writeFloat(rdram, middle + kSpriteScaleX, scale);
        writeHalf(rdram, right,
                  static_cast<int16_t>(readHalf(rdram, right) + (scale - kMapQuestionUs) * kMapQuestionPiece));
    }
}

void spaceMapBuild(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (europeanColumn() < 0)
    {
        g_originalSpaceMapBuild(rdram, ctx, runtime);
        return;
    }
    rg::hooks::callThen(g_originalSpaceMapBuild, rdram, ctx, runtime, &afterSpaceMapBuild, getRegU32(ctx, 4));
}

void spacePanels(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (europeanColumn() < 0)
    {
        g_originalSpacePanels(rdram, ctx, runtime);
        return;
    }
    rg::hooks::callThen(g_originalSpacePanels, rdram, ctx, runtime, &afterSpacePanels, getRegU32(ctx, 4));
}

// A widget's sub-items (numbers and the like), 0x20 bytes each, x an s16 at +0.
constexpr uint32_t kWidgetSubItems = 0x24u;

uint32_t widgetSubItems(const uint8_t *rdram, uint32_t ui, uint16_t id)
{
    const uint32_t widget = ui ? findWidget(rdram, ui, id) : 0u;
    return widget ? readWord(rdram, widget + kWidgetSubItems) : 0u;
}

void afterPartyOpen(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t)
{
    const int column = europeanColumn();
    if (column < 0)
    {
        return;
    }
    const uint32_t ui = readWord(rdram, kMenuUi);
    for (const PartyList &list : kPartyLists)
    {
        const uint32_t sprites = widgetSprites(rdram, ui, list.id);
        // The frame as the US code has just written it.
        if (sprites == 0u || readHalf(rdram, sprites + list.edge) != list.us + 17)
        {
            continue;
        }
        const int16_t width = list.widths[column];
        for (const uint32_t row : list.rows)
        {
            if (row != 0u && readHalf(rdram, sprites + row) == list.us + 14)
            {
                writeHalf(rdram, sprites + row, static_cast<int16_t>(width + 14));
            }
        }
        for (const uint32_t middle : list.middles)
        {
            writeHalf(rdram, sprites + middle, width);
        }
        for (const uint32_t corner : list.corners)
        {
            if (corner != 0u)
            {
                writeHalf(rdram, sprites + corner, static_cast<int16_t>(width + 12));
            }
        }
        writeHalf(rdram, sprites + list.edge, static_cast<int16_t>(width + 17));
    }
}

void partyCmdOpen(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (europeanColumn() < 0)
    {
        g_originalPartyOpen(rdram, ctx, runtime);
        return;
    }
    rg::hooks::callThen(g_originalPartyOpen, rdram, ctx, runtime, &afterPartyOpen, 0u);
}

// `data`: the highlight's menu, with its low bit set for the four-row list
// (the game's ids are 0x11A and 0x119, from its table at 0x4614C0).
void afterPartyHighlight(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t data)
{
    const int column = europeanColumn();
    if (column < 0)
    {
        return;
    }
    const PartyList &list = (data & 1u) ? kPartyLists[0] : kPartyLists[1];
    const uint16_t id = list.id;
    const uint32_t ui = readWord(rdram, (data & ~1u) + kPartyCmdMenuUi);
    const int16_t width = static_cast<int16_t>(list.widths[column] + 14);
    if (const uint32_t sprites = widgetSprites(rdram, ui, id))
    {
        for (uint32_t row = 0; row < 4u; ++row)
        {
            const uint32_t at = sprites + row * kSpriteBytes + kSpriteWidth;
            if (readHalf(rdram, at) == list.us + 14)
            {
                writeHalf(rdram, at, width);
            }
        }
    }
    if (const uint32_t sprites = widgetSprites(rdram, ui, kPartyCmdHighlightWidget);
        sprites != 0u && readHalf(rdram, sprites + kSpriteWidth) == list.us + 14)
    {
        writeHalf(rdram, sprites + kSpriteWidth, width);
    }
}

void partyCmdHighlight(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t menu = getRegU32(ctx, 4);
    const uint16_t id = static_cast<uint16_t>(getRegU32(ctx, 5));
    if (europeanColumn() < 0 || menu == 0u || (menu & 1u) != 0u ||
        (id != kPartyLists[0].id && id != kPartyLists[1].id))
    {
        g_originalPartyHighlight(rdram, ctx, runtime);
        return;
    }
    rg::hooks::callThen(g_originalPartyHighlight, rdram, ctx, runtime, &afterPartyHighlight,
                        menu | (id == kPartyLists[0].id ? 1u : 0u));
}

// An item's description (MenuItemInfoPopupLayout, 0x289F30) shows a weapon's
// kind as a 22x22 cell of gaiji2, picked from {s16 kind, u, v} x13 at
// 0x461060, read only there: the main weapon's "M", the sub weapon's "S".
// The PAL executable has a table per language (0x46E580): "P" in French,
// Spanish and Italian, "H" and "Z" in German. The European font pack
// carries PAL's gaiji2, which has those cells (the US one is blank there):
// only with that pack in the text. Written once, like the item commands;
// the caller holds g_mutex, the text's index loaded.
constexpr uint32_t kItemKindIcons = 0x00461060u;
struct KindIcon
{
    int16_t kind, u, v;
};
constexpr KindIcon kKindIconsUs[2] = {{0, 66, 126}, {1, 88, 126}};
constexpr KindIcon kKindIcons[2][4] = {
    {{0, 110, 82}, {0, 110, 104}, {0, 110, 82}, {0, 110, 82}},
    {{1, 88, 126}, {1, 110, 126}, {1, 88, 126}, {1, 88, 126}},
};
bool g_kindIconsPatched = false;

void patchItemKindIcons(uint8_t *rdram)
{
    const int column = europeanColumn();
    if (g_kindIconsPatched || column < 0)
    {
        return;
    }
    g_kindIconsPatched = true;
    std::string font = "meswin\\fontset_main_" + upperCode() + ".pak";
    std::transform(font.begin(), font.end(), font.begin(), [](unsigned char c) { return std::tolower(c); });
    if (g_text.files.count(font) == 0u)
    {
        std::fprintf(stderr, "[rg] the weapons' kind icons stay M and S (no European font in the text)\n");
        return;
    }
    for (uint32_t entry = 0; entry < 2u; ++entry)
    {
        const uint32_t at = kItemKindIcons + 6u * entry;
        const KindIcon &us = kKindIconsUs[entry];
        if (readHalf(rdram, at) != us.kind || readHalf(rdram, at + 2u) != us.u || readHalf(rdram, at + 4u) != us.v)
        {
            std::fprintf(stderr, "[rg] the weapons' kind icons stay M and S (not the table expected)\n");
            return;
        }
    }
    for (uint32_t entry = 0; entry < 2u; ++entry)
    {
        const uint32_t at = kItemKindIcons + 6u * entry;
        writeHalf(rdram, at + 2u, kKindIcons[entry][column].u);
        writeHalf(rdram, at + 4u, kKindIcons[entry][column].v);
    }
}

// The item menu's Rare Items tab: once the story is far enough (the flag
// MenuItemTabsAvailUpdate, 0x2B0070, reads), the "Ancient Key Pieces"
// heading shows, a picture 256 wide (widget 0x6D's sprite 0x11, in the UI at
// 0x482360) with the word at its left. The layout puts it at x 210, which
// centres the English word (132 wide) on 276; the PAL executable sets x to
// 276 - half the language's word (0x46EAA0: 160, 160, 116, 138 for Spanish,
// French, Italian, German). As it, after the original.
constexpr uint32_t kItemTabsUpdate = 0x002B0070u;
constexpr uint16_t kItemTabsWidget = 0x6Du;
constexpr uint32_t kKeyPiecesSprite = 0x11u;
constexpr int16_t kKeyPiecesUsX = 210;
constexpr int16_t kKeyPiecesWidth = 0x100;
constexpr int16_t kKeyPiecesX[4] = {196, 207, 196, 218};
PS2Runtime::RecompiledFunction g_originalItemTabs = nullptr;

void afterItemTabs(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t)
{
    const int column = europeanColumn();
    const uint32_t sprites = column < 0 ? 0u : widgetSprites(rdram, readWord(rdram, kMenuUi), kItemTabsWidget);
    if (sprites == 0u)
    {
        return;
    }
    const uint32_t sprite = sprites + kKeyPiecesSprite * kSpriteBytes;
    if (readHalf(rdram, sprite + kSpriteWidth) == kKeyPiecesWidth && readHalf(rdram, sprite) == kKeyPiecesUsX)
    {
        writeHalf(rdram, sprite, kKeyPiecesX[column]);
    }
}

void itemTabsUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (europeanColumn() < 0)
    {
        g_originalItemTabs(rdram, ctx, runtime);
        return;
    }
    rg::hooks::callThen(g_originalItemTabs, rdram, ctx, runtime, &afterItemTabs, 0u);
}

// The "Open Revelation Flow spaces" list (Items > an item > Revelation, and
// the transporter's): a title window and a list window, both as wide as the
// title plus 40 (UiWindowFitToText, 0x28D0C0, centred in a box), then a row
// per member with its name, "Available" or "None", an icon and a count
// (MenuPartyItemSkillListLayoutMaybe, 0x2A2EE0). The US code leaves the
// title bar (238), the highlight bar (200 between its caps) and the icons
// (row + 160) where a window 246 wide has them. The PAL executable gives
// the windows a minimum width per language (0x46EAD8), sizes the title bar
// W - 8 and the highlight W - 46, and puts the icons at its own offset
// (0x46EA28), the counts 24 after. As it, after each original: a window
// narrower than the minimum is laid out again at that width about the same
// centre, then the list's pieces follow its width.
constexpr uint32_t kWindowFit = 0x0028D0C0u;
constexpr uint32_t kRevelationFitReturns[] = {0x002A6C40u, 0x002A6C54u, 0x0037C6D4u, 0x0037C6E8u};
constexpr uint32_t kFitSprite = 0x0u; // the window's first sprite, as the fit is called
constexpr int kRevelationMinWidth[4] = {265, 260, 270, 265};
constexpr uint32_t kSkillLayout = 0x002A2EE0u;
constexpr uint32_t kSkillLayoutMain = 0x002A6DA8u;
constexpr uint32_t kSkillLayoutTransporter = 0x0037C83Cu;
struct RevelationIds
{
    uint16_t list, highlight, icons, counts, titleBar;
};
constexpr RevelationIds kRevelationMain = {0x9Cu, 0x9Fu, 0x9Du, 0x9Eu, 0x9Au};
constexpr RevelationIds kRevelationTransporter = {0x761Au, 0x761Du, 0x761Bu, 0x761Cu, 0x7618u};
constexpr int kRevelationIconOffset[4] = {178, 170, 190, 175};
constexpr int kRevelationUsIcon = 0xC0;  // from the window's left: row 32 + 160
constexpr int kRevelationUsCount = 0xD8; // row 32 + 184
constexpr int kRevelationIconWidth = 0x1C;
constexpr int16_t kRevelationUsHighlight = 200;
constexpr int16_t kRevelationUsTitleBar = 238;
PS2Runtime::RecompiledFunction g_originalWindowFit = nullptr;
PS2Runtime::RecompiledFunction g_originalSkillLayout = nullptr;

// `first`: the window's first sprite (the fit's thirteen follow it). Both
// windows are centred in a box (the fit's mode 4), so the new width keeps
// the centre. The text the fit also places is the list's, which its caller
// empties right after.
void afterRevelationFit(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t first)
{
    const int column = europeanColumn();
    if (column < 0 || first == 0u)
    {
        return;
    }
    auto sprite = [first](uint32_t index) { return first + index * kSpriteBytes; };
    const int16_t middle = readHalf(rdram, sprite(8) + kSpriteWidth);
    const int width = middle + 32;
    const int minimum = kRevelationMinWidth[column];
    if (middle <= 0 || width >= minimum)
    {
        return;
    }
    // The fit's x is the box's centre less half the width.
    const int x = readHalf(rdram, sprite(5)) + width / 2 - minimum / 2;
    const int inner = minimum - 32;
    const int16_t left = static_cast<int16_t>(x);
    const int16_t right = static_cast<int16_t>(x + 16 + inner);
    for (const uint32_t index : {0u, 1u, 2u, 10u, 11u, 12u})
    {
        writeHalf(rdram, sprite(index), right);
    }
    for (const uint32_t index : {3u, 5u, 6u, 7u})
    {
        writeHalf(rdram, sprite(index), left);
    }
    writeHalf(rdram, sprite(4), static_cast<int16_t>(x + 6));
    writeHalf(rdram, sprite(4) + kSpriteWidth, static_cast<int16_t>(inner + 0x15));
    for (const uint32_t index : {8u, 9u})
    {
        writeHalf(rdram, sprite(index), static_cast<int16_t>(x + 16));
        writeHalf(rdram, sprite(index) + kSpriteWidth, static_cast<int16_t>(inner));
    }
}

void windowFit(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    // Every window of the game fits through here: the four calls first.
    const uint32_t ra = getRegU32(ctx, 31);
    const bool revelation = europeanColumn() >= 0 &&
                            std::find(std::begin(kRevelationFitReturns), std::end(kRevelationFitReturns), ra) !=
                                std::end(kRevelationFitReturns);
    const uint32_t desc = revelation ? getRegU32(ctx, 4) : 0u;
    const uint32_t first = desc != 0u ? readWord(rdram, desc + kFitSprite) : 0u;
    if (first == 0u)
    {
        g_originalWindowFit(rdram, ctx, runtime);
        return;
    }
    rg::hooks::callThen(g_originalWindowFit, rdram, ctx, runtime, &afterRevelationFit, first);
}

// `data`: the layout's a0 (where the UI's address is), its low bit set in
// the transporter.
void afterRevelationList(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t data)
{
    const int column = europeanColumn();
    if (column < 0)
    {
        return;
    }
    const RevelationIds &ids = (data & 1u) ? kRevelationTransporter : kRevelationMain;
    const uint32_t ui = readWord(rdram, data & ~1u);
    const uint32_t list = widgetSprites(rdram, ui, ids.list);
    if (list == 0u)
    {
        return;
    }
    const int16_t middle = readHalf(rdram, list + 8u * kSpriteBytes + kSpriteWidth);
    const int width = middle + 32;
    const int left = readHalf(rdram, list) - middle - 16;
    const int icon = left + 32 + kRevelationIconOffset[column];
    if (const uint32_t icons = widgetSprites(rdram, ui, ids.icons))
    {
        for (uint32_t row = 0; row < 8u; ++row)
        {
            const uint32_t at = icons + row * kSpriteBytes;
            if (readHalf(rdram, at + kSpriteWidth) == kRevelationIconWidth &&
                readHalf(rdram, at) == left + kRevelationUsIcon)
            {
                writeHalf(rdram, at, static_cast<int16_t>(icon));
            }
        }
    }
    if (const uint32_t counts = widgetSubItems(rdram, ui, ids.counts))
    {
        for (uint32_t row = 0; row < 8u; ++row)
        {
            const uint32_t at = counts + row * kSpriteBytes;
            if (readHalf(rdram, at) == left + kRevelationUsCount)
            {
                writeHalf(rdram, at, static_cast<int16_t>(icon + 24));
            }
        }
    }
    if (const uint32_t bar = widgetSprites(rdram, ui, ids.highlight);
        bar != 0u && readHalf(rdram, bar + kSpriteBytes + kSpriteWidth) == kRevelationUsHighlight)
    {
        const int16_t barMiddle = static_cast<int16_t>(width - 46);
        writeHalf(rdram, bar + kSpriteBytes + kSpriteWidth, barMiddle);
        writeHalf(rdram, bar + 2u * kSpriteBytes,
                  static_cast<int16_t>(readHalf(rdram, bar + kSpriteBytes) + barMiddle));
    }
    if (const uint32_t title = widgetSprites(rdram, ui, ids.titleBar);
        title != 0u && readHalf(rdram, title + kSpriteWidth) == kRevelationUsTitleBar)
    {
        writeHalf(rdram, title + kSpriteWidth, static_cast<int16_t>(width - 8));
    }
}

void skillLayout(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    const uint32_t where = getRegU32(ctx, 4);
    const uint16_t list = static_cast<uint16_t>(getRegU32(ctx, 5));
    const bool main = ra == kSkillLayoutMain && list == kRevelationMain.list;
    const bool transporter = ra == kSkillLayoutTransporter && list == kRevelationTransporter.list;
    if (europeanColumn() < 0 || where == 0u || (where & 1u) != 0u || (!main && !transporter))
    {
        g_originalSkillLayout(rdram, ctx, runtime);
        return;
    }
    rg::hooks::callThen(g_originalSkillLayout, rdram, ctx, runtime, &afterRevelationList,
                        where | (transporter ? 1u : 0u));
}

// The main menu's weapons page heads "JASTER's Weapons" with two pictures
// (widget 0x24B: sprite 0 the name, sprite 1 the label), and tags the two
// slots "M-W" and "S-W" (widget 0x248, a letter a sprite: 0 to 2 and 3 to
// 5). MenuModelPageCharaLabelLayoutMaybe (0x359120, a0 the page, its UI at
// +0x134) puts the label after the name, at a place per character, and never
// touches the tags. The European pictures say "Armas de", "Waffen von"...,
// which the PAL executable puts first, the name after it, each sprite as wide
// as its word, and it reverses the tags in Spanish, French and Italian
// ("A-P", "A-S"). As it, after the original.
constexpr uint32_t kWeaponsHeader = 0x00359120u;
constexpr uint32_t kWeaponsPageUi = 0x134u;
constexpr uint32_t kWeaponsPageChara = 0xDAu;    // s16 ids, indexed by the byte at +0x175
constexpr uint32_t kWeaponsPageCharaAt = 0x175u;
constexpr int kWeaponsFirstChara = 0x2AF9;
constexpr uint16_t kWeaponsLabelWidget = 0x24Bu;
constexpr uint16_t kWeaponsTagWidget = 0x248u;
constexpr uint32_t kSpriteUvWidth = 0xCu;
constexpr int16_t kWeaponsLabelUsX[8] = {0x78, 0x74, 0x72, 0x75, 0x70, 0x70, 0x6D, 0x80};
constexpr int16_t kWeaponsNameWidth[8] = {64, 60, 58, 60, 58, 56, 54, 74};
constexpr int16_t kWeaponsLabelWidth[4] = {72, 84, 71, 58};
constexpr int16_t kWeaponsLabelX = 57;
constexpr int16_t kWeaponsTagLayoutX[6] = {246, 260, 268, 300, 312, 320};
constexpr int16_t kWeaponsTagLayoutWidth[6] = {14, 8, 14, 14, 8, 14};
constexpr int16_t kWeaponsTagX[2][6] = {{268, 260, 246, 322, 314, 300}, {246, 260, 268, 300, 312, 320}};
constexpr int16_t kWeaponsTagWidth[2][6] = {{13, 8, 14, 12, 8, 14}, {14, 8, 14, 12, 8, 14}};
PS2Runtime::RecompiledFunction g_originalWeaponsHeader = nullptr;

void setSpriteWidth(uint8_t *rdram, uint32_t sprite, int16_t width)
{
    writeHalf(rdram, sprite + kSpriteWidth, width);
    writeHalf(rdram, sprite + kSpriteUvWidth, width);
}

void afterWeaponsHeader(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t page)
{
    const int column = europeanColumn();
    if (column < 0)
    {
        return;
    }
    const uint8_t slot = rdram[(page + kWeaponsPageCharaAt) & 0x1FFFFFFFu];
    const int chara = readHalf(rdram, page + kWeaponsPageChara + 2u * slot) - kWeaponsFirstChara;
    const uint32_t ui = readWord(rdram, page + kWeaponsPageUi);
    const uint32_t label = widgetSprites(rdram, ui, kWeaponsLabelWidget);
    if (chara < 0 || chara >= 8 || label == 0u)
    {
        return;
    }
    // The label where the US code has just put it (a place per character).
    const uint32_t name = label, word = label + kSpriteBytes;
    if (std::find(std::begin(kWeaponsLabelUsX), std::end(kWeaponsLabelUsX), readHalf(rdram, word)) !=
        std::end(kWeaponsLabelUsX))
    {
        const int16_t labelWidth = kWeaponsLabelWidth[column];
        writeHalf(rdram, word, kWeaponsLabelX);
        setSpriteWidth(rdram, word, labelWidth);
        writeHalf(rdram, name, static_cast<int16_t>(kWeaponsLabelX + labelWidth + 1));
        setSpriteWidth(rdram, name, kWeaponsNameWidth[chara]);
    }
    // The tags as the layout has them (nothing else moves them), else as
    // they were left here.
    const uint32_t tags = widgetSprites(rdram, ui, kWeaponsTagWidget);
    if (tags == 0u)
    {
        return;
    }
    for (uint32_t letter = 0; letter < 6u; ++letter)
    {
        const uint32_t sprite = tags + letter * kSpriteBytes;
        if (readHalf(rdram, sprite) != kWeaponsTagLayoutX[letter] ||
            readHalf(rdram, sprite + kSpriteWidth) != kWeaponsTagLayoutWidth[letter])
        {
            return;
        }
    }
    const int order = column == 1 ? 1 : 0; // German keeps "H-W" and "Z-W"
    for (uint32_t letter = 0; letter < 6u; ++letter)
    {
        const uint32_t sprite = tags + letter * kSpriteBytes;
        writeHalf(rdram, sprite, kWeaponsTagX[order][letter]);
        setSpriteWidth(rdram, sprite, kWeaponsTagWidth[order][letter]);
    }
}

// The Attack Chain (the button presses some abilities ask for) shows "PUSH!!",
// the hits with a "Hits" label at the bottom right and the damage at the
// bottom left, pictures of chn\common.pac. A European text carries the PAL
// pack's picture of its language (european.py), longer words ("Golpes",
// "Treffer"), and the PAL executable draws the label and the count further
// left by an offset per language (0x471970). As it, on the x (f12) of those
// draws in AttackChainDraw (0x380660), told by where they return. In a wide
// frame (IsWidescreen, 0x1C6AB0: the game's flag at 0x481638 or our wide
// mode) the game draws the chain 0.75 as wide and places it so; the offset
// shrinks with it.
constexpr uint32_t kSpriteAnchorBL = 0x00383860u;
constexpr uint32_t kGameWidescreen = 0x00481638u;
constexpr float kWideScale = 0.75f;
constexpr uint32_t kSpriteAnchorBR = 0x003836A0u;
constexpr uint32_t kChainLabelReturn = 0x00381A18u;
constexpr uint32_t kChainCountReturns[] = {0x00381C84u, 0x00381CB8u, 0x00381CF8u, 0x00381D94u};
constexpr float kChainOffset[4] = {-8.0f, -14.0f, -10.0f, -4.0f};
PS2Runtime::RecompiledFunction g_originalAnchorBL = nullptr;
PS2Runtime::RecompiledFunction g_originalAnchorBR = nullptr;

void moveChainPiece(const uint8_t *rdram, R5900Context *ctx, bool count)
{
    const int column = europeanColumn();
    if (column < 0 || !g_chainPictures.load(std::memory_order_relaxed))
    {
        return;
    }
    const uint32_t ra = getRegU32(ctx, 31);
    const bool chain = count ? std::find(std::begin(kChainCountReturns), std::end(kChainCountReturns), ra) !=
                                   std::end(kChainCountReturns)
                             : ra == kChainLabelReturn;
    if (chain)
    {
        const bool wide = rg::widescreen::wide() || readWord(rdram, kGameWidescreen) == 1u;
        ctx->f[12] += kChainOffset[column] * (wide ? kWideScale : 1.0f);
    }
}

void spriteAnchorBL(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    moveChainPiece(rdram, ctx, false);
    g_originalAnchorBL(rdram, ctx, runtime);
}

void spriteAnchorBR(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    moveChainPiece(rdram, ctx, true);
    g_originalAnchorBR(rdram, ctx, runtime);
}

// The minimap marks a shop with an "S" (MinimapDrawEntry, 0x325720: the people
// with f8 & 6), a 14x14 cut at (0, 50) of the minimap_icon picture in the map
// pack's minimap IM3. The PAL map packs' picture has the other languages'
// letters beside it, and the PAL executable cuts the language's (0x4603E0):
// M in French, G in German, T in Spanish, B in Italian. A European text carries
// that picture (european.py); MinimapLoad (0x32A240, a1 the IM3, a2 its size,
// copied whole) gets it in place of the US one, and then the sign's call to
// MinimapEmitSprite (0x324D30, t2 and t3 the cut's u and v) takes the letter.
constexpr uint32_t kMinimapLoad = 0x0032A240u;
constexpr uint32_t kMinimapEmitSprite = 0x00324D30u;
constexpr uint32_t kShopSignReturn = 0x00327074u;
constexpr uint32_t kRdramSize = 0x02000000u;
constexpr char kIconPicture[] = "minimap_icon";
constexpr size_t kTim2Head = 0x40; // the file's header and the picture's, alike in both
struct Cut
{
    int32_t u;
    int32_t v;
};
constexpr Cut kShopSignUs = {0, 50};
constexpr Cut kShopSign[4] = {{42, 50}, {42, 36}, {28, 50}, {14, 50}};
PS2Runtime::RecompiledFunction g_originalMinimapLoad = nullptr;
PS2Runtime::RecompiledFunction g_originalEmitSprite = nullptr;
std::vector<uint8_t> g_minimapIcon; // empty when the text has none
bool g_minimapIconRead = false;
// The minimap loaded last has the PAL picture.
std::atomic<bool> g_shopLetters{false};

const std::vector<uint8_t> &minimapIcon()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_minimapIconRead)
    {
        return g_minimapIcon;
    }
    g_minimapIconRead = true;
    const auto found = g_text.files.find(kMinimapIcon);
    if (found == g_text.files.end() || found->second.size < kTim2Head || found->second.size > 0x10000u)
    {
        return g_minimapIcon;
    }
    const std::string upper = upperCode();
    std::ifstream in(PS2Runtime::getIoPaths().cdRoot / kFolder / (upper + ".DAT"), std::ios::binary);
    std::vector<uint8_t> icon(found->second.size);
    in.seekg(static_cast<std::streamoff>(found->second.sector) * 2048);
    if (in.read(reinterpret_cast<char *>(icon.data()), static_cast<std::streamsize>(icon.size())) &&
        std::memcmp(icon.data(), "TIM2", 4) == 0)
    {
        g_minimapIcon = std::move(icon);
    }
    else
    {
        std::fprintf(stderr, "[rg] %s.DAT: the minimap's icons could not be read; the shops keep the S\n",
                     upper.c_str());
    }
    return g_minimapIcon;
}

// Puts the PAL picture over the US one in a minimap IM3 (entries of 0x40 bytes
// from 0x10, a name of 0x20, the TIM2's offset at +0x24); the headers must match.
bool swapMinimapIcon(uint8_t *rdram, uint32_t data, int32_t size)
{
    const std::vector<uint8_t> &icon = minimapIcon();
    const uint32_t at = data & 0x1FFFFFFFu;
    if (icon.empty() || size < 0x10 || at >= kRdramSize || static_cast<uint32_t>(size) > kRdramSize - at)
    {
        return false;
    }
    uint8_t *im3 = rdram + at;
    if (std::memcmp(im3, "IM3\0", 4) != 0)
    {
        return false;
    }
    uint32_t count = 0;
    std::memcpy(&count, im3 + 8, 4);
    count = std::min<uint32_t>(count, static_cast<uint32_t>(size - 0x10) / 0x40u);
    for (uint32_t i = 0; i < count; ++i)
    {
        const uint8_t *entry = im3 + 0x10 + 0x40 * i;
        if (std::memcmp(entry, kIconPicture, sizeof(kIconPicture)) != 0)
        {
            continue;
        }
        uint32_t offset = 0;
        std::memcpy(&offset, entry + 0x24, 4);
        if (offset > static_cast<uint32_t>(size) || icon.size() > static_cast<uint32_t>(size) - offset ||
            std::memcmp(im3 + offset, icon.data(), kTim2Head) != 0)
        {
            return false;
        }
        std::memcpy(im3 + offset, icon.data(), icon.size());
        return true;
    }
    return false;
}

void minimapLoad(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const bool swapped = europeanColumn() >= 0 &&
                         swapMinimapIcon(rdram, getRegU32(ctx, 5), static_cast<int32_t>(getRegU32(ctx, 6)));
    g_shopLetters.store(swapped, std::memory_order_relaxed);
    g_originalMinimapLoad(rdram, ctx, runtime);
}

void minimapEmitSprite(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const int column = europeanColumn();
    if (column >= 0 && getRegU32(ctx, 31) == kShopSignReturn && g_shopLetters.load(std::memory_order_relaxed) &&
        static_cast<int32_t>(getRegU32(ctx, 10)) == kShopSignUs.u &&
        static_cast<int32_t>(getRegU32(ctx, 11)) == kShopSignUs.v)
    {
        ctx->r[10] = _mm_set_epi64x(0, kShopSign[column].u);
        ctx->r[11] = _mm_set_epi64x(0, kShopSign[column].v);
    }
    g_originalEmitSprite(rdram, ctx, runtime);
}

// The Seventh Mystery quiz (its UI at 0x4E9550). Its title banner (widget 3,
// the picture 7mys_01) is two halves 128 wide at 128 and 256 in the PAL
// layout a European text takes, the words not centred in them; the PAL
// executable moves them when the quiz starts (SeventhMysteryQuizStart,
// 0x394ED0, a1 set the first time) to (512 - W) / 2 - O and on, W the words'
// width and O where they start (0x471EA0, 0x471E80). Its result box puts
// "Correct!" at x 60 (UiSetTextPos, 0x28F5D0, a2 the x, from
// SeventhMysteryQuizResult), where a longer word reaches the count beside
// it; the PAL executable puts it at 45 in Spanish and French (0x471E68).
constexpr uint32_t kQuizStart = 0x00394ED0u;
constexpr uint32_t kUiSetTextPos = 0x0028F5D0u;
constexpr uint32_t kQuizUi = 0x004E9550u;
constexpr uint16_t kQuizBannerWidget = 3;
constexpr int16_t kQuizBannerUsX[2] = {128, 256};
constexpr int16_t kQuizBannerHalf = 128;
constexpr int16_t kQuizBannerWords[4] = {194, 200, 178, 168};
constexpr int16_t kQuizBannerStart[4] = {12, 26, 28, 38};
constexpr uint32_t kQuizResultTextReturn = 0x0039442Cu;
constexpr int32_t kQuizResultUsX = 0x3C;
constexpr int32_t kQuizResultX[4] = {45, 60, 45, 60};
PS2Runtime::RecompiledFunction g_originalQuizStart = nullptr;
PS2Runtime::RecompiledFunction g_originalTextPos = nullptr;

void quizStart(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const int column = europeanColumn();
    const uint32_t sprites = column >= 0 && getRegU32(ctx, 5) != 0u ? widgetSprites(rdram, kQuizUi, kQuizBannerWidget)
                                                                    : 0u;
    // Only on the PAL layout's halves (the US layout's are 90 wide).
    if (sprites != 0u && readHalf(rdram, sprites) == kQuizBannerUsX[0] &&
        readHalf(rdram, sprites + kSpriteBytes) == kQuizBannerUsX[1] &&
        readHalf(rdram, sprites + kSpriteWidth) == kQuizBannerHalf)
    {
        const int16_t x = static_cast<int16_t>((512 - kQuizBannerWords[column]) / 2 - kQuizBannerStart[column]);
        writeHalf(rdram, sprites, x);
        writeHalf(rdram, sprites + kSpriteBytes, static_cast<int16_t>(x + kQuizBannerHalf));
    }
    g_originalQuizStart(rdram, ctx, runtime);
}

void uiSetTextPos(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const int column = europeanColumn();
    if (column >= 0 && getRegU32(ctx, 31) == kQuizResultTextReturn &&
        static_cast<int32_t>(getRegU32(ctx, 6)) == kQuizResultUsX)
    {
        ctx->r[6] = _mm_set_epi64x(0, kQuizResultX[column]);
    }
    g_originalTextPos(rdram, ctx, runtime);
}

void weaponsHeader(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t page = getRegU32(ctx, 4);
    if (europeanColumn() < 0 || page == 0u)
    {
        g_originalWeaponsHeader(rdram, ctx, runtime);
        return;
    }
    rg::hooks::callThen(g_originalWeaponsHeader, rdram, ctx, runtime, &afterWeaponsHeader, page);
}

// The save screens' Yes/No box (SaveMsgBoxShow, 0x376BF0, a1 the UI): the US
// code puts its two labels at fixed places in their buttons (the box's
// sprites 9 and 10, its widget id at 0x47FB04), 12 and 18 in, where "Yes"
// and "No" sit in the middle; the PAL code centres them on the buttons
// (UiSetTextCenteredX, 0x28F300, at a button's x + 26), so "Sí" or "Oui" do
// not sit to one side. As it, after the original, in a European text.
constexpr uint32_t kSaveMsgBoxShow = 0x00376BF0u;
constexpr uint32_t kUiSetTextCenteredX = 0x0028F300u;
constexpr uint32_t kSaveMsgBoxId = 0x0047FB04u;
constexpr uint32_t kButtonsFirst = 9u;
// A widget's texts (+0x28), 0x10 bytes each, x an s16 at +0.
constexpr uint32_t kWidgetTexts = 0x28u;
constexpr uint32_t kTextStride = 0x10u;
constexpr int16_t kButtonMiddle = 0x1A;
PS2Runtime::RecompiledFunction g_originalSaveMsgBox = nullptr;
PS2Runtime::RecompiledFunction g_originalCentredX = nullptr;

// UiSetTextCenteredX(ui, id, x, text), the game's own (past the hook), to
// its end.
void centreText(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t ui, uint32_t id, int32_t x,
                uint32_t text)
{
    if (!g_originalCentredX)
    {
        return;
    }
    R5900Context local = *ctx;
    local.r[4] = _mm_set_epi64x(0, static_cast<int64_t>(ui));
    local.r[5] = _mm_set_epi64x(0, static_cast<int64_t>(id));
    local.r[6] = _mm_set_epi64x(0, static_cast<int64_t>(x));
    local.r[7] = _mm_set_epi64x(0, static_cast<int64_t>(text));
    if (!rg::hooks::runToEnd(g_originalCentredX, kUiSetTextCenteredX, rdram, local, runtime))
    {
        std::fprintf(stderr, "[rg] centring a label stopped at 0x%08X\n", local.pc);
    }
}

void afterSaveMsgBox(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t ui)
{
    if (europeanColumn() < 0 || ui == 0u)
    {
        return;
    }
    const uint16_t id = static_cast<uint16_t>(readHalf(rdram, kSaveMsgBoxId));
    const uint32_t widget = findWidget(rdram, ui, id);
    const uint32_t sprites = widget ? readWord(rdram, widget + kWidgetSprites) : 0u;
    const uint32_t texts = widget ? readWord(rdram, widget + kWidgetTexts) : 0u;
    // A question: the US code has just put "Yes" 12 into its button (the
    // buttons are sized later, so their width says nothing yet).
    if (sprites == 0u || texts == 0u ||
        readHalf(rdram, texts + kTextStride) != readHalf(rdram, sprites + kButtonsFirst * kSpriteBytes) + 12)
    {
        return;
    }
    for (uint32_t label = 1u; label <= 2u; ++label)
    {
        const int16_t x = readHalf(rdram, sprites + (kButtonsFirst + label - 1u) * kSpriteBytes);
        centreText(rdram, ctx, runtime, ui, id, x + kButtonMiddle, label);
    }
}

void saveMsgBoxShow(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (europeanColumn() < 0)
    {
        g_originalSaveMsgBox(rdram, ctx, runtime);
        return;
    }
    rg::hooks::callThen(g_originalSaveMsgBox, rdram, ctx, runtime, &afterSaveMsgBox, getRegU32(ctx, 5));
}

// The battle's warning with the gauge empty (widget 0x83 of the normal
// overlay's FieldHudWidget83Open, 0x4F95B0: "You can't fight until [atg]
// recharges!" over "Guard against attacks with [r1] to recharge it!"): the US
// code centres the second line (UiSetTextCenteredX at 0xEC) and leaves the
// first where the layout puts it, made for the English line, so a longer
// European one ran out of the window's right side. After that call, the
// first line is centred at the same place. Told by where the call returns
// (0x4F962C, the overlay's) and its arguments, as other overlays use those
// addresses.
constexpr uint32_t kWarningCentreReturn = 0x004F962Cu;
constexpr uint32_t kWarningWidget = 0x83u;
constexpr uint32_t kWarningMiddle = 0xECu;

void afterWarningCentre(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t ui)
{
    if (europeanColumn() >= 0)
    {
        centreText(rdram, ctx, runtime, ui, kWarningWidget, static_cast<int32_t>(kWarningMiddle), 0u);
    }
}

void uiSetTextCenteredX(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (europeanColumn() >= 0 && getRegU32(ctx, 31) == kWarningCentreReturn &&
        (getRegU32(ctx, 5) & 0xFFFFu) == kWarningWidget && getRegU32(ctx, 6) == kWarningMiddle &&
        getRegU32(ctx, 7) == 1u)
    {
        rg::hooks::callThen(g_originalCentredX, rdram, ctx, runtime, &afterWarningCentre, getRegU32(ctx, 4));
        return;
    }
    g_originalCentredX(rdram, ctx, runtime);
}

// The shop's title says what it is doing beside "Shop": "(Buy)" or "(Sell)"
// (sprite 0 of the widget 0x19). The US picture has the two words in one row,
// and the US code picks one by its column (UiSetSpriteU), 158 in
// ShopMenuBuyListOpenState (0x50E740) and 208 in ShopMenuSellOpenState
// (0x510A30). The European pictures have one over the other, in rows 156 and
// 232, and the PAL code picks the row; the US column cut the end of
// "(Acheter)" for "(Vendre)". Here those two calls set the row instead, when
// the sprite is as wide as the European layouts have it. Told by where they
// return (the normal overlay's) and their arguments.
constexpr uint32_t kUiSetSpriteU = 0x0028F930u; // (ui, id, u, sprite)
constexpr uint32_t kShopTitleWidget = 0x19u;
constexpr int16_t kShopTitleWidth = 98;
constexpr uint32_t kSpriteV = 0xAu;
struct ShopTitle
{
    uint32_t ret;
    uint32_t us;
    int16_t row;
};
constexpr ShopTitle kShopTitles[] = {{0x0050E778u, 158u, 156}, {0x00510A68u, 208u, 232}};
PS2Runtime::RecompiledFunction g_originalSpriteU = nullptr;

void uiSetSpriteU(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t from = getRegU32(ctx, 31);
    for (const ShopTitle &title : kShopTitles)
    {
        if (from != title.ret || europeanColumn() < 0 || (getRegU32(ctx, 5) & 0xFFFFu) != kShopTitleWidget ||
            getRegU32(ctx, 6) != title.us || getRegU32(ctx, 7) != 0u)
        {
            continue;
        }
        const uint32_t sprites = widgetSprites(rdram, getRegU32(ctx, 4), kShopTitleWidget);
        if (sprites != 0u && readHalf(rdram, sprites + kSpriteWidth) == kShopTitleWidth)
        {
            writeHalf(rdram, sprites + kSpriteV, title.row);
            ctx->pc = from;
            return;
        }
    }
    g_originalSpriteU(rdram, ctx, runtime);
}

// The small words over a character in battle (DamagePopupDraw, 0x2D3240):
// five numbers a row {kind, u, v, w, h} at 0x4518D0, "Miss" (kinds 3 and 6)
// and "No Damage" (4 and 5), cut from the btl_st01 of battle_menu_fix_b.
// The European pictures have both wider and "Miss" elsewhere: the PAL
// executable's cuts (0x45F520, one table for its languages) take the US
// ones' place. The US code draws a word from the character's point to the
// right; PAL (0x2D8504) first moves it left by half its width, so the point
// ProjectToScreen (0x15D340) gives that function moves the same.
constexpr uint32_t kDamagePopupCuts = 0x004518D0u;
constexpr uint32_t kPopupCutsUs[4][5] = {
    {3, 121, 90, 31, 18}, {4, 24, 40, 66, 20}, {6, 121, 90, 31, 18}, {5, 24, 40, 66, 20}};
constexpr uint32_t kPopupCutsPal[4][5] = {
    {3, 144, 158, 56, 18}, {4, 24, 40, 84, 20}, {6, 144, 158, 56, 18}, {5, 24, 40, 84, 20}};
constexpr uint32_t kProjectToScreen = 0x0015D340u;
constexpr uint32_t kPopupProjectReturn = 0x002D344Cu;
constexpr uint32_t kPopupKind = 0x38u; // in the popup, s5 there
PS2Runtime::RecompiledFunction g_originalProject = nullptr;
bool g_popupsChecked = false;
bool g_popupsPatched = false;

void patchDamagePopups(uint8_t *rdram)
{
    // (Without the hook below the wider words would stand off their place.)
    if (g_popupsChecked || g_originalProject == nullptr || europeanColumn() < 0)
    {
        return;
    }
    g_popupsChecked = true;
    if (std::memcmp(rdram + kDamagePopupCuts, kPopupCutsUs, sizeof(kPopupCutsUs)) != 0)
    {
        std::fprintf(stderr, "[rg] the small words over a hit keep the US cuts (not the table expected)\n");
        return;
    }
    std::memcpy(rdram + kDamagePopupCuts, kPopupCutsPal, sizeof(kPopupCutsPal));
    g_popupsPatched = true;
}

// `point`: the x and y ProjectToScreen wrote, in sixteenths of a pixel. The
// US code draws nothing with that x left of the screen (0x2D34CC), where PAL
// looks at the word's right side: near that edge a word stops at it, whole.
void afterPopupProject(uint8_t *rdram, R5900Context *ctx, PS2Runtime *, uint32_t point)
{
    const uint32_t kind = readWord(rdram, getRegU32(ctx, 21) + kPopupKind);
    for (const auto &cut : kPopupCutsPal)
    {
        if (cut[0] == kind)
        {
            const int32_t x = static_cast<int32_t>(readWord(rdram, point));
            const int32_t first = (static_cast<int32_t>(getRegU32(ctx, 22)) + 1) * 16; // s6: the screen's left
            if (x >= first)
            {
                const int32_t moved = x - static_cast<int32_t>(cut[3] / 2u * 16u);
                writeWord(rdram, point, static_cast<uint32_t>(std::max(moved, first)));
            }
            return;
        }
    }
}

void projectToScreen(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_popupsPatched && getRegU32(ctx, 31) == kPopupProjectReturn)
    {
        rg::hooks::callThen(g_originalProject, rdram, ctx, runtime, &afterPopupProject, getRegU32(ctx, 4));
        return;
    }
    g_originalProject(rdram, ctx, runtime);
}

// The Insectron cage's commands (View Abilities, Feed, ... Rename; the cage
// menu's UI at 0x483308). InsectCageMenuLoadRes (0x38B280) lays out the
// list's frame (widget 0x7562, six rows) and the frame of resource 0x7558
// 162 wide (UiLayoutWindowFrame, 0x28B8E0, a1 the width), and sizes widget
// 0x756C's frame the same (UiWindowFrameSetSize, 0x388380, a1);
// InsectCageMenuSetCursorTarget (0x389790) sets the unselected rows and the
// highlight 152 wide (UiSetSpriteW, 0x28FBF0, a2). The PAL executable takes
// that width from a table per language (0x4719C0: the longest command in the
// system font and some room, 162 in English) and the rows and highlight 10
// less: German "Weiteren Käfig prüfen" ran past the US frame, French and
// Italian had room to spare. As it, on those calls, told by where they return.
constexpr uint32_t kUiLayoutWindowFrame = 0x0028B8E0u;
constexpr uint32_t kUiWindowFrameSetSize = 0x00388380u;
constexpr uint32_t kUiSetSpriteW = 0x0028FBF0u;
constexpr uint32_t kCageFrameReturns[] = {0x0038B754u, 0x0038B774u};
constexpr uint32_t kCageBoxReturn = 0x0038B7F0u;
constexpr uint32_t kCageRowReturns[] = {0x0038992Cu, 0x00389958u};
constexpr int32_t kCageListUs = 0xA2;
constexpr int32_t kCageRowInset = 10;
constexpr int32_t kCageList[4] = {142, 170, 168, 124};
PS2Runtime::RecompiledFunction g_originalWindowFrame = nullptr;
PS2Runtime::RecompiledFunction g_originalFrameSize = nullptr;
PS2Runtime::RecompiledFunction g_originalSpriteW = nullptr;

void setArg(R5900Context *ctx, int reg, int32_t value)
{
    ctx->r[reg] = _mm_set_epi64x(0, static_cast<int64_t>(value));
}

void uiLayoutWindowFrame(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const int column = europeanColumn();
    const uint32_t from = getRegU32(ctx, 31);
    if (column >= 0 && static_cast<int32_t>(getRegU32(ctx, 5)) == kCageListUs &&
        std::find(std::begin(kCageFrameReturns), std::end(kCageFrameReturns), from) != std::end(kCageFrameReturns))
    {
        setArg(ctx, 5, kCageList[column]);
    }
    g_originalWindowFrame(rdram, ctx, runtime);
}

void uiWindowFrameSetSize(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const int column = europeanColumn();
    if (column >= 0 && getRegU32(ctx, 31) == kCageBoxReturn &&
        static_cast<int32_t>(getRegU32(ctx, 5)) == kCageListUs)
    {
        setArg(ctx, 5, kCageList[column]);
    }
    g_originalFrameSize(rdram, ctx, runtime);
}

void uiSetSpriteW(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const int column = europeanColumn();
    const uint32_t from = getRegU32(ctx, 31);
    if (column >= 0 && static_cast<int32_t>(getRegU32(ctx, 6)) == kCageListUs - kCageRowInset &&
        std::find(std::begin(kCageRowReturns), std::end(kCageRowReturns), from) != std::end(kCageRowReturns))
    {
        setArg(ctx, 6, kCageList[column] - kCageRowInset);
    }
    g_originalSpriteW(rdram, ctx, runtime);
}

// The text entry (the cage's Rename, the game's only one: InsectCageMenuRename
// opens it in mode 1, TextEntrySetMode at 0x436450). Its letters stand in
// cells 21 wide: the palette's text style (TextEntryPaletteTextStyle,
// 0x433490: TextStyleSetFixedCell, 0x26F0E0, a1 the width) and the grid
// cursor's step (TextEntrySetMode: an s16 at +8 of the palette's entry, tag
// 0x6D61, in the list at the entry's +4); the PAL executable has 20 in
// Spanish (0x476F60). The commands at the grid's right (widgets 8, 9 and 10:
// Delete and Confirm in mode 1) stand at x 410, put there by
// TextEntrySetupState (0x4359F0) on its first call (a1 set), where German
// "Bestätigen" ran past the window; the PAL code measures the labels
// (UiGetWidgetTextWidth, 0x28F400; in modes 1 and 3 those of widgets 8 and 9)
// and puts the three at 468 less the widest, 410 at most, and moves the grid
// cursor on that column (18) by that x less 18 cells and 32, which keeps it
// beside them with Spanish's narrower cells too (TextEntryPaletteCursorBob,
// 0x433DC0: UiMoveWidgetUniform, 0x290F50, a2 the x, s0 the cursor's place,
// its column an s16 at +0x10). As it, with the step the palette really holds
// (TextEntrySetMode runs first). The PAL code moves the labels in the other
// modes too (measuring both words of Upper/Lower as well); nothing in the game
// opens those, so they keep 410 here, the cursor beside them.
constexpr uint32_t kTextStyleSetFixedCell = 0x0026F0E0u;
constexpr uint32_t kPaletteCellReturn = 0x004334D8u;
constexpr uint32_t kTextEntrySetMode = 0x00436450u;
constexpr uint32_t kTextEntrySetupState = 0x004359F0u;
constexpr uint32_t kUiMoveWidgetUniform = 0x00290F50u;
constexpr uint32_t kPaletteCursorReturn = 0x00433E70u;
constexpr uint32_t kUiGetWidgetTextWidth = 0x0028F400u;
constexpr int32_t kEntryCellUs = 21;
constexpr int32_t kEntryCell[4] = {21, 21, 20, 21};
constexpr uint32_t kEntryUi = 0x0u;
constexpr uint32_t kEntryParts = 0x4u;
constexpr uint32_t kEntryMode = 0xE0u;
constexpr uint16_t kPaletteTag = 0x6D61u;
constexpr uint32_t kPartBytes = 0x20u;
constexpr uint32_t kPartCellStep = 0x8u;
constexpr uint16_t kEntryCommands[3] = {8u, 9u, 10u};
constexpr int32_t kEntryCommandsUsX = 410;
constexpr int32_t kEntryCommandsRight = 468;
constexpr int32_t kEntryCommandColumn = 18;
constexpr int32_t kEntryColumnStart = 32;
constexpr uint32_t kCursorColumn = 0x10u;
// A widget's place, floats: UiSetWidgetPos writes x at +0x14 and +0x60.
constexpr uint32_t kWidgetX = 0x14u;
constexpr uint32_t kWidgetMoveX = 0x60u;
PS2Runtime::RecompiledFunction g_originalFixedCell = nullptr;
PS2Runtime::RecompiledFunction g_originalSetMode = nullptr;
PS2Runtime::RecompiledFunction g_originalEntrySetup = nullptr;
PS2Runtime::RecompiledFunction g_originalMoveWidget = nullptr;
PS2Runtime::RecompiledFunction g_textWidth = nullptr;
// How far the cursor on the commands' column goes from the US place, set
// with the commands' x (the game thread's only).
int32_t g_entryShift = 0;

// The text entry's part with `tag` (UiEntryListFindByTag, 0x28EA40: parts of
// 0x20 bytes from the list's +4, each a node with the tag, a u16, at its
// +0; ended by a null node), or 0.
uint32_t entryPart(const uint8_t *rdram, uint32_t entry, uint16_t tag)
{
    const uint32_t list = readWord(rdram, entry + kEntryParts);
    uint32_t part = list ? readWord(rdram, list + 4u) : 0u;
    for (int guard = 0; part != 0u && guard < 256; ++guard, part += kPartBytes)
    {
        const uint32_t node = readWord(rdram, part);
        if (node == 0u)
        {
            return 0u;
        }
        if (static_cast<uint16_t>(readHalf(rdram, node)) == tag)
        {
            return part;
        }
    }
    return 0u;
}

void textStyleSetFixedCell(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const int column = europeanColumn();
    if (column >= 0 && getRegU32(ctx, 31) == kPaletteCellReturn &&
        static_cast<int32_t>(getRegU32(ctx, 5)) == kEntryCellUs)
    {
        setArg(ctx, 5, kEntryCell[column]);
    }
    g_originalFixedCell(rdram, ctx, runtime);
}

void afterSetMode(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t entry)
{
    const int column = europeanColumn();
    const uint32_t palette = column >= 0 ? entryPart(rdram, entry, kPaletteTag) : 0u;
    if (palette != 0u && readHalf(rdram, palette + kPartCellStep) == kEntryCellUs)
    {
        writeHalf(rdram, palette + kPartCellStep, static_cast<int16_t>(kEntryCell[column]));
    }
}

void textEntrySetMode(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const int column = europeanColumn();
    const uint32_t entry = getRegU32(ctx, 4);
    if (column < 0 || entry == 0u || kEntryCell[column] == kEntryCellUs)
    {
        g_originalSetMode(rdram, ctx, runtime);
        return;
    }
    rg::hooks::callThen(g_originalSetMode, rdram, ctx, runtime, &afterSetMode, entry);
}

// UiGetWidgetTextWidth(ui, id, 0), the game's own, or -1.
int32_t widgetTextWidth(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t ui, uint32_t id)
{
    if (!g_textWidth)
    {
        return -1;
    }
    R5900Context local = *ctx;
    setArg(&local, 4, static_cast<int32_t>(ui));
    setArg(&local, 5, static_cast<int32_t>(id));
    setArg(&local, 6, 0);
    if (!rg::hooks::runToEnd(g_textWidth, kUiGetWidgetTextWidth, rdram, local, runtime))
    {
        std::fprintf(stderr, "[rg] measuring a label stopped at 0x%08X\n", local.pc);
        return -1;
    }
    return static_cast<int32_t>(getRegU32(&local, 2));
}

void afterEntrySetup(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t entry)
{
    if (europeanColumn() < 0)
    {
        return;
    }
    // The commands where the US code has just put them; when one is not, they
    // stay and the cursor keeps the US place.
    const uint32_t ui = readWord(rdram, entry + kEntryUi);
    uint32_t commands[3] = {};
    bool found = ui != 0u;
    for (size_t i = 0; found && i < std::size(kEntryCommands); ++i)
    {
        commands[i] = findWidget(rdram, ui, kEntryCommands[i]);
        found = commands[i] != 0u &&
                readFloat(rdram, commands[i] + kWidgetX) == static_cast<float>(kEntryCommandsUsX);
    }
    int32_t x = kEntryCommandsUsX;
    const int16_t mode = readHalf(rdram, entry + kEntryMode);
    if (found && (mode == 1 || mode == 3))
    {
        const int32_t first = widgetTextWidth(rdram, ctx, runtime, ui, kEntryCommands[0]);
        const int32_t second = widgetTextWidth(rdram, ctx, runtime, ui, kEntryCommands[1]);
        if (first >= 0 && second >= 0)
        {
            x = std::min(kEntryCommandsUsX, kEntryCommandsRight - std::max(first, second));
            for (const uint32_t command : commands)
            {
                writeFloat(rdram, command + kWidgetX, static_cast<float>(x));
                writeFloat(rdram, command + kWidgetMoveX, static_cast<float>(x));
            }
        }
    }
    // The cursor's step as the grid uses it: 21 unless the cell hooks set it.
    const uint32_t palette = entryPart(rdram, entry, kPaletteTag);
    const int16_t held = palette != 0u ? readHalf(rdram, palette + kPartCellStep) : int16_t{0};
    const int32_t step = held > 0 ? held : kEntryCellUs;
    g_entryShift = x - (kEntryCommandColumn * step + kEntryColumnStart);
}

void textEntrySetupState(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t entry = getRegU32(ctx, 4);
    if (europeanColumn() < 0 || entry == 0u || getRegU32(ctx, 5) == 0u)
    {
        g_originalEntrySetup(rdram, ctx, runtime);
        return;
    }
    g_entryShift = 0; // not the last entry's while this one is set up
    rg::hooks::callThen(g_originalEntrySetup, rdram, ctx, runtime, &afterEntrySetup, entry);
}

void uiMoveWidgetUniform(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_entryShift != 0 && europeanColumn() >= 0 && getRegU32(ctx, 31) == kPaletteCursorReturn &&
        readHalf(rdram, getRegU32(ctx, 16) + kCursorColumn) == kEntryCommandColumn)
    {
        setArg(ctx, 6, static_cast<int32_t>(getRegU32(ctx, 6)) + g_entryShift);
    }
    g_originalMoveWidget(rdram, ctx, runtime);
}

// The open state's labels, centred on the language's list (in the label
// call's a3: the US W/2+11, 73 or 53).
void centrePartyLabel(R5900Context *ctx)
{
    const int column = europeanColumn();
    const uint32_t from = getRegU32(ctx, 31);
    if (column < 0 || std::find(std::begin(kPartyLabelReturns), std::end(kPartyLabelReturns), from) ==
                          std::end(kPartyLabelReturns))
    {
        return;
    }
    const int32_t x = static_cast<int16_t>(getRegU32(ctx, 7));
    for (const PartyList &list : kPartyLists)
    {
        if (x == list.us / 2 + 11)
        {
            ctx->r[7] = _mm_set_epi64x(_mm_extract_epi64(ctx->r[7], 1),
                                       static_cast<int64_t>(list.widths[column] / 2 + 11));
            return;
        }
    }
}

void returnSize(R5900Context *ctx, uint32_t size, const char *what)
{
    std::fprintf(stderr, "[rg] %s: 0x%X blocks (the PAL size)\n", what, size);
    setReturnU32(ctx, size);
    ctx->pc = getRegU32(ctx, 31);
}

void menuResStackSize(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!g_active)
    {
        g_originalMenuResSize(rdram, ctx, runtime);
        return;
    }
    returnSize(ctx, 0x1900u, "menu resource stack");
}

void gameDataStackSize(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!g_active)
    {
        g_originalGameDataSize(rdram, ctx, runtime);
        return;
    }
    returnSize(ctx, 0x12A00u, "game data stack");
}

// ResGroupStackInit (group, parent, index, name, size): size is the fifth argument, t0.
void resGroupStackInit(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_active)
    {
        const uint32_t size = getRegU32(ctx, 8);
        for (const Resize &resize : kGroupSizes)
        {
            if (size == resize.us)
            {
                ctx->r[8] = _mm_set_epi64x(0, static_cast<int64_t>(resize.pal));
                break;
            }
        }
    }
    g_originalGroupInit(rdram, ctx, runtime);
}

} // namespace

int europeanColumn()
{
    const int language = g_language.load(std::memory_order_relaxed);
    return g_active && g_text.loaded && g_text.ok && language >= 1 && language <= 4 ? language - 1 : -1;
}

void setPreferred(int choice)
{
    g_preferred.store(choice, std::memory_order_relaxed);
}

int language()
{
    return g_language.load(std::memory_order_relaxed);
}

bool installed(int language)
{
    if (language == 0)
    {
        return true;
    }
    std::error_code ec;
    return language > 0 && language < static_cast<int>(std::size(kCodes)) &&
           std::filesystem::is_regular_file(languageIndex(kCodes[language]), ec);
}

void chooseAtBoot(uint8_t *rdram, PS2Runtime &runtime)
{
    // RG_TEXT_LANG (a developer's switch, any two letters of the game's table) over
    // the menu's choice.
    std::string wanted;
    if (const char *env = std::getenv("RG_TEXT_LANG"); env && *env)
    {
        wanted = env;
    }
    else
    {
        const int choice = g_preferred.load(std::memory_order_relaxed);
        if (choice > 0 && choice < static_cast<int>(sizeof(kCodes) / sizeof(kCodes[0])))
        {
            wanted = kCodes[choice];
        }
    }
    if (wanted.empty())
    {
        return;
    }
    for (char &c : wanted)
    {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    std::error_code ec;
    if (wanted != "EN" && !std::filesystem::exists(languageIndex(wanted), ec))
    {
        std::fprintf(stderr,
                     "[rg] the text stays English: disc/EU/%s.idx is missing (Install-European.bat makes it "
                     "from your European disc)\n",
                     wanted.c_str());
        return;
    }
    for (int i = 0; i < kLanguageTableSize; ++i)
    {
        const uint32_t text = readWord(rdram, kLanguageTable + 4u * static_cast<uint32_t>(i));
        if (text == 0)
        {
            continue;
        }
        const char *name = reinterpret_cast<const char *>(rdram + (text & 0x1FFFFFFFu));
        if (std::strncmp(name, wanted.c_str(), 2) == 0 && name[2] == '\0')
        {
            writeWord(rdram, kTextLanguage, text);
            g_code.clear();
            for (const char *p = name; *p; ++p)
            {
                g_code += static_cast<char>(std::tolower(static_cast<unsigned char>(*p)));
            }
            g_runtime = &runtime;
            g_active = g_code != "en";
            for (int choice = 1; choice < static_cast<int>(sizeof(kCodes) / sizeof(kCodes[0])); ++choice)
            {
                if (wanted == kCodes[choice])
                {
                    g_language.store(choice, std::memory_order_relaxed);
                }
            }
            std::fprintf(stderr, "[rg] text in %s\n", name);
            return;
        }
    }
    std::fprintf(stderr, "[rg] %s is not in the game's language table; the text stays English\n", wanted.c_str());
}

// A scene's dialogue: the window at a fixed place (MesWinSetStyle 1; the byte at +0x84),
// low on the screen, over the black band. The US code gives every line 26 (the font's
// 22 and 4, plus the line's own spacing, 20 s16 at +0x1D4C) and stands the text at 0.95
// of the height it leaves free, 12 lower (MesWinCalcPos, 0x2710B0; one line, 5 higher): a
// third line, which the European texts often have, starts on the picture. The PAL code
// (its MesWinSetText, 0x2742A0) takes the line's height and the shift by the text's
// count of lines, from a table its window's constructor fills (0x278DFC): 24, 24, 21
// and 19, and -5, 12, 14 and 23. Here the same, in a European text: the lines' spacing
// changed while MesWinSetText (0x2727B0) measures and lays out the text, the text's
// height (+0x56) as the PAL code has it, and the shift of three and four lines, told by
// that height. The US code finds a glyph's line, for its centring and for a choice's
// state, by dividing its y by 26: a window that centres each line (+0x1DED), one with a
// choice and one whose script set a spacing of its own keep the US lines, and a choice
// that starts later (MesWinSelectChoice, 0x271980) gives them back.
constexpr uint32_t kMesWinSetText = 0x002727B0u;
constexpr uint32_t kMesWinSetTextWithEnd = 0x002726C0u; // jumps to it (j), past its hook
constexpr uint32_t kMesWinMeasureText = 0x00272B80u; // (window, text), called by it alone
constexpr uint32_t kMesWinCalcPos = 0x002710B0u;
constexpr uint32_t kMesWinScrollOnNewline = 0x00276520u;
constexpr uint32_t kMesWinSelectChoice = 0x00271980u; // (window, choice)
constexpr uint32_t kMesWinY = 0x44u;
constexpr uint32_t kMesWinHeight = 0x56u;
constexpr uint32_t kMesWinGlyphY = 0x80u; // the last glyph drawn
constexpr uint32_t kMesWinFixed = 0x84u;
constexpr uint32_t kMesWinGlyphs = 0xC4u; // 8 bytes each, y at +4
constexpr uint32_t kMesWinGlyphsMost = 0x300; // MesWinPushChar, 0x2743C0
constexpr uint32_t kMesWinChoice = 0x1C24u; // below 0: none
constexpr uint32_t kMesWinCentred = 0x1DEDu;
constexpr uint32_t kMesWinSpacing = 0x1D4Cu;
constexpr uint32_t kMesWinSpacings = 20;
constexpr size_t kMesWinTextSize = 800;
constexpr int16_t kSceneLineUs = 26;
struct SceneText
{
    int16_t line;   // a line's height
    int16_t height; // the text's (PAL: the lines', and one or three more where they are closer than the font's 22)
    int16_t lower;  // how far below the US place for that height
};
constexpr SceneText kSceneTexts[] = {{24, 24, 0}, {24, 48, 0}, {21, 64, 2}, {19, 79, 11}};
static_assert(kSceneTexts[2].height % kSceneLineUs != 0 && kSceneTexts[3].height % kSceneLineUs != 0,
              "a US text's height would be taken for one of these");
// The window whose text is being set, and its lines (0: left as the US code has it).
uint32_t g_sceneWindow = 0;
int g_sceneLines = 0;
// The windows whose text has these lines, each with its row.
std::unordered_map<uint32_t, const SceneText *> g_sceneTexts;
PS2Runtime::RecompiledFunction g_originalMesSetText = nullptr;
PS2Runtime::RecompiledFunction g_originalMesSetTextWithEnd = nullptr;
PS2Runtime::RecompiledFunction g_originalMesMeasure = nullptr;
PS2Runtime::RecompiledFunction g_originalMesCalcPos = nullptr;
PS2Runtime::RecompiledFunction g_originalMesNewline = nullptr;
PS2Runtime::RecompiledFunction g_originalMesSelectChoice = nullptr;

bool isSceneWindow(const uint8_t *rdram, uint32_t window)
{
    return europeanColumn() >= 0 && window != 0u && rdram[(window + kMesWinFixed) & 0x1FFFFFFFu] != 0;
}

// The row of a window whose text was set here, or null.
const SceneText *sceneTextOf(const uint8_t *rdram, uint32_t window)
{
    const auto found = g_sceneTexts.find(window);
    return found != g_sceneTexts.end() && readHalf(rdram, window + kMesWinHeight) == found->second->height
               ? found->second
               : nullptr;
}

// The lines of the text's longest page, an empty last line left out, as the PAL counts.
int sceneTextLines(const char *text)
{
    int most = 0, lines = 0;
    bool open = false;
    for (size_t i = 0; i < kMesWinTextSize && text[i] != '\0'; ++i)
    {
        if (std::strncmp(text + i, "<page>", 6) == 0)
        {
            most = std::max(most, lines + (open ? 1 : 0));
            lines = 0;
            open = false;
            i += 5;
            // The next page starts after the line's end.
            while (i + 1 < kMesWinTextSize && text[i + 1] != '\0' && text[i + 1] != '\n')
            {
                ++i;
            }
            i += text[i + 1] == '\n' ? 1u : 0u;
        }
        else if (text[i] == '\n')
        {
            ++lines;
            open = false;
        }
        else
        {
            open = true;
        }
    }
    return std::max(most, lines + (open ? 1 : 0));
}

bool hasLineSpacing(const uint8_t *rdram, uint32_t window)
{
    for (uint32_t i = 0; i < kMesWinSpacings; ++i)
    {
        if (readHalf(rdram, window + kMesWinSpacing + 2u * i) != 0)
        {
            return true;
        }
    }
    return false;
}

void addLineSpacing(uint8_t *rdram, uint32_t window, int more)
{
    for (uint32_t i = 0; i < kMesWinSpacings; ++i)
    {
        const uint32_t at = window + kMesWinSpacing + 2u * i;
        writeHalf(rdram, at, static_cast<int16_t>(readHalf(rdram, at) + more));
    }
}

void mesWinMeasureText(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t window = getRegU32(ctx, 4);
    const uint32_t text = getRegU32(ctx, 5);
    if (window == g_sceneWindow && window != 0u && text != 0u && g_sceneLines == 0)
    {
        const int lines = sceneTextLines(reinterpret_cast<const char *>(rdram + (text & 0x1FFFFFFFu)));
        if (lines >= 1 && lines <= static_cast<int>(std::size(kSceneTexts)))
        {
            g_sceneLines = lines;
            addLineSpacing(rdram, window, kSceneTexts[lines - 1].line - kSceneLineUs);
        }
    }
    g_originalMesMeasure(rdram, ctx, runtime);
}

// The spacing back as it was, and nothing being set.
const SceneText *endSceneText(uint8_t *rdram)
{
    const SceneText *text = g_sceneLines > 0 ? &kSceneTexts[g_sceneLines - 1] : nullptr;
    if (text != nullptr)
    {
        addLineSpacing(rdram, g_sceneWindow, kSceneLineUs - text->line);
    }
    g_sceneWindow = 0;
    g_sceneLines = 0;
    return text;
}

void afterMesWinSetText(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t window)
{
    if (window != g_sceneWindow)
    {
        return;
    }
    if (const SceneText *text = endSceneText(rdram))
    {
        // The US height counts an empty last line, and 26 for the last one.
        writeHalf(rdram, window + kMesWinHeight, text->height);
        g_sceneTexts[window] = text;
    }
}

void setSceneText(PS2Runtime::RecompiledFunction original, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t window = getRegU32(ctx, 4);
    if (getRegU32(ctx, 5) == 0u) // no text: the game does nothing
    {
        original(rdram, ctx, runtime);
        return;
    }
    // Left by a thread that ended inside MesWinSetText.
    endSceneText(rdram);
    g_sceneTexts.erase(window);
    if (!isSceneWindow(rdram, window) || rdram[(window + kMesWinCentred) & 0x1FFFFFFFu] != 0 ||
        static_cast<int32_t>(readWord(rdram, window + kMesWinChoice)) >= 0 || hasLineSpacing(rdram, window))
    {
        original(rdram, ctx, runtime);
        return;
    }
    g_sceneWindow = window;
    rg::hooks::callThen(original, rdram, ctx, runtime, &afterMesWinSetText, window);
}

void mesWinSetText(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    setSceneText(g_originalMesSetText, rdram, ctx, runtime);
}

void mesWinSetTextWithEnd(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    setSceneText(g_originalMesSetTextWithEnd, rdram, ctx, runtime);
}

void afterMesWinCalcPos(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t window)
{
    if (const SceneText *text = sceneTextOf(rdram, window))
    {
        writeWord(rdram, window + kMesWinY, readWord(rdram, window + kMesWinY) + static_cast<uint32_t>(text->lower));
    }
}

void mesWinCalcPos(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t window = getRegU32(ctx, 4);
    const SceneText *text = sceneTextOf(rdram, window);
    if (text == nullptr || text->lower == 0 || !isSceneWindow(rdram, window))
    {
        g_originalMesCalcPos(rdram, ctx, runtime);
        return;
    }
    rg::hooks::callThen(g_originalMesCalcPos, rdram, ctx, runtime, &afterMesWinCalcPos, window);
}

void mesWinSelectChoice(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t window = getRegU32(ctx, 4);
    const SceneText *text = sceneTextOf(rdram, window);
    if (text != nullptr && static_cast<int32_t>(getRegU32(ctx, 5)) >= 0)
    {
        for (uint32_t i = 0; i < kMesWinGlyphsMost; ++i)
        {
            const uint32_t y = window + kMesWinGlyphs + 8u * i + 4u;
            writeHalf(rdram, y, static_cast<int16_t>(readHalf(rdram, y) / text->line * kSceneLineUs));
        }
        const auto lines = static_cast<int16_t>(text - kSceneTexts + 1);
        writeHalf(rdram, window + kMesWinHeight, static_cast<int16_t>(lines * kSceneLineUs));
    }
    g_originalMesSelectChoice(rdram, ctx, runtime);
}

// From a text's second page on, a new line scrolls the window when its height has no
// room for one more, in lines of 26: these texts, whose height holds every line, would
// scroll with a line to go.
void mesWinScrollOnNewline(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t window = getRegU32(ctx, 4);
    if (const SceneText *text = sceneTextOf(rdram, window))
    {
        const int32_t down = static_cast<int32_t>(readWord(rdram, window + kMesWinGlyphY) -
                                                  readWord(rdram, window + kMesWinY));
        if (text->height / text->line - (down / text->line + 1) > 0)
        {
            ctx->pc = getRegU32(ctx, 31);
            return;
        }
    }
    g_originalMesNewline(rdram, ctx, runtime);
}

struct Hook
{
    uint32_t address;
    PS2Runtime::RecompiledFunction replacement;
    PS2Runtime::RecompiledFunction &original;
};

// Hooks that only work together: all in, or none (those already in are put
// back when one cannot go in).
bool hookAll(PS2Runtime &runtime, std::initializer_list<Hook> hooks)
{
    for (const Hook *hook = hooks.begin(); hook != hooks.end(); ++hook)
    {
        if (!rg::timing::hookFunction(runtime, hook->address, hook->replacement, hook->original))
        {
            while (hook != hooks.begin())
            {
                --hook;
                runtime.replaceFunction(hook->address, hook->original);
            }
            return false;
        }
    }
    return true;
}

void install(PS2Runtime &runtime)
{
    g_runtime = &runtime;
    if (!rg::timing::hookFunction(runtime, kDirTableFindFile, &dirTableFindFile, g_original))
    {
        std::fprintf(stderr, "[rg] the text stays in English\n");
    }
    if (!rg::timing::hookFunction(runtime, kArchiveFindEntryByName, &archiveFindEntryByName, g_originalFindEntry))
    {
        std::fprintf(stderr, "[rg] the font entries keep the text language's names\n");
    }
    if (!rg::timing::hookFunction(runtime, kTextSymbolTagFind, &textSymbolTagFind, g_originalSymbolFind))
    {
        std::fprintf(stderr, "[rg] the accent tags stay as they are\n");
    }
    if (!rg::timing::hookFunction(runtime, kFontGetCharWidth, &fontGetCharWidth, g_originalCharWidth) ||
        !rg::timing::hookFunction(runtime, kFontGetGlyphWidth, &fontGetGlyphWidth, g_originalGlyphWidth))
    {
        std::fprintf(stderr, "[rg] the accents keep the width of a full-width letter\n");
    }
    if (!rg::timing::hookFunction(runtime, kFontGetCharCellSize, &fontGetCharCellSize, g_originalCellSize))
    {
        std::fprintf(stderr, "[rg] the items' names keep their wide gaps\n");
    }
    if (!rg::timing::hookFunction(runtime, kFontGetLineHeight, &fontGetLineHeight, g_originalLineHeight) ||
        !rg::timing::hookFunction(runtime, kFontGetGlyphRect, &fontGetGlyphRect, g_originalGlyphRect))
    {
        std::fprintf(stderr, "[rg] the names over people keep the US letter rows\n");
    }
    if (!rg::timing::hookFunction(runtime, kMenuResStackSize, &menuResStackSize, g_originalMenuResSize) ||
        !rg::timing::hookFunction(runtime, kGameDataStackSize, &gameDataStackSize, g_originalGameDataSize) ||
        !rg::timing::hookFunction(runtime, kResGroupStackInit, &resGroupStackInit, g_originalGroupInit))
    {
        std::fprintf(stderr, "[rg] the menus keep the US sizes (European layouts may not fit)\n");
    }
    if (!rg::timing::hookFunction(runtime, kUiSetSpriteU, &uiSetSpriteU, g_originalSpriteU))
    {
        std::fprintf(stderr, "[rg] the shop's title keeps the US places of (Buy) and (Sell)\n");
    }
    if (!rg::timing::hookFunction(runtime, kUiLayoutStringGlyphs, &uiLayoutStringGlyphs, g_originalUiLayout))
    {
        std::fprintf(stderr, "[rg] the menus' accent tags stay as they are\n");
    }
    if (!rg::timing::hookFunction(runtime, kCaptionPanelSetText, &captionPanelSetText, g_originalCaptionText))
    {
        std::fprintf(stderr, "[rg] the place names stop at their first accent\n");
    }
    if (!rg::timing::hookFunction(runtime, kMapCaptionSetGlyphSpacing, &mapCaptionSetGlyphSpacing,
                                  g_originalCaptionSpacing))
    {
        std::fprintf(stderr, "[rg] the place names keep the US glyph spacing\n");
    }
    if (!rg::timing::hookFunction(runtime, kPauseReasonDraw, &pauseReasonDraw, g_originalPauseDraw))
    {
        std::fprintf(stderr, "[rg] the pause screen keeps the US pieces\n");
    }
    if (!rg::timing::hookFunction(runtime, kMainSubSelectLayout, &mainSubSelectLayout, g_originalSubLayout))
    {
        std::fprintf(stderr, "[rg] the main menu's System list keeps the US rows' width\n");
    }
    if (!rg::timing::hookFunction(runtime, kPartyCmdOpen, &partyCmdOpen, g_originalPartyOpen) ||
        !rg::timing::hookFunction(runtime, kPartyCmdHighlight, &partyCmdHighlight, g_originalPartyHighlight))
    {
        std::fprintf(stderr, "[rg] a party member's commands keep the US widths\n");
    }
    if (!rg::timing::hookFunction(runtime, kItemTabsUpdate, &itemTabsUpdate, g_originalItemTabs))
    {
        std::fprintf(stderr, "[rg] the Rare Items tab's heading keeps the English place\n");
    }
    if (!hookAll(runtime,
                 {{kWindowFit, &windowFit, g_originalWindowFit}, {kSkillLayout, &skillLayout, g_originalSkillLayout}}))
    {
        std::fprintf(stderr, "[rg] the Revelation Flow list keeps the US layout\n");
    }
    if (!rg::timing::hookFunction(runtime, kWeaponsHeader, &weaponsHeader, g_originalWeaponsHeader))
    {
        std::fprintf(stderr, "[rg] the weapons page keeps the US heading order\n");
    }
    if (!hookAll(runtime, {{kSpriteAnchorBL, &spriteAnchorBL, g_originalAnchorBL},
                           {kSpriteAnchorBR, &spriteAnchorBR, g_originalAnchorBR}}))
    {
        std::fprintf(stderr, "[rg] the Attack Chain's count keeps the English place\n");
    }
    if (!hookAll(runtime, {{kMinimapLoad, &minimapLoad, g_originalMinimapLoad},
                           {kMinimapEmitSprite, &minimapEmitSprite, g_originalEmitSprite}}))
    {
        std::fprintf(stderr, "[rg] the minimap's shops keep the English S\n");
    }
    if (!rg::timing::hookFunction(runtime, kQuizStart, &quizStart, g_originalQuizStart))
    {
        std::fprintf(stderr, "[rg] the Seventh Mystery's title keeps the English place\n");
    }
    if (!rg::timing::hookFunction(runtime, kUiSetTextPos, &uiSetTextPos, g_originalTextPos))
    {
        std::fprintf(stderr, "[rg] the Seventh Mystery's result keeps the English place\n");
    }
    if (!rg::timing::hookFunction(runtime, kSaveMsgBoxShow, &saveMsgBoxShow, g_originalSaveMsgBox))
    {
        std::fprintf(stderr, "[rg] the save screens' Yes and No keep the US places\n");
    }
    if (!rg::timing::hookFunction(runtime, kUiSetTextCenteredX, &uiSetTextCenteredX, g_originalCentredX))
    {
        std::fprintf(stderr, "[rg] the battle's empty-gauge warning keeps its first line where English has it\n");
        // The save screens' Yes/No centre with the game's own all the same.
        if (runtime.hasFunction(kUiSetTextCenteredX))
        {
            g_originalCentredX = runtime.lookupFunction(kUiSetTextCenteredX);
        }
    }
    if (!rg::timing::hookFunction(runtime, kProjectToScreen, &projectToScreen, g_originalProject))
    {
        std::fprintf(stderr, "[rg] the small words over a hit keep the US cuts\n");
    }
    if (!hookAll(runtime, {{kUiLayoutWindowFrame, &uiLayoutWindowFrame, g_originalWindowFrame},
                           {kUiWindowFrameSetSize, &uiWindowFrameSetSize, g_originalFrameSize},
                           {kUiSetSpriteW, &uiSetSpriteW, g_originalSpriteW}}))
    {
        std::fprintf(stderr, "[rg] the Insectron cage's commands keep the US width\n");
    }
    if (runtime.hasFunction(kUiGetWidgetTextWidth))
    {
        g_textWidth = runtime.lookupFunction(kUiGetWidgetTextWidth);
    }
    // Apart: the column's cursor follows the step the grid really has.
    if (!hookAll(runtime, {{kTextStyleSetFixedCell, &textStyleSetFixedCell, g_originalFixedCell},
                           {kTextEntrySetMode, &textEntrySetMode, g_originalSetMode}}))
    {
        std::fprintf(stderr, "[rg] the name entry keeps the US cells\n");
    }
    if (!hookAll(runtime, {{kTextEntrySetupState, &textEntrySetupState, g_originalEntrySetup},
                           {kUiMoveWidgetUniform, &uiMoveWidgetUniform, g_originalMoveWidget}}))
    {
        std::fprintf(stderr, "[rg] the name entry keeps the US command column\n");
    }
    if (!hookAll(runtime, {{kMesWinMeasureText, &mesWinMeasureText, g_originalMesMeasure},
                           {kMesWinCalcPos, &mesWinCalcPos, g_originalMesCalcPos},
                           {kMesWinScrollOnNewline, &mesWinScrollOnNewline, g_originalMesNewline},
                           {kMesWinSelectChoice, &mesWinSelectChoice, g_originalMesSelectChoice},
                           {kMesWinSetTextWithEnd, &mesWinSetTextWithEnd, g_originalMesSetTextWithEnd},
                           {kMesWinSetText, &mesWinSetText, g_originalMesSetText}}))
    {
        std::fprintf(stderr, "[rg] the scenes' dialogue keeps the US lines\n");
    }
    if (!rg::overlay::hookFunction("normal", kSpaceMapBuild, &spaceMapBuild, g_originalSpaceMapBuild))
    {
        std::fprintf(stderr, "[rg] the Galaxy Map's names keep the US boxes\n");
    }
    if (!rg::overlay::hookFunction("normal", kSpacePanelsLayout, &spacePanels, g_originalSpacePanels))
    {
        std::fprintf(stderr, "[rg] the Galaxy Map's question keeps the US window\n");
    }
    // Last: four of its hooks wrap ones above (UiLayoutWindowFrame and
    // UiSetSpriteW, the cage's; UiMoveWidgetUniform, the name entry's;
    // UiSetTextPos, the Seventh Mystery's result), as the original they call.
    installInsectronLayouts(runtime);
}

} // namespace rg::textlanguage
