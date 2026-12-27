#include "quick_combine.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#include <emmintrin.h>

#include "ps2_runtime.h"
#include "return_hook.h"
#include "scene_timing.h"

namespace rg::quickcombine
{
namespace
{

// The states and helpers of the item menu.
constexpr uint32_t kCommandOpenState = 0x002B0A00u;
constexpr uint32_t kCommandSelectStart = 0x002B04E0u;
constexpr uint32_t kCommandSelectEnd = 0x002B0990u;
constexpr uint32_t kGridCursorInput = 0x0028E170u;
constexpr uint32_t kSetSelItem = 0x002A02E0u;
constexpr uint32_t kCmdFrameResize = 0x002A5750u;
constexpr uint32_t kCmdSetRowHighlight = 0x002A1800u;
constexpr uint32_t kCmdPopupPlace = 0x002A4620u;
constexpr uint32_t kCmdLabelsSet = 0x002A6060u;
constexpr uint32_t kCmdColors = 0x002A1140u;
constexpr uint32_t kCmdFadeStep = 0x002ADCE0u;
constexpr uint32_t kCombineUpdate = 0x00362920u;
constexpr uint32_t kGridStateStart = 0x002B1E10u;
constexpr uint32_t kGridStateEnd = 0x002B2864u;
constexpr uint32_t kMsgTableLookup = 0x0028AA30u;
constexpr uint32_t kUiLayoutStringGlyphs = 0x0028A800u;

// The item menu's globals (pointers, but kFusing, a byte).
constexpr uint32_t kUi = 0x00482360u;
constexpr uint32_t kEntryLists = 0x00482364u;
constexpr uint32_t kMenu = 0x00482374u;
constexpr uint32_t kFusing = 0x004823CCu;
constexpr uint32_t kMessages = 0x004823D8u;
constexpr uint32_t kGameData = 0x004B8B30u;
// The colour of a command that cannot be chosen (a float).
constexpr uint32_t kDimmed = 0x0047D288u;

// The menu: how it was opened (2 in a place without Toady), its mode (9 for
// the full bag's overflow), the tab shown, the kind of list open.
constexpr uint32_t kMenuMode = 0x14u;
constexpr uint32_t kMenuTab = 0x11u;
constexpr uint32_t kMenuList = 0x42u;
constexpr uint32_t kMenuOpenMode = 0x44u;
constexpr int32_t kOverflowMode = 9;
constexpr int16_t kWeaponList = 1;
constexpr int16_t kFusionList = 2;
constexpr int16_t kToadyList = 3;

// {s16 rows, s16 width} for each list. text_language.cpp writes the widths.
constexpr uint32_t kListTable = 0x00450DD0u;
constexpr int16_t kGameRows = 5;
constexpr int16_t kOurRows = 6;
constexpr int16_t kOurRow = 5;

// The cursors: an entry list's node per grid, the commands' and the items'.
constexpr uint16_t kCommandsEntry = 4u;
constexpr uint16_t kItemsEntry = 3u;
constexpr uint32_t kEntryBytes = 0x20u;
constexpr uint32_t kEntryLast = 0xEu;
constexpr uint32_t kEntryColumn = 0x14u;
constexpr uint32_t kEntryRow = 0x16u;

constexpr uint16_t kFirstRowWidget = 0x83u;
constexpr uint16_t kOurRowWidget = 0x88u;
constexpr uint32_t kWidgetSprites = 0x20u;
constexpr uint32_t kWidgetColour = 0x30u;
constexpr uint32_t kFuseMessage = 0x4BAu;

// The fusion (a0 of its update): an animation runs, the step it goes back
// to, its step.
constexpr uint32_t kFusionAnimating = 0x60u;
constexpr uint32_t kFusionBack = 0x94u;
constexpr uint32_t kFusionStep = 0x95u;
constexpr uint8_t kStepFirstWeapon = 1u;
constexpr uint8_t kStepCommands = 3u;
constexpr uint8_t kStepMessage = 6u;
constexpr int32_t kKeyConfirm = 1;

// Items (inventory.cpp has the pool's layout): the slot, and the definition
// with its id and kind.
constexpr uint32_t kItemSlot = 0x6u;
constexpr uint32_t kItemDef = 0x10u;
constexpr uint32_t kDefKind = 0x2u;
// What ItemDefIsWeapon (0x40E400) takes; kinds 2 and 3, the other equipment,
// open the same list.
constexpr int8_t kWeaponKinds = 2; // kinds 0 and 1
// A discarded item stays in the pool, slot and all, until the menu closes.
constexpr uint32_t kItemFlags = 0xAu;
constexpr uint8_t kItemRemoved = 2u;
constexpr int8_t kToadyKind = 6;
// The bag's pages (6, or inventory.cpp's 7), and a page's cells: 8 across,
// 5 down.
constexpr uint32_t kBagPages = 0x004659E8u;
constexpr int kPageColumns = 8;
constexpr int kPageCells = 40;
// The weapons MenuWeaponCombineIsFeedable (0x3627A0) turns away by id.
constexpr int16_t kNeverFused[] = {0x4110, 0x3F03, 0x3F0B, 0x3F07};

PS2Runtime::RecompiledFunction g_commandOpen = nullptr;
PS2Runtime::RecompiledFunction g_commandSelect = nullptr;
PS2Runtime::RecompiledFunction g_gridCursorInput = nullptr;
PS2Runtime::RecompiledFunction g_setSelItem = nullptr;
PS2Runtime::RecompiledFunction g_frameResize = nullptr;
PS2Runtime::RecompiledFunction g_rowHighlight = nullptr;
PS2Runtime::RecompiledFunction g_popupPlace = nullptr;
PS2Runtime::RecompiledFunction g_labelsSet = nullptr;
PS2Runtime::RecompiledFunction g_colors = nullptr;
PS2Runtime::RecompiledFunction g_fadeStep = nullptr;
PS2Runtime::RecompiledFunction g_combineUpdate = nullptr;

std::atomic<bool> g_enabled{false};

// All on the game's thread. The list open now has our row.
bool g_row = false;
// Our row was chosen: the weapon is still to be given to Toady.
bool g_give = false;
// The next fade of the list is of one that never opened.
bool g_noFade = false;

template <typename T> T read(const uint8_t *rdram, uint32_t address)
{
    T value{};
    std::memcpy(&value, rdram + (address & 0x1FFFFFFu), sizeof(value));
    return value;
}

template <typename T> void write(uint8_t *rdram, uint32_t address, T value)
{
    std::memcpy(rdram + (address & 0x1FFFFFFu), &value, sizeof(value));
}

void setReg(R5900Context *ctx, int r, int32_t value)
{
    ctx->r[r] = _mm_set_epi64x(0, static_cast<int64_t>(value));
}

uint32_t entryFor(const uint8_t *rdram, uint16_t tag)
{
    const uint32_t lists = read<uint32_t>(rdram, kEntryLists);
    uint32_t entry = lists ? read<uint32_t>(rdram, lists + 4u) : 0u;
    for (int i = 0; entry && i < 256; ++i, entry += kEntryBytes)
    {
        const uint32_t node = read<uint32_t>(rdram, entry);
        if (!node)
            return 0u;
        if (read<uint16_t>(rdram, node) == tag)
            return entry;
    }
    return 0u;
}

uint32_t findWidget(const uint8_t *rdram, uint32_t ui, uint16_t id)
{
    uint32_t node = ui ? read<uint32_t>(rdram, ui) : 0u;
    for (int i = 0; node && i < 4096; ++i)
    {
        const uint32_t widget = read<uint32_t>(rdram, node);
        if (!widget)
            return 0u;
        if (read<uint16_t>(rdram, widget) == id)
            return widget;
        node = read<uint32_t>(rdram, node + 8u);
    }
    return 0u;
}

// Calls `visit(item)` for each item held until it returns true.
template <typename Visit> uint32_t findItem(const uint8_t *rdram, Visit visit)
{
    const uint32_t party = read<uint32_t>(rdram, kGameData + 0x18u);
    const uint32_t pool = party ? read<uint32_t>(rdram, party + 0x168u) : 0u;
    if (!pool)
        return 0u;
    const uint32_t elements = read<uint32_t>(rdram, pool + 0x8u);
    const uint32_t size = read<uint32_t>(rdram, pool + 0x10u);
    const uint32_t count = std::min(read<uint32_t>(rdram, pool + 0x14u), 2000u);
    const uint32_t used = read<uint32_t>(rdram, pool + 0x20u);
    for (uint32_t i = 0; i < count; ++i)
    {
        const uint32_t item = elements + i * size;
        if ((read<uint32_t>(rdram, used + i / 32u * 4u) >> (i % 32u) & 1u) &&
            (read<uint8_t>(rdram, item + kItemFlags) & kItemRemoved) == 0u && visit(item))
            return item;
    }
    return 0u;
}

int8_t itemKind(const uint8_t *rdram, uint32_t item)
{
    const uint32_t def = read<uint32_t>(rdram, item + kItemDef);
    return def ? read<int8_t>(rdram, def + kDefKind) : int8_t{-1};
}

// Toady is an item of the bag like any other, and can be left in the
// transporter's storage.
bool hasToady(const uint8_t *rdram)
{
    const int cells = read<int32_t>(rdram, kBagPages) * kPageCells;
    return findItem(rdram, [&](uint32_t item) {
               const int slot = read<int16_t>(rdram, item + kItemSlot);
               return slot >= 0 && slot < cells && itemKind(rdram, item) == kToadyKind;
           }) != 0u;
}

// The cursor is on a weapon of the bag page shown (not the special items',
// nor the overflow's).
bool cursorOnWeapon(const uint8_t *rdram, uint32_t menu)
{
    const uint32_t entry = entryFor(rdram, kItemsEntry);
    const int page = read<int8_t>(rdram, menu + kMenuTab);
    if (!entry || page < 0 || page >= read<int32_t>(rdram, kBagPages) ||
        read<int32_t>(rdram, menu + kMenuMode) == kOverflowMode)
        return false;
    const int slot = page * kPageCells + read<int16_t>(rdram, entry + kEntryRow) * kPageColumns +
                     read<int16_t>(rdram, entry + kEntryColumn);
    const uint32_t item = findItem(rdram, [&](uint32_t at) { return read<int16_t>(rdram, at + kItemSlot) == slot; });
    const int8_t kind = item ? itemKind(rdram, item) : int8_t{-1};
    return kind >= 0 && kind < kWeaponKinds;
}

// The game's function at `entry`, run to its end: its v0, or 0.
uint32_t callGame(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t entry,
                  std::initializer_list<uint32_t> args)
{
    PS2Runtime::RecompiledFunction function = runtime->lookupFunction(entry);
    if (!function)
        return 0u;
    R5900Context local = *ctx;
    int r = 4;
    for (const uint32_t arg : args)
        setReg(&local, r++, static_cast<int32_t>(arg));
    if (!rg::hooks::runToEnd(function, entry, rdram, local, runtime))
    {
        std::fprintf(stderr, "[rg] Toady's row stopped at 0x%08X\n", local.pc);
        return 0u;
    }
    return getRegU32(&local, 2);
}

// The list is about to open: whether it gets our row is settled here, for
// everything that lays it out.
void commandOpen(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_row = false;
    if (read<uint8_t>(rdram, kFusing) == 0u)
    {
        g_give = false;
        g_noFade = false;
        g_row = g_enabled.load(std::memory_order_relaxed) && cursorOnWeapon(rdram, read<uint32_t>(rdram, kMenu)) &&
                hasToady(rdram);
    }
    g_commandOpen(rdram, ctx, runtime);
}

// The rows of the weapons' list, for the two functions that read them; the
// transporter's menu shares both and the table, and keeps the game's five.
void setRows(uint8_t *rdram, uint32_t menu)
{
    const bool ours = g_row && menu == read<uint32_t>(rdram, kMenu);
    write<int16_t>(rdram, kListTable + 4u * kWeaponList, ours ? kOurRows : kGameRows);
}

void frameResize(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    setRows(rdram, getRegU32(ctx, 4));
    g_frameResize(rdram, ctx, runtime);
}

void rowHighlight(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    setRows(rdram, getRegU32(ctx, 4));
    g_rowHighlight(rdram, ctx, runtime);
}

// (menu, frame, highlight, column, row, rows, list, panel): the list's place
// follows its rows. The cursor's last row was written just before, by the
// open state.
void popupPlace(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_row && getRegU32(ctx, 4) == read<uint32_t>(rdram, kMenu) &&
        static_cast<int16_t>(getRegU32(ctx, 10)) == kWeaponList)
    {
        setReg(ctx, 9, kOurRows);
        if (const uint32_t entry = entryFor(rdram, kCommandsEntry))
            write<int16_t>(rdram, entry + kEntryLast, kOurRow);
    }
    g_popupPlace(rdram, ctx, runtime);
}

void afterLabels(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t menu)
{
    const uint32_t result = getRegU32(ctx, 2);
    const uint32_t widget = findWidget(rdram, read<uint32_t>(rdram, menu), kOurRowWidget);
    const uint32_t glyphs = widget ? read<uint32_t>(rdram, widget + kWidgetSprites) : 0u;
    const uint32_t text = callGame(rdram, ctx, runtime, kMsgTableLookup, {read<uint32_t>(rdram, kMessages), kFuseMessage});
    if (!glyphs || !text)
        return;
    const int32_t middle = read<int16_t>(rdram, kListTable + 4u * kWeaponList + 2u) / 2 + 4;
    callGame(rdram, ctx, runtime, kUiLayoutStringGlyphs, {glyphs, text, 1u, static_cast<uint32_t>(middle), static_cast<uint32_t>(-2)});
    setReturnS32(ctx, static_cast<int32_t>(result));
}

void labelsSet(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t menu = getRegU32(ctx, 4);
    if (!g_row || static_cast<int16_t>(getRegU32(ctx, 5)) != kWeaponList)
    {
        g_labelsSet(rdram, ctx, runtime);
        return;
    }
    rg::hooks::callThen(g_labelsSet, rdram, ctx, runtime, &afterLabels, menu);
}

uint32_t g_colouredItem = 0u;

void afterColors(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t menu)
{
    const uint32_t widget = findWidget(rdram, read<uint32_t>(rdram, menu), kOurRowWidget);
    if (!widget)
        return;
    const uint32_t def = g_colouredItem ? read<uint32_t>(rdram, g_colouredItem + kItemDef) : 0u;
    const int16_t id = def ? read<int16_t>(rdram, def) : int16_t{0};
    const bool taken = std::find(std::begin(kNeverFused), std::end(kNeverFused), id) == std::end(kNeverFused);
    const bool here = read<uint8_t>(rdram, menu + kMenuOpenMode) != 2u;
    const float shade = taken && here ? 1.0f : read<float>(rdram, kDimmed);
    for (uint32_t i = 0; i < 3u; ++i)
        write<float>(rdram, widget + kWidgetColour + 4u * i, shade);
    write<float>(rdram, widget + kWidgetColour + 12u, 1.0f);
}

// (menu, item, list).
void colors(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!g_row || static_cast<int16_t>(getRegU32(ctx, 6)) != kWeaponList)
    {
        g_colors(rdram, ctx, runtime);
        return;
    }
    g_colouredItem = getRegU32(ctx, 5);
    rg::hooks::callThen(g_colors, rdram, ctx, runtime, &afterColors, getRegU32(ctx, 4));
}

