#include "menu_cursor.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>

#if defined(RG_HAS_SDLGPU)
#include <SDL3/SDL.h>
#endif

#include "Stubs/Pad.h"
#include "mouse_camera.h"
#include "overlay/overlay_manager.h"
#include "ps2_runtime.h"
#include "return_hook.h"
#include "runtime/ps2_pad_host.h"
#include "scene_timing.h"
#include "ui_fit.h"

namespace rg::menucursor
{
namespace
{

// MenuGridCursorInput(list, pad, flags, pad2); UiMoveWidgetUniform(ui,
// widget, x, y, mode, f12 share), which the callbacks move the arrow with (a
// tail jump to UiMoveWidget: hooked here, not there); UiSetWidgetPos(ui,
// widget, x, y), which puts it on a cell as a menu opens.
constexpr uint32_t kGridInput = 0x0028E170u;
constexpr uint32_t kMoveWidget = 0x00290F50u;
constexpr uint32_t kSetWidgetPos = 0x00290F60u;
// MenuTabCycleWrap(int *tab, tabs), which the bag's L1 and R1 ask for the next
// tab, and MenuItemSelectTab(tab, mode, sound).
constexpr uint32_t kTabCycle = 0x002B15A0u;
constexpr uint32_t kSelectTab = 0x002B3550u;
// RevelationBoardCursorUpdate(board, member, character, opening), and
// MenuGridGetCursor(board, int *x, int *y), what the board scrolls by.
constexpr uint32_t kBoardCursor = 0x0034D080u;
constexpr uint32_t kBoardGetCursor = 0x0034D060u;
// MenuYesNoCursorInput(int *answer), 0 for the one at the left.
constexpr uint32_t kYesNo = 0x00377180u;

// The main menu's widgets, and the arrow drawn pointing up and left, its tip
// its place; the others point right.
constexpr uint32_t kMainMenuUi = 0x004DB1B0u;
constexpr uint32_t kUpArrow = 0x0227u;
constexpr float kUpArrowWide = 24.0f, kUpArrowHigh = 28.0f;
constexpr uint32_t kBoardArrow = 0x004Fu;
// What the callbacks move beside the arrow the same way: an item carried, a
// "more" sign.
constexpr uint32_t kNotArrows[] = {0x007Bu, 0x018Eu};
constexpr float kRightArrowWide = 32.0f, kRightArrowHigh = 26.0f;
// The callbacks move the arrow a quarter of the way a frame; the Factory's and
// some of the battle menu's, half, and the others of that one this much.
constexpr float kArrowShares[] = {0.25f, 0.5f, 0.4f};

// The list's grids, how many, its current one, whether it takes input (bit 1 of the flags, and a
// count of frames to wait).
constexpr uint32_t kListGrids = 0x04u, kListCount = 0x08u, kGridSize = 0x20u;
constexpr uint32_t kListGrid = 0x0Cu;
constexpr uint32_t kListFlags = 0x20u;
constexpr uint32_t kListWait = 0x22u;
// The grid, halfwords, x then y: its first cell's place, a cell's size, the
// last cell shown, the last there is, the cell selected among those shown,
// and how far it is scrolled.
constexpr uint32_t kGridPlace = 0x04u;
constexpr uint32_t kGridStep = 0x08u;
constexpr uint32_t kGridLast = 0x0Cu;
constexpr uint32_t kGridEnd = 0x10u;
constexpr uint32_t kGridCell = 0x14u;
constexpr uint32_t kGridScroll = 0x18u;

// A pad: its buttons held now and the frame before (PadIsTriggered), and its
// left stick.
constexpr uint32_t kPadHeld = 0x04u;
constexpr uint32_t kPadStickY = 0x08u;
constexpr uint32_t kPadStickX = 0x0Cu;
constexpr uint32_t kPadBefore = 0x5Cu;
constexpr uint32_t kMenuPad = 0x004B2570u;
constexpr uint32_t kUp = 0x1000u, kRight = 0x2000u, kDown = 0x4000u, kLeft = 0x8000u;
constexpr uint32_t kDirections = kUp | kRight | kDown | kLeft;
constexpr uint32_t kCross = 0x40u, kCircle = 0x20u, kTriangle = 0x10u;
constexpr uint32_t kL1 = 0x4u, kR1 = 0x8u, kL2 = 0x1u;

// A widget: its number, its parent's, its place, its sprites (x, y, width
// and height first) and where it moves to.
constexpr uint32_t kWidgetParent = 0x02u;
constexpr uint32_t kWidgetPlace = 0x14u;
constexpr uint32_t kWidgetFlags = 0x1Cu; // bit 0: hidden
constexpr uint32_t kWidgetSprites = 0x20u;
constexpr uint32_t kWidgetAlpha = 0x3Cu;
constexpr uint32_t kSpriteSize = 0x20u;
constexpr uint32_t kWidgetTarget = 0x60u;

// The item menu: its widgets, its tabs and the one open. A tab in the row's
// widget (MenuDrawItemTabs): 42 pixels wide from 27, from 26 above to 5 below.
constexpr uint32_t kItemMenuPointer = 0x00482374u;
constexpr uint32_t kItemUiPointer = 0x00482360u;
constexpr uint32_t kItemTabs = 0x10u;
constexpr uint32_t kItemTab = 0x11u;
constexpr uint32_t kItemCarried = 0x1Cu, kItemOpenMode = 0x44u, kCombining = 0x004823CCu;
constexpr uint32_t kEntryCallbacks = 0x20u, kRevelationTabs = 0x00346590u;
constexpr uint32_t kTabRow = 0x0067u;
constexpr float kTabWide = 42.0f, kTabLeft = 27.0f, kTabTop = -26.0f, kTabBottom = 5.0f;

// The screens in parts, three grids each by their tags: the members' portraits,
// a bar, and a list of the chosen one's abilities. Their places, from a
// widget's or in the picture, and where each has how many abilities there are.
constexpr uint32_t kMenuList = 0x00482364u;
constexpr uint32_t kPortraits = 0x019Cu;
struct Parts
{
    uint32_t members, bar, list; // tags
    uint32_t arrow;
    uint32_t widget;             // the places are from it; 0: from the picture's corner
    float left, right, barTop, barBottom, listBottom;
    uint32_t menu, abilities;    // the pointer to the menu's object; the count in it
};
constexpr Parts kParts[] = {
    // Revelation: the bar opens the member's board. A portrait is 42 by 54,
    // each 50.
    {0x17u, 0x18u, 0x19u, 0x019Eu, kPortraits, -10.0f, 372.0f, 70.0f, 102.0f, 272.0f, 0x00482378u, 0x74u},
    // Strategy: the bar is the Team Command.
    {0x1Fu, 0x21u, 0x23u, 0x01A6u, 0u, 88.0f, 480.0f, 198.0f, 236.0f, 425.0f, 0x0048237Cu, 0x70u},
};
// A right click leaves the whole screen, whichever part it is in: for this many
// calls at most; and one no grid was there to take counts for this many vsyncs.
constexpr int kLeaving = 90;
// How many calls the click that chose a member stays off Cross at least.
constexpr int kDropCross = 4;
constexpr uint64_t kPartsGone = 60u;

// The party's panels in Allies and Strategy, and in Allies the reserve's
// portraits under them, in the picture; Strategy's chosen member. Allies' grids:
// whose screen it is, and whom to change them with.
constexpr float kPanelsLeft = 88.0f, kPanelWide = 130.0f, kPanelsTop = 90.0f, kPanelsBottom = 193.0f;
constexpr float kReserveTop = 333.0f, kReserveBottom = 420.0f;
constexpr uint32_t kAlliesGrid = 0x10u, kSwapGrid = 0x12u;
constexpr uint32_t kStrategyMember = 0x00482F14u;
constexpr uint32_t kPanelFrame = 0x00B8u;
// Allies' row now, and the column it was in on the party's; its menu's object,
// with who is to be changed.
constexpr uint32_t kAlliesRow = 0x0048253Eu, kAlliesColumn = 0x0048253Cu;
constexpr uint32_t kAlliesMenu = 0x00482370u;
constexpr uint32_t kSwapFrom = 0x5Eu;
// The game's data, its party, and the party's members (three at most) and
// reserve, -1 where there is none.
constexpr uint32_t kGameData = 0x004B8B30u;
constexpr uint32_t kGameParty = 0x18u;
constexpr uint32_t kPartySize = 0x18Cu, kPartyMembers = 0x190u, kPartyReserve = 0x196u;
constexpr int kMostMembers = 3, kMostReserve = 7;

// The title's own menu: its list and grid, its band's widget, whose place is
// here for the first row, and whether it has a fourth row, all then closer.
constexpr uint32_t kTitleList = 0x0048415Cu, kTitleUi = 0x00484170u;
constexpr uint32_t kTitleGrid = 0x7531u, kTitleBand = 0x0002u;
constexpr uint32_t kTitleFour = 0x0048419Cu;
constexpr float kTitleLeft = 180.0f, kTitleWide = 150.0f, kTitleTop = 310.0f;

// The title's Load screen and the transporter's Save: their widgets, and their
// two arrows, at a message's answers (a card's slot, yes or no) and at the
// files. They stay beside what is chosen, which little else there shows. A
// message is one widget, its yes and no two of its sprites, its slots a line
// each.
struct Files
{
    uint32_t messageUi, answer; // the pointer to the widgets, and the arrow's
    uint32_t listUi, file;
};
constexpr Files kFiles[] = {{0x00484174u, 0x00CAu, 0x004841E4u, 0x0043u}, {0x00484714u, 0x80ECu, 0x004847D4u, 0x75A2u}};
constexpr uint32_t kMessage = 0x0047FB04u;
constexpr uint32_t kYesSprite = 9u;
constexpr float kAnswerWide = 52.0f, kAnswerHigh = 26.0f; // the sprites' own is 0: the picture's
constexpr float kSlotLine = 22.0f, kSlotLeft = 24.0f, kSlotWide = 200.0f;
constexpr float kArrowMiddle = 13.0f;
constexpr uint64_t kAnswerGone = 4u;
// A press of Cross this soon after the left button is its.
constexpr uint64_t kClickLasts = 4u;
// Or this soon after a click whose Cross has not come yet: a slow frame reads
// the pad late.
constexpr uint64_t kCrossLate = 30u;
// An answer clicked is given this soon after the button that goes to it.
constexpr uint64_t kAnswerLate = 8u;
// A file's box on the Load and Save screens: from its arrow's tip down to its
// middle.
constexpr float kFileMiddle = 38.0f;

// The boxes that ask how many: their grid (its list's pointer, 0 for any, and
// its tag), the widget their number and two arrows are placed from, the place
// of the lot, and how far from it a click still takes the number, in pixels:
// the Factory's (the material over it), the shop's (all of its window), the Item
// Storage's and the bag's.
constexpr uint32_t kMaterialMenu = 0x00484A58u;
constexpr uint32_t kShopUi = 0x004845C8u, kShopWindows = 0x004845CCu, kShopList = 0x004845D0u;
constexpr uint32_t kTransporterUi = 0x00484710u, kTransporterList = 0x00484720u;
struct Amount
{
    uint32_t list, tag;
    uint32_t menu, ui; // as in Row
    uint32_t widget;
    float left, top, wide, high, arrow;
    float before, above, after, below;
};
constexpr Amount kAmounts[] = {
    {0u, 0x8930u, kMaterialMenu, 0x40u, 0x0077u, 0.0f, 0.0f, 82.0f, 32.0f, 24.0f, 0.0f, 50.0f, 0.0f, 0.0f},
    {kShopList, 0x7533u, kShopWindows, 0u, 0x0048u, 178.0f, 84.0f, 80.0f, 32.0f, 24.0f, 178.0f, 84.0f, 44.0f, 26.0f},
    {kShopList, 0x7535u, kShopWindows, 0u, 0x0048u, 178.0f, 84.0f, 80.0f, 32.0f, 24.0f, 178.0f, 84.0f, 44.0f, 26.0f},
    {kTransporterList, 0x000Du, kTransporterUi, 0u, 0x7613u, 0.0f, 0.0f, 82.0f, 32.0f, 24.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {kMenuList, 0x000Bu, kItemUiPointer, 0u, 0x008Au, 0.0f, 0.0f, 82.0f, 32.0f, 24.0f, 0.0f, 0.0f, 0.0f, 0.0f},
};
// Held down, an arrow starts to repeat after so many calls, every so many.
constexpr int kAmountWait = 12, kAmountEvery = 3;

// The yes and no of the shop's, the Item Storage's and the bag's own windows:
// their grid, of one cell, the widget whose first two sprites they are, and the
// chosen one's own place in the picture (a sprite's +8), or where that is.
struct Question
{
    uint32_t list, tag, ui, widget, chosen;
};
constexpr Question kQuestions[] = {
    {kShopList, 0x7536u, kShopWindows, 0x0065u, 0x005264BAu},
    {kTransporterList, 0x000Fu, kTransporterUi, 0x7620u, 0x00463B3Au},
    {kMenuList, 0x0026u, kItemUiPointer, 0x00A2u, 0x4Cu}, // an item thrown away
    {kMenuList, 0x0026u, kItemUiPointer, 0x0225u, 0x4Cu}, // weapons combined
    {kMenuList, 0x0026u, kItemUiPointer, 0x00A5u, 0x4Cu}, // a weapon's information
};
constexpr uint32_t kSpriteFrom = 8u;

// The bag's grid of whom an item is for: the party's panels in the first row,
// the reserve's in the second, whose places go by how many there are (five at
// most, six, seven: MenuItemUseTargetSelFrameLayout), counted from the parent of
// the frame round the chosen one. That frame is this wide for the lot of them.
// The column last chosen: the same one again would be moved for the new row.
constexpr uint32_t kWhomGrid = 0x0009u, kWhomFrame = 0x008Eu;
constexpr uint32_t kWhomColumn = 0x004824C0u;
constexpr uint32_t kFrameTopWidth = 4u * 0x20u + 4u;
constexpr int16_t kWhomAll = 0x174;
constexpr float kWhomLeft = 9.0f, kWhomStep = 131.0f, kWhomWide = 126.0f, kWhomTop = 8.0f, kWhomBottom = 114.0f;
constexpr float kWhomReserveTop = 115.0f, kWhomReserveBottom = 205.0f;
constexpr float kWhomReserve[3][7] = {
    {0.0f, 79.0f, 158.0f, 237.0f, 316.0f, 0.0f, 0.0f},
    {0.0f, 66.0f, 129.0f, 192.0f, 255.0f, 320.0f, 0.0f},
    {0.0f, 58.0f, 112.0f, 166.0f, 220.0f, 274.0f, 328.0f},
};
constexpr float kWhomReserveWide[3] = {56.0f, 47.0f, 38.0f};

// Grids whose step across is 0, their arrows' own callbacks having it: the
// battle menu's allies an item is for, and its yes and no for an ability and for
// a weapon.
constexpr uint32_t kBattleList = 0x004844A0u, kBattleUi = 0x0048449Cu;
constexpr uint32_t kSteps[][3] = {{kBattleList, 0x55F5u, 130u}, {kBattleList, 0x55F8u, 95u}, {kBattleList, 0x55FAu, 80u}};
// Its arrows, whose sprites give no size: the picture's. Its commands' grid,
// whose columns are the members, each with the box under the name: by the keys
// alone, the pointer staying in the box; and the allies' panels, in the picture.
constexpr uint32_t kBattleArrows[] = {0x002Au, 0x003Bu, 0x0040u, 0x0048u, 0x0050u};
constexpr uint32_t kCommandGrid = 0x55F2u, kAllyGrid = 0x55F5u;
constexpr float kCommandWide = 150.0f, kAllyTop = 360.0f, kAllyBottom = 440.0f;

// The screen a name is typed on (TextEntry): its object, with its widgets, its
// list and what is in each cell of its keys and of the name (rows of 29, '_' and
// '.' where there is none); its three grids, the keys, the name's letters and a
// question's answers; and its hands. The keys' and the name's cells are counted
// from their widgets, and their middles are this far from the hand's place.
constexpr uint32_t kNameEntry = 0x00484104u;
constexpr uint32_t kNameKeyCells = 0xE8u, kNameLetterCells = 0x197u;
constexpr int kNameRow = 29;
constexpr uint32_t kNameKeys = 0x6D61u, kNameLetters = 0x6D62u, kNameAnswers = 0x6D63u;
constexpr uint32_t kNameKeysWidget = 0x0004u, kNameLettersWidget = 0x0002u, kNameAnswersWidget = 0x0011u;
constexpr uint32_t kNameSwitchWidget = 0x0014u; // Triangle's sign, a button for the mouse
constexpr float kNameSwitchWide = 112.0f, kNameSwitchHigh = 36.0f;
constexpr uint64_t kNamesOver = 4u; // vsyncs
constexpr uint32_t kNameHands[] = {0x000Cu, 0x000Du, 0x0012u};
constexpr float kNameKeyMiddle[2] = {14.0f, 8.0f}, kNameLetterMiddle[2] = {7.0f, 10.0f};
constexpr float kNameKeysWide = 480.0f, kNameKeysHigh = 88.0f, kNameLettersHigh = 38.0f;

// The rearing cage's menus: their list, widgets and arrow. What each grid's
// arrow is put at (InsectCageMenuSetCursorTarget) goes by which of these
// callbacks it has: the commands, the cages, or the places in a cage.
constexpr uint32_t kCageList = 0x004E94E0u, kCageUi = 0x00483308u, kCageArrowUi = 0x0048330Cu;
constexpr uint32_t kCageArrow = 0x7602u;
constexpr uint32_t kCageCommands = 0x0038FF70u, kCageCages[] = {0x0038CA70u, 0x0038D230u}, kCagePlaces = 0x0038D040u;
constexpr uint32_t kCageCommandsWidget = 0x7562u, kCagePlacesWidget = 0x7580u;
constexpr uint32_t kCageQuestion = 0x75E4u, kCageAnswers = 0x75EEu;
// The cage chosen in the grid of them, for the one of its places.
constexpr uint32_t kCageCagesGrid = 0x753Au;
constexpr float kCageWide = 155.0f, kCageHigh = 232.0f; // a cage's picture and the places under it
constexpr float kCageCommandHigh = 24.0f, kCageCommandMiddle = 19.0f, kCageCommandWide = 160.0f;
constexpr uint32_t kWidgetTexts = 0x28u, kTextSize = 0x10u;
// The insects in the cage, that the left and right buttons go along: their
// models, whose place and height these are, and how near one the pointer is on it.
// The insects' grid, and those that choose a partner for a training or a
// breeding item.
constexpr uint32_t kCageInsectsGrids[] = {0x7531u, 0x7538u, 0x7539u}, kCageInsects = 0x004E94A0u, kInsectPlace = 0x0180u, kInsectHigh = 0x04CCu;
// A partner is chosen in the first step of those two; what follows, up to its
// last message, is the same grid's: {its callback, its step}.
constexpr uint32_t kCagePairs[][2] = {{0x0038DE90u, 0x0047FBD4u}, {0x0038D6B0u, 0x0047FBD8u}};
constexpr float kCageInsectReach = 56.0f;
// The game's pause, which holds every grid but at these steps.
constexpr uint32_t kPauseStep = 0x0048276Cu;

// The Teleport list's arrow, which the game puts in its place each frame, and
// the one on the map over it, that a pointer beside would be taken for: the
// place has a ring too.
constexpr uint32_t kWarpArrow = 0x75DDu, kWarpMapArrow = 0x75DEu;
// Lists whose rows are wider than most, by their arrow.
constexpr uint32_t kWideLists[][2] = {{kShopUi, 0x002Fu}, {kTransporterUi, kWarpArrow}, {kTransporterUi, 0x764Du}};
constexpr float kReachWide = 345.0f;

// The Item Storage's two bags, turned by L2 and R2: a widget each, its first
// sprite drawn while it is the one open and its second while it is not.
constexpr uint32_t kBags[] = {0x75FBu, 0x75FCu};

// The game's mode, and those that are a menu from end to end: the factory, the
// main menu, the ship's and the transporter's.
constexpr uint32_t kGameMode = 0x004B51A0u;
constexpr uint32_t kMenuModes[] = {16u, 17u, 19u, 20u};

// The Factory's object, and its floor: what is done there, the farthest places,
// the place in the middle of the view, the cell's middle it goes to and the
// place the stick moves (x, and z at +8), the camera's angle and distance.
constexpr uint32_t kFactoryMode = 16u;
constexpr uint32_t kFactoryObject = 0x004830E8u;
constexpr uint32_t kFloorState = 0x2C8u;
constexpr int32_t kFloorPlace = 17, kFloorRemove = 18, kFloorMove = 19;
constexpr uint32_t kFloorFrom = 0x2B8u, kFloorTo = 0x2BCu;
constexpr uint32_t kFloorAt = 0x360u, kFloorGoal = 0x380u, kFloorFree = 0x390u;
constexpr uint32_t kFloorAngle = 0x3A0u, kFloorDistance = 0x3A8u;
// How many steps without a move until the game has the place back, and how many
// vsyncs after its last call the floor is still what the mouse moves.
constexpr int kFloorHold = 8;
// The camera's sensitivity is too fast to aim at a cell: this much of it.
constexpr float kFloorSpeed = 0.5f;
constexpr uint64_t kFloorGone = 10u;

// The board: whether it takes the cursor (0), and the cursor's place.
constexpr uint32_t kBoardBusy = 0x076Eu;
constexpr uint32_t kBoardX = 0x14u;
constexpr uint32_t kBoardY = 0x16u;
// The stick just past what the board takes for a push (21 of 128), which
// moves its cursor a pixel right.
constexpr int32_t kSmallPush = 0x80 + 49 + 13;
// The middle of what the board does not scroll by (160 to 352, 160 to 288),
// those ends, and how near the picture's edges the pointer scrolls it.
constexpr float kBoardEdge = 44.0f;
constexpr float kBoardPush = 1.6f;

// The Insectron's battle has lists and a pad reader of its own (INSECT.BIN):
// InsectCursorSetInput(set), and InsectBattleCursorUpdate(battle, page, list,
// list, dx, dy, step x, step y, at once, widget...), which puts the one arrow at
// the page's cell, counted from that widget.
constexpr uint32_t kInsectInput = 0x00511090u;
constexpr uint32_t kInsectArrowUpdate = 0x004F43A0u;
constexpr uint32_t kInsectUis = 0x00525FF0u, kInsectUiSize = 0x14u; // its lists of widgets
constexpr uint32_t kInsectArrowUi = kInsectUis + kInsectUiSize, kInsectArrow = 0xC37Du;
// The set: its pads, the pages open (the last is the one that takes input), what
// it does (2: nothing, 0x20: the other pad's turn) and where the camera is and
// looks, which the board's directions go by.
constexpr uint32_t kSetPads = 0x00u, kSetPages = 0x0Cu, kSetFlags = 0x2Cu, kSetFrom = 0x40u, kSetTo = 0x50u;
constexpr uint32_t kSetPageCount = 8u;
// A page: its number, and in bytes, x then y, the cell, the scroll, the cells
// shown and the farthest scroll; its flags (0x10: the board's, whose directions
// turn with the camera).
constexpr uint32_t kPageCell = 0x08u, kPageScroll = 0x0Au, kPageShown = 0x0Cu, kPageEnd = 0x0Eu, kPageFlags = 0x18u;
constexpr uint32_t kPageBoard = 0x10u;
// The page a piece is first placed on is two rows of the board: the player's own
// are the last ones. From the set, whose turn it is.
constexpr int kPagePlace = 9, kPlaceRow = 5;
constexpr uint32_t kSetPlayer = 0x5EF1u - 0x4F90u;
// The board's cells, 4 wide, the middle of the third column and the fourth row at
// 0; their height; the camera's matrix to the GS's screen, and that screen's corner.
constexpr float kBoardCell = 4.0f, kBoardColumn = 2.0f, kBoardRow = 3.0f;
constexpr uint32_t kBoardHeight = 0x0047D878u;
constexpr uint32_t kView = 0x004810A4u, kViewCamera = 0x0F20u, kCameraMatrix = 0x01C0u;
constexpr float kScreenLeft = 2048.0f - 256.0f, kScreenTop = 2048.0f - 224.0f;
// The page of the player's insects, whose rows are wider than the others'.
constexpr int kPageTeam = 1;
constexpr float kTeamWide = 430.0f;

constexpr float kFrameWidth = 512.0f;
constexpr float kFrameHeight = 448.0f;
// How far past the middle between two cells the pointer goes before the other
// is selected, in cells, so that a hand at rest never flickers.
constexpr float kHold = 0.06f;
// How far from the outer cells' middles the pointer is still on them: in
// cells, and in a list one cell wide or high, in pixels.
constexpr float kReachCells = 0.7f;
constexpr float kReachBefore = 48.0f;
constexpr float kReachAfter = 170.0f;
// In a grid of rows and columns the up arrow rests this far right of and below
// the middle of its cell: the items' (the dashed frame, 40 by 46, at the arrow
// less 36 and 39: MenuInvGridSelectState), and the Options', their rows 30
// pixels high, less far below. On a button, at its middle.
constexpr float kCellRest = 16.0f;
constexpr float kCellRestShare = 0.37f;
// The arrow's place on its cell bobs by 6 pixels: averaged over some updates.
constexpr float kBobFollow = 0.05f;
// Where the arrow is kept while the pointer is shown: above the picture.
constexpr float kAway = -1000.0f;
// A menu is up while one of these functions ran in as many vsyncs: some of
// its states between two (a page turning) do not call them.
constexpr uint64_t kMenuGone = 40u;
// The longest a page of a menu loads with none, in vsyncs.
constexpr uint64_t kPageLoads = 240u;
// How long a notch of the wheel waits for a list, in vsyncs, and how many calls
// a grid has gone without an arrow when it is taken to have none.
constexpr uint64_t kWheelLasts = 30u;
constexpr int kNoArrow = 10;

PS2Runtime::RecompiledFunction g_gridOriginal = nullptr;
PS2Runtime::RecompiledFunction g_moveOriginal = nullptr;
PS2Runtime::RecompiledFunction g_setPosOriginal = nullptr;
PS2Runtime::RecompiledFunction g_yesNoOriginal = nullptr;
PS2Runtime::RecompiledFunction g_tabCycleOriginal = nullptr;
PS2Runtime::RecompiledFunction g_selectTabOriginal = nullptr;
PS2Runtime::RecompiledFunction g_boardOriginal = nullptr;
PS2Runtime::RecompiledFunction g_boardGetOriginal = nullptr;
PS2Runtime::RecompiledFunction g_insectInputOriginal = nullptr;
PS2Runtime::RecompiledFunction g_insectArrowOriginal = nullptr;

bool g_enabled = false;
bool g_trace = false;
std::atomic<int> g_size{70}; // the option's

// The window's thread to the game's: the pointer's place in the picture's
// pixels, how often it has moved, whether it is over the picture and the
// mouse in use, the wheel's notches and the clicks not taken yet.
std::atomic<float> g_x{0.0f};
std::atomic<float> g_y{0.0f};
std::atomic<uint32_t> g_moves{0u};
std::atomic<bool> g_over{false};
std::atomic<int> g_wheel{0};
std::atomic<uint64_t> g_wheelAt{0u}; // the vsync of its last notch
std::atomic<uint32_t> g_clicks{0u};
std::atomic<bool> g_leftDown{false};
std::atomic<uint32_t> g_backs{0u};
// And back: the vsync a menu last ran at, and whether the pointer is shown.
std::atomic<uint64_t> g_menuAt{0u};
std::atomic<bool> g_mouse{false};
std::atomic<uint64_t> g_floorAt{0u}; // the vsync the mouse last moved the floor at

// The game's thread from here on.
uint32_t g_movesSeen = 0u;
uint32_t g_clicksSeen = 0u;
bool g_crossDue = false;   // a click was seen, not its Cross yet
uint64_t g_answerDue = 0u; // when an answer was clicked, to be given; 0 for none
uint64_t g_clickAt = 0u;   // when it last did, in vsyncs
uint64_t g_namesAt = 0u;   // the vsync the screen a name is typed on last ran at
bool g_byKey = false;      // Cross was pressed, at this call, and not by the mouse
bool g_again = false;      // look for the cell though the pointer is still
bool g_inGrid = false;     // inside MenuGridCursorInput
uint32_t g_grid = 0u;      // the grid whose arrow is known
bool g_known = false;
int g_unknown = 0;         // its calls without one
uint32_t g_step = 0u;      // its step across, where it has none of its own
bool g_upArrow = false;    // which way it points
uint32_t g_arrow = 0u;     // its widget
uint32_t g_arrowUi = 0u;
uint32_t g_drawn = 0u;     // the widget with its picture: itself, or a child
float g_tip[2] = {};       // its tip's place from its cell's
float g_rest[2] = {};      // the same less its window's, which slides in
float g_anchor = 0.0f;     // its left from its tip
bool g_crossing = false;   // on the way to another part of a screen
int g_leaving = 0;         // on the way out of one
uint64_t g_partsAt = 0u;   // the vsync one last ran at
uint32_t g_backsSeen = 0u;
uint32_t g_answerUi = 0u;  // the message whose answers the arrow was last at
float g_answerX = 0.0f, g_answerY = 0.0f;
uint64_t g_answerAt = 0u;  // when, in vsyncs
bool g_pointed = false;    // the mouse moved or clicked, at this call of the grid
int g_dropCross = 0;       // calls for which the click that chose a member is not Cross
int g_amountHeld = 0;      // calls an arrow of the amount's box has been held for
uint32_t g_amountWay = 0u;
int g_tab = -1;            // the tab clicked, for the game to open
int g_tabWanted = -1;      // the same, until it is open
int g_tabTries = 0;

struct Arrow
{
    uint32_t ui = 0u, id = 0u;
    int16_t size[2] = {}; // its picture's: another menu's list may get the address
    bool away = false;
};
std::vector<Arrow> g_arrows;

// What the pad had, put back once the function handed it is done.
struct PadKept
{
    uint32_t pad = 0u;
    uint32_t held = 0u, before = 0u, stickX = 0u, stickY = 0u;
} g_kept;

template <typename T>
T get(const uint8_t *rdram, uint32_t address)
{
    T value{};
    std::memcpy(&value, rdram + (address & 0x1FFFFFFFu), sizeof(value));
    return value;
}

template <typename T>
void put(uint8_t *rdram, uint32_t address, T value)
{
    std::memcpy(rdram + (address & 0x1FFFFFFFu), &value, sizeof(value));
}

void setArgument(R5900Context *ctx, int reg, int32_t value)
{
    ctx->r[reg] = _mm_set_epi64x(0, static_cast<int64_t>(value));
}

struct TestPoint
{
    float x = 0.0f, y = 0.0f;
    double read = 0.0;
    char what = 0;
};
std::vector<TestPoint> g_test;
size_t g_testNext = 0u;

void readTest()
{
    const char *value = std::getenv("RG_MENU_CURSOR_TEST");
    while (value && *value)
    {
        TestPoint point;
        char comma = 0;
        if (std::sscanf(value, "%f,%f,%lf%c%c", &point.x, &point.y, &point.read, &comma, &point.what) < 3)
        {
            std::fprintf(stderr, "[rg] menu cursor: RG_MENU_CURSOR_TEST not understood from \"%s\"\n", value);
            return;
        }
        if (comma != ',')
        {
            point.what = 0;
        }
        g_test.push_back(point);
        value = std::strchr(value, ';');
        value = value ? value + 1 : nullptr;
    }
}

void playTest()
{
    if (g_testNext >= g_test.size())
    {
        return;
    }
    const double reads = ps2_stubs::getPadDebugSnapshot().ports[0][0].readCount;
    while (g_testNext < g_test.size() && reads >= g_test[g_testNext].read)
    {
        const TestPoint &p = g_test[g_testNext++];
        g_x.store(p.x);
        g_y.store(p.y);
        g_over.store(true);
        g_moves.fetch_add(1u);
        if (p.what == 'w')
        {
            g_wheel.fetch_add(1);
            g_wheelAt.store(ps2PadCurrentGuestFrame());
        }
        if (p.what == 'b')
        {
            g_backs.fetch_add(1u);
        }
        if (p.what == 'c')
        {
            g_clicks.fetch_add(1u);
        }
    }
}

// A menu of ours runs: who has the arrow now. `directions`: the pad's new ones.
// Answers whether the pointer moved.
bool follow(uint32_t directions)
{
    g_menuAt.store(ps2PadCurrentGuestFrame(), std::memory_order_relaxed);
    playTest();
    const uint32_t moves = g_moves.load(std::memory_order_acquire);
    const bool moved = moves != g_movesSeen;
    g_movesSeen = moves;
    // Between two menus the pointer is away for a moment: whose turn it is stays.
    if (directions != 0u)
    {
        g_mouse.store(false, std::memory_order_relaxed);
    }
    else if (moved)
    {
        g_mouse.store(true, std::memory_order_relaxed);
    }
    return moved;
}

bool mouse()
{
    return g_mouse.load(std::memory_order_relaxed) && g_over.load(std::memory_order_relaxed);
}

// The pointer for a menu's call, `fresh` the pad's new buttons: whether it moved
// or clicked, and whether it clicked. Sets g_byKey.
bool takePointer(uint32_t fresh, bool &click)
{
    const bool moved = follow(fresh & kDirections);
    const uint32_t clicks = g_clicks.load(std::memory_order_acquire);
    click = clicks != g_clicksSeen;
    g_clicksSeen = clicks;
    if (click || g_leftDown.load(std::memory_order_relaxed))
    {
        g_clickAt = ps2PadCurrentGuestFrame();
    }
    g_crossDue = g_crossDue || click;
    // The keyboard's takes what is selected, wherever the pointer is.
    const bool crossed = (fresh & kCross) != 0u;
    g_byKey = crossed && ps2PadCurrentGuestFrame() - g_clickAt > (g_crossDue ? kCrossLate : kClickLasts);
    g_crossDue = g_crossDue && !crossed;
    // A click takes the cell under the pointer, moved to it or not.
    return moved || (mouse() && (click || (crossed && !g_byKey)));
}

// A widget's record in the list `ui` (UiFindWidget): a node's record, and
// the next node; a record starts with its number.
uint32_t findWidget(const uint8_t *rdram, uint32_t ui, uint32_t id)
{
    uint32_t node = ui != 0u ? get<uint32_t>(rdram, ui) : 0u;
    for (int i = 0; node != 0u && i < 4096; ++i)
    {
        const uint32_t record = get<uint32_t>(rdram, node);
        if (record == 0u || get<uint16_t>(rdram, record) == id)
        {
            return record;
        }
        node = get<uint32_t>(rdram, node + 8u);
    }
    return 0u;
}

// The widget that draws `record`: itself, or, with no sprites of its own, a
// child with some (the main menu's arrow is an empty 0x227 and its picture
// 0x228).
uint32_t drawnWidget(const uint8_t *rdram, uint32_t ui, uint32_t record)
{
    if (get<uint32_t>(rdram, record + kWidgetSprites) != 0u)
    {
        return record;
    }
    const uint16_t id = get<uint16_t>(rdram, record);
    uint32_t node = get<uint32_t>(rdram, ui);
    for (int i = 0; node != 0u && i < 4096; ++i)
    {
        const uint32_t child = get<uint32_t>(rdram, node);
        if (child == 0u)
        {
            break;
        }
        if (child != record && get<uint16_t>(rdram, child + kWidgetParent) == id &&
            get<uint32_t>(rdram, child + kWidgetSprites) != 0u)
        {
            return child;
        }
        node = get<uint32_t>(rdram, node + 8u);
    }
    return record;
}

// Where a widget's place is counted from: its parents' places added up, as
// UiDrawWidgets does (an item's window for its arrow; most have none).
void widgetOrigin(const uint8_t *rdram, uint32_t ui, uint32_t record, float (&origin)[2])
{
    origin[0] = origin[1] = 0.0f;
    for (int i = 0; record != 0u && i < 16; ++i)
    {
        const uint32_t parent = get<uint16_t>(rdram, record + kWidgetParent);
        record = parent != 0u ? findWidget(rdram, ui, parent) : 0u;
        if (record != 0u)
        {
            for (uint32_t axis = 0; axis < 2u; ++axis)
            {
                origin[axis] += get<float>(rdram, record + kWidgetPlace + axis * 4u);
            }
        }
    }
}

// Whether a widget is drawn: it and its parents neither hidden nor faded out.
bool shown(const uint8_t *rdram, uint32_t ui, uint32_t record)
{
    for (int i = 0; record != 0u && i < 16; ++i)
    {
        if ((get<uint16_t>(rdram, record + kWidgetFlags) & 1u) != 0u ||
            get<float>(rdram, record + kWidgetAlpha) <= 0.0f)
        {
            return false;
        }
        const uint32_t parent = get<uint16_t>(rdram, record + kWidgetParent);
        record = parent != 0u ? findWidget(rdram, ui, parent) : 0u;
    }
    return true;
}

int16_t gridValue(const uint8_t *rdram, uint32_t field, uint32_t axis)
{
    const int16_t value = get<int16_t>(rdram, g_grid + field + axis * 2u);
    return field == kGridStep && axis == 0u && value == 0 ? static_cast<int16_t>(g_step) : value;
}

float reachAfter(const uint8_t *rdram)
{
    const bool wide = std::any_of(std::begin(kWideLists), std::end(kWideLists), [&](const uint32_t (&list)[2]) {
        return g_arrow == list[1] && g_arrowUi == get<uint32_t>(rdram, list[0]);
    });
    return wide ? kReachWide : kReachAfter;
}

// The cell of one axis under the pointer at `at`, false away from them all.
bool cellAt(const uint8_t *rdram, uint32_t axis, float at, float rest, int &cell)
{
    const int now = gridValue(rdram, kGridCell, axis), last = gridValue(rdram, kGridLast, axis);
    const float place = g_tip[axis] - rest + static_cast<float>(gridValue(rdram, kGridPlace, axis));
    const int step = gridValue(rdram, kGridStep, axis);
    const auto shown = [&](int i) {
        const float x = place + static_cast<float>(step * i);
        return axis == 0u ? rg::uifit::shownX(x, x + rest + g_anchor, g_arrowUi, g_drawn) : x;
    };
    cell = now;
    if (last <= 0 || step == 0)
    {
        return at >= shown(now) - (axis == 0u ? kReachBefore : 24.0f) &&
               at <= shown(now) + (axis == 0u ? reachAfter(rdram) : 24.0f);
    }
    const float wide = std::max(1.0f, std::abs(shown(last) - shown(0)) / static_cast<float>(last));
    float nearest = std::abs(at - shown(now)) - 2.0f * kHold * wide;
    for (int i = 0; i <= last; ++i)
    {
        const float far = std::abs(at - shown(i));
        if (i != now && far < nearest)
        {
            nearest = far;
            cell = i;
        }
    }
    return std::abs(at - shown(cell)) <= kReachCells * wide;
}

// Leaves the axis one cell short of `target` and answers the direction that
// takes the last step.
uint32_t stepTo(uint8_t *rdram, uint32_t axis, int target)
{
    put<int16_t>(rdram, g_grid + kGridCell + axis * 2u, static_cast<int16_t>(target > 0 ? target - 1 : 1));
    return target > 0 ? (axis == 0u ? kRight : kDown) : (axis == 0u ? kLeft : kUp);
}

// The wheel, in a list with more than it shows: from its last cell shown one
// down, or from its first one up, as the game scrolls it.
uint32_t scrollBy(uint8_t *rdram, int notches)
{
    const int last = gridValue(rdram, kGridLast, 1u), end = gridValue(rdram, kGridEnd, 1u);
    const int scroll = gridValue(rdram, kGridScroll, 1u);
    if (notches > 0 ? scroll + last >= end : scroll <= 0)
    {
        return 0u;
    }
    put<int16_t>(rdram, g_grid + kGridCell + 2u, static_cast<int16_t>(notches > 0 ? last : 0));
    return notches > 0 ? kDown : kUp;
}

void keepPad(const uint8_t *rdram, uint32_t pad)
{
    g_kept = {pad, get<uint32_t>(rdram, pad + kPadHeld), get<uint32_t>(rdram, pad + kPadBefore),
              get<uint32_t>(rdram, pad + kPadStickX), get<uint32_t>(rdram, pad + kPadStickY)};
}

void putPadBack(uint8_t *rdram)
{
    if (g_kept.pad != 0u)
    {
        put(rdram, g_kept.pad + kPadHeld, g_kept.held);
        put(rdram, g_kept.pad + kPadBefore, g_kept.before);
        put(rdram, g_kept.pad + kPadStickX, g_kept.stickX);
        put(rdram, g_kept.pad + kPadStickY, g_kept.stickY);
        g_kept.pad = 0u;
    }
}

// A row of tabs, or of members' portraits, that L1 and R1 turn: where its
// widget is, its sprites a tab, and the tab open, which the menu's own code
// counts from. A click leaves the one beside the tab wanted open and presses
// the button once, so that the menu opens it as it does any.
struct Row
{
    uint32_t menu;      // the pointer to the menu's object
    uint32_t ui;        // the list's pointer: from the object, or, an address, a global's
    uint32_t widget;
    uint32_t sprites;   // a tab
    int tabs;           // at most
    uint32_t open;      // from the object
    uint32_t openBytes;
    uint32_t chosen;    // the member whose own tab it is (added to `open`), or 0
};
constexpr Row kRows[] = {
    {0x00482388u, 0x274u, 0x01EFu, 3u, 3, 0x284u, 4u, 0u},         // the Battle Recorder's
    {0x00482380u, 0x134u, 0x0247u, 3u, 2, 0x16Du, 1u, 0x175u},     // the Frog Log's
    {0x00484A58u, 0x40u, 0x005Eu, 3u, 5, 0x04u, 2u, 0u},           // the Factory's materials'
    {0x00482378u, kItemUiPointer, kPortraits, 1u, 8, 0x6Cu, 1u, 0u}, // Revelation's members
    {0x004845D4u, kShopUi, 0x0038u, 2u, 8, 0x11u, 1u, 0u},         // the shop's, selling
    {0x00484740u, kTransporterUi, 0x75FAu, 2u, 8, 0x11u, 1u, 0u},  // the Item Storage's
};
const Row *g_poked = nullptr; // the row whose button was pressed last call
int g_pokedTo = 0, g_pokedFrom = 0;

uint32_t rowOpen(const uint8_t *rdram, const Row &row)
{
    const uint32_t menu = get<uint32_t>(rdram, row.menu);
    return menu + row.open + (row.chosen != 0u ? get<uint8_t>(rdram, menu + row.chosen) : 0u);
}

int openTab(const uint8_t *rdram, const Row &row)
{
    const uint32_t at = rowOpen(rdram, row);
    return row.openBytes == 4u ? get<int32_t>(rdram, at) : row.openBytes == 2u ? get<int16_t>(rdram, at) : get<int8_t>(rdram, at);
}

void setOpenTab(uint8_t *rdram, const Row &row, int tab)
{
    const uint32_t at = rowOpen(rdram, row);
    if (row.openBytes == 4u)
    {
        put<int32_t>(rdram, at, tab);
    }
    else if (row.openBytes == 2u)
    {
        put<int16_t>(rdram, at, static_cast<int16_t>(tab));
    }
    else
    {
        put<int8_t>(rdram, at, static_cast<int8_t>(tab));
    }
}

// The row whose tab is under the pointer, of the list its arrow is in, and the
// tab.
const Row *rowAt(const uint8_t *rdram, float x, float y, int &tab)
{
    for (const Row &row : kRows)
    {
        const uint32_t menu = get<uint32_t>(rdram, row.menu);
        const uint32_t ui = menu == 0u ? 0u : get<uint32_t>(rdram, row.ui < 0x10000u ? menu + row.ui : row.ui);
        const uint32_t record = ui != 0u && ui == g_arrowUi ? findWidget(rdram, ui, row.widget) : 0u;
        if (record == 0u || !shown(rdram, ui, record))
        {
            continue;
        }
        const uint32_t sprites = get<uint32_t>(rdram, record + kWidgetSprites);
        float origin[2];
        widgetOrigin(rdram, ui, record, origin);
        const float left = origin[0] + get<float>(rdram, record + kWidgetPlace);
        const float top = origin[1] + get<float>(rdram, record + kWidgetPlace + 4u);
        for (int i = 0; sprites != 0u && i < row.tabs; ++i)
        {
            float from = 1e9f, to = -1e9f, high = 1e9f, low = -1e9f;
            for (uint32_t k = 0; k < row.sprites; ++k)
            {
                const uint32_t sprite = sprites + (static_cast<uint32_t>(i) * row.sprites + k) * kSpriteSize;
                const float px = get<int16_t>(rdram, sprite), py = get<int16_t>(rdram, sprite + 2u);
                if (px == -1.0f)
                {
                    return nullptr;
                }
                if (get<int16_t>(rdram, sprite + 4u) <= 0)
                {
                    continue; // one the game keeps no room for
                }
                from = std::min(from, px);
                to = std::max(to, px + get<int16_t>(rdram, sprite + 4u));
                high = std::min(high, py);
                low = std::max(low, py + get<int16_t>(rdram, sprite + 6u));
            }
            if (y >= top + high && y <= top + low &&
                x >= rg::uifit::shownX(left + from, left + from, ui, row.widget) &&
                x <= rg::uifit::shownX(left + to, left + to, ui, row.widget))
            {
                tab = i;
                return &row;
            }
        }
    }
    return nullptr;
}

// Whether the pointer is in a widget's sprite, of the size given or its own.
bool inSprite(const uint8_t *rdram, uint32_t ui, uint32_t id, uint32_t index, float wide = 0.0f, float high = 0.0f)
{
    const uint32_t record = findWidget(rdram, ui, id);
    const uint32_t sprites = record != 0u ? get<uint32_t>(rdram, record + kWidgetSprites) : 0u;
    if (sprites == 0u || !shown(rdram, ui, record))
    {
        return false;
    }
    const uint32_t at = sprites + index * kSpriteSize;
    wide = wide > 0.0f ? wide : get<int16_t>(rdram, at + 4u);
    high = high > 0.0f ? high : get<int16_t>(rdram, at + 6u);
    float origin[2];
    widgetOrigin(rdram, ui, record, origin);
    const float left = origin[0] + get<float>(rdram, record + kWidgetPlace) + get<int16_t>(rdram, at);
    const float top = origin[1] + get<float>(rdram, record + kWidgetPlace + 4u) + get<int16_t>(rdram, at + 2u);
    const float x = g_x.load(std::memory_order_relaxed), y = g_y.load(std::memory_order_relaxed);
    return wide > 0.0f && high > 0.0f && y >= top && y <= top + high && x >= rg::uifit::shownX(left, left, ui, id) &&
           x <= rg::uifit::shownX(left + wide, left + wide, ui, id);
}

// The Item Storage's bag under the pointer, if it is the one closed.
bool closedBagAt(const uint8_t *rdram)
{
    const uint32_t ui = get<uint32_t>(rdram, kTransporterUi);
    return ui != 0u && ui == g_arrowUi &&
           std::any_of(std::begin(kBags), std::end(kBags), [&](uint32_t id) { return inSprite(rdram, ui, id, 1u); });
}

// Whether the game keeps the bag's last tab (the special items) shut, as
// the game's own tab buttons do: MenuTabCycleWrap while weapons are combined or
// an item is carried, and Revelation's callback always.
bool lastTabClosed(const uint8_t *rdram, uint32_t menu)
{
    const uint32_t entry = get<uint32_t>(rdram, g_grid);
    for (uint32_t i = 0; entry != 0u && i < 8u; ++i)
    {
        if (get<uint32_t>(rdram, entry + kEntryCallbacks + i * 4u) == kRevelationTabs)
        {
            return true;
        }
    }
    return get<int32_t>(rdram, kCombining) != 0 ||
           (get<int8_t>(rdram, menu + kItemCarried) != 0 && get<uint8_t>(rdram, menu + kItemOpenMode) != 2u);
}

// Whether the grid's arrow is at the Load or Save screen's files.
bool onFiles(const uint8_t *rdram)
{
    return std::any_of(std::begin(kFiles), std::end(kFiles), [&](const Files &files) {
        return g_arrow == files.file && g_arrowUi == get<uint32_t>(rdram, files.listUi);
    });
}

// The bag's tab under the pointer, or -1: only with the tab row up, in the
// item menu's own grids (its list, and its arrow known).
int tabAt(const uint8_t *rdram, float x, float y)
{
    const uint32_t menu = get<uint32_t>(rdram, kItemMenuPointer), ui = get<uint32_t>(rdram, kItemUiPointer);
    if (menu == 0u || ui == 0u || g_arrow != kUpArrow || g_arrowUi != ui)
    {
        return -1;
    }
    const uint32_t row = findWidget(rdram, ui, kTabRow);
    const int tabs = get<int8_t>(rdram, menu + kItemTabs);
    const int open = tabs - (lastTabClosed(rdram, menu) ? 1 : 0);
    if (row == 0u || tabs <= 1 || tabs > 16)
    {
        return -1;
    }
    float origin[2];
    widgetOrigin(rdram, ui, row, origin);
    const float left = origin[0] + get<float>(rdram, row + kWidgetPlace) + kTabLeft;
    const float top = origin[1] + get<float>(rdram, row + kWidgetPlace + 4u);
    if (y < top + kTabTop || y > top + kTabBottom)
    {
        return -1;
    }
    for (int i = 0; i < open; ++i)
    {
        const float from = left + kTabWide * static_cast<float>(i);
        if (x >= rg::uifit::shownX(from, from, ui, kTabRow) &&
            x < rg::uifit::shownX(from + kTabWide, from + kTabWide, ui, kTabRow))
        {
            return i;
        }
    }
    return -1;
}

// The screen in parts a grid is of, and the part under the pointer, by its
// grid's tag; 0 for none.
const Parts *partsOf(const uint8_t *rdram, uint32_t list, uint32_t tag)
{
    for (const Parts &parts : kParts)
    {
        if (list == get<uint32_t>(rdram, kMenuList) && (tag == parts.members || tag == parts.bar || tag == parts.list))
        {
            return &parts;
        }
    }
    return nullptr;
}

uint32_t partAt(const uint8_t *rdram, const Parts &parts, float x, float y)
{
    float left = 0.0f, top = 0.0f;
    if (parts.widget != 0u)
    {
        const uint32_t record = findWidget(rdram, g_arrowUi, parts.widget);
        if (record == 0u)
        {
            return 0u;
        }
        float origin[2];
        widgetOrigin(rdram, g_arrowUi, record, origin);
        left = origin[0] + get<float>(rdram, record + kWidgetPlace);
        top = origin[1] + get<float>(rdram, record + kWidgetPlace + 4u);
    }
    const uint32_t id = parts.widget != 0u ? parts.widget : kPanelFrame;
    if (x < rg::uifit::shownX(left + parts.left, left, g_arrowUi, id) ||
        x > rg::uifit::shownX(left + parts.right, left, g_arrowUi, id))
    {
        return 0u;
    }
    const float at = y - top;
    const uint32_t menu = get<uint32_t>(rdram, parts.menu);
    const bool abilities = menu != 0u && get<int16_t>(rdram, menu + parts.abilities) > 0;
    return at >= parts.barTop && at <= parts.barBottom                   ? parts.bar
           : abilities && at > parts.barBottom && at <= parts.listBottom ? parts.list
                                                                         : 0u;
}

int partyCount(const uint8_t *rdram, bool reserve)
{
    const uint32_t party = get<uint32_t>(rdram, kGameData + kGameParty);
    const int most = reserve ? kMostReserve : std::clamp<int>(get<int16_t>(rdram, party + kPartySize), 0, kMostMembers);
    int count = 0;
    for (int i = 0; party != 0u && i < most; ++i)
    {
        count += get<int16_t>(rdram, party + (reserve ? kPartyReserve : kPartyMembers) + 2u * static_cast<uint32_t>(i)) >= 0;
    }
    return count;
}

// Whose panel or portrait the pointer is on in Allies and Strategy: the row, 0
// the party's and 1 the reserve's, and who in it.
bool memberAt(const uint8_t *rdram, bool reserves, float x, float y, int &row, int &column)
{
    const auto shownAt = [&](float at) { return rg::uifit::shownX(at, at, g_arrowUi, kPanelFrame); };
    float left = kPanelsLeft, wide = kPanelWide;
    row = 0;
    if (reserves && y >= kReserveTop && y <= kReserveBottom)
    {
        // As MenuPartyWidgetToCursorCell places them, by how many there are.
        const int count = partyCount(rdram, true);
        row = 1;
        left = count > 6 ? 78.0f : 85.0f;
        wide = count > 6 ? 54.0f : count == 6 ? 63.0f : 79.0f;
    }
    else if (y < kPanelsTop || y > kPanelsBottom)
    {
        return false;
    }
    const int count = partyCount(rdram, row == 1);
    for (column = 0; column < count; ++column)
    {
        const float from = left + wide * static_cast<float>(column);
        if (x >= shownAt(from) && x < shownAt(from + wide))
        {
            return true;
        }
    }
    return false;
}

// Whom an item is for, under the pointer: the row, 0 the party's and 1 the
// reserve's, and who in it.
bool whomAt(const uint8_t *rdram, float x, float y, int &row, int &column)
{
    const uint32_t frame = findWidget(rdram, g_arrowUi, kWhomFrame);
    if (frame == 0u)
    {
        return false;
    }
    float origin[2];
    widgetOrigin(rdram, g_arrowUi, frame, origin);
    y -= origin[1];
    row = y >= kWhomReserveTop ? 1 : 0;
    if (y < kWhomTop || y > kWhomReserveBottom || (row == 0 && y > kWhomBottom))
    {
        return false;
    }
    const int count = partyCount(rdram, row == 1), many = std::clamp(partyCount(rdram, true) - 5, 0, 2);
    for (column = 0; column < count; ++column)
    {
        const float from = origin[0] + (row == 0 ? kWhomLeft + kWhomStep * static_cast<float>(column)
                                                 : kWhomLeft + kWhomReserve[many][column]);
        const float to = from + (row == 0 ? kWhomWide : kWhomReserveWide[many] + 16.0f);
        if (x >= rg::uifit::shownX(from, from, g_arrowUi, kWhomFrame) &&
            x <= rg::uifit::shownX(to, to, g_arrowUi, kWhomFrame))
        {
            return true;
        }
    }
    return false;
}

// Whether it is for all of them: the frame is round them all.
bool whomAll(const uint8_t *rdram)
{
    const uint32_t frame = findWidget(rdram, g_arrowUi, kWhomFrame);
    const uint32_t sprites = frame != 0u ? get<uint32_t>(rdram, frame + kWidgetSprites) : 0u;
    return sprites != 0u && get<int16_t>(rdram, sprites + kFrameTopWidth) == kWhomAll;
}

// In the grid of whom to change a member with, how many cells before theirs
// each of a row is.
int swapShift(const uint8_t *rdram, int row)
{
    const int whom = get<uint8_t>(rdram, get<uint32_t>(rdram, kAlliesMenu) + kSwapFrom);
    return whom == (row == 1 ? partyCount(rdram, false) : 0) ? 1 : 0;
}

bool answering()
{
    return g_answerUi != 0u && ps2PadCurrentGuestFrame() - g_answerAt <= kAnswerGone;
}

// The card's slot under the pointer, given the one the arrow is at; -1 for none.
int slotAt(const uint8_t *rdram, int now, float x, float y)
{
    const uint32_t message = get<uint16_t>(rdram, kMessage);
    const auto shownAt = [&](float at) { return rg::uifit::shownX(at, at, g_answerUi, message); };
    const float first = g_answerY + kArrowMiddle - kSlotLine * (static_cast<float>(now) + 0.5f);
    const int slot = static_cast<int>(std::floor((y - first) / kSlotLine));
    return slot >= 0 && slot < 2 && x >= shownAt(g_answerX - kSlotLeft) && x <= shownAt(g_answerX + kSlotWide) ? slot : -1;
}

// The answer under the pointer, 0 yes and 1 no; -1 for none.
int answerAt(const uint8_t *rdram)
{
    const uint32_t message = get<uint16_t>(rdram, kMessage);
    for (uint32_t answer = 0; answer < 2u; ++answer)
    {
        if (inSprite(rdram, g_answerUi, message, kYesSprite + answer, kAnswerWide, kAnswerHigh))
        {
            return static_cast<int>(answer);
        }
    }
    return -1;
}

const Question *questionOf(const uint8_t *rdram, uint32_t list, uint32_t tag)
{
    for (const Question &question : kQuestions)
    {
        const uint32_t ui = get<uint32_t>(rdram, question.ui);
        if (list != 0u && list == get<uint32_t>(rdram, question.list) && tag == question.tag && ui != 0u)
        {
            const uint32_t record = findWidget(rdram, ui, question.widget);
            if (record != 0u && shown(rdram, ui, record))
            {
                return &question;
            }
        }
    }
    return nullptr;
}

const Amount *amountOf(const uint8_t *rdram, uint32_t list, uint32_t tag)
{
    for (const Amount &amount : kAmounts)
    {
        if (tag == amount.tag && (amount.list == 0u || list == get<uint32_t>(rdram, amount.list)))
        {
            return &amount;
        }
    }
    return nullptr;
}

// Presses the button to the answer under the pointer; away from both a click
// is not Cross. Those screens read Cross before the button, so a click on the
// other answer goes to it first and gives it on the next call. For what reads
// the pad after it, until its next read.
void pointAnswer(uint8_t *rdram, uint32_t pad, int answer, int now)
{
    const uint32_t held = get<uint32_t>(rdram, pad + kPadHeld), before = get<uint32_t>(rdram, pad + kPadBefore);
    const uint64_t vsync = ps2PadCurrentGuestFrame();
    const bool due = g_answerDue != 0u && vsync - g_answerDue <= kAnswerLate;
    const uint32_t press = answer < 0 || answer == now || !(g_pointed || due) ? 0u : answer > now ? kRight : kLeft;
    const bool give = due && answer == now;
    if (press == 0u)
    {
        g_answerDue = 0u;
    }
    else if ((held & ~before & kCross) != 0u)
    {
        g_answerDue = std::max<uint64_t>(vsync, 1u);
    }
    const bool hold = answer < 0 || press != 0u;
    put<uint32_t>(rdram, pad + kPadHeld, (held & ~(press != 0u ? kDirections : 0u)) | press | (give ? kCross : 0u));
    put<uint32_t>(rdram, pad + kPadBefore, ((before & ~press) | (hold ? kCross : 0u)) & ~(give ? kCross : 0u));
    if (g_trace && press != 0u)
    {
        std::fprintf(stderr, "[rg] menu cursor: answer %d to %d\n", now, answer);
    }
}

// The title's row under the pointer, -1 for none.
int titleRowAt(const uint8_t *rdram, float x, float y)
{
    const uint32_t ui = get<uint32_t>(rdram, kTitleUi);
    const auto shownAt = [&](float at) { return rg::uifit::shownX(at, at, ui, kTitleBand); };
    const float high = get<int16_t>(rdram, kTitleFour) != 0 ? 20.0f : 24.0f;
    const int row = static_cast<int>(std::floor((y - kTitleTop) / high));
    return row >= 0 && row <= gridValue(rdram, kGridLast, 1u) && x >= shownAt(kTitleLeft) &&
                   x <= shownAt(kTitleLeft + kTitleWide)
               ? row
               : -1;
}

void yesNo(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (mouse() && !g_byKey && answering())
    {
        pointAnswer(rdram, kMenuPad, answerAt(rdram), get<int32_t>(rdram, getRegU32(ctx, 4)));
    }
    g_yesNoOriginal(rdram, ctx, runtime);
}

// The button that goes to `to`, pressed for the grid and for the menu after it,
// and where to go to it from.
int cycleTo(uint8_t *rdram, uint32_t pad, int to)
{
    const uint32_t held = get<uint32_t>(rdram, pad + kPadHeld), before = get<uint32_t>(rdram, pad + kPadBefore);
    put<uint32_t>(rdram, pad + kPadHeld, (held & ~(kDirections | kCross | kL1 | kR1)) | (to > 0 ? kR1 : kL1));
    put<uint32_t>(rdram, pad + kPadBefore, before & ~(kL1 | kR1));
    return to > 0 ? to - 1 : 1;
}

// Allies' two grids, on a click on somebody: left beside them, in their row,
// as the menu's own callback goes on from there.
void chooseAlly(uint8_t *rdram, uint32_t grid, uint32_t pad, bool swap, int row, int column)
{
    if (swap)
    {
        // The one to be changed is not a cell of it: the first cell is the
        // next one along if they are the first of their row, and it is a
        // cell shorter if the first or the last (MenuPartySwapCursorUpdateCb).
        const int members = partyCount(rdram, false);
        const int whom = get<uint8_t>(rdram, get<uint32_t>(rdram, kAlliesMenu) + kSwapFrom);
        const bool same = (whom >= members) == (row == 1);
        const int at = whom - (row == 1 ? members : 0), last = partyCount(rdram, row == 1) - 1;
        if (same && at == column)
        {
            return;
        }
        const int16_t step = row == 1 ? 0x50 : 0x82;
        put<int16_t>(rdram, grid + kGridPlace, static_cast<int16_t>((row == 1 ? 0x8F : 0xD0) + (same && at == 0 ? step : 0)));
        put<int16_t>(rdram, grid + kGridPlace + 2u, row == 1 ? 0x196 : 0xBE);
        put<int16_t>(rdram, grid + kGridStep, step);
        put<int16_t>(rdram, grid + kGridLast, static_cast<int16_t>(last - (same && (at == 0 || at == last) ? 1 : 0)));
        column -= same && at == 0 ? 1 : 0;
    }
    else if (get<int16_t>(rdram, grid + kGridCell + 2u) == 0 && row == 1)
    {
        put<int16_t>(rdram, kAlliesColumn, get<int16_t>(rdram, grid + kGridCell));
    }
    put<int16_t>(rdram, kAlliesRow, static_cast<int16_t>(row));
    put<int16_t>(rdram, grid + kGridCell + 2u, static_cast<int16_t>(row));
    put<int16_t>(rdram, grid + kGridCell, static_cast<int16_t>(cycleTo(rdram, pad, column)));
}

// A box that asks how many: its arrows by click, held down or by the wheel, a
// click on the number or near it to take it.
void amountBox(uint8_t *rdram, const Amount &box, uint32_t pad, uint32_t held, uint32_t before, bool click)
{
    const uint32_t menu = get<uint32_t>(rdram, box.menu);
    const uint32_t ui = menu != 0u && box.ui != 0u ? get<uint32_t>(rdram, menu + box.ui) : menu;
    const uint32_t record = ui != 0u ? findWidget(rdram, ui, box.widget) : 0u;
    if (record == 0u)
    {
        return;
    }
    float origin[2];
    widgetOrigin(rdram, ui, record, origin);
    const uint32_t sprites = get<uint32_t>(rdram, record + kWidgetSprites);
    if (g_trace && click)
    {
        std::fprintf(stderr, "[rg] menu cursor: amount box at %.0f, %.0f:", origin[0] + get<float>(rdram, record + kWidgetPlace),
                     origin[1] + get<float>(rdram, record + kWidgetPlace + 4u));
        for (uint32_t i = 0; sprites != 0u && i < 16u && get<int16_t>(rdram, sprites + i * kSpriteSize) != -1; ++i)
        {
            const uint32_t at = sprites + i * kSpriteSize;
            std::fprintf(stderr, " (%d,%d %dx%d)", get<int16_t>(rdram, at), get<int16_t>(rdram, at + 2u),
                         get<int16_t>(rdram, at + 4u), get<int16_t>(rdram, at + 6u));
        }
        std::fprintf(stderr, "\n");
    }
    const float left = origin[0] + get<float>(rdram, record + kWidgetPlace) + box.left;
    const float top = origin[1] + get<float>(rdram, record + kWidgetPlace + 4u) + box.top;
    const auto shownAt = [&](float at) { return rg::uifit::shownX(at, at, ui, box.widget); };
    const float x = g_x.load(std::memory_order_relaxed), y = g_y.load(std::memory_order_relaxed);
    const bool in = x >= shownAt(left) && x <= shownAt(left + box.wide) && y >= top && y <= top + box.high;
    const uint32_t over = !in                                          ? 0u
                          : x < shownAt(left + box.arrow)              ? kLeft
                          : x > shownAt(left + box.wide - box.arrow)   ? kRight
                                                                       : 0u;
    uint32_t press = 0u;
    if (click && over != 0u)
    {
        press = g_amountWay = over;
        g_amountHeld = 0;
    }
    else if (g_amountWay != 0u && over == g_amountWay && ((held & kCross) != 0u || g_amountHeld < 2))
    {
        ++g_amountHeld;
        press = g_amountHeld >= kAmountWait && (g_amountHeld - kAmountWait) % kAmountEvery == 0 ? over : 0u;
    }
    else
    {
        g_amountWay = 0u;
        const int wheel = std::clamp(g_wheel.load(std::memory_order_relaxed), -1, 1);
        g_wheel.fetch_sub(wheel, std::memory_order_relaxed);
        press = wheel < 0 ? kRight : wheel > 0 ? kLeft : 0u;
    }
    const bool takes = over == 0u && x >= shownAt(left - box.before) && x <= shownAt(left + box.wide + box.after) &&
                       y >= top - box.above && y <= top + box.high + box.below;
    const uint32_t cross = takes && g_amountWay == 0u ? 0u : kCross;
    if (press != 0u || cross != 0u)
    {
        put<uint32_t>(rdram, pad + kPadHeld, (held & ~(press != 0u ? kDirections | cross : cross)) | press);
        put<uint32_t>(rdram, pad + kPadBefore, before & ~press);
    }
}

void afterGrid(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t)
{
    g_inGrid = false;
    putPadBack(rdram);
}

// The Factory's floor, while a part is placed, moved or removed there: its
// place stays in the middle of the view, which goes with it, so the mouse
// moves that place rather than a pointer. Answers whether the floor is it.
bool moveFloor(uint8_t *rdram)
{
    const uint32_t floor = get<uint32_t>(rdram, kGameMode) == kFactoryMode ? get<uint32_t>(rdram, kFactoryObject) : 0u;
    const int32_t state = floor != 0u ? get<int32_t>(rdram, floor + kFloorState) : 0;
    if (state != kFloorPlace && state != kFloorRemove && state != kFloorMove)
    {
        return false;
    }
    const uint64_t now = ps2PadCurrentGuestFrame();
    const bool back = now - g_floorAt.exchange(now, std::memory_order_relaxed) > kFloorGone;
    float move[2];
    rg::mousecamera::takeMotion(move[0], move[1]);
    // The game brings the place to the middle of its cell: ours is kept for
    // as long as the mouse goes on, or a slow hand would never leave a cell.
    static float at[2] = {};
    static int left = 0;
    static int32_t was = 0;
    if (back || std::exchange(was, state) != state)
    {
        was = state;
        left = 0; // the game has put the place elsewhere
    }
    if (move[0] == 0.0f && move[1] == 0.0f)
    {
        left = std::max(left - 1, 0);
    }
    else
    {
        if (left == 0)
        {
            at[0] = get<float>(rdram, floor + kFloorAt);
            at[1] = get<float>(rdram, floor + kFloorAt + 8u);
        }
        left = kFloorHold;
        const float angle = get<float>(rdram, floor + kFloorAngle), far = get<float>(rdram, floor + kFloorDistance);
        const float right = move[0] * far * kFloorSpeed, down = move[1] * far * kFloorSpeed;
        const float from = get<float>(rdram, floor + kFloorFrom), to = get<float>(rdram, floor + kFloorTo);
        at[0] = std::clamp(at[0] + right * std::cos(angle) + down * std::sin(angle), from, to);
        at[1] = std::clamp(at[1] - right * std::sin(angle) + down * std::cos(angle), from, to);
    }
    if (left > 0)
    {
        for (const uint32_t place : {kFloorAt, kFloorGoal, kFloorFree})
        {
            put<float>(rdram, floor + place, at[0]);
            put<float>(rdram, floor + place + 8u, at[1]);
        }
    }
    return true;
}

void afterFloor(uint8_t *, R5900Context *, PS2Runtime *, uint32_t)
{
    g_inGrid = false;
}

int16_t pictureSize(const uint8_t *rdram, uint32_t ui, uint32_t record, uint32_t axis)
{
    const uint32_t sprites = get<uint32_t>(rdram, drawnWidget(rdram, ui, record) + kWidgetSprites);
    return sprites != 0u ? get<int16_t>(rdram, sprites + 4u + axis * 2u) : int16_t{0};
}

Arrow &arrowOf(const uint8_t *rdram, uint32_t ui, uint32_t id, uint32_t record)
{
    const auto known = std::find_if(g_arrows.begin(), g_arrows.end(),
                                    [&](const Arrow &arrow) { return arrow.ui == ui && arrow.id == id; });
    Arrow &arrow = known != g_arrows.end() ? *known : g_arrows.emplace_back(Arrow{ui, id});
    arrow.size[0] = pictureSize(rdram, ui, record, 0u);
    arrow.size[1] = pictureSize(rdram, ui, record, 1u);
    return arrow;
}

// A widget's own place in the picture, its parents' in it; false for none.
bool widgetPlace(const uint8_t *rdram, uint32_t ui, uint32_t id, float (&place)[2])
{
    const uint32_t record = findWidget(rdram, ui, id);
    if (record == 0u)
    {
        return false;
    }
    widgetOrigin(rdram, ui, record, place);
    place[0] += get<float>(rdram, record + kWidgetPlace);
    place[1] += get<float>(rdram, record + kWidgetPlace + 4u);
    return true;
}

// A point of the world in the picture; false behind the camera.
bool worldShown(const uint8_t *rdram, const float (&world)[3], float (&at)[2])
{
    const uint32_t view = get<uint32_t>(rdram, kView);
    const uint32_t camera = view != 0u ? get<uint32_t>(rdram, view + kViewCamera) : 0u;
    if (camera == 0u)
    {
        return false;
    }
    const float place[4] = {world[0], world[1], world[2], 1.0f};
    float out[4] = {};
    for (uint32_t i = 0; i < 4u; ++i)
    {
        for (uint32_t j = 0; j < 4u; ++j)
        {
            out[i] += place[j] * get<float>(rdram, camera + kCameraMatrix + (j * 4u + i) * 4u);
        }
    }
    if (out[3] <= 0.0f)
    {
        return false;
    }
    at[0] = out[0] / out[3] - kScreenLeft;
    at[1] = out[1] / out[3] - kScreenTop;
    return true;
}

// Has the grid go to the cell under the pointer, if it moved, and take Cross
// there alone: away from the cells it stays held from before until the pad's
// next read, for the menu after the grid too.
void pointCell(uint8_t *rdram, uint32_t pad, const int (&target)[2], bool on)
{
    const uint32_t held = get<uint32_t>(rdram, pad + kPadHeld), before = get<uint32_t>(rdram, pad + kPadBefore);
    uint32_t press = 0u;
    for (uint32_t axis = 0; on && g_pointed && axis < 2u; ++axis)
    {
        if (target[axis] != gridValue(rdram, kGridCell, axis))
        {
            press |= stepTo(rdram, axis, target[axis]);
        }
    }
    if (!on)
    {
        put<uint32_t>(rdram, pad + kPadBefore, before | kCross);
    }
    keepPad(rdram, pad);
    put<uint32_t>(rdram, pad + kPadHeld, (held & ~kDirections) | press);
    put<uint32_t>(rdram, pad + kPadBefore, (before & ~press) | (on ? 0u : kCross));
    if (g_trace && g_pointed)
    {
        std::fprintf(stderr, "[rg] menu cursor: %.0f, %.0f: press %x to %d, %d%s\n", g_x.load(std::memory_order_relaxed),
                     g_y.load(std::memory_order_relaxed), press, target[0], target[1], on ? "" : " (away)");
    }
}

// A list's grid by its tag, 0 for none.
uint32_t gridOf(const uint8_t *rdram, uint32_t list, uint32_t tag)
{
    const uint32_t grids = get<uint32_t>(rdram, list + kListGrids), count = get<uint32_t>(rdram, list + kListCount);
    for (uint32_t i = 0; grids != 0u && i < std::min(count, 256u); ++i)
    {
        const uint32_t grid = grids + i * kGridSize, entry = get<uint32_t>(rdram, grid);
        if (entry != 0u && get<uint16_t>(rdram, entry) == tag)
        {
            return grid;
        }
    }
    return 0u;
}

// The screen a name is typed on, if the list is its; 0 for none.
uint32_t nameScreen(const uint8_t *rdram, uint32_t list)
{
    const uint32_t names = get<uint32_t>(rdram, kNameEntry);
    return names != 0u && list == get<uint32_t>(rdram, names + 4u) ? names : 0u;
}

// A key under the pointer, or a letter of the name: the nearest cell with one.
// The last column's keys are words.
bool nameCellAt(const uint8_t *rdram, uint32_t names, bool keys, float x, float y, int (&target)[2])
{
    const uint32_t ui = get<uint32_t>(rdram, names), id = keys ? kNameKeysWidget : kNameLettersWidget;
    float place[2];
    if (!widgetPlace(rdram, ui, id, place))
    {
        return false;
    }
    const float (&middle)[2] = keys ? kNameKeyMiddle : kNameLetterMiddle;
    const uint32_t cells = names + (keys ? kNameKeyCells : kNameLetterCells);
    const float stepX = gridValue(rdram, kGridStep, 0u), stepY = gridValue(rdram, kGridStep, 1u);
    const int lastX = std::min<int>(gridValue(rdram, kGridLast, 0u), kNameRow - 1), lastY = gridValue(rdram, kGridLast, 1u);
    const float left = place[0] + gridValue(rdram, kGridPlace, 0u), top = place[1] + gridValue(rdram, kGridPlace, 1u);
    float nearest = 1e9f;
    for (int row = 0; row <= lastY; ++row)
    {
        for (int column = 0; column <= lastX; ++column)
        {
            const char cell = get<char>(rdram, cells + static_cast<uint32_t>(row * kNameRow + column));
            if (cell == '_' || cell == '.' || cell == 0)
            {
                continue;
            }
            const float at = left + stepX * static_cast<float>(column) + middle[0];
            const float word = keys && column == lastX ? place[0] + kNameKeysWide : at;
            const float from = rg::uifit::shownX(at, at, ui, id), to = rg::uifit::shownX(word, word, ui, id);
            const float dx = std::max({from - x, x - to, 0.0f});
            const float dy = std::abs(y - top - stepY * static_cast<float>(row) - middle[1]);
            if (dx <= 0.8f * stepX && dy <= 0.6f * stepY && dx + dy < nearest)
            {
                nearest = dx + dy;
                target[0] = column;
                target[1] = row;
            }
        }
    }
    return nearest < 1e9f;
}

// How many letters the first row of the name has room for.
int nameLetters(const uint8_t *rdram, uint32_t names)
{
    int count = 0;
    for (int i = 0; i < kNameRow; ++i)
    {
        const char cell = get<char>(rdram, names + kNameLetterCells + static_cast<uint32_t>(i));
        count = cell != '_' && cell != '.' && cell != 0 ? i + 1 : count;
    }
    return count;
}

void pointNames(uint8_t *rdram, uint32_t names, uint32_t pad, uint32_t tag, bool click)
{
    const uint32_t ui = get<uint32_t>(rdram, names);
    const float x = g_x.load(std::memory_order_relaxed), y = g_y.load(std::memory_order_relaxed);
    const auto inBox = [&](uint32_t id, float wide, float high) {
        const uint32_t record = findWidget(rdram, ui, id);
        float place[2];
        return record != 0u && shown(rdram, ui, record) && widgetPlace(rdram, ui, id, place) && y >= place[1] &&
               y <= place[1] + high && x >= rg::uifit::shownX(place[0], place[0], ui, id) &&
               x <= rg::uifit::shownX(place[0] + wide, place[0] + wide, ui, id);
    };
    for (const uint32_t id : kNameHands)
    {
        // The keys' own is put there before this grid first runs.
        if (const uint32_t hand = findWidget(rdram, ui, id))
        {
            put<float>(rdram, hand + kWidgetPlace + 4u, kAway);
            arrowOf(rdram, ui, id, hand).away = true;
        }
    }
    if (tag == kNameAnswers)
    {
        const uint32_t question = findWidget(rdram, ui, kNameAnswersWidget);
        if (question == 0u || !shown(rdram, ui, question))
        {
            return; // the first message, which any click closes
        }
        const int answer = inSprite(rdram, ui, kNameAnswersWidget, 0u) ? 0 : inSprite(rdram, ui, kNameAnswersWidget, 1u) ? 1 : -1;
        pointAnswer(rdram, pad, answer, gridValue(rdram, kGridCell, 0u));
        return;
    }
    const uint32_t keysWidget = findWidget(rdram, ui, kNameKeysWidget);
    if ((tag != kNameKeys && tag != kNameLetters) || keysWidget == 0u || !shown(rdram, ui, keysWidget))
    {
        return;
    }
    int target[2] = {gridValue(rdram, kGridCell, 0u), gridValue(rdram, kGridCell, 1u)};
    const bool on = nameCellAt(rdram, names, tag == kNameKeys, x, y, target);
    // Triangle goes from the keys to the name and back: by a click on its sign
    // or on the name, and back as the pointer comes to the keys.
    const bool cross = click && inBox(kNameSwitchWidget, kNameSwitchWide, kNameSwitchHigh);
    const uint32_t letters = gridOf(rdram, get<uint32_t>(rdram, names + 4u), kNameLetters);
    const float nameWide = letters == 0u ? 0.0f
                                         : static_cast<float>(2 * get<int16_t>(rdram, letters + kGridPlace) +
                                                              get<int16_t>(rdram, letters + kGridStep) *
                                                                  nameLetters(rdram, names));
    const bool toName = tag == kNameKeys && click && !on && inBox(kNameLettersWidget, nameWide, kNameLettersHigh);
    const bool toKeys = tag == kNameLetters && g_pointed && inBox(kNameKeysWidget, kNameKeysWide, kNameKeysHigh);
    if (cross || toName || toKeys)
    {
        const uint32_t held = get<uint32_t>(rdram, pad + kPadHeld), before = get<uint32_t>(rdram, pad + kPadBefore);
        g_crossing = true;
        put<uint32_t>(rdram, pad + kPadHeld, (held & ~(kDirections | kCross)) | kTriangle);
        put<uint32_t>(rdram, pad + kPadBefore, before & ~kTriangle);
        return;
    }
    pointCell(rdram, pad, target, on);
}

// Answers whether the grid is one of the cage's own: not its bag's, nor a
// message, which Cross closes from anywhere.
bool pointCage(uint8_t *rdram, uint32_t pad, uint32_t tag)
{
    const uint32_t ui = get<uint32_t>(rdram, kCageUi), entry = get<uint32_t>(rdram, g_grid);
    const float x = g_x.load(std::memory_order_relaxed), y = g_y.load(std::memory_order_relaxed);
    const auto has = [&](uint32_t callback) {
        for (uint32_t i = 0; i < 8u; ++i)
        {
            if (get<uint32_t>(rdram, entry + kEntryCallbacks + i * 4u) == callback)
            {
                return true;
            }
        }
        return false;
    };
    const int lastX = gridValue(rdram, kGridLast, 0u), lastY = gridValue(rdram, kGridLast, 1u);
    int target[2] = {gridValue(rdram, kGridCell, 0u), gridValue(rdram, kGridCell, 1u)};
    bool on = false;
    float place[2];
    const uint32_t question = findWidget(rdram, ui, kCageQuestion);
    if (lastX == 1 && question != 0u && shown(rdram, ui, question))
    {
        const int answer = inSprite(rdram, ui, kCageAnswers, 0u) ? 0 : inSprite(rdram, ui, kCageAnswers, 1u) ? 1 : -1;
        pointAnswer(rdram, pad, answer, target[0]);
        return true;
    }
    for (const uint32_t (&pair)[2] : kCagePairs)
    {
        if (has(pair[0]) && get<int32_t>(rdram, pair[1]) != 0)
        {
            return false;
        }
    }
    if (std::find(std::begin(kCageInsectsGrids), std::end(kCageInsectsGrids), tag) != std::end(kCageInsectsGrids))
    {
        float nearest = kCageInsectReach;
        for (int i = 0; i <= lastX && i < 5; ++i)
        {
            const uint32_t insect = get<uint32_t>(rdram, kCageInsects + static_cast<uint32_t>(i) * 4u);
            const float world[3] = {get<float>(rdram, insect + kInsectPlace), get<float>(rdram, insect + kInsectPlace + 4u) + 0.5f * get<float>(rdram, insect + kInsectHigh),
                                    get<float>(rdram, insect + kInsectPlace + 8u)};
            if (insect != 0u && worldShown(rdram, world, place))
            {
                if (g_trace && g_pointed)
                {
                    std::fprintf(stderr, "[rg] menu cursor: insect %d at %.0f, %.0f\n", i, place[0], place[1]);
                }
                if (const float far = std::hypot(x - place[0], y - place[1]); far < nearest)
                {
                    nearest = far;
                    target[0] = i;
                    on = true;
                }
            }
        }
    }
    else if (has(kCageCommands) && widgetPlace(rdram, ui, kCageCommandsWidget, place))
    {
        const auto shownAt = [&](float at) { return rg::uifit::shownX(at, at, ui, kCageCommandsWidget); };
        const int row = static_cast<int>(std::lround((y - place[1] - kCageCommandMiddle) / kCageCommandHigh));
        on = row >= 0 && row <= lastY && x >= shownAt(place[0] - kArrowMiddle) && x <= shownAt(place[0] + kCageCommandWide);
        target[1] = on ? row : target[1];
    }
    else if (has(kCageCages[0]) || has(kCageCages[1]))
    {
        for (int i = 0; i <= lastX && !on; ++i)
        {
            const uint32_t id = kCagePlacesWidget + static_cast<uint32_t>(i);
            on = widgetPlace(rdram, ui, id, place) && y >= place[1] && y <= place[1] + kCageHigh &&
                 x >= rg::uifit::shownX(place[0], place[0], ui, id) &&
                 x <= rg::uifit::shownX(place[0] + kCageWide, place[0] + kCageWide, ui, id);
            target[0] = on ? i : target[0];
        }
    }
    else if (has(kCagePlaces))
    {
        const uint32_t cages = gridOf(rdram, kCageList, kCageCagesGrid);
        const uint32_t id = kCagePlacesWidget + (cages != 0u ? get<uint16_t>(rdram, cages + kGridCell) : 0u);
        const uint32_t record = findWidget(rdram, ui, id), texts = record != 0u ? get<uint32_t>(rdram, record + kWidgetTexts) : 0u;
        const auto shownAt = [&](float at) { return rg::uifit::shownX(at, at, ui, id); };
        for (int i = 0; texts != 0u && widgetPlace(rdram, ui, id, place) && i <= lastY && !on; ++i)
        {
            const uint32_t text = texts + static_cast<uint32_t>(i) * kTextSize;
            const float left = place[0] + get<int16_t>(rdram, text);
            const float middle = place[1] + get<int16_t>(rdram, text + 2u) - 2.0f + kArrowMiddle;
            on = std::abs(y - middle) <= kArrowMiddle && x >= shownAt(left - kArrowMiddle) && x <= shownAt(left + kCageCommandWide);
            target[1] = on ? i : target[1];
        }
    }
    else
    {
        return false;
    }
    pointCell(rdram, pad, target, on);
    return true;
}

void gridInput(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t list = getRegU32(ctx, 4);
    const uint32_t pad = getRegU32(ctx, 5) != 0u ? getRegU32(ctx, 5) : getRegU32(ctx, 7);
    const uint32_t grid = list != 0u && pad != 0u ? get<uint32_t>(rdram, list + kListGrid) : 0u;
    if (grid == 0u)
    {
        g_gridOriginal(rdram, ctx, runtime);
        return;
    }
    const uint32_t names = nameScreen(rdram, list);
    if (names != 0u)
    {
        g_namesAt = ps2PadCurrentGuestFrame();
    }
    else if (g_namesAt != 0u && ps2PadCurrentGuestFrame() - g_namesAt <= kNamesOver)
    {
        // The menu under that screen still reads its own grid.
        g_gridOriginal(rdram, ctx, runtime);
        return;
    }
    if (grid != g_grid)
    {
        g_grid = grid;
        g_known = false;
        g_unknown = 0;
        g_step = 0u;
        const uint32_t described = get<uint32_t>(rdram, grid);
        for (const uint32_t (&step)[3] : kSteps)
        {
            if (described != 0u && list == get<uint32_t>(rdram, step[0]) && get<uint16_t>(rdram, described) == step[1])
            {
                g_step = step[2];
            }
        }
        // Crossing the Revelation screen, on to the part under the pointer.
        g_again = std::exchange(g_crossing, false);
        if (g_trace)
        {
            const uint32_t entry = get<uint32_t>(rdram, grid);
            std::fprintf(stderr, "[rg] menu cursor: grid %x:", entry != 0u ? get<uint16_t>(rdram, entry) : 0u);
            for (uint32_t at = kGridPlace; at <= kGridScroll + 2u; at += 2u)
            {
                std::fprintf(stderr, " %d", get<int16_t>(rdram, grid + at));
            }
            std::fprintf(stderr, "\n");
        }
    }
    // A dialog over the floor has an arrow, known from its second call on.
    if (!g_known && moveFloor(rdram))
    {
        g_mouse.store(false, std::memory_order_relaxed);
        g_inGrid = true;
        rg::hooks::callThen(g_gridOriginal, rdram, ctx, runtime, &afterFloor, 0u);
        return;
    }
    const uint32_t held = get<uint32_t>(rdram, pad + kPadHeld), before = get<uint32_t>(rdram, pad + kPadBefore);
    if (const Row *const poked = std::exchange(g_poked, nullptr))
    {
        // The menu did not take the button: the tab stays.
        if (get<uint32_t>(rdram, poked->menu) != 0u && openTab(rdram, *poked) == g_pokedTo && g_pokedTo != g_pokedFrom)
        {
            setOpenTab(rdram, *poked, g_pokedFrom);
        }
    }
    const uint32_t fresh = held & ~before;
    const bool crossed = (fresh & kCross) != 0u;
    bool click = false;
    const bool moved = takePointer(fresh, click);
    g_tab = -1;
    g_pointed = moved;

    const int32_t pause = get<int32_t>(rdram, kPauseStep);
    const bool waiting = (get<uint8_t>(rdram, list + kListFlags) & 2u) != 0u ||
                         get<int8_t>(rdram, list + kListWait) > 0 || (pause != 0 && pause != 3);
    if (ps2PadCurrentGuestFrame() - g_wheelAt.load(std::memory_order_relaxed) > kWheelLasts)
    {
        g_wheel.store(0, std::memory_order_relaxed); // turned while nothing took it
    }
    if (waiting && moved)
    {
        g_again = true;
    }
    const uint32_t entry = get<uint32_t>(rdram, grid);
    const uint32_t tag = entry != 0u ? get<uint16_t>(rdram, entry) : 0u;
    // A right click in a part of a screen leaves the screen: back to the
    // members, where the pointer would only cross to its part again, and out.
    const Parts *const parts = partsOf(rdram, list, tag);
    const uint32_t backs = g_backs.load(std::memory_order_acquire);
    if (parts)
    {
        const uint64_t now = ps2PadCurrentGuestFrame();
        const bool lost = backs != g_backsSeen && now - g_partsAt <= kPartsGone;
        // Not what is pressed in a page that Cross or Triangle opens.
        g_partsAt = (fresh & (kCross | kTriangle)) != 0u ? 0u : now;
        if (mouse() && ((fresh & kCircle) != 0u || lost))
        {
            g_leaving = kLeaving;
        }
    }
    else
    {
        g_leaving = 0;
    }
    g_backsSeen = backs;
    if (g_leaving > 0)
    {
        --g_leaving;
        if (!waiting)
        {
            keepPad(rdram, pad);
            put<uint32_t>(rdram, pad + kPadHeld, (held & ~(kDirections | kCross | kL1 | kR1)) | kCircle);
            put<uint32_t>(rdram, pad + kPadBefore, before & ~kCircle);
            g_leaving = tag == parts->members ? 0 : g_leaving;
            if (g_trace)
            {
                std::fprintf(stderr, "[rg] menu cursor: leaving from grid %x\n", tag);
            }
        }
        g_inGrid = true;
        rg::hooks::callThen(g_gridOriginal, rdram, ctx, runtime, waiting ? &afterFloor : &afterGrid, 0u);
        return;
    }
    if (g_byKey && mouse())
    {
        g_dropCross = 0;
        g_inGrid = true;
        rg::hooks::callThen(g_gridOriginal, rdram, ctx, runtime, &afterFloor, 0u);
        return;
    }
    bool pointed = false;
    if (mouse() && !waiting && (names != 0u || list == kCageList))
    {
        const bool again = g_again;
        g_pointed = g_pointed || again;
        if (names != 0u)
        {
            g_again = false;
            pointNames(rdram, names, pad, tag, click);
            pointed = true;
        }
        else
        {
            pointed = pointCage(rdram, pad, tag);
            g_again = again && !pointed;
        }
    }
    if (pointed)
    {
        g_wheel.store(0, std::memory_order_relaxed);
        g_inGrid = true;
        const bool kept = g_kept.pad != 0u;
        rg::hooks::callThen(g_gridOriginal, rdram, ctx, runtime, kept ? &afterGrid : &afterFloor, 0u);
        return;
    }
    const Amount *const amount = mouse() ? amountOf(rdram, list, tag) : nullptr;
    if (amount)
    {
        if (!waiting)
        {
            keepPad(rdram, pad);
            amountBox(rdram, *amount, pad, held, before, click);
        }
        rg::hooks::callThen(g_gridOriginal, rdram, ctx, runtime, waiting ? &afterFloor : &afterGrid, 0u);
        return;
    }
    if (const Question *const question = mouse() ? questionOf(rdram, list, tag) : nullptr)
    {
        if (!waiting)
        {
            const uint32_t ui = get<uint32_t>(rdram, question->ui);
            const uint32_t sprites = get<uint32_t>(rdram, findWidget(rdram, ui, question->widget) + kWidgetSprites);
            const int answer = inSprite(rdram, ui, question->widget, 0u) ? 0 : inSprite(rdram, ui, question->widget, 1u) ? 1 : -1;
            const bool no = get<int16_t>(rdram, sprites + kSpriteSize + kSpriteFrom) ==
                            (question->chosen < 0x10000u ? static_cast<int16_t>(question->chosen)
                                                         : get<int16_t>(rdram, question->chosen));
            g_pointed = std::exchange(g_again, false) || g_pointed; // moved while it waited
            pointAnswer(rdram, pad, answer, no ? 1 : 0);
        }
        g_wheel.store(0, std::memory_order_relaxed);
        g_inGrid = true;
        rg::hooks::callThen(g_gridOriginal, rdram, ctx, runtime, &afterFloor, 0u);
        return;
    }
    // A notch at a time: the list may take a few frames to scroll.
    // A click takes what is under the pointer now, not where they lead.
    int wheel = 0;
    if (mouse() && (click || crossed) && g_wheel.exchange(0, std::memory_order_relaxed) != 0)
    {
        g_again = true;
    }
    if (!waiting && g_tabWanted < 0)
    {
        wheel = std::clamp(g_wheel.load(std::memory_order_relaxed), -1, 1);
        g_wheel.fetch_sub(wheel, std::memory_order_relaxed);
    }
    if (!mouse())
    {
        g_tabWanted = -1;
    }
    const int lastX = gridValue(rdram, kGridLast, 0u), lastY = gridValue(rdram, kGridLast, 1u);
    if (mouse() && !g_known && !waiting && answering() && lastX == 1 && lastY == 0)
    {
        // Yes or no, as a grid of its own (leaving the Save screen).
        pointAnswer(rdram, pad, answerAt(rdram), gridValue(rdram, kGridCell, 0u));
    }
    g_unknown = g_known ? 0 : g_unknown + 1;
    if (mouse() && wheel != 0 && g_unknown > kNoArrow)
    {
        // A page with no arrow, whose text the directions scroll.
        const uint32_t way = wheel > 0 ? kDown : kUp;
        put<uint32_t>(rdram, pad + kPadHeld, held | way);
        put<uint32_t>(rdram, pad + kPadBefore, before & ~way);
    }
    if (mouse() && !waiting && tag == kTitleGrid && list == get<uint32_t>(rdram, kTitleList))
    {
        const int row = titleRowAt(rdram, g_x.load(std::memory_order_relaxed), g_y.load(std::memory_order_relaxed));
        const uint32_t press =
            row >= 0 && moved && row != gridValue(rdram, kGridCell, 1u) ? stepTo(rdram, 1u, row) : 0u;
        if (g_trace && press != 0u)
        {
            std::fprintf(stderr, "[rg] menu cursor: title row %d\n", row);
        }
        keepPad(rdram, pad);
        put<uint32_t>(rdram, pad + kPadHeld, (held & ~kDirections) | press);
        put<uint32_t>(rdram, pad + kPadBefore, (before & ~press) | (row < 0 ? kCross : 0u));
    }
    else if (mouse() && g_known && !waiting)
    {
        const float x = g_x.load(std::memory_order_relaxed), y = g_y.load(std::memory_order_relaxed);
        const int stepX = gridValue(rdram, kGridStep, 0u), stepY = gridValue(rdram, kGridStep, 1u);
        const bool columns = gridValue(rdram, kGridLast, 0u) > 0, rows = gridValue(rdram, kGridLast, 1u) > 0;
        const bool cells = g_upArrow && columns && rows;
        // An arrow pointing right rests before its cell.
        const float restX = cells ? kCellRest : !g_upArrow && columns ? -0.5f * static_cast<float>(stepX) : 0.0f;
        const float restY = cells            ? std::min(kCellRest, kCellRestShare * static_cast<float>(stepY))
                            : onFiles(rdram) ? -kFileMiddle
                                             : 0.0f;
        int target[2];
        const int tab = tabAt(rdram, x, y);
        int rowTab = 0;
        const Row *const row = rowAt(rdram, x, y, rowTab);
        const bool panel = parts && g_arrow == parts->arrow;
        const uint32_t part = panel ? partAt(rdram, *parts, x, y) : 0u;
        const bool swap = list == get<uint32_t>(rdram, kMenuList) && tag == kSwapGrid;
        const bool allies = swap || (list == get<uint32_t>(rdram, kMenuList) && tag == kAlliesGrid);
        const bool strategy = panel && parts->widget == 0u;
        int who[2] = {};
        const bool member = (allies || strategy) && memberAt(rdram, allies, x, y, who[1], who[0]);
        bool onColumn = cellAt(rdram, 0u, x, restX, target[0]);
        bool onRow = cellAt(rdram, 1u, y, restY, target[1]);
        if (answering() && g_arrowUi == g_answerUi && lastX == 0 && lastY == 1)
        {
            // A card's slots, whose grid does not say where they are.
            const int slot = slotAt(rdram, target[1], x, y);
            onColumn = onRow = slot >= 0;
            target[1] = slot >= 0 ? slot : target[1];
        }
        if (panel && tag != parts->members)
        {
            // The bar and the list are as wide as the panel, their one arrow
            // at their left whoever's they are.
            onColumn = part == tag;
            onRow = onRow || tag == parts->bar;
        }
        bool on = onColumn && onRow && tab < 0 && !row && !(panel && tag == parts->members) && !(strategy && member);
        if (allies)
        {
            // By click, not as the pointer passes; on the one chosen it is
            // Cross.
            const int shift = swap ? swapShift(rdram, who[1]) : 0;
            on = member && who[1] == gridValue(rdram, kGridCell, 1u) && who[0] - shift == gridValue(rdram, kGridCell, 0u);
            target[0] = gridValue(rdram, kGridCell, 0u);
            target[1] = gridValue(rdram, kGridCell, 1u);
        }
        if (list == get<uint32_t>(rdram, kBattleList) && tag == kCommandGrid)
        {
            target[0] = gridValue(rdram, kGridCell, 0u);
            const float tip = g_tip[0] + static_cast<float>(gridValue(rdram, kGridPlace, 0u) + stepX * target[0]);
            const auto shownAt = [&](float at) { return rg::uifit::shownX(at, tip + g_anchor, g_arrowUi, g_drawn); };
            on = onRow && x >= shownAt(tip) - kArrowMiddle && x <= shownAt(tip + kCommandWide);
        }
        else if (list == get<uint32_t>(rdram, kBattleList) && tag == kAllyGrid)
        {
            on = onColumn && y >= kAllyTop && y <= kAllyBottom;
            target[1] = gridValue(rdram, kGridCell, 1u);
        }
        const bool whom = list == get<uint32_t>(rdram, kMenuList) && tag == kWhomGrid;
        if (whom)
        {
            on = whomAt(rdram, x, y, target[1], target[0]);
            if (!on || whomAll(rdram))
            {
                target[0] = gridValue(rdram, kGridCell, 0u);
                target[1] = gridValue(rdram, kGridCell, 1u);
            }
        }
        if (g_dropCross > 0)
        {
            on = false;
            g_dropCross = std::max(g_dropCross - 1, (held & kCross) != 0u ? 1 : 0);
        }
        if (member && click && (allies ? !on : who[0] != get<int16_t>(rdram, kStrategyMember)))
        {
            put<uint32_t>(rdram, pad + kPadHeld, held & ~kCross);
            if (allies)
            {
                chooseAlly(rdram, grid, pad, swap, who[1], who[0]);
            }
            else
            {
                put<int16_t>(rdram, kStrategyMember, static_cast<int16_t>(cycleTo(rdram, pad, who[0])));
            }
            g_dropCross = kDropCross;
            if (g_trace)
            {
                std::fprintf(stderr, "[rg] menu cursor: %.0f, %.0f chooses member %d of row %d\n", x, y, who[0], who[1]);
            }
            g_inGrid = true;
            rg::hooks::callThen(g_gridOriginal, rdram, ctx, runtime, &afterFloor, 0u);
            return;
        }
        if (row && click && rowTab != openTab(rdram, *row))
        {
            const bool next = rowTab > 0;
            g_poked = row;
            g_pokedFrom = openTab(rdram, *row);
            g_pokedTo = next ? rowTab - 1 : 1;
            setOpenTab(rdram, *row, g_pokedTo);
            put<uint32_t>(rdram, pad + kPadHeld, (held & ~(kDirections | kCross)) | (next ? kR1 : kL1));
            put<uint32_t>(rdram, pad + kPadBefore, before & ~(kL1 | kR1));
            if (g_trace)
            {
                std::fprintf(stderr, "[rg] menu cursor: row %x, tab %d to %d\n", row->widget, g_pokedFrom, rowTab);
            }
            g_inGrid = true;
            rg::hooks::callThen(g_gridOriginal, rdram, ctx, runtime, &afterGrid, 0u);
            return;
        }
        if (click && closedBagAt(rdram))
        {
            put<uint32_t>(rdram, pad + kPadHeld, (held & ~(kDirections | kCross)) | kL2);
            put<uint32_t>(rdram, pad + kPadBefore, before & ~kL2);
            g_inGrid = true;
            rg::hooks::callThen(g_gridOriginal, rdram, ctx, runtime, &afterGrid, 0u);
            return;
        }
        if (panel && part != 0u && part != tag && (moved || g_again))
        {
            // A direction the menu reads after the grid, off its edge.
            const uint32_t way = part > tag ? kDown : kUp; // the tags go down the screen
            g_again = false;
            if (way == kUp && tag == parts->list)
            {
                put<int16_t>(rdram, grid + kGridCell + 2u, 0);
                g_again = gridValue(rdram, kGridScroll, 1u) > 0;
            }
            g_crossing = true;
            put<uint32_t>(rdram, pad + kPadHeld, (held & ~(kDirections | kCross)) | way);
            put<uint32_t>(rdram, pad + kPadBefore, before & ~way);
            if (g_trace)
            {
                std::fprintf(stderr, "[rg] menu cursor: %.0f, %.0f from grid %x to %x\n", x, y, tag, part);
            }
            g_gridOriginal(rdram, ctx, runtime);
            return;
        }
        g_crossing = false;
        uint32_t press = 0u;
        if (g_tabWanted >= 0)
        {
            g_again = true; // once the tab is there
        }
        else if (wheel != 0)
        {
            press = scrollBy(rdram, wheel);
            g_again = press != 0u;
            if (press == 0u)
            {
                g_wheel.store(0, std::memory_order_relaxed);
            }
        }
        else if (on && (moved || g_again))
        {
            g_again = false;
            if (whom && (target[0] != gridValue(rdram, kGridCell, 0u) || target[1] != gridValue(rdram, kGridCell, 1u)))
            {
                put<int16_t>(rdram, grid + kGridLast, static_cast<int16_t>(partyCount(rdram, target[1] == 1) - 1));
                put<int16_t>(rdram, kWhomColumn, -1);
            }
            for (uint32_t axis = 0; axis < 2u; ++axis)
            {
                if (target[axis] != gridValue(rdram, kGridCell, axis))
                {
                    press |= stepTo(rdram, axis, target[axis]);
                }
            }
        }
        if (g_trace && (press != 0u || click))
        {
            std::fprintf(stderr, "[rg] menu cursor: %.0f, %.0f arrow %x: press %x to %d, %d%s, tab %d%s\n", x, y,
                         g_arrow, press, target[0], target[1], on ? "" : " (away)", tab, click ? ", click" : "");
        }
        if (click && tab >= 0)
        {
            g_tabWanted = tab;
            g_tabTries = 24;
        }
        if (g_tabWanted >= 0)
        {
            // The grid asks its tab callback for the next tab on L1, and the
            // sections' grids, after it, for the tab before: both get this
            // one (tabCycle, selectTab). Another menu's callback goes a tab at
            // a time, until it is there. The pad's next read clears the button.
            const int open = get<int8_t>(rdram, get<uint32_t>(rdram, kItemMenuPointer) + kItemTab);
            const uint32_t button = g_tabWanted < open ? kL1 : kR1;
            // The click's Cross stays held from before: let go here, it would
            // be new again on the next call.
            put<uint32_t>(rdram, pad + kPadBefore, before | kCross);
            if (g_tabWanted == open || --g_tabTries < 0)
            {
                g_tabWanted = -1;
            }
            else if ((before & button) == 0u)
            {
                g_tab = g_tabWanted;
                put<uint32_t>(rdram, pad + kPadHeld, held | button);
            }
        }
        else if (press != 0u || !on)
        {
            // Away from the cells a click is not Cross, for the menu after
            // the grid too: it stays held from before until the next read.
            if (!on)
            {
                put<uint32_t>(rdram, pad + kPadBefore, before | kCross);
            }
            keepPad(rdram, pad);
            put<uint32_t>(rdram, pad + kPadHeld, (held & ~kDirections) | press);
            put<uint32_t>(rdram, pad + kPadBefore, (before & ~press) | (on ? 0u : kCross));
        }
    }
    g_inGrid = true;
    rg::hooks::callThen(g_gridOriginal, rdram, ctx, runtime, &afterGrid, 0u);
}

// Whether an arrow is one of the Load and Save screens', noting where it is
// when at a message's answers.
bool filesArrow(const uint8_t *rdram, const R5900Context *ctx, uint32_t ui, uint32_t id)
{
    for (const Files &files : kFiles)
    {
        const bool answer = id == files.answer && ui == get<uint32_t>(rdram, files.messageUi);
        if (!answer && (id != files.file || ui != get<uint32_t>(rdram, files.listUi)))
        {
            continue;
        }
        const uint32_t record = answer ? findWidget(rdram, ui, id) : 0u;
        if (record != 0u)
        {
            float origin[2];
            widgetOrigin(rdram, ui, record, origin);
            g_answerUi = ui;
            g_answerX = origin[0] + static_cast<float>(static_cast<int32_t>(getRegU32(ctx, 6)));
            g_answerY = origin[1] + static_cast<float>(static_cast<int32_t>(getRegU32(ctx, 7)));
            g_answerAt = ps2PadCurrentGuestFrame();
        }
        return true;
    }
    return false;
}

// Keeps an arrow above the picture while the pointer is shown, and has it
// where the game puts it at once when it comes back.
void placeArrow(uint8_t *rdram, R5900Context *ctx, Arrow &arrow, uint32_t record, float originY)
{
    if (mouse())
    {
        const float y = kAway - originY;
        setArgument(ctx, 7, static_cast<int32_t>(y));
        put<float>(rdram, record + kWidgetPlace + 4u, y);
        arrow.away = true;
    }
    else if (arrow.away)
    {
        arrow.away = false;
        for (uint32_t axis = 0; axis < 2u; ++axis)
        {
            put<float>(rdram, record + kWidgetPlace + axis * 4u,
                       static_cast<float>(static_cast<int32_t>(getRegU32(ctx, 6 + static_cast<int>(axis)))));
        }
    }
}

// A widget about to be moved: the grid's arrow (`arrow`) or perhaps, whose place
// on its cell is learnt, or the board's; out of the picture for the pointer.
void arrowMoves(uint8_t *rdram, R5900Context *ctx, uint32_t ui, uint32_t id, bool arrow, bool boardArrow)
{
    const uint32_t record = arrow || boardArrow ? findWidget(rdram, ui, id) : 0u;
    if (record != 0u)
    {
        float origin[2];
        widgetOrigin(rdram, ui, record, origin);
        float shift[2] = {}, size[2] = {};
        const uint32_t drawn = arrow ? drawnWidget(rdram, ui, record) : 0u;
        if (arrow)
        {
            const uint32_t sprites = get<uint32_t>(rdram, drawn + kWidgetSprites);
            for (uint32_t axis = 0; sprites != 0u && axis < 2u; ++axis)
            {
                shift[axis] = get<int16_t>(rdram, sprites + axis * 2u);
                size[axis] = get<int16_t>(rdram, sprites + 4u + axis * 2u);
                if (drawn != record)
                {
                    shift[axis] += get<float>(rdram, drawn + kWidgetPlace + axis * 4u);
                }
            }
            if (size[0] < 0.0f && ui == get<uint32_t>(rdram, kBattleUi) &&
                std::find(std::begin(kBattleArrows), std::end(kBattleArrows), id) != std::end(kBattleArrows))
            {
                size[0] = kRightArrowWide;
                size[1] = kRightArrowHigh;
            }
            // By its picture: the callbacks move a list's scroll bar too.
            const bool up = size[0] == kUpArrowWide && size[1] == kUpArrowHigh;
            arrow = up || (size[0] == kRightArrowWide && size[1] == kRightArrowHigh);
            if (g_trace && !arrow)
            {
                static uint32_t told = 0u;
                if (told != id)
                {
                    told = id;
                    std::fprintf(stderr, "[rg] menu cursor: not an arrow: %x of %08x, %.0f x %.0f\n", id, ui, size[0], size[1]);
                }
            }
            g_upArrow = arrow ? up : g_upArrow;
        }
        if (arrow)
        {
            g_drawn = get<uint16_t>(rdram, drawn);
            const bool known = g_known && g_arrow == id && g_arrowUi == ui;
            for (uint32_t axis = 0; axis < 2u; ++axis)
            {
                const float tip = (g_upArrow ? 0.0f : shift[axis]) +
                                  static_cast<float>(static_cast<int32_t>(getRegU32(ctx, 6 + static_cast<int>(axis)))) +
                                  (g_upArrow ? 0.0f : axis == 0u ? size[0] : 0.5f * size[1]);
                const float from = tip - static_cast<float>(gridValue(rdram, kGridPlace, axis) +
                                                            gridValue(rdram, kGridStep, axis) *
                                                                gridValue(rdram, kGridCell, axis));
                g_rest[axis] = known ? g_rest[axis] + kBobFollow * (from - g_rest[axis]) : from;
                g_tip[axis] = origin[axis] + g_rest[axis];
            }
            g_anchor = g_upArrow ? shift[0] : -size[0];
            if (!known && g_trace)
            {
                std::fprintf(stderr, "[rg] menu cursor: arrow %x (%x) of %08x, tip %.0f, %.0f from its cell, sprite %.0f, %.0f, %.0f x %.0f\n",
                             id, g_drawn, ui, g_tip[0], g_tip[1], shift[0], shift[1], size[0], size[1]);
            }
            g_arrow = id;
            g_arrowUi = ui;
            g_known = true;
        }
        if ((arrow || boardArrow) && !filesArrow(rdram, ctx, ui, id))
        {
            placeArrow(rdram, ctx, arrowOf(rdram, ui, id, record), record, origin[1]);
        }
    }
}

void afterBoard(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t)
{
    putPadBack(rdram);
}

// Where the battle put the arrow of a page last, for its first cell.
struct InsectPage
{
    int number = -1;
    uint32_t ui = 0u, widget = 0u;
    float x = 0.0f, y = 0.0f; // the arrow's corner
    int step[2] = {};
};
InsectPage g_insectPage;

void insectArrow(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t stack = getRegU32(ctx, 29);
    const uint32_t ui = kInsectUis + getRegU32(ctx, 6) * kInsectUiSize;
    const uint32_t widget = get<uint32_t>(rdram, stack + 8u);
    float place[2] = {};
    if (widget != 0xFFFFFFFFu)
    {
        if (const uint32_t record = findWidget(rdram, ui, widget & 0xFFFFu))
        {
            widgetOrigin(rdram, ui, record, place);
            place[0] += get<float>(rdram, record + kWidgetPlace);
            place[1] += get<float>(rdram, record + kWidgetPlace + 4u);
        }
    }
    const int number = static_cast<int>(getRegU32(ctx, 5));
    if (g_trace && number != g_insectPage.number)
    {
        std::fprintf(stderr, "[rg] menu cursor: insect page %d: widget %x at %.0f, %.0f, arrow %d, %d from it, step %d, %d\n",
                     number, widget, place[0], place[1], static_cast<int>(getRegU32(ctx, 8)),
                     static_cast<int>(getRegU32(ctx, 9)), static_cast<int>(getRegU32(ctx, 10)),
                     static_cast<int>(getRegU32(ctx, 11)));
    }
    g_insectPage = {number,
                    ui,
                    widget & 0xFFFFu,
                    place[0] + static_cast<float>(static_cast<int32_t>(getRegU32(ctx, 8))),
                    place[1] + static_cast<float>(static_cast<int32_t>(getRegU32(ctx, 9))),
                    {static_cast<int>(getRegU32(ctx, 10)), static_cast<int>(getRegU32(ctx, 11))}};
    g_insectArrowOriginal(rdram, ctx, runtime);
}

// The cell of the page's list under the pointer.
bool insectListAt(const InsectPage &page, const int (&shownCells)[2], float x, float y, int (&target)[2])
{
    const auto shownAt = [&](float at) { return rg::uifit::shownX(at, at, page.ui, page.widget); };
    const float tip = page.x + kRightArrowWide, middle = page.y + kArrowMiddle;
    const float wide = static_cast<float>(page.step[0]), high = static_cast<float>(page.step[1]);
    target[0] = target[1] = 0;
    if (shownCells[0] > 1)
    {
        target[0] = std::clamp(static_cast<int>(std::floor((x - shownAt(tip)) / (shownAt(tip + wide) - shownAt(tip)))), 0,
                               shownCells[0] - 1);
    }
    if (shownCells[1] > 1)
    {
        target[1] = std::clamp(static_cast<int>(std::lround((y - middle) / high)), 0, shownCells[1] - 1);
    }
    const float left = tip + wide * static_cast<float>(target[0]);
    const float reach = shownCells[0] > 1 ? wide : page.number == kPageTeam ? kTeamWide : kReachAfter;
    return x >= shownAt(left - kArrowMiddle) && x <= shownAt(left + reach) &&
           std::abs(y - middle - high * static_cast<float>(target[1])) <= std::max(0.5f * high, kArrowMiddle);
}

// The middle of a cell of the board, in the picture; false behind the camera.
bool boardCellShown(const uint8_t *rdram, int column, int row, float (&at)[2])
{
    const float world[3] = {kBoardCell * (static_cast<float>(column) - kBoardColumn), get<float>(rdram, kBoardHeight),
                            kBoardCell * (static_cast<float>(row) - kBoardRow)};
    return worldShown(rdram, world, at);
}

// The cell of the board under the pointer, by the nearest middle.
bool insectBoardAt(const uint8_t *rdram, const int (&shownCells)[2], int firstRow, float x, float y, int (&target)[2])
{
    float nearest = 1e9f;
    for (int row = 0; row < shownCells[1]; ++row)
    {
        for (int column = 0; column < shownCells[0]; ++column)
        {
            float at[2], beside[2], below[2];
            if (!boardCellShown(rdram, column, firstRow + row, at) ||
                !boardCellShown(rdram, column + 1, firstRow + row, beside) ||
                !boardCellShown(rdram, column, firstRow + row + 1, below))
            {
                continue;
            }
            // In cells, along the board's own two ways: either is short in
            // the picture when the camera has turned to look along it.
            const float across[2] = {beside[0] - at[0], beside[1] - at[1]}, down[2] = {below[0] - at[0], below[1] - at[1]};
            const float area = across[0] * down[1] - across[1] * down[0];
            if (std::abs(area) < 1.0f)
            {
                continue;
            }
            const float dx = x - at[0], dy = y - at[1];
            const float far = std::max(std::abs(dx * down[1] - dy * down[0]), std::abs(dy * across[0] - dx * across[1])) /
                              std::abs(area);
            if (far < nearest)
            {
                nearest = far;
                target[0] = column;
                target[1] = row;
            }
        }
    }
    return nearest <= kReachCells;
}

// How many quarters the board's directions are turned by, as
// InsectCursorSetUpdatePadRotation finds it before it reads the pad.
uint32_t boardTurned(const uint8_t *rdram, uint32_t set)
{
    const float x = get<float>(rdram, set + kSetTo) - get<float>(rdram, set + kSetFrom);
    const float z = get<float>(rdram, set + kSetTo + 8u) - get<float>(rdram, set + kSetFrom + 8u);
    if (std::abs(x) > std::abs(z))
    {
        return x < 0.0f ? 1u : 3u;
    }
    return z > 0.0f ? 2u : 0u;
}

void insectInput(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t set = getRegU32(ctx, 4);
    const uint32_t flags = get<uint8_t>(rdram, set + kSetFlags);
    uint32_t page = 0u;
    for (uint32_t i = kSetPageCount; page == 0u && i-- > 0u;)
    {
        page = get<uint32_t>(rdram, set + kSetPages + i * 4u);
    }
    // InsectCursorSetGetPad: the second player's turn is the second pad's.
    const bool second = (flags & 0x10u) == 0u && ((flags & 1u) != 0u ? (flags & 8u) != 0u : (flags & 4u) != 0u);
    const uint32_t pad = get<uint32_t>(rdram, set + kSetPads);
    // The mouse is the first player's.
    if ((flags & 0x22u) != 0u || page == 0u || pad == 0u || second)
    {
        g_insectInputOriginal(rdram, ctx, runtime);
        return;
    }
    const uint32_t held = get<uint32_t>(rdram, pad + kPadHeld), before = get<uint32_t>(rdram, pad + kPadBefore);
    bool click = false;
    const bool moved = takePointer(held & ~before, click);
    const int number = get<int16_t>(rdram, page);
    const bool board = (get<uint32_t>(rdram, page + kPageFlags) & kPageBoard) != 0u;
    const bool list = !board && g_insectPage.number == number;
    const int cells[2] = {get<int8_t>(rdram, page + kPageShown), get<int8_t>(rdram, page + kPageShown + 1u)};
    if (g_trace)
    {
        static int told = -1;
        if (std::exchange(told, number) != number)
        {
            std::fprintf(stderr, "[rg] menu cursor: insect page %d takes input: %d by %d, %s\n", number, cells[0], cells[1],
                         board ? "the board" : list ? "a list" : "no arrow");
        }
    }
    if (!mouse() || g_byKey || (!board && !list))
    {
        g_wheel.store(0, std::memory_order_relaxed);
        g_insectInputOriginal(rdram, ctx, runtime);
        return;
    }
    const float x = g_x.load(std::memory_order_relaxed), y = g_y.load(std::memory_order_relaxed);
    const int now[2] = {get<int8_t>(rdram, page + kPageCell), get<int8_t>(rdram, page + kPageCell + 1u)};
    const int firstRow = number == kPagePlace && get<uint8_t>(rdram, set + kSetPlayer) == 0u ? kPlaceRow : 0;
    int target[2] = {now[0], now[1]};
    const bool on = board ? insectBoardAt(rdram, cells, firstRow, x, y, target)
                          : insectListAt(g_insectPage, cells, x, y, target);
    // As with the grids: one cell short of the one wanted, and the direction
    // that takes the last step, turned as the board is.
    constexpr uint32_t kWays[4] = {kUp, kRight, kDown, kLeft};
    const uint32_t turned = board ? boardTurned(rdram, set) : 0u;
    const auto way = [&](uint32_t which) { return kWays[(which + turned) & 3u]; };
    const int wheel = std::clamp(g_wheel.exchange(0, std::memory_order_relaxed), -1, 1);
    const int scroll = get<int8_t>(rdram, page + kPageScroll + 1u), end = get<int8_t>(rdram, page + kPageEnd + 1u);
    uint32_t press = 0u;
    // After a notch, back to the cell under the pointer.
    static int again = -1;
    const bool look = std::exchange(again, -1) == number || moved;
    if (list && wheel != 0 && !click && cells[1] > 1 && (wheel > 0 ? scroll < end : scroll > 0))
    {
        put<int8_t>(rdram, page + kPageCell + 1u, static_cast<int8_t>(wheel > 0 ? cells[1] - 1 : 0));
        press = wheel > 0 ? kDown : kUp;
        again = number;
    }
    else if (on && look)
    {
        for (uint32_t axis = 0; axis < 2u; ++axis)
        {
            if (target[axis] != now[axis] && cells[axis] > 1)
            {
                put<int8_t>(rdram, page + kPageCell + axis, static_cast<int8_t>(target[axis] > 0 ? target[axis] - 1 : 1));
                press |= way(axis == 0u ? (target[axis] > 0 ? 1u : 3u) : (target[axis] > 0 ? 2u : 0u));
            }
        }
    }
    if (g_trace && (press != 0u || click))
    {
        std::fprintf(stderr, "[rg] menu cursor: %.0f, %.0f insect page %d: press %x to %d, %d%s%s\n", x, y, number, press,
                     target[0], target[1], on ? "" : " (away)", click ? ", click" : "");
    }
    keepPad(rdram, pad);
    put<uint32_t>(rdram, pad + kPadHeld, (held & ~kDirections) | press);
    put<uint32_t>(rdram, pad + kPadBefore, (before & ~press) | (on ? 0u : kCross));
    rg::hooks::callThen(g_insectInputOriginal, rdram, ctx, runtime, &afterBoard, 0u);
}

// An arrow put on a cell by its menu, not by a grid's callback.
bool putByMenu(const uint8_t *rdram, uint32_t ui, uint32_t id)
{
    const uint32_t names = ps2PadCurrentGuestFrame() - g_namesAt <= kMenuGone ? get<uint32_t>(rdram, kNameEntry) : 0u;
    return (id == kInsectArrow && ui == kInsectArrowUi) || (id == kCageArrow && ui == get<uint32_t>(rdram, kCageArrowUi)) ||
           (names != 0u && ui == get<uint32_t>(rdram, names) &&
            std::find(std::begin(kNameHands), std::end(kNameHands), id) != std::end(kNameHands));
}

void placeMenuArrow(uint8_t *rdram, R5900Context *ctx, uint32_t ui, uint32_t id)
{
    if (const uint32_t record = findWidget(rdram, ui, id))
    {
        float origin[2];
        widgetOrigin(rdram, ui, record, origin);
        placeArrow(rdram, ctx, arrowOf(rdram, ui, id, record), record, origin[1]);
    }
}

void moveWidget(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ui = getRegU32(ctx, 4), id = getRegU32(ctx, 5) & 0xFFFFu;
    const bool arrow = g_inGrid && std::find(std::begin(kArrowShares), std::end(kArrowShares), ctx->f[12]) != std::end(kArrowShares) &&
                       getRegU32(ctx, 8) == 0u &&
                       std::find(std::begin(kNotArrows), std::end(kNotArrows), id) == std::end(kNotArrows);
    if (putByMenu(rdram, ui, id))
    {
        placeMenuArrow(rdram, ctx, ui, id);
    }
    else
    {
        arrowMoves(rdram, ctx, ui, id, arrow, ui == kMainMenuUi && id == kBoardArrow);
    }
    g_moveOriginal(rdram, ctx, runtime);
}

void setWidgetPos(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ui = getRegU32(ctx, 4), id = getRegU32(ctx, 5) & 0xFFFFu;
    if (g_inGrid && id == kWarpArrow && ui == get<uint32_t>(rdram, kTransporterUi))
    {
        arrowMoves(rdram, ctx, ui, id, true, false);
    }
    else if (putByMenu(rdram, ui, id) || (g_inGrid && id == kWarpMapArrow && ui == get<uint32_t>(rdram, kTransporterUi)))
    {
        placeMenuArrow(rdram, ctx, ui, id);
    }
    else if (!filesArrow(rdram, ctx, ui, id) && mouse())
    {
        for (Arrow &arrow : g_arrows)
        {
            if (arrow.ui == ui && arrow.id == id)
            {
                const uint32_t record = findWidget(rdram, ui, id);
                if (record != 0u && pictureSize(rdram, ui, record, 0u) == arrow.size[0] &&
                    pictureSize(rdram, ui, record, 1u) == arrow.size[1])
                {
                    float origin[2];
                    widgetOrigin(rdram, ui, record, origin);
                    placeArrow(rdram, ctx, arrow, record, origin[1]);
                }
                break;
            }
        }
    }
    g_setPosOriginal(rdram, ctx, runtime);
}

void tabCycle(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_tab < 0)
    {
        g_tabCycleOriginal(rdram, ctx, runtime);
        return;
    }
    put<int32_t>(rdram, getRegU32(ctx, 4), g_tab);
    setReturnS32(ctx, 1);
    ctx->pc = getRegU32(ctx, 31);
}

void selectTab(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_tab >= 0)
    {
        setArgument(ctx, 4, g_tab);
        g_tab = -1;
    }
    g_selectTabOriginal(rdram, ctx, runtime);
}

void boardCursor(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t board = getRegU32(ctx, 4);
    if (getRegU32(ctx, 7) != 0u || get<int16_t>(rdram, board + kBoardBusy) != 0)
    {
        g_boardOriginal(rdram, ctx, runtime);
        return;
    }
    const uint32_t held = get<uint32_t>(rdram, kMenuPad + kPadHeld);
    const auto pushed = [&](uint32_t at) { return std::abs(get<int32_t>(rdram, kMenuPad + at) - 0x80) >= 62; };
    follow((held & ~get<uint32_t>(rdram, kMenuPad + kPadBefore) & kDirections) |
           (pushed(kPadStickX) || pushed(kPadStickY) ? 1u : 0u));
    g_clicksSeen = g_clicks.load(std::memory_order_acquire); // the board's own
    g_wheel.store(0, std::memory_order_relaxed);
    if (!mouse())
    {
        g_boardOriginal(rdram, ctx, runtime);
        return;
    }
    keepPad(rdram, kMenuPad);
    const float x = rg::uifit::frameX(g_x.load(std::memory_order_relaxed));
    put<int16_t>(rdram, board + kBoardX, static_cast<int16_t>(std::lround(x) - 1));
    put<int16_t>(rdram, board + kBoardY, static_cast<int16_t>(std::lround(g_y.load(std::memory_order_relaxed))));
    put<int32_t>(rdram, kMenuPad + kPadStickX, kSmallPush);
    put<int32_t>(rdram, kMenuPad + kPadStickY, 0x80);
    rg::hooks::callThen(g_boardOriginal, rdram, ctx, runtime, &afterBoard, 0u);
}

// What the board scrolls by: the middle, but near the picture's edges.
void boardGetCursor(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!mouse())
    {
        g_boardGetOriginal(rdram, ctx, runtime);
        return;
    }
    const auto by = [](float at, float size, float from, float to) {
        return at < kBoardEdge          ? from - kBoardPush * (kBoardEdge - at)
               : at > size - kBoardEdge ? to + kBoardPush * (at - size + kBoardEdge)
                                        : 0.5f * (from + to);
    };
    put<int32_t>(rdram, getRegU32(ctx, 5),
                 static_cast<int32_t>(by(g_x.load(std::memory_order_relaxed), kFrameWidth, 160.0f, 352.0f)));
    put<int32_t>(rdram, getRegU32(ctx, 6),
                 static_cast<int32_t>(by(g_y.load(std::memory_order_relaxed), kFrameHeight, 160.0f, 288.0f)));
    ctx->pc = getRegU32(ctx, 31);
}

} // namespace