// The select state calls this once a row is chosen, and only then reads
// which list and row it was.
void setSelItem(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t menu = getRegU32(ctx, 4);
    const uint32_t from = getRegU32(ctx, 31);
    if (g_row && from >= kCommandSelectStart && from < kCommandSelectEnd &&
        read<int16_t>(rdram, menu + kMenuList) == kWeaponList)
    {
        const uint32_t entry = entryFor(rdram, kCommandsEntry);
        const uint32_t widget = findWidget(rdram, read<uint32_t>(rdram, kUi), kOurRowWidget);
        if (entry && widget && read<int16_t>(rdram, entry + kEntryRow) == kOurRow &&
            read<float>(rdram, widget + kWidgetColour) != read<float>(rdram, kDimmed))
        {
            write<int16_t>(rdram, menu + kMenuList, kToadyList);
            write<int16_t>(rdram, entry + kEntryRow, 0);
            g_give = true;
        }
    }
    g_setSelItem(rdram, ctx, runtime);
}

// The list is back with our row's weapon not given: a battle's "You can't use
// that" closed. It is the weapon's again, on our row.
void commandSelect(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_give)
    {
        g_give = false;
        write<int16_t>(rdram, read<uint32_t>(rdram, kMenu) + kMenuList, kWeaponList);
        if (const uint32_t entry = entryFor(rdram, kCommandsEntry))
            write<int16_t>(rdram, entry + kEntryRow, kOurRow);
    }
    g_commandSelect(rdram, ctx, runtime);
}