void install(PS2Runtime &runtime)
{
    const char *value = std::getenv("RG_MENU_CURSOR");
    if (value && *value == '0')
    {
        return;
    }
    const char *trace = std::getenv("RG_MENU_CURSOR_TRACE");
    g_trace = trace && *trace && *trace != '0';
    readTest();
    if (const char *size = std::getenv("RG_MENU_POINTER_SIZE"); size && *size)
    {
        setSize(std::atoi(size));
    }
    g_enabled = rg::timing::hookFunction(runtime, kMoveWidget, &moveWidget, g_moveOriginal) &&
                rg::timing::hookFunction(runtime, kSetWidgetPos, &setWidgetPos, g_setPosOriginal) &&
                rg::timing::hookFunction(runtime, kYesNo, &yesNo, g_yesNoOriginal) &&
                rg::timing::hookFunction(runtime, kTabCycle, &tabCycle, g_tabCycleOriginal) &&
                rg::timing::hookFunction(runtime, kSelectTab, &selectTab, g_selectTabOriginal) &&
                rg::timing::hookFunction(runtime, kBoardGetCursor, &boardGetCursor, g_boardGetOriginal) &&
                rg::timing::hookFunction(runtime, kBoardCursor, &boardCursor, g_boardOriginal) &&
                rg::timing::hookFunction(runtime, kGridInput, &gridInput, g_gridOriginal) &&
                rg::overlay::hookFunction("insect", kInsectArrowUpdate, &insectArrow, g_insectArrowOriginal) &&
                rg::overlay::hookFunction("insect", kInsectInput, &insectInput, g_insectInputOriginal);
    if (!g_enabled)
    {
        std::fprintf(stderr, "[rg] the menus keep the game's arrow\n");
    }
}

void setSize(int percent)
{
    g_size.store(std::clamp(percent, 50, 150), std::memory_order_relaxed);
}

bool inMenu(const uint8_t *rdram)
{
    static bool was = false; // since a menu's grid ran
    if (!g_enabled || rdram == nullptr)
    {
        return false;
    }
    const uint64_t floorAt = g_floorAt.load(std::memory_order_relaxed);
    if (floorAt != 0u && ps2PadCurrentGuestFrame() - floorAt <= kFloorGone)
    {
        return false;
    }
    const uint64_t at = g_menuAt.load(std::memory_order_relaxed);
    const uint32_t mode = get<uint32_t>(rdram, kGameMode);
    if (at != 0u && ps2PadCurrentGuestFrame() - at <= kMenuGone)
    {
        was = true;
        return true;
    }
    // A page of theirs loading runs no grid (the Frog Log's, for a second), nor
    // does going from one to another; a page that reads the pad by itself runs
    // none either, for longer.
    if (!was || ps2PadCurrentGuestFrame() - at > kPageLoads || std::find(std::begin(kMenuModes), std::end(kMenuModes), mode) == std::end(kMenuModes))
    {
        was = false;
        return false;
    }
    return true;
}

bool takesWheel()
{
    const uint64_t at = g_menuAt.load(std::memory_order_relaxed);
    return at != 0u && ps2PadCurrentGuestFrame() - at <= kMenuGone;
}