// (cursors, pad, wrap, pad): the item grid's cursor and tabs hold still until
// Toady has the weapon under it; nothing pressed (-1).
void gridCursorInput(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t from = getRegU32(ctx, 31);
    if (g_give && from >= kGridStateStart && from < kGridStateEnd && read<uint8_t>(rdram, kFusing) != 0u)
    {
        setReturnS32(ctx, -1);
        ctx->pc = from;
        return;
    }
    g_gridCursorInput(rdram, ctx, runtime);
}

// (row's widget): blinks the row chosen and closes the list, and answers 1
// when done.
void fadeStep(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_noFade)
    {
        g_noFade = false;
        setReturnS32(ctx, 1);
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    if (g_give && getRegU32(ctx, 4) == kFirstRowWidget)
        setReg(ctx, 4, kOurRowWidget);
    g_fadeStep(rdram, ctx, runtime);
}

// (fusion, key). Toady asks for the first weapon in a message, closed as if
// by the button; then the weapon under the cursor is given, as its list's
// first command ("Feed") would.
void combineUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t from = getRegU32(ctx, 31);
    const uint32_t fusion = getRegU32(ctx, 4);
    if (g_give && from >= kGridStateStart && from < kGridStateEnd && read<uint8_t>(rdram, fusion + kFusionAnimating) == 0u)
    {
        const uint8_t step = read<uint8_t>(rdram, fusion + kFusionStep);
        const uint32_t menu = read<uint32_t>(rdram, kMenu);
        const uint32_t commands = entryFor(rdram, kCommandsEntry);
        if (step == kStepMessage && read<uint8_t>(rdram, fusion + kFusionBack) == kStepFirstWeapon)
        {
            setReg(ctx, 5, kKeyConfirm);
        }
        else
        {
            g_give = false;
            if (step == kStepFirstWeapon && commands && cursorOnWeapon(rdram, menu))
            {
                write<int16_t>(rdram, menu + kMenuList, kFusionList);
                write<int16_t>(rdram, commands + kEntryRow, 0);
                write<uint8_t>(rdram, fusion + kFusionBack, kStepFirstWeapon);
                write<uint8_t>(rdram, fusion + kFusionStep, kStepCommands);
                setReg(ctx, 5, kKeyConfirm);
                g_noFade = true;
            }
        }
    }
    g_combineUpdate(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    const char *enabled = std::getenv("RG_QUICK_COMBINE");
    if (enabled && *enabled && *enabled != '0')
        setEnabled(true);
    // The open state last: without it our row never shows and the others do
    // nothing.
    if (!rg::timing::hookFunction(runtime, kCmdFrameResize, &frameResize, g_frameResize) ||
        !rg::timing::hookFunction(runtime, kCmdSetRowHighlight, &rowHighlight, g_rowHighlight) ||
        !rg::timing::hookFunction(runtime, kCmdPopupPlace, &popupPlace, g_popupPlace) ||
        !rg::timing::hookFunction(runtime, kCmdLabelsSet, &labelsSet, g_labelsSet) ||
        !rg::timing::hookFunction(runtime, kCmdColors, &colors, g_colors) ||
        !rg::timing::hookFunction(runtime, kSetSelItem, &setSelItem, g_setSelItem) ||
        !rg::timing::hookFunction(runtime, kCommandSelectStart, &commandSelect, g_commandSelect) ||
        !rg::timing::hookFunction(runtime, kGridCursorInput, &gridCursorInput, g_gridCursorInput) ||
        !rg::timing::hookFunction(runtime, kCmdFadeStep, &fadeStep, g_fadeStep) ||
        !rg::timing::hookFunction(runtime, kCombineUpdate, &combineUpdate, g_combineUpdate) ||
        !rg::timing::hookFunction(runtime, kCommandOpenState, &commandOpen, g_commandOpen))
    {
        std::fprintf(stderr, "[rg] no Toady in the weapons' commands\n");
    }
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::quickcombine