void point(bool over, float x, float y, bool mouseUsed, int wheel, bool click, bool held, bool back)
{
    if (!g_test.empty())
    {
        return;
    }
    static float lastX = -1.0f, lastY = -1.0f;
    static bool wasOver = false;
    if (over)
    {
        // Coming into a menu is not a move: what is selected stays until the
        // mouse does.
        g_x.store(x * kFrameWidth, std::memory_order_relaxed);
        g_y.store(y * kFrameHeight, std::memory_order_relaxed);
        if (wasOver && (x != lastX || y != lastY))
        {
            g_moves.fetch_add(1u, std::memory_order_release);
        }
        lastX = x;
        lastY = y;
        if (wheel != 0)
        {
            g_wheel.fetch_add(wheel, std::memory_order_relaxed);
            g_wheelAt.store(ps2PadCurrentGuestFrame(), std::memory_order_relaxed);
            g_moves.fetch_add(1u, std::memory_order_release);
        }
        if (click)
        {
            g_clicks.fetch_add(1u, std::memory_order_release);
        }
        if (back)
        {
            g_backs.fetch_add(1u, std::memory_order_release);
        }
    }
    wasOver = over;
    g_leftDown.store(over && held, std::memory_order_relaxed);
    g_over.store(over && mouseUsed, std::memory_order_relaxed);
}

void usedMouse()
{
    g_mouse.store(true, std::memory_order_relaxed);
}

#if defined(RG_HAS_SDLGPU)
namespace
{

// The pointer, drawn by us after the menus' own arrow's colours: a cream
// arrow with a dark edge and a darker right side. In units of its height.
SDL_Cursor *drawCursor(int size)
{
    struct Point
    {
        float x, y;
    };
    constexpr Point kShape[] = {{0.06f, 0.04f}, {0.06f, 0.80f}, {0.24f, 0.63f}, {0.37f, 0.93f},
                                {0.51f, 0.87f}, {0.38f, 0.58f}, {0.63f, 0.56f}};
    constexpr size_t kPoints = std::size(kShape);
    constexpr float kEdge = 0.055f;
    constexpr int kSamples = 4;
    SDL_Surface *surface = SDL_CreateSurface(size, size, SDL_PIXELFORMAT_RGBA32);
    if (!surface)
    {
        return nullptr;
    }
    for (int py = 0; py < size; ++py)
    {
        uint8_t *row = static_cast<uint8_t *>(surface->pixels) + py * surface->pitch;
        for (int px = 0; px < size; ++px)
        {
            float sum[3] = {}, cover = 0.0f;
            for (int s = 0; s < kSamples * kSamples; ++s)
            {
                const float x = (static_cast<float>(px) + (static_cast<float>(s % kSamples) + 0.5f) / kSamples) / size;
                const float y = (static_cast<float>(py) + (static_cast<float>(s / kSamples) + 0.5f) / kSamples) / size;
                bool in = false;
                float far = 1.0f;
                for (size_t i = 0, j = kPoints - 1u; i < kPoints; j = i++)
                {
                    const Point a = kShape[i], b = kShape[j];
                    if ((a.y > y) != (b.y > y) && x < (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x)
                    {
                        in = !in;
                    }
                    const float dx = b.x - a.x, dy = b.y - a.y;
                    const float t = std::clamp(((x - a.x) * dx + (y - a.y) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
                    far = std::min(far, std::hypot(x - a.x - t * dx, y - a.y - t * dy));
                }
                if (!in && far > kEdge)
                {
                    continue;
                }
                const float shade = std::clamp((x * 1.35f - y * 0.55f) * 1.6f, 0.0f, 1.0f);
                const float light[3] = {250.0f, 244.0f, 222.0f}, dark[3] = {196.0f, 172.0f, 128.0f};
                const float edge[3] = {38.0f, 28.0f, 22.0f};
                for (int c = 0; c < 3; ++c)
                {
                    sum[c] += in && far > 0.012f ? light[c] + (dark[c] - light[c]) * shade : edge[c];
                }
                cover += 1.0f;
            }
            for (int c = 0; c < 3; ++c)
            {
                row[px * 4 + c] = static_cast<uint8_t>(cover > 0.0f ? sum[c] / cover : 0.0f);
            }
            row[px * 4 + 3] = static_cast<uint8_t>(255.0f * cover / (kSamples * kSamples));
        }
    }
    SDL_Cursor *made = SDL_CreateColorCursor(surface, size / 20, size / 25);
    SDL_DestroySurface(surface);
    return made;
}

} // namespace

SDL_Cursor *cursor(int height)
{
    if (!mouse())
    {
        return nullptr;
    }
    static SDL_Cursor *drawn = nullptr;
    static int drawnSize = 0;
    // The game's arrow is about 1/14 of the picture's height.
    const int size = std::clamp(height * g_size.load(std::memory_order_relaxed) / 1500, 16, 192);
    if (size != drawnSize)
    {
        SDL_Cursor *made = drawCursor(size);
        if (made)
        {
            if (drawn)
            {
                SDL_DestroyCursor(drawn);
            }
            drawn = made;
        }
        drawnSize = size;
    }
    return drawn ? drawn : SDL_GetDefaultCursor();
}
#else
SDL_Cursor *cursor(int)
{
    return nullptr;
}
#endif

} // namespace rg::menucursor
