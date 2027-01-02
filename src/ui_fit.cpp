#include "ui_fit.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "loading_screen.h"
#include "menu_frames.h"
#include "native_regions.h"
#include "overlay/overlay_manager.h"
#include "ps2_runtime.h"
#include "runtime/ps2_memory.h"
#include "return_hook.h"
#include "runtime/ps2_pad_host.h"
#include "scene_timing.h"
#include "texture_pack.h"
#include "typeface_letters.h"
#include "widescreen.h"

namespace rg::uifit
{
namespace
{

constexpr uint32_t kDrawListBeginPrim = 0x00141B00u;
constexpr uint32_t kDrawListEndPrim = 0x00141A20u;
// The packet a draw list's group is written through, DrawListBeginPrim's
// answer.
constexpr uint32_t kListPacket = 0x130u;
constexpr uint32_t kPacketPrim = 0x70u; // PRIM's staged value, its type in the low 3 bits
constexpr uint32_t kPacketWrite = 0xF4u;
constexpr uint32_t kPacketOffsetX = 0x120u;
constexpr uint32_t kPacketOffsetY = 0x124u;
constexpr uint8_t kPrimSprite = 6u;
constexpr uint32_t kRegScissor1 = 0x40u;
// The frame the game draws, 512 wide about x 2048 of the GS's drawing area,
// in the 12.4 units of XYZ2 (the menus' packets add 0x7000 to x from 0, the
// compass's give it whole).
constexpr int32_t kFrameLeft = 1792 * 16;
constexpr int32_t kFrameRight = 2304 * 16;
constexpr int32_t kFrameCentre = 2048 * 16;
// Scissors count from the frame's left, in pixels.
constexpr int32_t kScissorWidth = 512;

struct Range
{
    uint32_t start, end;
};
constexpr Range kFontDrawText{0x0026CDC0u, 0x0026D428u};
constexpr Range kFontDrawTextGradient{0x0026C6E0u, 0x0026CDB8u};
constexpr uint32_t kFontDrawGlyphOutline = 0x0026E450u;
constexpr Range kCompassHudRender{0x00370FB0u, 0x00371470u};

// UiDrawWidgets(list) draws a list's widgets one by one, each a group and
// then its texts (UiDrawWidgetText); in its second loop, the texts left. The
// widget is in s0 in the first loop, s1 in the second.
constexpr uint32_t kUiUpdateWidgets = 0x002913A0u;
constexpr Range kUiDrawWidgets{0x00291910u, 0x002921E4u};
constexpr Range kUiDrawWidgetText{0x002921F0u, 0x002922F4u};
constexpr uint32_t kUiDrawWidgetsTexts = 0x00291F2Cu;
constexpr uint32_t kWidgetId = 0x00u;
constexpr uint32_t kWidgetParent = 0x02u;
constexpr uint32_t kWidgetTexture = 0x04u; // its name
constexpr uint32_t kWidgetAlpha = 0x3Cu;

// A script's window over the scene (MenuWinDraw(window), the window in s3).
// One that shows a copy of the screen (the scene darkened behind a help card
// that comes up in play, a scene's frozen picture) is left as drawn, wherever
// it is: the copy is of the wide frame.
constexpr Range kMenuWinDraw{0x0026B840u, 0x0026BFE0u};
constexpr uint32_t kMenuWinCapture = 0xB8u; // MenuWinSetUseCaptureTex's

// What of a screen was made for the 4:3 frame's left or right edge stays at
// the wide one's: a menu's frame (the rail with its buttons and the strip
// along the top) at the left, the bars under the strip at the right, a
// battle's panels in their corners. The rest is about the centre. By widget,
// its list and its id. The title's and the transporter menu's lists are in the
// heap, and other menus number theirs alike (the Think menu, the insects'
// ones): those are told by who draws the list, as the Galaxy Map's.
enum class Side : uint8_t
{
    Centre,
    Left,
    Right,
    Cursor, // with what it points at: the buttons at the left, or a panel
    Whole,  // left as drawn, across the frame
    Galaxy, // the Galaxy Map's (galaxyCentre)
};
enum class Menu : uint8_t
{
    Listed,      // by its list's address
    Title,       // any list, with the title overlay resident
    Transporter, // the lists TransMenuDraw draws
    GalaxyMap,   // SpaceMenuWidgetsDraw's
};
struct Placed
{
    uint32_t list; // 0: any of its menu's
    uint16_t first, last;
    Side side;
    bool strip = false; // its pieces along the top go on to the right edge
    Menu menu = Menu::Listed;
    bool reach = false; // what ends at the right edge goes on to it
};
constexpr uint32_t kDrawContext = 0x004810A4u, kNameTable = 0x3BA0u; // the textures loaded, by name
constexpr uint32_t kMainMenuList = 0x004DB1B0u;     // MenuMainDraw's
constexpr uint32_t kMenuOpeningList = 0x004DB190u; // the panel it opens with, until its data is in
// Set once the main menu's own list is built, until it takes over.
constexpr uint32_t kMenuListReady = 0x004823B4u;
constexpr uint16_t kOpeningFaded[] = {0x0001u, 0x0002u}; // the sheets and the field's picture, in either list
constexpr uint32_t kFactoryList = 0x0050FD00u;      // the factory overlay's
constexpr uint32_t kFactoryMenuLast = 0x0019u;      // its menu's last number, but the hand's
constexpr uint32_t kShopList = 0x00527C40u;         // the normal overlay's, as the next two
constexpr uint32_t kBattleWeaponList = 0x00527C00u; // the weapon's gauge
constexpr uint32_t kBattleList = 0x00527020u;
constexpr uint32_t kBattleMenuList = 0x00527840u;
constexpr uint32_t kBattleEndList = 0x004BBA54u;
constexpr uint32_t kInsectVsList = 0x004FA180u; // the insmenu overlay's
constexpr Placed kPlaced[] = {
    // The title's load menu: its frame. The files and the slots over them are
    // about the centre, as the title's own menu (1 to 6 in the same list).
    {0u, 0x000Du, 0x000Du, Side::Left, true, Menu::Title},
    {0u, 0x0016u, 0x0016u, Side::Left, true, Menu::Title}, // its shadow
    {0u, 0x000Au, 0x0015u, Side::Left, false, Menu::Title},
    // The main menu and its screens.
    {kMainMenuList, 0x000Cu, 0x000Cu, Side::Left, true}, // the frame
    {kMainMenuList, 0x0043u, 0x0043u, Side::Left, true}, // its shadow
    {kMainMenuList, 0x000Bu, 0x0028u, Side::Left},       // buttons, their names and icons
    // Hunter points; money and bag; place and time; a member's name.
    {kMainMenuList, 0x0029u, 0x0038u, Side::Right},
    {kMainMenuList, 0x0039u, 0x0042u, Side::Left},
    {kMainMenuList, 0x0049u, 0x0049u, Side::Left, true}, // the Revelation Flow's frame
    {kMainMenuList, 0x0050u, 0x0050u, Side::Left, true}, // its shadow
    {kMainMenuList, 0x0048u, 0x0048u, Side::Left},
    {kMainMenuList, 0x004Bu, 0x004Eu, Side::Left},  // the member's card
    {kMainMenuList, 0x0051u, 0x0052u, Side::Right}, // the item's name
    {kMainMenuList, 0x01ADu, 0x01B2u, Side::Left}, // System's window, by its button, and its arrow
    {kMainMenuList, 0x0228u, 0x0228u, Side::Cursor},
    {kMainMenuList, 0x024Au, 0x024Au, Side::Right}, // the Frog Log's buttons
    // The factory's menu, over its scene.
    {kFactoryList, 0x0002u, 0x0002u, Side::Left, true},
    {kFactoryList, 0x0017u, 0x0017u, Side::Left, true},
    // Its notices and its question, 0x1A to 0x1D, are about the centre.
    {kFactoryList, 0x0001u, kFactoryMenuLast, Side::Left},
    {kFactoryList, 0x001Eu, 0x001Eu, Side::Left}, // the hand
    // A shop.
    {kShopList, 0x0005u, 0x0005u, Side::Left, true},
    {kShopList, 0x0018u, 0x0018u, Side::Left, true},
    {kShopList, 0x0004u, 0x000Fu, Side::Left},
    {kShopList, 0x0010u, 0x0015u, Side::Right},
    {kShopList, 0x0016u, 0x0019u, Side::Left},
    {kShopList, 0x0031u, 0x0031u, Side::Cursor},
    // The transporter's menu.
    {0u, 0x7535u, 0x7535u, Side::Left, true, Menu::Transporter},
    {0u, 0x7555u, 0x7555u, Side::Left, true, Menu::Transporter},
    {0u, 0x7534u, 0x754Au, Side::Left, false, Menu::Transporter},
    {0u, 0x754Bu, 0x754Eu, Side::Right, false, Menu::Transporter},
    {0u, 0x754Fu, 0x7554u, Side::Left, false, Menu::Transporter},
    {0u, 0x7557u, 0x7557u, Side::Cursor, false, Menu::Transporter},
    // A battle: the party's panels and the suggestions over them, the radar.
    {kBattleWeaponList, 0x0001u, 0x0005u, Side::Left},
    {kBattleList, 0x0001u, 0x001Du, Side::Left},
    {kBattleList, 0x0025u, 0x0027u, Side::Right},
    {kBattleList, 0x0060u, 0x0077u, Side::Left},
    {kBattleMenuList, 0x002Au, 0x002Au, Side::Left}, // the arrow at the ally an item is for
    // Its results: experience at the left, skills and items at the right, the
    // two lines over them across the frame.
    {kBattleEndList, 0x0002u, 0x000Eu, Side::Right},
    {kBattleEndList, 0x000Fu, 0x000Fu, Side::Whole},
    {kBattleEndList, 0x0010u, 0x0011u, Side::Left},
    {kBattleEndList, 0x0012u, 0x0012u, Side::Whole},
    {kBattleEndList, 0x0013u, 0x0014u, Side::Right},
    {kBattleEndList, 0x0015u, 0x002Cu, Side::Left},
    {kBattleEndList, 0x002Du, 0x003Eu, Side::Right},
    // The Insectron's own menu, from the title: its screens' title over a band
    // along the top, and its load menu's frame, the title's by other numbers.
    {kInsectVsList, 0x0039u, 0x0039u, Side::Left, false, Menu::Listed, true},
    {kInsectVsList, 0x88BFu, 0x88BFu, Side::Left, true}, // the shadow
    {kInsectVsList, 0x88C5u, 0x88C5u, Side::Left, true},
    {kInsectVsList, 0x88BCu, 0x88C4u, Side::Left},
};
// The shading over a menu's background, the size of the frame: drawn only
// when the menu covers the screen.
struct Cover
{
    uint32_t list;
    uint16_t id;
    Menu menu = Menu::Listed;
};
constexpr Cover kCovers[] = {
    {kMainMenuList, 0x0007u}, {kShopList, 0x0003u}, {kInsectVsList, 0x88BBu}, {0u, 0x7533u, Menu::Transporter},
    {0u, 0x0003u, Menu::GalaxyMap}};
// The Galaxy Map's background has the orbits the planets stand on, so it is
// narrowed with them, all about the right edge, where the sun and the orbits
// run off the screen. The background goes on at the left (extendSheets). The
// title, "Where to?" and Mariglenn's box with its compass run off the left
// edge and stay there; the question to confirm is about the centre. What moves
// from planet to planet (the pointer, the ship, the chosen one's name and
// ring, the route) is with the planet it is at (galaxyCentre).
constexpr uint16_t kGalaxySky = 0x0003u;
constexpr uint16_t kGalaxyLeft[] = {0x0004u, 0x0005u, 0x0006u, 0x0021u};
constexpr uint16_t kGalaxyText[] = {0x0022u, 0x0023u}; // the planet's description
constexpr uint16_t kGalaxyAsk[] = {0x0024u, 0x0026u};  // first and last
constexpr uint16_t kGalaxyPointer[] = {0x0027u, 0x002Bu};
// Mariglenn's place on the 4:3 screen: whole up to the first figure, none from
// the second.
constexpr float kMariglennRight[] = {90.0f, 150.0f};
constexpr float kMariglennBottom[] = {255.0f, 285.0f};
// The main menu's circle shows the field the menu opened over: a copy of a
// wide frame, which fitPicture puts in shape. The sheet drawn over it cuts it
// to its hole. The opening panel's has the same number.
constexpr uint16_t kFieldPicture = 0x0002u;
constexpr int32_t kPictureLeft = 186; // its x as the menu opens
constexpr Range kSpaceMenuRouteDraw{0x00511150u, 0x005115B0u};
// The normal overlay's own drawing over them: the radar's blips, and the glow
// of a level gained over the experience.
constexpr Range kFieldHudRadarDraw{0x004F33F0u, 0x004F4044u};
constexpr Range kLevelUpGlowDraw{0x004E9F00u, 0x004EA0E8u};
constexpr Range kSpaceMenuWidgetsDraw{0x00511910u, 0x0051193Cu};
constexpr Range kTransMenuDraw{0x005163A0u, 0x005165B0u};
// The sparkle over the battle's panels as they heal (UiGlowSpriteListDraw).
constexpr Range kPanelSparkleDraw{0x0033BD20u, 0x0033BF40u};
// The icon turning at the bottom right while the disc is read.
constexpr Range kLoadingIconDraw{0x002EE320u, 0x002EE738u};
// The cursor's x (its left, in the frame's pixels) on the buttons, and on the
// panels; between them it crosses from one to the other.
constexpr float kCursorOnButtons = 64.0f;
constexpr float kCursorOnPanels = 112.0f;

// The Revelation Flow's board, larger than the screen: its squares, over a
// background of tiles as large (a widget's) that scrolls with them.
constexpr Range kRevelationBoardDraw{0x00348D60u, 0x0034C290u};
constexpr double kMedalU = 138.0 * 16.0; // its round medal in the sheet, in 12.4

// How a group's owner is fitted: about the frame's centre, as the 4:3
// screen it was laid out for (Uncut: without cutting it to that screen, for
// what goes on past its edges); about its own, in place; each sprite about
// its own; or each number, sprites in a row, about its own. The Story screen's one group (fitStory) and the title's movie
// (titleSides) have their own.
enum class Fit
{
    None,
    Screen,
    ScreenUncut,
    InPlace,
    EachSprite,
    EachNumber,
    Story,
    Movie,
};
struct Owner
{
    Range range;
    Fit fit;
    const char *overlay = nullptr; // the overlay it is of, or the game's own code
};
constexpr Owner kOwners[] = {
    // The menus' widgets.
    {{0x0028C430u, 0x0028CF40u}, Fit::Screen}, // UiDrawSpriteTiled
    {{0x00291910u, 0x002921E4u}, Fit::Screen}, // UiDrawWidgets
    {{0x002921F0u, 0x002922F4u}, Fit::Screen}, // UiDrawWidgetText
    {{0x00298B00u, 0x00298B58u}, Fit::Screen}, // TextClipRectDrawCb
    {{0x00399ED0u, 0x00399F28u}, Fit::Screen}, // TextClipRectDrawCb
    {{0x002B3BB0u, 0x002B3EF8u}, Fit::Screen}, // ItemSpriteSpinDrawCb
    {{0x0033DDC0u, 0x0033DE0Cu}, Fit::Screen}, // UiPanelDraw
    // Message windows.
    {kMenuWinDraw, Fit::Screen},
    {{0x00270CB0u, 0x002710B0u}, Fit::Screen}, // MesWinDraw
    {{0x00271220u, 0x002712B4u}, Fit::Screen}, // MesWinDrawName
    {{0x002713F0u, 0x002715E4u}, Fit::Screen}, // MesWinDrawPageIcon
    {{0x00271730u, 0x002718B4u}, Fit::Screen}, // MesWinDrawChoiceArrow
    {{0x00271B70u, 0x00271E84u}, Fit::Screen}, // MesWinDrawGlyphs
    {{0x00277720u, 0x00277A18u}, Fit::Screen}, // MesWinDrawFrameBg
    {{0x0033F330u, 0x0033F578u}, Fit::Screen}, // MapCaptionDraw
    {{0x002F5C40u, 0x002F5E88u}, Fit::Screen}, // PauseReasonDrawMaybe
    {{0x002F5E90u, 0x002F5F98u}, Fit::Screen}, // PadLostMsgDrawMaybe
    {{0x0039ECF0u, 0x0039EE00u}, Fit::Screen}, // DiscStatusMessageDraw
    // Screens of their own.
    {kRevelationBoardDraw, Fit::ScreenUncut}, // RevelationBoardDraw*
    {{0x003764B0u, 0x003768CCu}, Fit::Screen}, // SaveMenuDraw*
    {{0x00397BD0u, 0x00397D2Cu}, Fit::Screen}, // InsectMenuDraw
    {{0x0039D400u, 0x0039DAA8u}, Fit::Screen}, // WarpMenuDrawIconsMaybe
    {{0x00436610u, 0x0043663Cu}, Fit::Screen}, // TextEntryDraw
    {{0x00385D80u, 0x00385F4Cu}, Fit::Screen}, // InsectCageItemIconDraw
    {{0x003884B0u, 0x003888D4u}, Fit::Screen}, // InsectCageStatusPanelDraw
    {{0x003888E0u, 0x00388E60u}, Fit::Screen}, // InsectCageUnitMarkersDraw
    {{0x00388EE0u, 0x00389298u}, Fit::Screen}, // InsectCageButtonHintDraw
    {{0x0051B8D0u, 0x0051BD78u}, Fit::Screen, "insect"}, // InsectBattleLogDraw
    {{0x004F0DB0u, 0x004F0F5Cu}, Fit::Screen, "insect"}, // InsectBattleDrawText (the results)
    {kSpaceMenuRouteDraw, Fit::Screen, "normal"},
    {{0x00503930u, 0x00503FE4u}, Fit::Screen, "normal"}, // BtlChgMenuWeaponGridDrawCb
    {{0x003435D0u, 0x00344690u}, Fit::Story}, // LoadingScreenFrame
    // Over a point of the scene: each group narrows where it is. The doors'
    // triangle (DoorCursorDraw) the game's wide mode narrows itself, and the
    // status effects' icons (StatusEffect*IconsDraw) are sized by the view.
    {{0x0031AF50u, 0x0031BCC4u}, Fit::InPlace}, // ScreenMarkerDrawAll (names over heads)
    {{0x002FBB20u, 0x002FC3ECu}, Fit::InPlace}, // NpcObjDrawIcons
    {{0x002D2EA0u, 0x002D38C4u}, Fit::EachNumber}, // DamagePopupDrawAll, one group for all
    {{0x0031EAE0u, 0x0031ECE8u}, Fit::InPlace}, // TargetMngDrawAimArrow
    {kPanelSparkleDraw, Fit::Screen},
    {kLoadingIconDraw, Fit::Screen},
    // The compass's letters about the dial, which the wide view keeps round.
    {kCompassHudRender, Fit::EachSprite},
};

// The title's movie, 4:3 (MovieDrawFrame): the logo and, in the corners, art
// cut at the picture's edges, all over one light grey. The rest of the
// picture takes that grey, and the movie's sides fade into it. The movies
// before and after it (the opening, the ones shown to a title left alone)
// stay in a 4:3 picture.
constexpr Range kMovieDrawFrame{0x001D5870u, 0x001D5B30u};
constexpr const char *kTitleMovieName = "title02."; // title01 is the opening
constexpr uint32_t kTitleGrey = 209u;
constexpr float kTitleFade = 0.1f; // of the movie's width, at each side
constexpr int kTitleFadeSteps = 8;
constexpr uint32_t kTitleMoviePlay = 0x004F0600u;   // (path, ...), the title overlay's
constexpr uint32_t kTitleMovieUpdate = 0x004F04C0u;

// The transporter menu (the normal overlay's) shows the map and the compass
// inside its panel. In the field they stay at the frame's edges, the map
// narrowed by the game's wide mode (MinimapDrawEntries' 3/4) and the compass
// round by its view; with the menu up (its markers drawn the frame before)
// the map is drawn for 4:3 (widescreen.cpp asks mapForFourThree()) and
// narrowed with the panel, and the compass's centre moves in with it.
constexpr Range kTransMenuMarkersDraw{0x005174D0u, 0x00517C88u};
// MinimapDrawEntry's groups drawn to the frame: the map's view and the
// player's arrow (its first, from 0x325944, draws the map's tiles into a
// texture of its own, which stays).
constexpr uint32_t kMinimapViewDraw = 0x003279F4u;
constexpr uint32_t kMinimapArrowDraw = 0x00328AE0u;
// ViewSetScreenMatrix(view, params): CompassHudRender's own centre, x at
// params+0x24 (1866.9, from 0x47D830), before its 3D dial.
constexpr uint32_t kViewSetScreenMatrix = 0x001562B0u;
constexpr uint32_t kCompassCentreX = 0x0047D830u;
constexpr uint32_t kScreenParamsCentreX = 0x24u;

// DrawModelWithCamera's own centre, the same way: the insects' 3D models, in
// the windows of their menus.
constexpr uint32_t kModelScreenReturn = 0x0028C048u;

// The setters that write a vertex's XYZ2 (A+D) at the packet's write
// pointer.
constexpr uint32_t kSetters[] = {
    0x0013F110u, // GsPktSetXYZPixel(packet, x, y, z)
    0x0013EF70u, // GsPktSetXYZPixelVec(packet, int xyz[])
    0x0013EF10u, // GsPktSetXYZ(packet, x, y, z), 12.4
    0x0013F060u, // GsPktSetXYZf(packet, f12 x, f13 y, f14 z)
    0x0013EEB0u, // GsPktSetXYZVecI(packet, int xyz[]), 12.4
    0x0013EFE0u, // GsPktSetXYZfVec(packet, float xyz[])
};
constexpr size_t kSetterCount = sizeof(kSetters) / sizeof(kSetters[0]);

// And those that write a vertex's texture coordinates before it.
enum class Tex : uint8_t
{
    None,
    UV, // U in bits 0-13, 10.4
    ST, // S the low word's float
};
struct TexSetter
{
    uint32_t address;
    Tex kind;
};
constexpr TexSetter kTexSetters[] = {
    {0x0013ED60u, Tex::UV}, // GsPktSetUV(packet, u, v)
    {0x0013ED90u, Tex::UV}, // GsPktSetUVFixed(packet, u, v), 10.4
    {0x0013ED10u, Tex::ST}, // GsPktSetST(packet, f12 s, f13 t, f14 q)
    {0x0013ECC0u, Tex::ST}, // GsPktSetSTVec(packet, float stq[])
};
constexpr size_t kTexSetterCount = sizeof(kTexSetters) / sizeof(kTexSetters[0]);

// GsPktWriteAD(packet, register, value), which sets the game's scissors.
constexpr uint32_t kGsPktWriteAD = 0x0013EC80u;

// GsPktClose(packet) ends a run of vertices: it counts what was written since
// the run opened, from the packet's write pointer, into the run's GIF tag. What
// is added at the pointer just before is part of the run.
constexpr uint32_t kGsPktClose = 0x0013F5B0u;

// The frame's clear: DrawListClearScreen's GsPktSetRGBAQ, at the start of
// each frame, in the colour of the scene's setup (blue in the menus, where
// nothing is meant to show it). A frame without the map (MapDrawPre opens
// its drawing) is a screen of the game's own, a menu over nothing: once
// narrowed, the frame's sides show the clear, made black before GfxEndFrame
// sends the frame.
constexpr uint32_t kGsPktSetRGBAQ = 0x0013EE40u;
constexpr Range kDrawListClearScreen{0x001423C0u, 0x001425C4u};
constexpr uint32_t kMapDrawPre = 0x00200C90u;
constexpr uint32_t kGfxEndFrame = 0x00141C20u;

PS2Runtime::RecompiledFunction g_rgbaqOriginal = nullptr;
PS2Runtime::RecompiledFunction g_mapDrawPreOriginal = nullptr;
PS2Runtime::RecompiledFunction g_endFrameOriginal = nullptr;
std::vector<uint32_t> g_clears; // RGBAQ data of the frame's clears
bool g_mapDrawn = false;
// The transporter menu's markers drawn in this frame, and in the last.
bool g_transMenuDrawn = false;
bool g_transMenuShown = false;
// The Revelation Flow's board drawn in this frame.
bool g_boardDrawn = false;
bool g_medalsFitted = false; // fitMedal, this frame
rg::overlay::Function g_moviePlayOriginal = nullptr;
rg::overlay::Function g_movieUpdateOriginal = nullptr;
bool g_titleMovieNext = false; // the movie asked for is the title's
std::atomic<bool> g_titleMovie{false}; // and is the one drawn
PS2Runtime::RecompiledFunction g_screenMatrixOriginal = nullptr;

PS2Runtime::RecompiledFunction g_beginOriginal = nullptr;
PS2Runtime::RecompiledFunction g_endOriginal = nullptr;
PS2Runtime::RecompiledFunction g_widgetsOriginal = nullptr;
PS2Runtime::RecompiledFunction g_widgetsUpdateOriginal = nullptr;
PS2Runtime::RecompiledFunction g_widgetTextOriginal = nullptr;
PS2Runtime::RecompiledFunction g_fontOriginal = nullptr;
PS2Runtime::RecompiledFunction g_fontGradientOriginal = nullptr;
PS2Runtime::RecompiledFunction g_outlineOriginal = nullptr;
PS2Runtime::RecompiledFunction g_writeAdOriginal = nullptr;
PS2Runtime::RecompiledFunction g_closeOriginal = nullptr;
PS2Runtime::RecompiledFunction g_setterOriginals[kSetterCount] = {};
PS2Runtime::RecompiledFunction g_texSetterOriginals[kTexSetterCount] = {};

std::atomic<int> g_menus{static_cast<int>(Menus::Fitted)};
// A menu that covers the screen drawn in this frame, and shown in the last
// without the map: read from the presenting thread too.
bool g_menuDrawn = false;
std::atomic<bool> g_menuShown{false};
// The shape drawn for (shapeNow): the last frame ended, and the one before,
// which the flip inside GfxEndFrame shows.
int g_endedShape = -1;
std::atomic<int> g_frameShape{-1};
// RG_UI_FIT_BACKGROUNDS=0: menu backgrounds cut and narrowed as the rest.
bool g_backgrounds = true;
bool g_trace = false;

// The group open, on the game's thread.
struct Vertex
{
    uint32_t address; // of its XYZ2 data
    int32_t offsetX, offsetY;
    uint32_t tex; // of the texture coordinates written before it, or 0
    Tex texKind;
    uint8_t prim;
    bool added = false; // by extendStrip
};
bool g_open = false;
Fit g_fit = Fit::None;
bool g_record = false;
uint32_t g_packet = 0u;
uint32_t g_owner = 0u;
uint32_t g_fontCaller = 0u;
uint32_t g_widget = 0u;     // the widget the group draws, or 0
uint32_t g_textWidget = 0u; // the widget whose text was last asked for
uint32_t g_list = 0u;       // the list UiDrawWidgets was last called with
Menu g_listMenu = Menu::Listed; // by whom
// The last ones TransMenuDraw drew, which has more than one, and when, in
// vsyncs: another menu's may get the address after it.
struct DrawnList
{
    uint32_t list = 0u;
    uint64_t at = 0u;
};
std::array<DrawnList, 4> g_transporterLists{};
constexpr uint64_t kListGone = 20u;
bool g_picture = false;         // the group is kFieldPicture, the main menu's or its opening panel's
std::vector<Vertex> g_vertices;
bool g_panelChart = false;        // the main menu's opening panel was drawn with a pack's chart at its sides
std::vector<size_t> g_shadows;    // the first vertex of each shadow glyphOutline noted
std::vector<uint32_t> g_scissors; // SCISSOR_1 data written in the group
size_t g_runStart = 0u;           // the first vertex of the run open
bool g_textGroup = false;         // the group is a text of FontDrawText's
bool g_uncut = false;             // the group is the board's background, or a sheet cut to the frame's width
bool g_sky = false;               // or the Galaxy Map's, extended
bool g_capture = false;           // the group is a window showing a copy of the screen
bool g_asked = false;             // the Galaxy Map's question was drawn this frame
int32_t g_centre = kFrameCentre;  // what the group is narrowed about
// The left side of the Revelation Flow's ground in this frame, or 0: it moves
// with the board. A group of the board is narrowed from there (g_onBoard).
int32_t g_boardLeft = 0;
bool g_onBoard = false;
// The Revelation Flow's ground, which the board scrolls with, the one that stays
// under it between two members, when for a frame no board is drawn, and the
// cursor.
constexpr uint32_t kBoardGround = 0x47u, kBoardGroundStill = 0x24Fu, kBoardCursor = 0x4Fu;
// The widgets that stay on a cell: the name of what a panel gives, the item it
// lacks, in a ring with its own picture and arrow, and an item as it is put in:
// its picture, a flash and the lit cell.
constexpr uint32_t kBoardName = 0x53u, kBoardItemRing = 0x5Au, kBoardItemPicture = 0x5Bu, kBoardItemArrow = 0x5Cu;
constexpr uint32_t kOnCell[] = {kBoardName, kBoardItemRing, kBoardItemPicture, kBoardItemArrow, 0x58u, 0x59u, 0xB5u};
// The places of the ground and the cursor are floats (moveBoard), but the game
// draws them on whole pixels: as the scroll ended, the board shook. They are
// drawn where the floats are; only what is drawn moves (glide). The name and
// the item's arrow bob a whole pixel at a time: eased, as is any last pixel
// the game goes at once.
struct Glide
{
    uint32_t id;
    float ease;      // of the way left, each frame
    float at[2];     // where it is drawn
    float place[2];  // where the game has it
    float target[2]; // where the game takes it
    float past[2];   // that, from the whole pixel the game draws it on
    bool live, done; // drawn in the last frame; worked out in this one
};
Glide g_glides[] = {{kBoardGround, 0.2f, {}, {}, {}, {}, false, false},
                    {kBoardCursor, 0.35f, {}, {}, {}, {}, false, false},
                    {kBoardName, 0.35f, {}, {}, {}, {}, false, false},
                    {kBoardItemArrow, 0.35f, {}, {}, {}, {}, false, false}};
int32_t g_boardShift[2] = {}; // the board's pieces', in 12.4
// The name's label, while the group draws it. The game puts it on the board, but
// holds it inside the screen: there it stays as the board moves. Its pieces are
// narrowed from its own left side.
struct Label
{
    bool open;
    bool held[2];   // by the screen's side, by axis
    int32_t under[2]; // to where it goes from where the game draws it, in 12.4
    int32_t from;   // its left side, as the game draws it
};
Label g_label = {};
// The board's pieces or an item put in, while the group draws them: to as far
// from the ground as ever, in 12.4. The game adds their place, 4 pixels in for
// the pieces, to the board's float and cuts the sum: near 0 they fell a pixel
// behind the ground.
int32_t g_piecesUnder[2] = {};

// The background sheets this frame has drawn, where the game put them.
struct Sheet
{
    int32_t left, right;
    float top, bottom;
};
std::vector<Sheet> g_sheets;
// A mirrored strip extendSheets added at a side of g_sheets[sheet].
struct Strip
{
    size_t sheet;
    bool left;
    Vertex a, b;
};
std::vector<Strip> g_strips;
uint32_t g_pendingTex = 0u;
Tex g_pendingTexKind = Tex::None;

struct Stats
{
    uint32_t groups = 0u, vertices = 0u, fitted = 0u;
    float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
};
std::map<uint32_t, Stats> g_stats;
std::map<uint32_t, uint32_t> g_loose; // setter calls outside a group, by caller
std::chrono::steady_clock::time_point g_lastDump{};
// RG_UI_FIT_DUMP=FILE: once FILE.trigger appears, the next groups one by one.
const char *g_dumpPath = nullptr;
uint32_t g_dumpLeft = 0u;

bool inside(Range range, uint32_t address)
{
    return address >= range.start && address < range.end;
}

bool inFont(uint32_t address)
{
    return inside(kFontDrawText, address) || inside(kFontDrawTextGradient, address);
}

// The frame is drawn wide and shown wider than 4:3.
bool fitting()
{
    return rg::widescreen::wide() && rg::widescreen::shownWide();
}

// The menus are set to be fitted to a wide screen: by the settings alone, not
// by what is on the screen, which changes as a menu opens or an area loads.
bool menusFitted()
{
    return rg::widescreen::enabled() && rg::widescreen::shownWide() && !menusInFourThree();
}

bool titleResident()
{
    return std::strcmp(rg::overlay::residentName(), "title") == 0;
}

bool normalResident()
{
    return std::strcmp(rg::overlay::residentName(), "normal") == 0;
}

Fit fitOf(uint32_t owner)
{
    if (inside(kRevelationBoardDraw, owner))
    {
        g_boardDrawn = true;
    }
    for (const Owner &o : kOwners)
    {
        if (inside(o.range, owner) && (!o.overlay || std::strcmp(rg::overlay::residentName(), o.overlay) == 0))
        {
            return o.fit;
        }
    }
    if (inside(kMovieDrawFrame, owner))
    {
        return titleResident() ? Fit::Movie : Fit::None;
    }
    if ((owner == kMinimapViewDraw || owner == kMinimapArrowDraw) && g_transMenuShown)
    {
        return Fit::Screen;
    }
    const bool own = inside(kTransMenuMarkersDraw, owner);
    if ((own || inside(kFieldHudRadarDraw, owner) || inside(kLevelUpGlowDraw, owner)) &&
        normalResident())
    {
        g_transMenuDrawn = g_transMenuDrawn || own;
        return Fit::Screen;
    }
    return Fit::None;
}

template <typename T>
bool load(uint8_t *rdram, uint32_t address, T &out)
{
    const uint8_t *p = getConstMemPtr(rdram, address);
    if (!p)
    {
        return false;
    }
    std::memcpy(&out, p, sizeof(T));
    return true;
}

template <typename T>
void store(uint8_t *rdram, uint32_t address, T value)
{
    if (uint8_t *p = getMemPtr(rdram, address))
    {
        std::memcpy(p, &value, sizeof(T));
    }
}

uint32_t word(uint8_t *rdram, uint32_t address)
{
    uint32_t value = 0u;
    load(rdram, address, value);
    return value;
}

uint32_t half(uint8_t *rdram, uint32_t address)
{
    uint16_t value = 0u;
    load(rdram, address, value);
    return value;
}

void dump()
{
    const auto now = std::chrono::steady_clock::now();
    if (now - g_lastDump < std::chrono::seconds(2))
    {
        return;
    }
    g_lastDump = now;
    if (g_dumpPath)
    {
        const std::string trigger = std::string(g_dumpPath) + ".trigger";
        if (std::remove(trigger.c_str()) == 0)
        {
            g_dumpLeft = 3000u;
        }
    }
    static const auto start = now;
    std::fprintf(stderr, "[uifit] --- %.1f s\n", std::chrono::duration<double>(now - start).count());
    for (const auto &[owner, s] : g_stats)
    {
        std::fprintf(stderr, "[uifit] owner=0x%06X groups=%u fitted=%u verts=%u x=%.0f..%.0f y=%.0f..%.0f\n", owner,
                     s.groups, s.fitted, s.vertices, s.minX, s.maxX, s.minY, s.maxY);
    }
    for (const auto &[caller, count] : g_loose)
    {
        std::fprintf(stderr, "[uifit] loose=0x%06X calls=%u\n", caller, count);
    }
    g_stats.clear();
    g_loose.clear();
}

bool readU(uint8_t *rdram, const Vertex &v, double &u);

void traceGroup(uint8_t *rdram, Stats &stats)
{
    ++stats.groups;
    const bool listed = g_dumpLeft > 0u;
    if (listed)
    {
        --g_dumpLeft;
        std::fprintf(stderr, "[uigroup] owner=0x%06X n=%zu sc=%zu", g_owner, g_vertices.size(), g_scissors.size());
        if (g_widget != 0u)
        {
            std::fprintf(stderr, " list=%06X widget=%06X id=%04X parent=%04X", g_list, g_widget, half(rdram, g_widget + kWidgetId),
                         half(rdram, g_widget + kWidgetParent));
        }
    }
    for (size_t i = 0; i < g_vertices.size(); ++i)
    {
        const Vertex &v = g_vertices[i];
        uint64_t xyz = 0u;
        if (!load(rdram, v.address, xyz))
        {
            continue;
        }
        const float x = (static_cast<int32_t>(xyz & 0xFFFFu) - v.offsetX) / 16.0f;
        const float y = (static_cast<int32_t>((xyz >> 16) & 0xFFFFu) - v.offsetY) / 16.0f;
        ++stats.vertices;
        stats.minX = std::min(stats.minX, x);
        stats.maxX = std::max(stats.maxX, x);
        stats.minY = std::min(stats.minY, y);
        stats.maxY = std::max(stats.maxY, y);
        if (listed && i < 96u)
        {
            double u = 0.0;
            readU(rdram, v, u);
            std::fprintf(stderr, " %u:%.2f,%.2f u=%.3f", v.prim, x, y, v.texKind == Tex::UV ? u / 16.0 : u);
        }
    }
    if (listed)
    {
        std::fprintf(stderr, "\n");
    }
}

// x about `centre`, by `scale`, in 12.4, on a whole pixel of the frame: a
// half pixel starts a sprite one pixel late in the renderer while the one
// before it ends on time, which left seams between the item panel's tiles.
// The Revelation Flow's board moves under the cursor: each piece on the
// nearest pixel by itself, some moved on a frame before the others and the
// board shook. There only the board's side is, and the pieces stay as far
// from it as they were.
int32_t squeeze(int32_t x, float scale, int32_t centre = kFrameCentre)
{
    // A width the game works out in floats ends a sixteenth short of the piece
    // after it (Frog Log's panel): on the same pixel, or the two round apart.
    x += (x & 15) == 15 ? 1 : 0;
    const auto onPixel = [](float at) { return static_cast<int32_t>(std::lround(at / 16.0f)) * 16; };
    const auto narrowed = [&](int32_t at) { return static_cast<float>(centre) + (at - centre) * scale; };
    if (g_onBoard && centre == kFrameCentre && g_label.open)
    {
        const int32_t left = g_label.from + g_label.under[0];
        const int32_t at = g_label.held[0] ? onPixel(narrowed(left))
                                           : onPixel(narrowed(g_boardLeft)) + onPixel((left - g_boardLeft) * scale);
        return at + onPixel((x - g_label.from) * scale);
    }
    if (g_onBoard && centre == kFrameCentre)
    {
        return onPixel(narrowed(g_boardLeft)) + onPixel((x + g_piecesUnder[0] - g_boardLeft) * scale);
    }
    return onPixel(narrowed(x));
}

// A vertex's x where the GS draws it: its XYZ2 field, 12.4.
bool readX(uint8_t *rdram, const Vertex &v, int32_t &x)
{
    uint16_t field = 0u;
    if (!load(rdram, v.address, field))
    {
        return false;
    }
    x = field;
    return true;
}

void writeX(uint8_t *rdram, const Vertex &v, int32_t x)
{
    if (x >= 0 && x <= 0xFFFF)
    {
        store(rdram, v.address, static_cast<uint16_t>(x));
    }
}

// The texture's horizontal coordinate at a vertex, as a float of its own
// units.
bool readU(uint8_t *rdram, const Vertex &v, double &u)
{
    if (v.texKind == Tex::UV)
    {
        uint32_t low = 0u;
        if (!load(rdram, v.tex, low))
        {
            return false;
        }
        u = static_cast<double>(low & 0x3FFFu);
        return true;
    }
    if (v.texKind == Tex::ST)
    {
        float s = 0.0f;
        if (!load(rdram, v.tex, s))
        {
            return false;
        }
        u = s;
        return true;
    }
    return false;
}

void writeU(uint8_t *rdram, const Vertex &v, double u)
{
    if (v.texKind == Tex::UV)
    {
        uint32_t low = 0u;
        if (load(rdram, v.tex, low))
        {
            const uint32_t value = static_cast<uint32_t>(std::clamp(std::lround(u), 0l, 0x3FFFl));
            store(rdram, v.tex, (low & ~0x3FFFu) | value);
        }
    }
    else if (v.texKind == Tex::ST)
    {
        store(rdram, v.tex, static_cast<float>(u));
    }
}

// A vertex's y in the frame's pixels (from its packet's offset).
bool readY(uint8_t *rdram, const Vertex &v, float &y)
{
    uint32_t field = 0u;
    if (!load(rdram, v.address, field))
    {
        return false;
    }
    y = (static_cast<int32_t>(field >> 16) - v.offsetY) / 16.0f;
    return true;
}

// A menu's background reaches across the wide screen behind the menu
// narrowed to 4:3, instead of black sides. A group of large sprites, none
// under 128 pixels a side nor wider than the frame, that covers the frame
// (the save menu's tiles, scrolling a pixel a frame; the main menu's
// shading, the frame's size) is left as the game drew it, stretched. A
// sprite wider than the frame (the main menu's sheets: the one in the
// middle with a hole for the circle the field shows in, and its neighbours
// past the frame's edges) is narrowed with the menu but not cut to the
// frame: stretched, the hole came off the circle; this way it stays, and
// the neighbours come in at the sides. The game draws only the sheets a 4:3
// frame shows, so a side may have none: extendSheets fills it.
constexpr int32_t kFrameWidth = kFrameRight - kFrameLeft;
constexpr float kFrameHeight = 448.0f;
constexpr float kLargeSprite = 128.0f;

bool wideSprite(uint8_t *rdram, const Vertex &a, const Vertex &b)
{
    int32_t xa = 0, xb = 0;
    return readX(rdram, a, xa) && readX(rdram, b, xb) && std::abs(xb - xa) > kFrameWidth;
}

// A sprite's sides about `centre`; one that had a width keeps a pixel of it.
void narrowSides(uint8_t *rdram, const Vertex &a, const Vertex &b, int32_t xa, int32_t xb, float scale,
                 int32_t centre = kFrameCentre)
{
    int32_t na = squeeze(xa, scale, centre), nb = squeeze(xb, scale, centre);
    if (na == nb && xa != xb)
    {
        (xa < xb ? nb : na) += 16;
    }
    writeX(rdram, a, na);
    writeX(rdram, b, nb);
    uint32_t ta = 0u, tb = 0u, pa = 0u, pb = 0u;
    if (a.texKind == Tex::UV && b.texKind == Tex::UV && load(rdram, a.tex, ta) && load(rdram, b.tex, tb) &&
        load(rdram, a.address, pa) && load(rdram, b.address, pb))
    {
        const auto at = [](uint32_t pair, int shift, uint32_t mask) { return static_cast<int32_t>((pair >> shift) & mask); };
        rg::nativeregions::narrowed(xa, xb,
                                    {nb - na, at(pb, 16, 0xFFFFu) - at(pa, 16, 0xFFFFu), at(ta, 0, 0x3FFFu),
                                     at(tb, 0, 0x3FFFu), at(ta, 16, 0x3FFFu), at(tb, 16, 0x3FFFu)});
    }
}

void narrowWhole(uint8_t *rdram, const Vertex &a, const Vertex &b, float scale, int32_t centre)
{
    int32_t xa = 0, xb = 0;
    if (readX(rdram, a, xa) && readX(rdram, b, xb))
    {
        narrowSides(rdram, a, b, xa, xb, scale, centre);
    }
}

// A sheet's side with no neighbour, between its narrowed edge and the
// frame's, filled with the strip of the sheet along that edge, mirrored (then
// as it is, and mirrored again, on a very wide screen), so the drawing goes on
// without a seam. The strips are copies of the sheet's own vertices, added to
// the run about to close, so they take its texture, colours and blending. A
// neighbour the game draws later takes their place (dropStrips: under one that
// fades with its menu they would show through); one drawn before is left
// showing. The Revelation Flow's background, tiles in one run that end where
// the board does, goes on the same way from the tiles at its edge. With a
// pack that has the main menu's chart past its sheets (kChart below), the
// strips show that instead.
constexpr int32_t kStrip = 128 * 16;
constexpr float kStripBottom = 32.0f; // the menu's top strip ends at 24
constexpr uint32_t kRegRgbaq = 0x01u;
constexpr uint32_t kSpriteBytes = 5u * 16u; // RGBAQ, UV, XYZ2, UV, XYZ2, an A+D each

// The main menu's chart, one drawing in four sheets by their widgets, and the
// palette each has in a pack. The disc has nothing past them, and a page
// stops with one alone on the screen, both its sides open. A pack's picture
// of a sheet may be wider than the game's, up to the 512 texels a texture
// has here: after the game's own columns, half of the rest is the chart going
// on at the right and the other half the chart at the left. The strips show
// that in place of the mirror.
struct Chart
{
    uint16_t widget;
    uint64_t clut;
};
constexpr Chart kChart[] = {{0x0003u, 0xA7D9EEEFEAA25C37ull},  // the middle
                            {0x0004u, 0xBED462927414A57Full},  // the right
                            {0x0005u, 0xC049F7F6951D2D9Bull},  // the top
                            {0x0006u, 0xC162C5AEB45C441Dull}}; // the bottom
constexpr uint16_t kRightSheet = 0x0004u;
constexpr uint32_t kRegTex0 = 0x06u;
constexpr uint32_t kChartTexels = 512u, kChartTw = 9u;

// The group's TEX0, a few registers before its first sprite's.
bool readTex0(uint8_t *rdram, const Vertex &first, uint64_t &tex0)
{
    for (uint32_t back = 1u; back <= 4u; ++back)
    {
        const uint32_t at = first.tex - 16u - back * 16u;
        uint64_t reg = 0u;
        if (load(rdram, at + 8u, reg) && reg == kRegTex0)
        {
            return load(rdram, at, tex0);
        }
    }
    return false;
}

uint32_t texWidth(uint64_t tex0)
{
    return 1u << std::min<uint32_t>(static_cast<uint32_t>(tex0 >> 26) & 15u, 10u);
}

// The chart's pictures, asked for before the menu first opens: read as it
// opened, its sides would show the mirror and then, at once, the chart.
void askForChart()
{
    static uint64_t asked = UINT64_MAX;
    const uint64_t packs = rg::texturePack::packsGeneration();
    if (asked == packs || rg::menuframes::scale() < 2u)
    {
        return;
    }
    asked = packs;
    if (g_trace)
    {
        std::fprintf(stderr, "[uifit] chart asked for\n");
    }
    for (const Chart &chart : kChart)
    {
        uint32_t width = 0u, height = 0u;
        if (rg::texturePack::sheetSize(chart.clut, width, height) && width == kChartTexels)
        {
            rg::texturePack::sheetReady(chart.clut);
        }
    }
}

// The texels of the chart a pack has past each side of the sheet the group
// draws, `texels` wide and `rows` high, or 0. The other sheets are asked for
// with it, read by the time a page slides to them.
uint32_t chartPast(uint8_t *rdram, uint32_t texels, uint32_t rows)
{
    if (g_widget == 0u || (g_list != kMainMenuList && g_list != kMenuOpeningList) || rg::menuframes::scale() < 2u)
    {
        return 0u;
    }
    const uint32_t id = half(rdram, g_widget + kWidgetId);
    uint32_t past = 0u;
    for (const Chart &chart : kChart)
    {
        uint32_t width = 0u, height = 0u;
        if (rg::texturePack::sheetSize(chart.clut, width, height) && width == kChartTexels &&
            rg::texturePack::sheetReady(chart.clut) && chart.widget == id && width > texels && height >= rows)
        {
            past = (width - texels) / 2u;
        }
    }
    return past;
}

// The Galaxy Map's widget the group draws, or 0.
uint32_t galaxyWidget(uint8_t *rdram)
{
    return g_widget != 0u && g_listMenu == Menu::GalaxyMap && !titleResident() ? half(rdram, g_widget + kWidgetId) : 0u;
}

// Of two sheets, `other` is beside `sheet` at that side, to two pixels.
bool beside(const Sheet &sheet, const Sheet &other, bool left)
{
    const float top = std::max(sheet.top, 0.0f), bottom = std::min(sheet.bottom, kFrameHeight);
    if (std::min(other.bottom, bottom) - std::max(other.top, top) < (bottom - top) / 2.0f)
    {
        return false;
    }
    return left ? other.left < sheet.left && other.right >= sheet.left - 32
                : other.right > sheet.right && other.left <= sheet.right + 32;
}

// The strips where `sheet`, drawn after them, goes: left with no width. The
// frame's packets are the game's until GfxEndFrame.
void dropStrips(uint8_t *rdram, const Sheet &sheet)
{
    std::erase_if(g_strips, [&](const Strip &strip) {
        int32_t x = 0;
        if (!beside(g_sheets[strip.sheet], sheet, strip.left) || !readX(rdram, strip.a, x))
        {
            return false;
        }
        writeX(rdram, strip.b, x);
        return true;
    });
}

void extendSheets(uint8_t *rdram, float scale)
{
    const size_t first = std::min(g_runStart, g_vertices.size());
    const size_t count = g_vertices.size() - first;
    if (count == 0u || count % 2u != 0u)
    {
        return;
    }
    const bool sky = galaxyWidget(rdram) == kGalaxySky;
    Sheet sheet{INT32_MAX, INT32_MIN, 1e9f, -1e9f};
    bool wide = true;
    for (size_t i = 0; i < count; i += 2u)
    {
        const Vertex &a = g_vertices[first + i], &b = g_vertices[first + i + 1u];
        int32_t xa = 0, xb = 0;
        float ya = 0.0f, yb = 0.0f;
        uint64_t reg = 0u;
        if (a.prim != kPrimSprite || b.prim != kPrimSprite || a.texKind != Tex::UV || b.texKind != Tex::UV ||
            !readX(rdram, a, xa) || !readX(rdram, b, xb) || !readY(rdram, a, ya) || !readY(rdram, b, yb) || xa >= xb ||
            std::abs(yb - ya) < kLargeSprite || b.address + 16u != a.tex - 16u + kSpriteBytes ||
            !load(rdram, a.tex - 8u, reg) || (reg & 0xFFu) != kRegRgbaq)
        {
            return;
        }
        wide = wide && (xb - xa > kFrameWidth || (sky && xb - xa == kFrameWidth)) && (i == 0u || (xa == sheet.left && xb == sheet.right));
        sheet.left = std::min(sheet.left, xa);
        sheet.right = std::max(sheet.right, xb);
        sheet.top = std::min({sheet.top, ya, yb});
        sheet.bottom = std::max({sheet.bottom, ya, yb});
    }
    // The chart's right sheet is drawn 288 texels wide from a texture of 256,
    // the last one again to the end: past a 4:3 frame, but not a wide one.
    uint64_t tex0 = 0u;
    const bool textured = wide && !sky && readTex0(rdram, g_vertices[first], tex0);
    if (textured)
    {
        const double held = texWidth(tex0) * 16.0;
        for (size_t i = 0; i < count; i += 2u)
        {
            const Vertex &a = g_vertices[first + i], &b = g_vertices[first + i + 1u];
            int32_t xa = 0, xb = 0;
            double ua = 0.0, ub = 0.0;
            if (readX(rdram, a, xa) && readX(rdram, b, xb) && readU(rdram, a, ua) && readU(rdram, b, ub) && ua < held && ub > held)
            {
                xb = xa + static_cast<int32_t>(std::lround((xb - xa) * (held - ua) / (ub - ua)));
                writeX(rdram, b, xb);
                writeU(rdram, b, held);
                sheet.right = xb;
                g_uncut = true; // no wider than the frame now, but a sheet still
            }
        }
    }
    // One sheet, drawn once or more in the same place, or the board's tiles.
    const uint32_t id = g_widget != 0u && g_list == kMainMenuList ? half(rdram, g_widget + kWidgetId) : 0u;
    const bool board = !wide && (id == kBoardGround || id == kBoardGroundStill) && sheet.right - sheet.left > kFrameWidth;
    const float top = std::max(sheet.top, 0.0f), bottom = std::min(sheet.bottom, kFrameHeight);
    if ((!wide && !board) || top >= bottom)
    {
        return;
    }
    g_uncut = g_uncut || board;
    g_sky = g_sky || sky;
    bool openLeft = true, openRight = true;
    if (board)
    {
        // Between two members the board's ground fades over another that stays:
        // one over the other, neither beside it.
        g_boardLeft = sheet.left;
        g_onBoard = true;
    }
    else
    {
        for (const Sheet &other : g_sheets)
        {
            openLeft = openLeft && !beside(sheet, other, true);
            openRight = openRight && !beside(sheet, other, false);
        }
        dropStrips(rdram, sheet);
    }
    g_sheets.push_back(sheet);
    if (g_trace)
    {
        static std::vector<Sheet> last(8u);
        const size_t at = (g_sheets.size() - 1u) % last.size();
        Sheet &was = last[at];
        if (was.left != sheet.left || was.right != sheet.right || was.top != sheet.top || was.bottom != sheet.bottom)
        {
            was = sheet;
            double ua = 0.0, ub = 0.0;
            readU(rdram, g_vertices[first], ua);
            readU(rdram, g_vertices[first + 1u], ub);
            std::fprintf(stderr, "[uifit] sheet %zu list=0x%06X widget=0x%X x=%d..%d y=%.0f..%.0f u=%.1f..%.1f open=%s%s\n", at, g_list,
                         g_widget != 0u ? half(rdram, g_widget + kWidgetId) : 0u, (sheet.left - kFrameLeft) / 16,
                         (sheet.right - kFrameLeft) / 16, sheet.top, sheet.bottom, ua / 16.0, ub / 16.0, openLeft ? "L" : "", openRight ? "R" : "");
        }
    }

    uint32_t write = word(rdram, g_packet + kPacketWrite);
    if (g_vertices.back().address + 16u != write)
    {
        return;
    }
    double texels = 0.0, rows = 0.0;
    readU(rdram, g_vertices[first + 1u], texels);
    for (size_t i = first; i < first + count; ++i)
    {
        rows = std::max(rows, static_cast<double>((word(rdram, g_vertices[i].tex) >> 16) & 0x3FFFu));
    }
    const uint32_t past =
        textured ? chartPast(rdram, static_cast<uint32_t>(texels / 16.0), static_cast<uint32_t>(rows / 16.0)) : 0u;
    if (g_list == kMenuOpeningList)
    {
        // The neighbour comes at the right before long: a mirror until then
        // would change to it at once (drawOpening).
        g_panelChart = past != 0u;
        openRight = openRight && g_panelChart;
    }
    // The chart's sides are past a texture of 256.
    const bool widen = past != 0u && texWidth(tex0) < kChartTexels;
    const auto setTex0 = [&](uint64_t value) {
        store(rdram, write, value);
        store(rdram, write + 8u, uint64_t(kRegTex0));
        write += 16u;
    };
    // Each sprite at the sheet's edge, from there outwards to the frame's.
    const auto extend = [&](const Vertex &a, const Vertex &b, bool left) {
        int32_t xa = 0, xb = 0;
        double ua = 0.0, ub = 0.0;
        readX(rdram, a, xa);
        readX(rdram, b, xb);
        readU(rdram, a, ua);
        readU(rdram, b, ub);
        const bool chart = past != 0u && ua == 0.0;
        const int32_t mirror = sky ? kFrameWidth : kStrip;
        const int32_t width = chart ? static_cast<int32_t>(std::lround(past * 16.0 * (xb - xa) / ub)) : std::min(mirror, xb - xa);
        const int32_t step = std::max(static_cast<int32_t>(std::lround(width * scale / 16.0f)) * 16, 16);
        // The texture's u at the edge, and a strip's width into the sprite.
        double edge = left ? ua : ub;
        double into = edge + (left ? ub - ua : ua - ub) * width / (xb - xa);
        if (chart)
        {
            into = ub + past * 16.0;
            edge = left ? into + past * 16.0 : ub;
        }
        bool mirrored = true;
        // The board moves by up to two pixels more (glide).
        const int32_t more = board ? 48 : 0;
        for (int32_t x = squeeze(left ? xa : xb, scale, sky ? kFrameRight : kFrameCentre);
             left ? x > kFrameLeft - more : x < kFrameRight + more;
             x += left ? -step : step, mirrored = !mirrored)
        {
            const uint32_t from = a.tex - 16u;
            for (uint32_t i = 0; i < kSpriteBytes; i += 8u)
            {
                uint64_t data = 0u;
                load(rdram, from + i, data);
                store(rdram, write + i, data);
            }
            Vertex na = a, nb = b;
            for (Vertex *v : {&na, &nb})
            {
                v->address += write - from;
                v->tex += write - from;
            }
            const double inner = mirrored ? edge : into, outer = mirrored ? into : edge;
            writeX(rdram, na, left ? x - step : x);
            writeX(rdram, nb, left ? x : x + step);
            writeU(rdram, na, left ? outer : inner);
            writeU(rdram, nb, left ? inner : outer);
            g_strips.push_back({g_sheets.size() - 1u, left, na, nb});
            write += kSpriteBytes;
        }
    };
    if (widen)
    {
        setTex0((tex0 & ~(uint64_t(15u) << 26)) | (uint64_t(kChartTw) << 26));
    }
    for (size_t i = 0; i < count; i += 2u)
    {
        const Vertex a = g_vertices[first + i], b = g_vertices[first + i + 1u];
        int32_t xa = 0, xb = 0;
        readX(rdram, a, xa);
        readX(rdram, b, xb);
        if (openLeft && xa == sheet.left)
        {
            extend(a, b, true);
        }
        if (openRight && xb == sheet.right)
        {
            extend(a, b, false);
        }
    }
    if (widen)
    {
        setTex0(tex0);
    }
    store(rdram, g_packet + kPacketWrite, write);
}

// The menu the group's widget is of, for the lists no address tells.
Menu widgetMenu()
{
    return titleResident() ? Menu::Title : g_listMenu;
}

const Placed *placedAs(Menu menu, uint32_t list, uint32_t id)
{
    for (const Placed &p : kPlaced)
    {
        if (p.menu == menu && (p.list == 0u || p.list == list) && id >= p.first && id <= p.last)
        {
            return &p;
        }
    }
    return nullptr;
}

// Where a group's widget belongs.
const Placed *placed(uint8_t *rdram)
{
    if (g_widget == 0u)
    {
        return nullptr;
    }
    const uint32_t id = half(rdram, g_widget + kWidgetId);
    // The factory's panels in the middle have parts numbered as its menu's
    // (0x16, the line under a material's name).
    if (g_list == kFactoryList && half(rdram, g_widget + kWidgetParent) > kFactoryMenuLast)
    {
        return nullptr;
    }
    return placedAs(widgetMenu(), g_list, id);
}

// A band across the frame (the red one along the top of the Think menu,
// Teleport's with the place, the blue one with what to do in the Insectron): a
// sprite from edge to edge, low and of one colour along it, and nothing above
// or under it. Its words are a group of their own, and Teleport's shadow too:
// as wide as the frame, 3 pixels to the right.
bool band(uint8_t *rdram)
{
    constexpr float kBandHeight = 64.0f, kBandTexels = 16.0f, kBandEdge = 8.0f; // its shadow
    if (g_widget == 0u || g_textGroup || widgetMenu() == Menu::Title || g_vertices.empty() ||
        g_vertices.size() % 2u != 0u)
    {
        return false;
    }
    bool across = false;
    float top = 1e9f, bottom = -1e9f, bandTop = 1e9f, bandBottom = -1e9f;
    for (size_t i = 0; i < g_vertices.size(); i += 2u)
    {
        const Vertex &a = g_vertices[i], &b = g_vertices[i + 1u];
        int32_t xa = 0, xb = 0;
        float ya = 0.0f, yb = 0.0f;
        double ua = 0.0, ub = 0.0;
        if (a.prim != kPrimSprite || !readX(rdram, a, xa) || !readX(rdram, b, xb) || !readY(rdram, a, ya) ||
            !readY(rdram, b, yb))
        {
            return false;
        }
        top = std::min(top, ya);
        bottom = std::max(bottom, yb);
        if (xa <= kFrameLeft + static_cast<int32_t>(kBandEdge * 16.0f) && xb >= kFrameRight &&
            yb - ya <= kBandHeight && a.texKind == Tex::UV &&
            readU(rdram, a, ua) && readU(rdram, b, ub) && std::abs(ub - ua) <= kBandTexels * 16.0f)
        {
            across = true;
            bandTop = std::min(bandTop, ya);
            bandBottom = std::max(bandBottom, yb);
        }
    }
    return across && top >= bandTop - kBandEdge && bottom <= bandBottom + kBandEdge;
}

// What a piece of the Galaxy Map at (x, y), in the 4:3 frame's pixels, is
// narrowed about: the left edge at Mariglenn, the right one at the rest, from
// one to the other between them.
int32_t galaxyCentreAt(float x, float y)
{
    const auto near = [](float at, const float (&range)[2]) {
        return std::clamp((range[1] - at) / (range[1] - range[0]), 0.0f, 1.0f);
    };
    const float left = near(x, kMariglennRight) * near(y, kMariglennBottom);
    return kFrameRight - static_cast<int32_t>((kFrameRight - kFrameLeft) * left);
}

int32_t galaxyCentre(uint8_t *rdram)
{
    const uint32_t id = galaxyWidget(rdram);
    const auto any = [id](const auto &ids) { return std::find(std::begin(ids), std::end(ids), id) != std::end(ids); };
    if (any(kGalaxyLeft))
    {
        return kFrameLeft;
    }
    if (id == kGalaxySky || any(kGalaxyText))
    {
        return kFrameRight;
    }
    if (id >= kGalaxyAsk[0] && id <= kGalaxyAsk[1])
    {
        g_asked = g_asked || !g_vertices.empty();
        return kFrameCentre;
    }
    // The pointer is on the question's answers while there is one; its
    // widgets are drawn after the question's.
    if (g_asked && id >= kGalaxyPointer[0] && id <= kGalaxyPointer[1])
    {
        return kFrameCentre;
    }
    int32_t left = INT32_MAX, right = INT32_MIN;
    float top = 1e9f, bottom = -1e9f;
    for (const Vertex &v : g_vertices)
    {
        int32_t x = 0;
        float y = 0.0f;
        if (readX(rdram, v, x) && readY(rdram, v, y))
        {
            left = std::min(left, x);
            right = std::max(right, x);
            top = std::min(top, y);
            bottom = std::max(bottom, y);
        }
    }
    return left > right ? kFrameRight
                        : galaxyCentreAt(((left + right) / 2 - kFrameLeft) / 16.0f, (top + bottom) / 2.0f);
}

// The Galaxy Map's route: dots in a line between two planets. The first and
// the last go with their planets, the others evenly between them.
void fitRoute(uint8_t *rdram, float scale)
{
    const size_t dots = g_vertices.size() / 2u;
    const auto centre = [&](size_t dot, int32_t &out) {
        const Vertex &a = g_vertices[dot * 2u], &b = g_vertices[dot * 2u + 1u];
        int32_t xa = 0, xb = 0;
        float ya = 0.0f, yb = 0.0f;
        if (!readX(rdram, a, xa) || !readX(rdram, b, xb) || !readY(rdram, a, ya) || !readY(rdram, b, yb))
        {
            return false;
        }
        out = galaxyCentreAt(((xa + xb) / 2 - kFrameLeft) / 16.0f, (ya + yb) / 2.0f);
        return true;
    };
    int32_t from = 0, to = 0;
    if (dots == 0u || !centre(0u, from) || !centre(dots - 1u, to))
    {
        return;
    }
    for (size_t i = 0; i < dots; ++i)
    {
        const float at = dots > 1u ? static_cast<float>(i) / static_cast<float>(dots - 1u) : 0.0f;
        const int32_t about = from + static_cast<int32_t>((to - from) * at);
        for (size_t k = i * 2u; k < i * 2u + 2u; ++k)
        {
            int32_t x = 0;
            if (readX(rdram, g_vertices[k], x))
            {
                writeX(rdram, g_vertices[k], squeeze(x, scale, about));
            }
        }
    }
}

Side sideOf(uint8_t *rdram)
{
    if (inside(kFieldHudRadarDraw, g_owner) || inside(kLoadingIconDraw, g_owner))
    {
        return Side::Right;
    }
    if (inside(kLevelUpGlowDraw, g_owner) || inside(kPanelSparkleDraw, g_owner))
    {
        return Side::Left;
    }
    if (galaxyWidget(rdram) != 0u)
    {
        return Side::Galaxy;
    }
    if (g_capture)
    {
        return Side::Whole;
    }
    const Placed *p = placed(rdram);
    return p ? p->side : band(rdram) ? Side::Whole : Side::Centre;
}

// The arrow's: from the left edge, on the buttons, to the centre, on a panel.
int32_t cursorCentre(float x)
{
    const float at = (x - kCursorOnButtons) / (kCursorOnPanels - kCursorOnButtons);
    return kFrameLeft + static_cast<int32_t>((kFrameCentre - kFrameLeft) * std::clamp(at, 0.0f, 1.0f));
}

// What a group is narrowed about: the edge it was made for, or the centre.
int32_t centreOf(uint8_t *rdram, Side side)
{
    int32_t x = 0;
    if (side == Side::Cursor && !g_vertices.empty() && readX(rdram, g_vertices.front(), x))
    {
        return cursorCentre((x - kFrameLeft) / 16.0f);
    }
    if (side == Side::Galaxy)
    {
        return galaxyCentre(rdram);
    }
    return side == Side::Left ? kFrameLeft : side == Side::Right ? kFrameRight : kFrameCentre;
}

// A frame's strip, and its shadow, run along the top in pieces alike to the
// 4:3 screen's right edge or some past it. Narrowed about the left one they
// end short of the wide screen's: the piece on that edge again, as many times
// as it takes, added to its run as extendSheets adds; the game's own past it
// are left out (fitGroup).
void extendStrip(uint8_t *rdram, float scale)
{
    const Placed *p = placed(rdram);
    const size_t first = std::min(g_runStart, g_vertices.size());
    const size_t count = g_vertices.size() - first;
    if (!p || !p->strip || count == 0u || count % 2u != 0u)
    {
        return;
    }
    uint32_t write = word(rdram, g_packet + kPacketWrite);
    if (g_vertices.back().address + 16u != write)
    {
        return;
    }
    for (size_t i = 0; i < count; i += 2u)
    {
        const Vertex a = g_vertices[first + i], b = g_vertices[first + i + 1u];
        int32_t xa = 0, xb = 0;
        float y = 0.0f;
        uint64_t reg = 0u;
        if (a.prim != kPrimSprite || a.texKind != Tex::UV || b.texKind != Tex::UV || !readX(rdram, a, xa) ||
            !readX(rdram, b, xb) || !readY(rdram, b, y) || xa >= kFrameRight || xb < kFrameRight || y > kStripBottom ||
            b.address + 16u != a.tex - 16u + kSpriteBytes || !load(rdram, a.tex - 8u, reg) ||
            (reg & 0xFFu) != kRegRgbaq)
        {
            continue;
        }
        const uint32_t from = a.tex - 16u;
        const int32_t width = xb - xa;
        for (int32_t x = xb; squeeze(x, scale, kFrameLeft) < kFrameRight; x += width)
        {
            for (uint32_t k = 0; k < kSpriteBytes; k += 8u)
            {
                uint64_t data = 0u;
                load(rdram, from + k, data);
                store(rdram, write + k, data);
            }
            Vertex na = a, nb = b;
            for (Vertex *v : {&na, &nb})
            {
                v->address += write - from;
                v->tex += write - from;
                v->added = true;
            }
            // Where the game would have put them: fitGroup narrows them with
            // the rest.
            writeX(rdram, na, x);
            writeX(rdram, nb, x + width);
            g_vertices.push_back(na);
            g_vertices.push_back(nb);
            write += kSpriteBytes;
        }
    }
    store(rdram, g_packet + kPacketWrite, write);
}

// The corner of a frame with its title on it ("Shop", "Factory", "Revelation
// Flow") is a picture of the PC's with Typeface letters on. The renderer clears
// in such a picture the texels the console's pixels never sample
// (GsTextureCache::replacement): at the frame's own width none, narrowed the
// corner's last ones, a gap before the strip at 2x and up. The strip's first
// piece, whose texture goes on from the corner's (to a texel), starts that much earlier, on
// the same texels; at 1x it covers the same pixels as before.
void joinCorner(uint8_t *rdram)
{
    for (size_t i = 0; i + 1u < g_vertices.size(); i += 2u)
    {
        const Vertex &a = g_vertices[i], &b = g_vertices[i + 1u];
        int32_t left = 0, right = 0;
        float top = 0.0f, bottom = 0.0f;
        double ua = 0.0, ub = 0.0;
        if (a.prim != kPrimSprite || a.texKind != Tex::UV || b.texKind != Tex::UV || !readX(rdram, a, left) ||
            !readX(rdram, b, right) || !readY(rdram, a, top) || !readY(rdram, b, bottom) || bottom <= kStripBottom ||
            left >= right || !readU(rdram, a, ua) || !readU(rdram, b, ub) || ua >= ub)
        {
            continue;
        }
        // Texels a pixel; the last one sampled is the last pixel's.
        const double ratio = (ub - ua) / (right - left);
        const double missing = ub / 16.0 - (std::floor(ub / 16.0 - ratio + 1.0 / 256.0) + 1.0);
        if (missing <= 0.0)
        {
            continue;
        }
        for (size_t k = 0; k + 1u < g_vertices.size(); k += 2u)
        {
            const Vertex &c = g_vertices[k];
            int32_t x = 0;
            float y = 0.0f, end = 0.0f;
            double u = 0.0;
            if (c.prim == kPrimSprite && c.texKind == Tex::UV && readX(rdram, c, x) && x == right && readY(rdram, c, y) &&
                y == top && readY(rdram, g_vertices[k + 1u], end) && end <= kStripBottom && readU(rdram, c, u) &&
                std::abs(u - ub) <= 16.0)
            {
                writeX(rdram, c, x - static_cast<int32_t>(std::lround(missing * 16.0 / ratio)));
                writeU(rdram, c, u - missing * 16.0);
            }
        }
    }
}

bool backgroundGroup(uint8_t *rdram)
{
    if (g_vertices.empty() || g_vertices.size() % 2u != 0u)
    {
        return false;
    }
    int32_t left = INT32_MAX, right = INT32_MIN;
    float top = 1e9f, bottom = -1e9f;
    for (size_t i = 0; i < g_vertices.size(); i += 2u)
    {
        const Vertex &a = g_vertices[i], &b = g_vertices[i + 1u];
        int32_t xa = 0, xb = 0;
        float ya = 0.0f, yb = 0.0f;
        if (a.prim != kPrimSprite || b.prim != kPrimSprite || !readX(rdram, a, xa) || !readX(rdram, b, xb) ||
            !readY(rdram, a, ya) || !readY(rdram, b, yb) || std::abs(xb - xa) < kLargeSprite * 16.0f ||
            std::abs(xb - xa) > kFrameWidth || std::abs(yb - ya) < kLargeSprite)
        {
            return false;
        }
        left = std::min({left, xa, xb});
        right = std::max({right, xa, xb});
        top = std::min({top, ya, yb});
        bottom = std::max({bottom, ya, yb});
    }
    return left <= kFrameLeft && right >= kFrameRight && top <= 0.0f && bottom >= kFrameHeight;
}

// A sprite cut to the 4:3 frame, as the screen it was made for showed it,
// then narrowed: what lay past the frame's edges stays out of the sides.
void fitSprite(uint8_t *rdram, const Vertex &a, const Vertex &b, float scale)
{
    int32_t xa = 0, xb = 0;
    if (!readX(rdram, a, xa) || !readX(rdram, b, xb))
    {
        return;
    }
    const int32_t lo = std::min(xa, xb), hi = std::max(xa, xb);
    if (hi <= kFrameLeft || lo >= kFrameRight)
    {
        // Wholly outside: nothing of it shows.
        const int32_t edge = squeeze(hi <= kFrameLeft ? kFrameLeft : kFrameRight, scale);
        writeX(rdram, a, edge);
        writeX(rdram, b, edge);
        return;
    }
    const int32_t ca = std::clamp(xa, kFrameLeft, kFrameRight), cb = std::clamp(xb, kFrameLeft, kFrameRight);
    double ua = 0.0, ub = 0.0;
    if (xa != xb && readU(rdram, a, ua) && readU(rdram, b, ub))
    {
        const double span = static_cast<double>(xb - xa);
        const double na = ua + (ub - ua) * (ca - xa) / span;
        const double nb = ua + (ub - ua) * (cb - xa) / span;
        if (na != ua)
        {
            writeU(rdram, a, na);
        }
        if (nb != ub)
        {
            writeU(rdram, b, nb);
        }
    }
    narrowSides(rdram, a, b, ca, cb, scale);
}

// A scissor the group set, narrowed with it; the whole frame's stays (the
// scene after it draws to the edges).
void fitScissor(uint8_t *rdram, uint32_t address, float scale, int32_t centre)
{
    uint64_t value = 0u;
    if (!load(rdram, address, value))
    {
        return;
    }
    const int32_t x0 = static_cast<int32_t>(value & 0x7FFu);
    const int32_t x1 = static_cast<int32_t>((value >> 16) & 0x7FFu);
    if (x0 <= 0 && x1 >= kScissorWidth - 1)
    {
        return;
    }
    // In the frame's pixels: squeeze() works where the GS draws.
    const auto narrowed = [scale, centre](int32_t x) {
        return (squeeze(kFrameLeft + x * 16, scale, centre) - kFrameLeft) / 16;
    };
    const int32_t left = narrowed(0), right = narrowed(kScissorWidth) - 1;
    const int32_t n0 = std::clamp(narrowed(x0), left, right);
    const int32_t n1 = std::clamp(narrowed(x1 + 1) - 1, left, right);
    value = (value & ~0x07FF07FFull) | static_cast<uint64_t>(n0) | (static_cast<uint64_t>(n1) << 16);
    store(rdram, address, value);
}

// The Story screen: its stars, squares turning about the frame's centre and
// reaching 384 from it, are narrowed and made just large enough to cover the
// corners at any turn; the veil over them, the frame's size, stays; the
// words, the bar and "Press" are narrowed about the centre. The stars keep
// their sixteenths of a pixel, or they would tremble as they turn.
void fitStory(uint8_t *rdram, float scale)
{
    constexpr float kStarsReach = 384.0f;
    constexpr float kHalfHeight = kFrameHeight / 2.0f;
    const float zoom = std::max(std::hypot(kScissorWidth / 2.0f / scale, kHalfHeight) / kStarsReach, 1.0f);
    for (size_t i = 0; i < g_vertices.size(); ++i)
    {
        const Vertex &v = g_vertices[i];
        int32_t x = 0, other = 0;
        if (!readX(rdram, v, x))
        {
            continue;
        }
        if (v.prim != kPrimSprite)
        {
            float y = 0.0f;
            if (readY(rdram, v, y))
            {
                writeX(rdram, v, kFrameCentre + static_cast<int32_t>(std::lround((x - kFrameCentre) * scale * zoom)));
                const long to = std::lround((kHalfHeight + (y - kHalfHeight) * zoom) * 16.0f) + v.offsetY;
                store(rdram, v.address + 2u, static_cast<uint16_t>(std::clamp(to, 0l, 0xFFFFl)));
            }
            continue;
        }
        if (i + 1u < g_vertices.size() && readX(rdram, g_vertices[i + 1u], other))
        {
            if (std::abs(other - x) < kFrameWidth - 2 * 16)
            {
                writeX(rdram, v, squeeze(x, scale));
                writeX(rdram, g_vertices[i + 1u], squeeze(other, scale));
            }
            ++i;
        }
    }
}

// The title movie's sides, added to the run of its picture (a sprite, which
// widescreen.cpp has narrowed) about to close: writes of A+D like the run's
// own. The next run writes PRIM and ALPHA again (GsPktOpenPrim).
void titleSides(uint8_t *rdram)
{
    const size_t first = std::min(g_runStart, g_vertices.size());
    if (g_vertices.size() - first != 2u || g_vertices.back().texKind != Tex::UV)
    {
        return;
    }
    const Vertex &a = g_vertices[first], &b = g_vertices[first + 1u];
    uint32_t write = word(rdram, g_packet + kPacketWrite);
    int32_t left = 0, right = 0;
    uint64_t from = 0u, to = 0u, prim = 0u;
    if (b.address + 16u != write || !readX(rdram, a, left) || !readX(rdram, b, right) || left >= right ||
        !load(rdram, a.address, from) || !load(rdram, b.address, to) || !load(rdram, g_packet + kPacketPrim, prim))
    {
        return;
    }
    constexpr uint32_t kRegPrim = 0x00u, kRegXyz2 = 0x05u, kRegAlpha1 = 0x42u;
    constexpr uint64_t kPrimGouraud = 1u << 3, kPrimTexture = 1u << 4, kPrimBlend = 1u << 6;
    constexpr uint64_t kPrimStrip = 4u;
    constexpr uint64_t kSourceOver = 0x44u; // (Cs - Cd) * As + Cd
    const uint64_t plain = prim & ~(7u | kPrimGouraud | kPrimTexture | kPrimBlend);
    const auto put = [&](uint32_t reg, uint64_t data) {
        store(rdram, write, data);
        store(rdram, write + 8u, static_cast<uint64_t>(reg));
        write += 16u;
    };
    const auto colour = [&](uint32_t alpha) {
        put(kRegRgbaq, kTitleGrey * 0x010101u | static_cast<uint64_t>(alpha) << 24 | 0x3F800000ull << 32);
    };
    // A corner at `x`, at the height, and depth, of the picture's.
    const auto corner = [&](int32_t x, uint64_t like) {
        put(kRegXyz2, (like & ~0xFFFFull) | static_cast<uint16_t>(x));
    };
    put(kRegPrim, plain | kPrimSprite);
    colour(0x80u);
    corner(kFrameLeft, from);
    corner(left, to);
    corner(right, from);
    corner(kFrameRight, to);
    put(kRegAlpha1, kSourceOver);
    const float width = (right - left) * kTitleFade;
    for (const bool atLeft : {true, false})
    {
        put(kRegPrim, plain | kPrimGouraud | kPrimBlend | kPrimStrip);
        for (int step = 0; step <= kTitleFadeSteps; ++step)
        {
            const float t = static_cast<float>(step) / kTitleFadeSteps;
            const int32_t in = static_cast<int32_t>(std::lround(width * t));
            colour(static_cast<uint32_t>(std::lround(128.0f * (1.0f - t * t * (3.0f - 2.0f * t)))));
            corner(atLeft ? left + in : right - in, from);
            corner(atLeft ? left + in : right - in, to);
        }
    }
    store(rdram, g_packet + kPacketWrite, write);
}

// How much wider than the edge below it a frame's corner comes out, both on
// whole pixels, for the drawing of them that has to meet
// (src/menu_frames.h). Of a frame at rest: one sliding in rounds anew at each
// step.
void noteCorner(uint8_t *rdram, float scale)
{
    // The frame lies on the screen's edge, its shadow five pixels in.
    constexpr int32_t kShadow = kFrameLeft + 5 * 16, kCorner = 106 * 16, kEdge = 56 * 16;
    for (size_t i = 0; i + 1u < g_vertices.size(); i += 2u)
    {
        int32_t left = 0, right = 0;
        if (g_vertices[i].texKind == Tex::UV && readX(rdram, g_vertices[i], left) &&
            (left == kFrameLeft || left == kShadow) &&
            readX(rdram, g_vertices[i + 1u], right) && right == left + kCorner)
        {
            const float from = float(squeeze(left, scale, g_centre));
            const float corner = float(squeeze(right, scale, g_centre)) - from;
            const float edge = float(squeeze(left + kEdge, scale, g_centre)) - from;
            if (edge > 0.0f)
            {
                rg::menuframes::setCornerStretch(left == kShadow, corner * kEdge / (edge * kCorner));
            }
            return;
        }
    }
}

// The save menu's shadow is cut from the sheet as the frame is, corner and all,
// so one picture is drawn for both corners, as wide as the frame's asks
// (noteCorner): the shadow, five pixels in, rounds on its own, and its edge
// came out up to a pixel off its corner. The edge's free side goes where the
// corner's drawing has it. True for that shadow, before it is narrowed.
bool sharedShadow(uint8_t *rdram)
{
    constexpr int32_t kShadow = kFrameLeft + 5 * 16, kCorner = 106 * 16;
    constexpr double kCut = 16.0; // the frame's first column; the other menus' shadow is cut a column before
    if (!rg::menuframes::showing())
    {
        return false;
    }
    for (size_t i = 0; i + 1u < g_vertices.size(); i += 2u)
    {
        int32_t left = 0, right = 0;
        double u = 0.0;
        if (g_vertices[i].texKind == Tex::UV && readX(rdram, g_vertices[i], left) && left == kShadow &&
            readX(rdram, g_vertices[i + 1u], right) && right == left + kCorner && readU(rdram, g_vertices[i], u))
        {
            return u == kCut;
        }
    }
    return false;
}
void joinShadow(uint8_t *rdram, float scale)
{
    constexpr int32_t kShadow = kFrameLeft + 5 * 16, kCorner = 106 * 16, kEdge = 56 * 16;
    const auto at = [&](int32_t x) { return squeeze(x, scale, g_centre); };
    const int32_t left = at(kShadow), edge = at(kShadow + kEdge), frame = at(kFrameLeft);
    const float corner = float(at(kFrameLeft + kCorner) - frame);
    if (corner <= 0.0f)
    {
        return;
    }
    const int32_t joined =
        left + int32_t(std::lround(float(at(kShadow + kCorner) - left) * float(at(kFrameLeft + kEdge) - frame) / corner));
    for (size_t i = 0; i + 1u < g_vertices.size(); i += 2u)
    {
        int32_t from = 0, to = 0;
        if (readX(rdram, g_vertices[i], from) && from == left && readX(rdram, g_vertices[i + 1u], to) && to == edge)
        {
            writeX(rdram, g_vertices[i + 1u], joined);
        }
    }
}

// The Revelation Flow's medals (src/menu_frames.h). The frame's line down runs
// 13 pixels in from a medal's left side, the one to the right starts at its
// right side, and each was put on whole pixels apart: the lines met a medal
// up to half a pixel off, now to one side, now to the other. Every medal now
// lies as far out from its line down, all of a width, the line's place in it
// one. Only while the drawings show.
bool fitMedal(uint8_t *rdram, const Vertex &a, const Vertex &b, float scale)
{
    constexpr int32_t kSide = 29, kDown = 13;
    int32_t xa = 0, xb = 0;
    float ya = 0.0f, yb = 0.0f;
    double ua = 0.0;
    if (!rg::menuframes::showing() || !inside(kRevelationBoardDraw, g_owner) || a.texKind != Tex::UV ||
        !readX(rdram, a, xa) || !readX(rdram, b, xb) || xb - xa != kSide * 16 || !readY(rdram, a, ya) ||
        !readY(rdram, b, yb) || std::lround(yb - ya) != kSide || !readU(rdram, a, ua) || ua != kMedalU)
    {
        return false;
    }
    const int32_t before = static_cast<int32_t>(std::ceil(kDown * scale - 0.001f));
    const int32_t wide = before + static_cast<int32_t>(std::ceil((kSide - kDown) * scale - 0.001f));
    const int32_t left = squeeze(xa + kDown * 16, scale, g_centre) - before * 16;
    writeX(rdram, a, left);
    writeX(rdram, b, left + wide * 16);
    g_medalsFitted = true;
    // A texel into the line's own piece.
    rg::menuframes::setMedalColumn((static_cast<float>(before) + scale) * kSide / static_cast<float>(wide));
    return true;
}

// A length in 12.4 to a pixel of the internal scale.
int32_t onInternalPixel(float length)
{
    const float unit = 16.0f / static_cast<float>(rg::menuframes::scale());
    return static_cast<int32_t>(std::lround(std::round(length / unit) * unit));
}

// The Revelation Flow's open cells: a ground of 44 by 48 is sent after the
// frame, over its inner line, and its square corner cuts the frame's bend. At a
// panel's own corner, with no cell beside nor above, the piece gives up its
// column of texels on that side: the drawing for that one ends at the bend
// (menu_frames.cpp's kGrounds). The other cells' grounds, 42 by 46, clear it.
// Narrowed, a ground and the line's own piece were each put on whole pixels: the
// ground hid a part of the line, or left a gap beside it. Its outer sides go
// where the drawn line ends (g_groundSides, written once the group is fitted).
struct GroundSide
{
    size_t vertex;
    int32_t x;
};
std::vector<GroundSide> g_groundSides;
void markGrounds(uint8_t *rdram, float scale)
{
    struct Ground
    {
        size_t at;
        float x, y;
        double u;
        bool open;
    };
    static std::vector<Ground> grounds;
    grounds.clear();
    g_groundSides.clear();
    for (size_t i = 0; i + 1 < g_vertices.size(); ++i)
    {
        const Vertex &a = g_vertices[i], &b = g_vertices[i + 1];
        int32_t xa = 0, xb = 0;
        float ya = 0.0f, yb = 0.0f;
        double ua = 0.0, ub = 0.0;
        if (a.prim != kPrimSprite || b.prim != kPrimSprite || a.texKind != Tex::UV || !readU(rdram, a, ua) ||
            !readU(rdram, b, ub) || ub - ua != 64.0 * 16.0 || !readX(rdram, a, xa) || !readX(rdram, b, xb) ||
            !readY(rdram, a, ya) || !readY(rdram, b, yb))
        {
            continue;
        }
        const int32_t wide = xb - xa;
        const long high = std::lround(yb - ya);
        if ((wide == 44 * 16 && high == 48) || (wide == 42 * 16 && high == 46))
        {
            grounds.push_back({i, static_cast<float>(xa) / 16.0f, ya, ua, wide == 44 * 16});
            ++i;
        }
    }
    constexpr float kAcross = 42.0f, kDown = 46.0f, kNear = 4.0f; // from a cell to the next
    const auto cellAt = [](float x, float y) {
        return std::any_of(grounds.begin(), grounds.end(), [x, y](const Ground &g) {
            return std::fabs(g.x - x) < kNear && std::fabs(g.y - y) < kNear;
        });
    };
    // The line's piece is 8 wide and the line ends, or starts on the right, a
    // texel before its inner side; the ground meets it there.
    const auto sideAt = [scale](int32_t piece, float texel) {
        const int32_t from = squeeze(piece, scale, g_centre), to = squeeze(piece + 8 * 16, scale, g_centre);
        return from + onInternalPixel(static_cast<float>(to - from) * texel / 8.0f);
    };
    for (const Ground &g : grounds)
    {
        if (!g.open)
        {
            continue;
        }
        const bool left = !cellAt(g.x - kAcross, g.y), right = !cellAt(g.x + kAcross, g.y);
        const int32_t x = static_cast<int32_t>(g.x * 16.0f);
        if (left && scale < 0.999f)
        {
            g_groundSides.push_back({g.at, sideAt(x - 7 * 16, 7.0f)});
        }
        if (right && scale < 0.999f)
        {
            g_groundSides.push_back({g.at + 1u, sideAt(x + 43 * 16, 1.0f)});
        }
        if (cellAt(g.x, g.y - kDown))
        {
            continue;
        }
        if (left)
        {
            writeU(rdram, g_vertices[g.at], g.u + 16.0);
        }
        if (right)
        {
            writeU(rdram, g_vertices[g.at + 1u], g.u + 63.0 * 16.0);
        }
    }
}

// The sprite lies wholly outside the 4:3 frame's sides.
bool outsideFrame(uint8_t *rdram, const Vertex &a, const Vertex &b)
{
    int32_t xa = 0, xb = 0;
    return readX(rdram, a, xa) && readX(rdram, b, xb) &&
           (std::max(xa, xb) <= kFrameLeft || std::min(xa, xb) >= kFrameRight);
}

void fitGroup(uint8_t *rdram, Fit fit, Stats *stats)
{
    const float scale = (4.0f / 3.0f) / rg::widescreen::aspect();
    if (scale >= 0.999f)
    {
        return;
    }
    if (fit == Fit::Movie)
    {
        return;
    }
    if (fit == Fit::Screen || fit == Fit::ScreenUncut)
    {
        const bool uncut = g_centre != kFrameCentre || (g_backgrounds && (fit == Fit::ScreenUncut || g_uncut));
        if (g_backgrounds && !uncut && !g_sky && backgroundGroup(rdram))
        {
            return;
        }
        // The main menu's panels come in from past the right edge, and leave
        // by it: cut to the 4:3 frame they came out of nothing, short of the
        // wide one's edge. At rest only the Revelation Flow's pieces pass it,
        // and those are not cut either way.
        // So do a script's windows: the help cards that come up in play cross
        // the whole screen. Those are parked just outside the 4:3 frame, with
        // no fade: there they stay cut, or a strip would show at the side.
        const bool window = g_backgrounds && inside(kMenuWinDraw, g_owner);
        const bool slides = window || (g_backgrounds && g_widget != 0u && g_list == kMainMenuList);
        const Placed *strip = placed(rdram);
        if (strip && strip->strip && menusFitted())
        {
            noteCorner(rdram, scale);
        }
        const bool shadow = strip && strip->strip && menusFitted() && sharedShadow(rdram);
        for (size_t i = 0; i < g_vertices.size();)
        {
            const Vertex &v = g_vertices[i];
            if (v.prim == kPrimSprite && i + 1 < g_vertices.size() && g_vertices[i + 1].prim == kPrimSprite)
            {
                int32_t x = 0;
                float y = 0.0f;
                if (strip && strip->strip && g_backgrounds && !v.added && readX(rdram, v, x) && x >= kFrameRight &&
                    readY(rdram, g_vertices[i + 1], y) && y <= kStripBottom)
                {
                    // extendStrip's pieces are there instead.
                    writeX(rdram, g_vertices[i + 1], x);
                }
                else if (uncut || (slides && !(window && outsideFrame(rdram, v, g_vertices[i + 1]))) ||
                         (g_backgrounds && wideSprite(rdram, v, g_vertices[i + 1])))
                {
                    if (uncut && fitMedal(rdram, v, g_vertices[i + 1], scale))
                    {
                        i += 2;
                        continue;
                    }
                    const bool toEdge = strip && strip->reach && readX(rdram, g_vertices[i + 1], x) && x >= kFrameRight;
                    narrowWhole(rdram, v, g_vertices[i + 1], scale, g_centre);
                    if (toEdge)
                    {
                        writeX(rdram, g_vertices[i + 1], kFrameRight);
                    }
                }
                else
                {
                    fitSprite(rdram, v, g_vertices[i + 1], scale);
                }
                i += 2;
                continue;
            }
            int32_t x = 0;
            if (readX(rdram, v, x))
            {
                writeX(rdram, v, squeeze(x, scale, g_centre));
            }
            ++i;
        }
        if (shadow)
        {
            joinShadow(rdram, scale);
        }
        if (strip && strip->strip)
        {
            joinCorner(rdram);
        }
        for (const uint32_t address : g_scissors)
        {
            fitScissor(rdram, address, scale, g_centre);
        }
    }
    else if (fit == Fit::Story)
    {
        // The lines, texts FontDrawText draws for the same function.
        if (g_textGroup)
        {
            for (const Vertex &v : g_vertices)
            {
                int32_t x = 0;
                if (readX(rdram, v, x))
                {
                    writeX(rdram, v, squeeze(x, scale));
                }
            }
        }
        else
        {
            fitStory(rdram, scale);
        }
    }
    else if (fit == Fit::EachSprite)
    {
        for (size_t i = 0; i + 1 < g_vertices.size(); ++i)
        {
            const Vertex &a = g_vertices[i], &b = g_vertices[i + 1];
            int32_t xa = 0, xb = 0;
            if (a.prim != kPrimSprite || b.prim != kPrimSprite || !readX(rdram, a, xa) || !readX(rdram, b, xb))
            {
                continue;
            }
            narrowSides(rdram, a, b, xa, xb, scale, (xa + xb) / 2);
            ++i;
        }
    }
    else if (fit == Fit::EachNumber)
    {
        // A number's digits: each starts where the one before it ends.
        for (size_t i = 0; i + 1u < g_vertices.size();)
        {
            int32_t left = 0, right = 0;
            float top = 0.0f;
            if (!readX(rdram, g_vertices[i], left) || !readX(rdram, g_vertices[i + 1u], right) ||
                !readY(rdram, g_vertices[i], top))
            {
                return;
            }
            size_t end = i + 2u;
            for (; end + 1u < g_vertices.size(); end += 2u)
            {
                int32_t xa = 0, xb = 0;
                float y = 0.0f;
                if (!readX(rdram, g_vertices[end], xa) || !readX(rdram, g_vertices[end + 1u], xb) ||
                    !readY(rdram, g_vertices[end], y) || xa != right || y != top)
                {
                    break;
                }
                right = xb;
            }
            for (const int32_t centre = (left + right) / 2; i < end; ++i)
            {
                int32_t x = 0;
                if (readX(rdram, g_vertices[i], x))
                {
                    writeX(rdram, g_vertices[i], squeeze(x, scale, centre));
                }
            }
        }
    }
    else
    {
        int32_t lo = INT32_MAX, hi = INT32_MIN;
        for (const Vertex &v : g_vertices)
        {
            int32_t x = 0;
            if (readX(rdram, v, x))
            {
                lo = std::min(lo, x);
                hi = std::max(hi, x);
            }
        }
        if (lo > hi)
        {
            return;
        }
        const int32_t centre = (lo + hi) / 2;
        for (const Vertex &v : g_vertices)
        {
            int32_t x = 0;
            if (readX(rdram, v, x))
            {
                writeX(rdram, v, squeeze(x, scale, centre));
            }
        }
    }
    if (stats)
    {
        ++stats->fitted;
    }
}

// The field in the main menu's circle. Its sprites are as wide as the hole they
// show through, narrowed with it when the menu is fitted, and take the part of
// the copy that lies where the field itself does: the panel fades in over the
// live one, and a copy beside it showed everyone twice, one wider than the hole
// its square edges. By the circle's place as the menu opens, so the picture
// goes with it when it moves. In a 4:3 picture the same part is in shape.
void fitPicture(uint8_t *rdram, bool fitted)
{
    const float scale = (4.0f / 3.0f) / rg::widescreen::aspect();
    for (size_t i = 0; i + 1u < g_vertices.size(); i += 2u)
    {
        const Vertex &va = g_vertices[i], &vb = g_vertices[i + 1u];
        int32_t a = 0, b = 0;
        double ua = 0.0, ub = 0.0;
        if (va.prim != kPrimSprite || !readX(rdram, va, a) || !readX(rdram, vb, b))
        {
            return;
        }
        if (fitted)
        {
            narrowSides(rdram, va, vb, a, b, scale);
        }
        if (a < b && readU(rdram, va, ua) && readU(rdram, vb, ub))
        {
            const int32_t left = kFrameLeft + kPictureLeft * 16, right = left + (b - a);
            const double texels = (ub - ua) / (b - a);
            writeU(rdram, va, ua + (squeeze(left, scale) - left) * texels);
            writeU(rdram, vb, ub + (squeeze(right, scale) - right) * texels);
        }
    }
}

// The game draws some pieces of its menus' frames a pixel off the ones they
// continue, and a gauge over the line beside it: hidden by the console's
// pixels, plain in the frames drawn sharp (src/menu_frames.h), and more so
// once a wide screen's narrowing has rounded each piece its own way. Put in
// place, with that option on.
// A panel's side, and the piece that continues it (the round foot some have, a
// tab's, a speech box's tail), by their first vertices (alignFrames notes
// them, joinSides uses them after the fitting).
struct PanelSide
{
    size_t at;
    size_t foot; // SIZE_MAX for none
    int32_t shift; // the foot's left from the side's
    int32_t width = 14, footWidth = 14; // the pieces', all in the game's pixels
    bool right = true; // a panel's right side, whose right edge nothing meets
};
std::vector<PanelSide> g_panelSides;

// The light in a chosen box of the Factory's, and the box's two ends.
struct BoxLight
{
    size_t left, right, light;
};
std::vector<BoxLight> g_boxLights;

// The gold line between the rows of System's window, and the window's two sides.
struct WindowLine
{
    size_t left, right, line;
};
std::vector<WindowLine> g_windowLines;

// A piece of the frame of a battle's command box: a side, a corner, the bar
// between two or the ground under them, and where the game put the box's two sides.
struct CommandPiece
{
    enum class Kind
    {
        LeftSide,
        RightSide,
        LeftCorner,
        Bar,
        RightCorner,
        Ground
    };
    size_t at; // its first vertex
    int32_t left, right; // the sides' lefts, in the game's pixels
    Kind kind;
};
std::vector<CommandPiece> g_commandPieces;

// Narrowed, each x goes to a whole pixel by itself, which moves a side
// against its foot, and leaves it short of the line of the next panel, drawn
// under it (the members' cards in Allies). The side gets its whole width, on
// the edge nothing else meets, and the foot takes the side's own scale.
void joinSides(uint8_t *rdram, float scale)
{
    for (const PanelSide &side : g_panelSides)
    {
        int32_t left = 0, right = 0;
        if (!readX(rdram, g_vertices[side.at], left) || !readX(rdram, g_vertices[side.at + 1u], right))
        {
            continue;
        }
        if (side.right)
        {
            right = std::max(right, left + static_cast<int32_t>(std::lround(side.width * 16 * scale)));
            writeX(rdram, g_vertices[side.at + 1u], right);
        }
        if (side.foot < g_vertices.size())
        {
            const int32_t foot = left + side.shift * (right - left) / side.width;
            writeX(rdram, g_vertices[side.foot], foot);
            writeX(rdram, g_vertices[side.foot + 1u], foot + side.footWidth * (right - left) / side.width);
        }
    }
    // The light goes from the middle of the one end to the middle of the other.
    for (const BoxLight &box : g_boxLights)
    {
        int32_t left = 0, right = 0, from = 0, to = 0;
        if (readX(rdram, g_vertices[box.left], left) && readX(rdram, g_vertices[box.left + 1u], from) &&
            readX(rdram, g_vertices[box.right], to) && readX(rdram, g_vertices[box.right + 1u], right))
        {
            writeX(rdram, g_vertices[box.light], (left + from) / 2);
            writeX(rdram, g_vertices[box.light + 1u], (to + right) / 2);
        }
    }
}

// The game draws the corners and the bars a pixel left of the sides they
// continue (alignFrames finds them): they go to the sides. Narrowed, each side
// goes where the lines between the commands and the chosen one's light end, the
// left one 7 of its 8 columns before them and the right one 2, or the rounding
// of each (squeeze) leaves the scene showing between them.
void joinCommandBox(uint8_t *rdram, float scale)
{
    using Kind = CommandPiece::Kind;
    // Not on whole pixels: a side and its corner would round apart at 2x.
    const auto across = [&](float pixels) { return static_cast<int32_t>(std::lround(pixels * 16.0f * scale)); };
    const auto at = [&](int32_t pixel) { return scale < 0.999f ? squeeze(pixel * 16, scale, g_centre) : pixel * 16; };
    for (const CommandPiece &piece : g_commandPieces)
    {
        const int32_t left = at(piece.left + 7) - across(7.0f), right = at(piece.right + 2) - across(2.0f);
        const int32_t barFrom = left + across(11.0f), barTo = right - across(4.0f);
        const auto place = [&](int32_t from, int32_t to) {
            writeX(rdram, g_vertices[piece.at], from);
            writeX(rdram, g_vertices[piece.at + 1u], to);
        };
        switch (piece.kind)
        {
        case Kind::LeftSide:
            place(left, left + across(8.0f));
            break;
        case Kind::RightSide:
            place(right, right + across(8.0f));
            break;
        case Kind::LeftCorner:
            place(left + across(1.0f), barFrom);
            break;
        case Kind::Bar:
            place(barFrom, barTo);
            break;
        case Kind::RightCorner:
            place(barTo, right + across(8.0f));
            break;
        case Kind::Ground:
            // Under the side, clear of the corner's outer bend.
            writeX(rdram, g_vertices[piece.at], left + across(5.0f));
            break;
        }
    }
}

// The line goes from the one side's dark edge to the other's: the sides were
// brought onto the corners (alignFrames), and the line, which the game draws
// over them, started past the one and ended on the other.
void joinWindowLines(uint8_t *rdram)
{
    for (const WindowLine &window : g_windowLines)
    {
        int32_t left = 0, right = 0, from = 0, to = 0;
        if (readX(rdram, g_vertices[window.left], left) && readX(rdram, g_vertices[window.left + 1u], from) &&
            readX(rdram, g_vertices[window.right], to) && readX(rdram, g_vertices[window.right + 1u], right))
        {
            // 6 of the 8 columns of a side are its frame.
            writeX(rdram, g_vertices[window.line], left + (from - left) * 6 / 8);
            writeX(rdram, g_vertices[window.line + 1u], to + (right - to) * 2 / 8);
        }
    }
}

// The panel in the Revelation Flow lies on another's frame, 2 pixels short of
// it on the right and 1 at the bottom: its last line there showed as a second
// one. Its right side and its foot go onto it; and with the panel's side, the
// lit tab's that ends on it, the eighth member's.
constexpr uint32_t kFlowPanel = 0x018Au, kFlowTab = 0x019Bu;
constexpr uint32_t kSettingsLight = 0x01B5u; // the chosen row's light in Settings
void joinFlowPanel(uint8_t *rdram, bool tab)
{
    constexpr int32_t kEdge = 2268 * 16; // the panel's side
    constexpr int32_t kRight = 2 * 16, kDown = 16;
    const auto lower = [&](const Vertex &v) {
        uint16_t y = 0u;
        if (load(rdram, v.address + 2u, y))
        {
            store(rdram, v.address + 2u, static_cast<uint16_t>(y + kDown));
        }
    };
    int32_t edge = INT32_MIN;
    for (size_t i = 0; i + 1u < g_vertices.size(); i += 2u)
    {
        double u = 0.0;
        int32_t left = 0;
        if (readU(rdram, g_vertices[i], u) && u == 112.0 * 16.0 && readX(rdram, g_vertices[i], left))
        {
            edge = std::max(edge, left);
        }
    }
    if (tab && edge != kEdge)
    {
        return;
    }
    for (size_t i = 0; i + 1u < g_vertices.size() && edge != INT32_MIN; i += 2u)
    {
        const Vertex &a = g_vertices[i], &b = g_vertices[i + 1u];
        int32_t left = 0, right = 0;
        double u = 0.0, uEnd = 0.0;
        uint16_t v = 0u;
        if (a.prim != kPrimSprite || a.texKind != Tex::UV || !readX(rdram, a, left) || !readX(rdram, b, right) ||
            !readU(rdram, a, u) || !readU(rdram, b, uEnd) || !load(rdram, a.tex + 2u, v))
        {
            continue;
        }
        if (left == edge || (tab && u == 142.0 * 16.0)) // the tab's foot
        {
            writeX(rdram, a, left + kRight);
            writeX(rdram, b, right + kRight);
        }
        else if (right >= edge)
        {
            // The runs, stretched, and the ground, as it is.
            writeX(rdram, b, right + kRight);
            writeU(rdram, b, u >= 192.0 * 16.0 ? uEnd + kRight : uEnd);
        }
        if (!tab && u < 192.0 * 16.0 && v >= 94u * 16u)
        {
            lower(b);
            if (v >= 102u * 16u)
            {
                lower(a);
            }
        }
    }
}

// The dashes that run about what the cursor is on (Frog Log's list): the list's
// clip runs along the middle of the top row's light and of the right column's,
// so that half of it shows. The rows and columns come inside it, and a dash
// that turns a corner ends there, for its end to be drawn round (dashOf).
void fitDashes(uint8_t *rdram)
{
    constexpr int32_t kLong = 16, kThick = 6, kDark = 2; // a dash's cell; the light starts and ends 2 inside it
    // The shortest piece of a dash drawn, 3 pixels of light: a column's has a longer dark foot.
    constexpr int32_t kLeastRow = 5, kLeastColumn = 8;
    if (g_vertices.size() < 16u || g_vertices.size() % 2u != 0u)
    {
        return;
    }
    struct Clip
    {
        int32_t left, top, right, bottom;
    };
    std::optional<Clip> clip;
    for (const uint32_t address : g_scissors)
    {
        uint64_t value = 0u;
        if (!load(rdram, address, value))
        {
            return;
        }
        const Clip c{int32_t(value & 0x7FFu), int32_t((value >> 32) & 0x7FFu), int32_t((value >> 16) & 0x7FFu) + 1,
                     int32_t((value >> 48) & 0x7FFu) + 1};
        if (!clip && (c.left > 0 || c.right < kScissorWidth))
        {
            clip = c;
        }
    }
    if (!clip)
    {
        return;
    }
    // In the frame's pixels.
    const auto box = [&](size_t i, Clip &c) {
        int32_t left = 0, right = 0;
        float top = 0.0f, bottom = 0.0f;
        if (g_vertices[i].prim != kPrimSprite || g_vertices[i].texKind != Tex::UV ||
            g_vertices[i + 1u].texKind != Tex::UV || !readX(rdram, g_vertices[i], left) ||
            !readX(rdram, g_vertices[i + 1u], right) || !readY(rdram, g_vertices[i], top) ||
            !readY(rdram, g_vertices[i + 1u], bottom))
        {
            return false;
        }
        left -= kFrameLeft;
        right -= kFrameLeft;
        c = {left / 16, int32_t(top), right / 16, int32_t(bottom)};
        const int32_t width = c.right - c.left, height = c.bottom - c.top;
        return (left & 15) == 0 && (right & 15) == 0 && float(c.top) == top && float(c.bottom) == bottom &&
               ((width == kLong && height == kThick) || (width == kThick && height == kLong));
    };
    // Across a dash, its light within the clip.
    const auto within = [&](Clip &d) {
        const auto move = [](int32_t &from, int32_t &to, int32_t low, int32_t high) {
            const int32_t by = from + kDark < low ? low - from - kDark : to - kDark > high ? high - to + kDark : 0;
            if (std::abs(by) <= kDark)
            {
                from += by;
                to += by;
            }
        };
        const bool level = d.right - d.left == kLong;
        level ? move(d.top, d.bottom, clip->top, clip->bottom) : move(d.left, d.right, clip->left, clip->right);
        return level;
    };
    Clip c{}, frame{INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN}; // the light of the rows and columns, about it all
    for (size_t i = 0; i < g_vertices.size(); i += 2u)
    {
        if (!box(i, c))
        {
            return;
        }
        if (within(c))
        {
            frame.top = std::min(frame.top, c.top + kDark);
            frame.bottom = std::max(frame.bottom, c.bottom - kDark);
        }
        else
        {
            frame.left = std::min(frame.left, c.left + kDark);
            frame.right = std::max(frame.right, c.right - kDark);
        }
    }
    if (frame.left >= frame.right || frame.top >= frame.bottom)
    {
        return;
    }
    for (size_t i = 0; i < g_vertices.size(); i += 2u)
    {
        box(i, c);
        const bool level = within(c);
        // Along it, no further than the corner.
        const auto cutAt = [&](int32_t &from, int32_t &to, int32_t low, int32_t high) {
            const int32_t before = std::clamp(low - from, 0, to - from);
            const int32_t after = std::clamp(to - high, 0, to - from - before);
            // What is left of one turning the corner, a dot by itself: whole,
            // outside the clip.
            if (before + after > 0 && to - from - before - after < (level ? kLeastRow : kLeastColumn))
            {
                from = low - 2 * kLong;
                to = low - kLong;
                return std::pair(0, 0);
            }
            from += before;
            to -= after;
            return std::pair(before, after);
        };
        const auto [cut, end] = level ? cutAt(c.left, c.right, frame.left, frame.right)
                                      : cutAt(c.top, c.bottom, frame.top, frame.bottom);
        const auto put = [&](const Vertex &v, int32_t x, int32_t y, int32_t u, int32_t t) {
            uint32_t uv = 0u;
            if (!load(rdram, v.tex, uv))
            {
                return;
            }
            store(rdram, v.address, uint32_t(kFrameLeft + x * 16) | uint32_t(y * 16 + v.offsetY) << 16);
            store(rdram, v.tex, uint32_t(int32_t(uv) + u * 16 + t * 16 * 0x10000));
        };
        put(g_vertices[i], c.left, c.top, level ? cut : 0, level ? 0 : cut);
        put(g_vertices[i + 1u], c.right, c.bottom, level ? -end : 0, level ? 0 : -end);
    }
}

void alignFrames(uint8_t *rdram)
{
    const uint32_t id = half(rdram, g_widget + kWidgetId);
    fitDashes(rdram);
    const bool ofMenu = g_list == kMainMenuList;
    if (ofMenu && (id == kFlowPanel || id == kFlowTab))
    {
        joinFlowPanel(rdram, id == kFlowTab);
    }
    struct Piece
    {
        size_t at; // its first vertex
        int32_t left, right, u, uEnd; // in pixels and texels
    };
    static std::vector<Piece> pieces;
    pieces.clear();
    for (size_t i = 0; i + 1u < g_vertices.size(); i += 2u)
    {
        int32_t left = 0, right = 0;
        double u = 0.0, uEnd = 0.0;
        if (g_vertices[i].prim == kPrimSprite && g_vertices[i].texKind == Tex::UV &&
            readX(rdram, g_vertices[i], left) && readX(rdram, g_vertices[i + 1u], right) &&
            readU(rdram, g_vertices[i], u) && readU(rdram, g_vertices[i + 1u], uEnd) && (left & 15) == 0 &&
            (right & 15) == 0)
        {
            pieces.push_back({i, left / 16, right / 16, int32_t(u) / 16, int32_t(uEnd) / 16});
        }
    }
    const auto place = [&](const Piece &p, int32_t left, int32_t right) {
        writeX(rdram, g_vertices[p.at], left * 16);
        writeX(rdram, g_vertices[p.at + 1u], right * 16);
    };
    const auto any = [&](const auto &is) { return std::any_of(pieces.begin(), pieces.end(), is); };
    const auto below = [&](const Piece &side, const Piece &p) {
        float end = 0.0f, top = 0.0f;
        return readY(rdram, g_vertices[side.at + 1u], end) && readY(rdram, g_vertices[p.at], top) && top == end;
    };
    for (const Piece &side : pieces)
    {
        if (side.u != 112 || side.uEnd != 126 || side.right - side.left != 14)
        {
            continue;
        }
        // One past the 4:3 frame's edge is hidden or cut there (fitSprite).
        const auto whole = [](const Piece &p) { return p.left * 16 >= kFrameLeft && p.right * 16 <= kFrameRight; };
        if (!whole(side))
        {
            continue;
        }
        // The game draws each piece twice: both copies of the foot.
        g_panelSides.push_back({side.at, SIZE_MAX, 0});
        for (const Piece &p : pieces)
        {
            // A lit tab's has a picture of its own.
            const bool ofTab = p.u == 142 && p.uEnd == 156 && p.left == side.left + 6;
            if ((ofTab || (p.u == 90 && p.uEnd == 104 && p.left == side.left + 5)) && p.right - p.left == 14 &&
                whole(p) && below(side, p))
            {
                g_panelSides.push_back({side.at, p.at, p.left - side.left});
            }
        }
    }
    // The shadow of a panel's upper right corner, the corner's own picture
    // drawn 6 pixels right of it and 5 below: its foot showed as a dark speck
    // inside our bend, thinner than the console's. Its first columns lie
    // under the corner but for that. (The lower right one's, on another row of
    // the picture, shows there under the panel.)
    for (const Piece &shadow : pieces)
    {
        constexpr int32_t kHidden = 2;
        float top = 0.0f, cornerTop = 0.0f;
        uint16_t v = 0u;
        if (shadow.u == 60 && shadow.uEnd == 90 && shadow.right - shadow.left == 30 &&
            load(rdram, g_vertices[shadow.at].tex + 2u, v) && v == 0u &&
            readY(rdram, g_vertices[shadow.at], top) && any([&](const Piece &p) {
                return p.u == 60 && p.uEnd == 90 && p.left == shadow.left - 6 && p.right == shadow.right - 6 &&
                       readY(rdram, g_vertices[p.at], cornerTop) && cornerTop == top - 5.0f;
            }))
        {
            writeX(rdram, g_vertices[shadow.at], (shadow.left + kHidden) * 16);
            writeU(rdram, g_vertices[shadow.at], (shadow.u + kHidden) * 16.0);
        }
    }
    // The ground of the shop's money box, under its frame, starts where the
    // frame's dark line ends: 2 pixels further in, or narrowed the two rounded
    // apart and the shop showed between them.
    constexpr uint32_t kMoneyBox = 0x0011u;
    for (const Piece &ground : pieces)
    {
        if (ground.u == 88 && ground.uEnd == 92 && half(rdram, g_widget + kWidgetId) == kMoneyBox &&
            any([&](const Piece &p) { return p.at > ground.at && p.u == 70 && p.uEnd == 86 && p.left == ground.left - 6; }))
        {
            writeX(rdram, g_vertices[ground.at], (ground.left - 2) * 16);
        }
    }
    // The frame of a battle's command box, by its sides.
    const auto sideAt = [&](int32_t u) {
        return std::find_if(pieces.begin(), pieces.end(), [&](const Piece &p) {
            return p.u == u && p.uEnd == u + 8 && p.right - p.left == 8;
        });
    };
    const auto leftSide = sideAt(67), rightSide = sideAt(100);
    if (!ofMenu && leftSide != pieces.end() && rightSide != pieces.end())
    {
        using Kind = CommandPiece::Kind;
        const int32_t left = leftSide->left, right = rightSide->left;
        const struct
        {
            int32_t u, uEnd, left, right;
            Kind kind;
        } parts[] = {
            {67, 75, left, left + 8, Kind::LeftSide},         {100, 108, right, right + 8, Kind::RightSide},
            {68, 78, left, left + 10, Kind::LeftCorner},      {80, 88, left + 10, right - 5, Kind::Bar},
            {96, 108, right - 5, right + 7, Kind::RightCorner}, {126, 130, left + 3, right + 2, Kind::Ground},
        };
        const auto find = [&](const auto &part) {
            return [&](const Piece &p) {
                return p.u == part.u && p.uEnd == part.uEnd && p.left == part.left && p.right == part.right;
            };
        };
        // A whole one: each part is there, and none past the 4:3 frame's edge,
        // where it is cut (fitSprite) as the box slides in.
        if (left * 16 >= kFrameLeft && (right + 8) * 16 <= kFrameRight &&
            std::all_of(std::begin(parts), std::end(parts), [&](const auto &part) { return any(find(part)); }))
        {
            for (const Piece &p : pieces)
            {
                for (const auto &part : parts)
                {
                    if (find(part)(p))
                    {
                        g_commandPieces.push_back({p.at, left, right, part.kind});
                    }
                }
            }
        }
    }
    // A lit tab's left side, and its foot.
    for (const Piece &side : pieces)
    {
        for (const Piece &p : pieces)
        {
            if (side.u == 90 && side.uEnd == 104 && side.right - side.left == 14 && p.u == 128 && p.uEnd == 142 &&
                p.right - p.left == 14 && p.left == side.left - 6 && below(side, p))
            {
                g_panelSides.push_back({side.at, p.at, -6, 14, 14, false});
            }
        }
    }
    // The tail of the frog's speech, over its box's right side: two columns on
    // it, where Frog Log's box has four.
    for (const Piece &tail : pieces)
    {
        const auto box = std::find_if(pieces.begin(), pieces.end(), [&](const Piece &p) {
            return p.u == 112 && p.uEnd == 128 && p.right - p.left == 16 && p.at < tail.at && tail.left > p.left + 8 &&
                   tail.left < p.right;
        });
        if (tail.u == 110 && tail.uEnd == 128 && box != pieces.end())
        {
            constexpr int32_t kOn = 12;
            place(tail, box->left + kOn, box->left + kOn + tail.right - tail.left);
            g_panelSides.push_back({box->at, tail.at, kOn, 16, tail.right - tail.left, false});
        }
    }
    // The arrow under the lines of the Factory's production plan, a pixel left
    // of the line it ends.
    for (const Piece &arrow : pieces)
    {
        const auto line = std::find_if(pieces.begin(), pieces.end(), [&](const Piece &p) {
            return p.u == 344 && p.uEnd == 352 && p.left == arrow.left + 7 && below(p, arrow);
        });
        if (arrow.u == 362 && arrow.uEnd == 382 && arrow.right - arrow.left == 20 && line != pieces.end())
        {
            place(arrow, arrow.left + 1, arrow.right + 1);
            g_panelSides.push_back({line->at, arrow.at, -6, 8, 20, false});
        }
    }
    // The light in a chosen box there, 2 pixels inside its ends.
    for (const Piece &light : pieces)
    {
        const auto end = [&](int32_t u, bool onRight) {
            const auto p = std::find_if(pieces.begin(), pieces.end(), [&](const Piece &o) {
                float ofLight = 0.0f, ofEnd = 0.0f;
                return o.u == u && o.uEnd == u + 4 && (onRight ? o.right == light.right + 2 : o.left == light.left - 2) &&
                       readY(rdram, g_vertices[light.at], ofLight) && readY(rdram, g_vertices[o.at], ofEnd) &&
                       ofLight == ofEnd;
            });
            return p != pieces.end() ? p->at : SIZE_MAX;
        };
        if (light.u == 38 && light.uEnd == 86)
        {
            if (const size_t left = end(24, false), right = end(32, true); left != SIZE_MAX && right != SIZE_MAX)
            {
                g_boxLights.push_back({left, right, light.at});
            }
        }
    }
    // The chosen row's light in Settings: past the rows' lines at both ends,
    // a rectangle beside the button, and over the dark line below it.
    if (ofMenu && id == kSettingsLight)
    {
        for (const Piece &light : pieces)
        {
            const Vertex &end = g_vertices[light.at + 1u];
            uint16_t y = 0u;
            if (light.right - light.left == 338 && load(rdram, end.address + 2u, y))
            {
                place(light, light.left + 2, light.right - 4);
                store(rdram, end.address + 2u, static_cast<uint16_t>(y - 16u));
            }
        }
    }
    // The line in System's window, drawn over the sides.
    for (const Piece &line : pieces)
    {
        const auto side = [&](int32_t u) {
            const auto p = std::find_if(pieces.begin(), pieces.end(), [&](const Piece &o) {
                float from = 0.0f, to = 0.0f, at = 0.0f;
                return o.u == u && o.uEnd == u + 8 && o.right - o.left == 8 && readY(rdram, g_vertices[o.at], from) &&
                       readY(rdram, g_vertices[o.at + 1u], to) && readY(rdram, g_vertices[line.at], at) && from < at &&
                       at < to && (u == 90 ? std::abs(o.right - line.left) : std::abs(o.left - line.right)) <= 3;
            });
            return p != pieces.end() ? p->at : SIZE_MAX;
        };
        if (line.u == 107 && line.uEnd == 113 && line.right - line.left > 14)
        {
            if (const size_t left = side(90), right = side(122); left != SIZE_MAX && right != SIZE_MAX)
            {
                g_windowLines.push_back({left, right, line.at});
            }
        }
    }
    // A panel's ground, a rectangle, showing past the round corner drawn over
    // its lower right or left: drawn back to the corner's gold, 8 pixels in.
    for (const Piece &corner : pieces)
    {
        float top = 0.0f, bottom = 0.0f;
        const bool onRight = corner.u == 112 && corner.uEnd == 126;
        if ((!onRight && (corner.u != 90 || corner.uEnd != 104)) || corner.right - corner.left != 14 ||
            !readY(rdram, g_vertices[corner.at], top) || !readY(rdram, g_vertices[corner.at + 1u], bottom) ||
            bottom - top != 14.0f)
        {
            continue;
        }
        const int32_t gold = (onRight ? corner.left + 8 : corner.right - 8) * 16;
        for (size_t i = 0; i + 1u < g_vertices.size(); i += 2u)
        {
            const Vertex &a = g_vertices[i], &b = g_vertices[i + 1u];
            int32_t left = 0, right = 0;
            float from = 0.0f, to = 0.0f;
            double u = 0.0, uEnd = 0.0;
            if (a.prim != kPrimSprite || !readX(rdram, a, left) || !readX(rdram, b, right) ||
                !readY(rdram, a, from) || !readY(rdram, b, to) || from >= top || to <= top + 5.0f ||
                to > top + 11.0f || !readU(rdram, a, u) || !readU(rdram, b, uEnd))
            {
                continue;
            }
            const bool past = onRight ? left < corner.left * 16 && right > gold && right <= gold + 3 * 16
                                      : right > corner.right * 16 && left < gold && left >= gold - 3 * 16;
            if (past)
            {
                writeX(rdram, onRight ? b : a, gold);
                writeU(rdram, onRight ? b : a, u + (uEnd - u) * (gold - left) / (right - left));
            }
        }
    }
    for (const Piece &p : pieces)
    {
        // A description's box: its ground starts right at its left side's line,
        // and narrowed the two may part.
        if (p.u == 74 && p.uEnd == 78 &&
            any([&](const Piece &o) { return o.u == 56 && o.uEnd == 72 && o.left == p.left - 6; }))
        {
            place(p, p.left - 1, p.right);
        }
        // The shadow of a panel's lower left corner, drawn over the panel's
        // ground (the Factory's materials): its first rows lie inside the
        // window, the rest under the box that stands there.
        constexpr int32_t kInWindow = 3;
        float top = 0.0f, over = 0.0f;
        if (p.u == 0 && p.uEnd == 30 && readY(rdram, g_vertices[p.at], top) &&
            any([&](const Piece &o) {
                return o.at > p.at && o.u == 0 && o.uEnd == 30 && o.left == p.left - 6 &&
                       readY(rdram, g_vertices[o.at], over) && over == top - 5.0f;
            }) &&
            any([&](const Piece &o) {
                float from = 0.0f, to = 0.0f;
                return o.at < p.at && o.u == 192 && o.uEnd == 256 && o.left <= p.left + 30 && o.right > p.left &&
                       readY(rdram, g_vertices[o.at], from) && readY(rdram, g_vertices[o.at + 1u], to) &&
                       from <= top && to > top;
            }))
        {
            const Vertex &corner = g_vertices[p.at];
            uint16_t y = 0u, v = 0u;
            if (load(rdram, corner.address + 2u, y) && load(rdram, corner.tex + 2u, v))
            {
                store(rdram, corner.address + 2u, static_cast<uint16_t>(y + kInWindow * 16));
                store(rdram, corner.tex + 2u, static_cast<uint16_t>(v + kInWindow * 16));
            }
        }
    }
    // The "Defense Status" box of Allies: its upper corners stand a pixel above
    // the line between them and one below it, which the console's pixels hid and
    // a drawn line shows as a step. The line takes their height.
    constexpr uint32_t kMemberBoxes = 0x00D8u;
    for (const Piece &line : pieces)
    {
        float top = 0.0f, bottom = 0.0f;
        if (!ofMenu || id != kMemberBoxes || line.u != 16 || line.uEnd != 32 ||
            !readY(rdram, g_vertices[line.at], top) || !readY(rdram, g_vertices[line.at + 1u], bottom))
        {
            continue;
        }
        const bool apart = any([&](const Piece &o) {
            float from = 0.0f, to = 0.0f;
            return o.u == 0 && o.uEnd == 16 && o.right == line.left && readY(rdram, g_vertices[o.at], from) &&
                   readY(rdram, g_vertices[o.at + 1u], to) && from == top - 1.0f && to == bottom + 1.0f;
        });
        uint16_t from = 0u, to = 0u;
        const uint32_t above = g_vertices[line.at].address + 2u, under = g_vertices[line.at + 1u].address + 2u;
        if (apart && load(rdram, above, from) && load(rdram, under, to))
        {
            store(rdram, above, static_cast<uint16_t>(from - 16));
            store(rdram, under, static_cast<uint16_t>(to + 16));
        }
    }
    // The gauges of a member's card: HP, AP and EXP, their frames (a cap, a
    // run, a cap) and what fills them. They end on the card's line.
    constexpr int32_t kOver = 2;
    const bool frames = ofMenu && id >= 0x00E9u && id <= 0x00EBu, fills = ofMenu && id >= 0x00EFu && id <= 0x00F1u;
    for (const Piece &p : pieces)
    {
        const int32_t width = p.right - p.left;
        if (frames && p.u == 144 && p.uEnd == 152)
        {
            place(p, p.left, p.right - kOver);
        }
        else if (frames && p.u == 152 && p.uEnd == 160)
        {
            place(p, p.left - kOver, p.right - kOver);
        }
        else if (fills && p.u == 162 && p.uEnd == 172)
        {
            // Where a full one ends; the cards are 131 apart.
            const int32_t full = 213 + 131 * int32_t(id - 0x00EFu) + kFrameLeft / 16;
            if (full - p.left > kOver)
            {
                writeX(rdram, g_vertices[p.at + 1u],
                       p.left * 16 + width * 16 * (full - p.left - kOver) / (full - p.left));
            }
        }
        // A panel's side with a rung, cut from its picture a column late.
        else if (width == 30 && any([&](const Piece &o) {
                     return o.left == p.left - 1 && o.right == p.right - 1 && o.u == p.u - 1 && o.uEnd == p.uEnd - 1;
                 }))
        {
            place(p, p.left - 1, p.right - 1);
            writeU(rdram, g_vertices[p.at], (p.u - 1) * 16.0);
            writeU(rdram, g_vertices[p.at + 1u], (p.uEnd - 1) * 16.0);
        }
        // A small box's sides, a pixel right of its corners.
        else if (width == 8 && ((p.u == 90 && p.uEnd == 98 && any([&](const Piece &o) {
                                     return o.u == 90 && o.uEnd == 102 && o.left == p.left - 1;
                                 })) ||
                                (p.u == 122 && p.uEnd == 130 && any([&](const Piece &o) {
                                     return o.u == 118 && o.uEnd == 130 && o.right == p.right - 1;
                                 }))))
        {
            place(p, p.left - 1, p.right - 1);
        }
    }
}

// A word in the menus' own letters (Str in Allies), each a sprite cut from its
// 14x22 cell a column or two past its ink: the r, and as narrow a cut of the l,
// a, d and y, lost its dark edge on the right, which the next letter's covers
// and nothing did at the word's end. The last letter takes one column more. (The
// letters before it may have theirs already, text_language.cpp's closeMenuLetters:
// the M and as wide ones are a column past the cell then.)
void wholeLastLetter(uint8_t *rdram)
{
    constexpr int32_t kCell = 14, kRows = 22, kOverlap = 3;
    struct Letter
    {
        size_t at;
        int32_t left, right;
        float top;
        double uEnd;
    };
    static std::vector<Letter> letters;
    letters.clear();
    for (size_t i = 0; i < g_vertices.size(); i += 2u)
    {
        if (i + 1u >= g_vertices.size() || g_vertices[i].prim != kPrimSprite || g_vertices[i].texKind != Tex::UV)
        {
            return;
        }
        const Vertex &a = g_vertices[i], &b = g_vertices[i + 1u];
        int32_t left = 0, right = 0;
        double u = 0.0, uEnd = 0.0;
        float top = 0.0f, bottom = 0.0f;
        uint16_t v = 0u;
        if (!readX(rdram, a, left) || !readX(rdram, b, right) || !readU(rdram, a, u) || !readU(rdram, b, uEnd) ||
            !readY(rdram, a, top) || !readY(rdram, b, bottom) || !load(rdram, a.tex + 2u, v) ||
            bottom - top != float(kRows) || v % (kRows * 16) != 0 || int32_t(u) % (kCell * 16) != 0 ||
            right - left != int32_t(uEnd - u) || right - left < 4 * 16 || right - left > (kCell + 1) * 16)
        {
            return;
        }
        letters.push_back({i, left, right, top, uEnd});
    }
    for (const Letter &last : letters)
    {
        if (last.right - last.left < kCell * 16 &&
            std::none_of(letters.begin(), letters.end(), [&](const Letter &o) {
                return o.top == last.top && o.left > last.left && o.left <= last.right + kOverlap * 16;
            }))
        {
            writeX(rdram, g_vertices[last.at + 1u], last.right + 16);
            writeU(rdram, g_vertices[last.at + 1u], last.uEnd + 16.0);
        }
    }
}

// The shadow of FontDrawGlyphOutline's mode 2, noted as the game draws it
// (glyphOutline): a grey copy of the glyph a pixel right and down, a black one
// two, then the glyph. Narrowed, each went to a whole pixel by itself, on some
// letters a copy to the glyph's own: the shadow of the Typeface letters, which
// reaches back to the glyph, then showed left of it. The copies go as far from
// the narrowed glyph as the text is narrower. Only the Typeface letters', which
// 1x does not show: the console's texels, read once a game pixel, need whole
// pixels.
constexpr size_t kShadowVertices = 4u; // the two copies', then the glyph's

// The sides of the glyph at vertex `at`: a sprite, or a gradient text's strip.
bool glyphSides(uint8_t *rdram, size_t at, int32_t &left, int32_t &right)
{
    const size_t count = at < g_vertices.size() && g_vertices[at].prim == kPrimSprite ? 2u : 4u;
    if (at + count > g_vertices.size())
    {
        return false;
    }
    left = INT32_MAX;
    right = INT32_MIN;
    for (size_t i = at; i < at + count; ++i)
    {
        int32_t x = 0;
        if (g_vertices[i].prim != g_vertices[at].prim || !readX(rdram, g_vertices[i], x))
        {
            return false;
        }
        left = std::min(left, x);
        right = std::max(right, x);
    }
    return left < right;
}

// Before the narrowing: drops the shadows it cuts at the frame's sides, and
// any not drawn as expected.
void checkShadows(uint8_t *rdram)
{
    std::erase_if(g_shadows, [rdram](size_t at) {
        int32_t left = 0, right = 0, grey = 0, greyEnd = 0, black = 0, blackEnd = 0;
        return !glyphSides(rdram, at + kShadowVertices, left, right) || !glyphSides(rdram, at, grey, greyEnd) ||
               !glyphSides(rdram, at + 2u, black, blackEnd) || g_vertices[at].prim != kPrimSprite ||
               g_vertices[at + 2u].prim != kPrimSprite || grey != left + 16 || black != left + 32 ||
               greyEnd != right + 16 || blackEnd != right + 32 || left < kFrameLeft || blackEnd > kFrameRight;
    });
}

void placeShadows(uint8_t *rdram, float scale)
{
    for (const size_t at : g_shadows)
    {
        int32_t left = 0, right = 0;
        if (!glyphSides(rdram, at + kShadowVertices, left, right))
        {
            continue;
        }
        for (size_t copy = 0; copy < 2u; ++copy)
        {
            const int32_t away = static_cast<int32_t>(std::lround(16.0f * static_cast<float>(copy + 1u) * scale));
            writeX(rdram, g_vertices[at + copy * 2u], left + away);
            writeX(rdram, g_vertices[at + copy * 2u + 1u], right + away);
        }
    }
}

// The Acquired Items frame at the battle's end: its left side, 10 pixels cut from
// the corner's 12 columns, was put on whole pixels apart from it on a wide
// screen, and came out wider than the corner's foot. It takes the corner's own
// scale, with the texels it has, for a texture pack's picture of it. The corner
// below is the same piece upside down, which the renderer draws a pixel of the
// internal scale low. Only while the corners are drawn sharp, which shows both
// steps.
void joinItemsFrame(uint8_t *rdram)
{
    constexpr double kFrom = 26.0 * 16.0, kCornerEnd = 38.0 * 16.0, kSideEnd = 36.0 * 16.0;
    constexpr int32_t kCornerColumns = 12, kSideColumns = 10;
    if (g_list != kBattleEndList || g_widget == 0u || half(rdram, g_widget + kWidgetId) != 0x0002u ||
        g_textGroup || !rg::menuframes::showing())
    {
        return;
    }
    int32_t from = 0, wide = 0; // the corner above, already in place
    bool below = false;
    // In sixteenths; never 2, which the renderer takes for a letter's shadow.
    const long up = std::max(std::lround(16.0 / rg::menuframes::scale()), 3l);
    for (size_t i = 0; i + 1u < g_vertices.size(); i += 2u)
    {
        const Vertex &a = g_vertices[i], &b = g_vertices[i + 1u];
        int32_t left = 0, right = 0;
        double u = 0.0, uEnd = 0.0;
        if (a.prim != kPrimSprite || a.texKind != Tex::UV || !readX(rdram, a, left) || !readX(rdram, b, right) ||
            !readU(rdram, a, u) || !readU(rdram, b, uEnd) || u != kFrom)
        {
            continue;
        }
        if (uEnd == kSideEnd && wide > 0 && left == from)
        {
            writeX(rdram, b, from + wide * kSideColumns / kCornerColumns);
            below = true;
        }
        else if (uEnd == kCornerEnd && !below)
        {
            from = left;
            wide = right - left;
        }
        else if (uEnd == kCornerEnd)
        {
            for (const Vertex *v : {&a, &b})
            {
                uint16_t y = 0u;
                if (load(rdram, v->address + 2u, y))
                {
                    store(rdram, v->address + 2u, static_cast<uint16_t>(y - up));
                }
            }
        }
    }
}

// The widget `id` of a list, or 0.
uint32_t widgetOf(uint8_t *rdram, uint32_t list, uint16_t id)
{
    uint32_t node = word(rdram, list);
    for (int guard = 0; node != 0u && guard < 4096; ++guard)
    {
        const uint32_t widget = word(rdram, node);
        if (widget == 0u || half(rdram, widget + kWidgetId) == id)
        {
            return widget;
        }
        node = word(rdram, node + 8u);
    }
    return 0u;
}

// Whether the missing item's ring is off its cell: RevelationBoardCursorUpdate
// (0x34D080) puts it there, which the game skips from Cross until the board stops.
bool ringLeftBehind(uint8_t *rdram)
{
    constexpr uint32_t kGrid = 0x0048238Cu, kCell = 0x10u, kPlace = 0x14u;
    constexpr int32_t kCellSize[] = {42, 46}, kFromCell[] = {-60, -5};
    const uint32_t grid = word(rdram, kGrid);
    const uint32_t ground = widgetOf(rdram, kMainMenuList, kBoardGround);
    const uint32_t ring = widgetOf(rdram, kMainMenuList, kBoardItemRing);
    if (grid == 0u || ground == 0u || ring == 0u)
    {
        return false;
    }
    for (uint32_t axis = 0; axis < 2u; ++axis)
    {
        float board = 0.0f, place = 0.0f;
        load(rdram, ground + kPlace + axis * 4u, board);
        load(rdram, ring + kPlace + axis * 4u, place);
        const int32_t cell = static_cast<int16_t>(half(rdram, grid + kCell + axis * 2u));
        if (static_cast<int32_t>(place) != static_cast<int32_t>(board) + cell * kCellSize[axis] + kFromCell[axis])
        {
            return true;
        }
    }
    return false;
}

// Whether the group draws a widget that stays on a cell of the board.
bool onCell(uint8_t *rdram)
{
    if (g_widget == 0u || g_list != kMainMenuList)
    {
        return false;
    }
    const uint32_t id = half(rdram, g_widget + kWidgetId);
    const bool ofRing = id == kBoardItemRing || id == kBoardItemPicture || id == kBoardItemArrow;
    return std::find(std::begin(kOnCell), std::end(kOnCell), id) != std::end(kOnCell) && !(ofRing && ringLeftBehind(rdram));
}

// The name's label as RevelationBoardDrawItemBalloonMaybe (0x349920) puts it:
// at `place` on the board, never left of 42 on the screen, past 518 on the right
// or above 30.
Label labelOf(uint8_t *rdram, uint32_t widget)
{
    constexpr uint32_t kPlace = 0x14u, kPieces = 0x20u, kPieceWidth = 0x04u, kPieceSize = 0x20u;
    Label label = {};
    const uint32_t ground = widgetOf(rdram, kMainMenuList, kBoardGround);
    if (ground == 0u)
    {
        return label;
    }
    int32_t wide = 0;
    for (uint32_t i = 0; i < 5u; ++i)
    {
        wide += static_cast<int16_t>(half(rdram, word(rdram, widget + kPieces) + i * kPieceSize + kPieceWidth));
    }
    label.open = true;
    for (uint32_t axis = 0; axis < 2u; ++axis)
    {
        float board = 0.0f, place = 0.0f;
        load(rdram, ground + kPlace + axis * 4u, board);
        load(rdram, widget + kPlace + axis * 4u, place);
        const int32_t shown = static_cast<int32_t>(place) + static_cast<int32_t>(board);
        label.held[axis] = axis == 0u ? shown == 42 || shown == 518 - wide : shown == 30;
        // The ground's child: drawn from the whole pixel before, not the one nearer 0.
        label.under[axis] = static_cast<int32_t>(std::trunc(board) - std::floor(board)) * 16;
        if (axis == 0u)
        {
            label.from = g_boardLeft + static_cast<int32_t>(place) * 16 - label.under[0];
        }
    }
    return label;
}

// g_piecesUnder, from the widget the group draws or, for the board's own
// drawing, the one it belongs to (RevelationBoardDrawCb).
void findPieces(uint8_t *rdram)
{
    constexpr uint32_t kPlace = 0x14u, kDraw = 0x2Cu, kBoardDrawCb = 0x00349830u;
    const uint32_t ground = widgetOf(rdram, kMainMenuList, kBoardGround);
    uint32_t pieces = g_widget, node = word(rdram, kMainMenuList);
    for (int guard = 0; node != 0u && pieces == 0u && guard < 4096; ++guard)
    {
        const uint32_t widget = word(rdram, node);
        pieces = widget != 0u && word(rdram, widget + kDraw) == kBoardDrawCb ? widget : 0u;
        node = word(rdram, node + 8u);
    }
    if (ground == 0u || pieces == 0u || half(rdram, pieces + kWidgetParent) != kBoardGround)
    {
        return;
    }
    for (uint32_t axis = 0; axis < 2u; ++axis)
    {
        float board = 0.0f, place = 0.0f;
        load(rdram, ground + kPlace + axis * 4u, board);
        load(rdram, pieces + kPlace + axis * 4u, place);
        g_piecesUnder[axis] =
            static_cast<int32_t>(std::trunc(place) + std::trunc(board) - std::trunc(std::trunc(place) + board)) * 16;
    }
}

// The glide of the widget the group draws, or none.
Glide *glideOf(uint8_t *rdram)
{
    if (g_widget == 0u || g_list != kMainMenuList || rg::menuframes::scale() < 2u)
    {
        return nullptr;
    }
    constexpr uint32_t kPlace = 0x14u, kTarget = 0x60u;
    constexpr float kJump = 4.0f, kThere = 0.06f;
    const uint32_t id = half(rdram, g_widget + kWidgetId);
    for (Glide &g : g_glides)
    {
        if (g.id != id)
        {
            continue;
        }
        const Label label = id == kBoardName && !g.done ? labelOf(rdram, g_widget) : Label{};
        const bool behindBoard = id == kBoardItemArrow && !g.done && ringLeftBehind(rdram);
        for (uint32_t axis = 0; !g.done && axis < 2u; ++axis)
        {
            float place = 0.0f, target = 0.0f;
            load(rdram, g_widget + kPlace + axis * 4u, place);
            load(rdram, g_widget + kTarget + axis * 4u, target);
            // The arrow is put where the board is, and the cursor moves with it
            // (moveBoard): what they do on the board alone is eased.
            const Glide &ground = g_glides[0];
            const float board = ground.place[axis];
            const float drawn = place;
            if (id == kBoardItemArrow)
            {
                place -= std::trunc(board);
                target -= std::trunc(board);
            }
            else if (id == kBoardCursor)
            {
                place -= board;
                target -= std::trunc(board);
            }
            // How far the drawn place is behind the game's: less each frame, and
            // more by what the game skipped to get there.
            // The target can be a new one by now: the last one tells it too.
            const bool skipped = std::fabs(place - target) < 0.01f || std::fabs(place - g.target[axis]) < 0.01f;
            const float before = g.at[axis] - (skipped ? place : g.place[axis]);
            // The name bobs up and down only.
            const bool still = (id == kBoardName && (axis == 0u || label.held[axis])) || (id == kBoardItemArrow && behindBoard);
            const float behind = g.live && !still && std::fabs(before) < kJump ? before * (1.0f - g.ease) : 0.0f;
            const float at = place + (std::fabs(behind) < kThere ? 0.0f : behind);
            g.at[axis] = at;
            g.place[axis] = place;
            g.target[axis] = target;
            g.past[axis] = at - std::trunc(place);
            if (id == kBoardCursor)
            {
                g.past[axis] = at + ground.at[axis] - std::trunc(drawn);
            }
        }
        g.done = true;
        return &g;
    }
    return nullptr;
}

void moveBy(uint8_t *rdram, const Vertex &v, const int32_t (&shift)[2])
{
    for (uint32_t axis = 0; axis < 2u; ++axis)
    {
        uint16_t field = 0u;
        if (load(rdram, v.address + axis * 2u, field))
        {
            store(rdram, v.address + axis * 2u, static_cast<uint16_t>(std::clamp(field + shift[axis], 0, 0xFFFF)));
        }
    }
}

// A move down that leaves no piece 1 to 3 sixteenths above a pixel: there the
// renderer takes it for a copy of a letter (typeface_letters.cpp).
int32_t unmarked(int32_t down)
{
    const int32_t part = down & 15;
    return part == 13 ? down - 1 : part > 13 ? down + 16 - part : down;
}

// The group moved by what its glide has past the whole pixel, on a pixel of the
// internal scale. `from` is its first vertex's x before it was narrowed by
// `scale`.
void glide(uint8_t *rdram, const Glide &g, int32_t from, float scale)
{
    int32_t x = 0;
    if (g_vertices.empty() || !readX(rdram, g_vertices[0], x))
    {
        return;
    }
    const float exact = static_cast<float>(g_centre) + (from - g_centre + g.past[0] * 16.0f) * scale;
    const int32_t shift[2] = {onInternalPixel(exact - static_cast<float>(x)),
                              unmarked(onInternalPixel(g.past[1] * 16.0f))};
    for (const Vertex &v : g_vertices)
    {
        moveBy(rdram, v, shift);
    }
    if (g.id == kBoardGround)
    {
        std::copy_n(shift, 2u, g_boardShift);
        for (const Strip &strip : g_strips)
        {
            if (strip.sheet + 1u == g_sheets.size())
            {
                moveBy(rdram, strip.a, shift);
                moveBy(rdram, strip.b, shift);
            }
        }
    }
}

void closeGroup(uint8_t *rdram)
{
    if (!g_open)
    {
        return;
    }
    g_open = false;
    Stats *stats = nullptr;
    if (g_trace)
    {
        stats = &g_stats[g_owner];
        traceGroup(rdram, *stats);
    }
    if (g_widget != 0u && !g_textGroup && rg::menuframes::showing())
    {
        alignFrames(rdram);
    }
    const bool grounds = inside(kRevelationBoardDraw, g_owner) && rg::menuframes::drawsGrounds();
    const bool ofBoard = inside(kRevelationBoardDraw, g_owner) || onCell(rdram);
    g_label = ofBoard && g_widget != 0u && half(rdram, g_widget + kWidgetId) == kBoardName ? labelOf(rdram, g_widget) : Label{};
    if (ofBoard && !g_label.open)
    {
        findPieces(rdram);
    }
    g_onBoard = g_onBoard || (g_boardLeft != 0 && ofBoard);
    const Glide *const gliding = glideOf(rdram);
    int32_t from = 0;
    float narrowed = 1.0f;
    if (gliding && !g_vertices.empty())
    {
        readX(rdram, g_vertices[0], from);
    }
    if (grounds && g_fit == Fit::None)
    {
        markGrounds(rdram, 1.0f);
    }
    if (g_widget != 0u && rg::typeface::enabled())
    {
        wholeLastLetter(rdram);
    }
    if (g_picture)
    {
        fitPicture(rdram, g_fit != Fit::None);
    }
    else if (g_fit != Fit::None && inside(kSpaceMenuRouteDraw, g_owner))
    {
        fitRoute(rdram, (4.0f / 3.0f) / rg::widescreen::aspect());
        if (stats)
        {
            ++stats->fitted;
        }
    }
    else if (g_fit != Fit::None)
    {
        const Side side = sideOf(rdram);
        g_centre = centreOf(rdram, side);
        if (grounds)
        {
            markGrounds(rdram, side != Side::Whole ? (4.0f / 3.0f) / rg::widescreen::aspect() : 1.0f);
        }
        if (side != Side::Whole)
        {
            const float scale = (4.0f / 3.0f) / rg::widescreen::aspect();
            checkShadows(rdram);
            fitGroup(rdram, g_fit, stats);
            if (grounds)
            {
                for (const GroundSide &ground : g_groundSides)
                {
                    writeX(rdram, g_vertices[ground.vertex], ground.x);
                }
            }
            narrowed = scale < 0.999f ? scale : 1.0f;
            if (scale < 0.999f)
            {
                placeShadows(rdram, scale);
            }
            if (g_fit == Fit::Screen && scale < 0.999f)
            {
                joinSides(rdram, scale);
            }
        }
    }
    joinWindowLines(rdram);
    joinCommandBox(rdram, narrowed);
    joinItemsFrame(rdram);
    if (gliding && !ofBoard)
    {
        glide(rdram, *gliding, from, narrowed);
    }
    else if (ofBoard && (gliding || g_glides[0].done))
    {
        int32_t shift[2] = {g_label.held[0] ? 0 : g_boardShift[0], g_label.held[1] ? 0 : g_boardShift[1]};
        if (gliding)
        {
            shift[0] += onInternalPixel(gliding->past[0] * 16.0f * narrowed);
            shift[1] += onInternalPixel(gliding->past[1] * 16.0f);
        }
        // Narrowed, both are already where they go across (squeeze).
        shift[0] += narrowed < 0.999f && g_onBoard && g_centre == kFrameCentre ? 0 : g_label.under[0] + g_piecesUnder[0];
        shift[1] += g_label.under[1] + g_piecesUnder[1];
        // The Typeface letters' border copies are known by their part of a pixel
        // (typeface_letters.cpp): the label moves whole ones up and down.
        shift[1] = g_label.open && rg::typeface::enabled()
                       ? static_cast<int32_t>(std::lround(static_cast<float>(shift[1]) / 16.0f)) * 16
                       : unmarked(shift[1]);
        for (const Vertex &v : g_vertices)
        {
            moveBy(rdram, v, shift);
        }
    }
    if (g_trace)
    {
        dump();
    }
    g_vertices.clear();
    g_shadows.clear();
    g_panelSides.clear();
    g_boxLights.clear();
    g_windowLines.clear();
    g_commandPieces.clear();
    g_scissors.clear();
    g_runStart = 0u;
    g_uncut = false;
    g_sky = false;
    g_onBoard = false;
    g_label = {};
    g_piecesUnder[0] = g_piecesUnder[1] = 0;
    g_capture = false;
    g_pendingTex = 0u;
    g_pendingTexKind = Tex::None;
}

void beginPrim(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    closeGroup(rdram);
    const uint32_t ra = getRegU32(ctx, 31);
    g_open = true;
    g_packet = getRegU32(ctx, 4) + kListPacket;
    g_textGroup = inFont(ra);
    g_owner = g_textGroup ? g_fontCaller : ra;
    if (inside(kUiDrawWidgets, ra))
    {
        g_list = getRegU32(ctx, 21);
    }
    g_widget = inside(kUiDrawWidgets, ra)             ? getRegU32(ctx, 16)
               : inside(kUiDrawWidgetText, g_owner) ? g_textWidget
                                                      : 0u;
    if (g_widget != 0u && !g_menuDrawn)
    {
        const uint32_t id = half(rdram, g_widget + kWidgetId);
        const Menu menu = widgetMenu();
        g_menuDrawn = std::any_of(std::begin(kCovers), std::end(kCovers), [id, menu](const Cover &c) {
            return c.id == id && c.menu == menu && (c.list == 0u || c.list == g_list);
        });
    }
    g_fit = fitting() ? fitOf(g_owner) : Fit::None;
    g_capture = inside(kMenuWinDraw, ra) && word(rdram, getRegU32(ctx, 19) + kMenuWinCapture) != 0u;
    g_picture = inside(kUiDrawWidgets, ra) && (g_list == kMainMenuList || g_list == kMenuOpeningList) &&
                rg::widescreen::enabled() && rg::widescreen::shownWide() && half(rdram, g_widget + kWidgetId) == kFieldPicture;
    // Only the groups to fit or to align keep their vertices, unless traced.
    g_record = g_trace || g_picture || g_fit != Fit::None ||
               (inside(kRevelationBoardDraw, g_owner) && rg::menuframes::showing()) ||
               (g_glides[0].done && (inside(kRevelationBoardDraw, g_owner) || onCell(rdram))) ||
               glideOf(rdram) || (g_widget != 0u && ((!g_textGroup && rg::menuframes::showing()) || rg::typeface::enabled()));
    g_beginOriginal(rdram, ctx, runtime);
}

void endPrim(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_open && getRegU32(ctx, 4) + kListPacket == g_packet)
    {
        closeGroup(rdram);
    }
    g_endOriginal(rdram, ctx, runtime);
}

// Whoever asked for the text, not the font's own second pass (its shadow).
void noteFontCaller(R5900Context *ctx)
{
    if (const uint32_t ra = getRegU32(ctx, 31); !inFont(ra))
    {
        g_fontCaller = ra;
    }
}

void fontDrawText(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    noteFontCaller(ctx);
    g_fontOriginal(rdram, ctx, runtime);
}

void fontDrawTextGradient(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    noteFontCaller(ctx);
    g_fontGradientOriginal(rdram, ctx, runtime);
}

// NameTableFindByName(0x159FB0) for a widget's texture, any of that name.
// While it is not there, UiDrawWidgets draws the widget from the texture of
// the one before it.
bool textureLoaded(uint8_t *rdram, uint32_t widget)
{
    const uint32_t context = word(rdram, kDrawContext);
    const uint32_t table = context != 0u ? word(rdram, context + kNameTable) : 0u;
    std::string name;
    const auto append = [&](uint32_t at) {
        uint8_t c = 0u;
        for (; name.size() < 64u && load(rdram, at, c) && c != 0u; ++at)
        {
            name.push_back(static_cast<char>(c));
        }
    };
    append(widget + kWidgetTexture);
    if (table == 0u || name.empty())
    {
        return false;
    }
    append(table + 0x1E4u);
    int32_t hash = 0;
    for (const char c : name)
    {
        hash = (((hash << 8) + static_cast<int8_t>(c)) % 0x65) & 0xFF;
    }
    uint32_t node = word(rdram, table + 0x30u + static_cast<uint32_t>(hash) * 4u);
    for (int guard = 0; node != 0u && guard < 4096; ++guard)
    {
        const uint32_t texture = word(rdram, node);
        uint8_t c = 0u;
        size_t i = 0u;
        while (i < name.size() && load(rdram, texture + 8u + static_cast<uint32_t>(i), c) && c == static_cast<uint8_t>(name[i]))
        {
            ++i;
        }
        if (i == name.size() && load(rdram, texture + 8u + static_cast<uint32_t>(i), c) && c == 0u)
        {
            return true;
        }
        node = word(rdram, node + 4u);
    }
    return false;
}

struct Alpha
{
    uint32_t address;
    uint32_t value;
};
std::array<Alpha, std::size(kOpeningFaded) + 1u> g_ownAlphas{}; // and the right sheet's

void restoreAlphas(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t)
{
    for (const Alpha &alpha : g_ownAlphas)
    {
        store(rdram, alpha.address, alpha.value);
    }
}

// The main menu fades in as its opening panel, and takes over once the fade is
// done, though its own list is ready halfway. The panel has the middle sheet
// alone, so a wide screen showed the neighbour's drawing at the right all at
// once. The menu's own list is drawn in the panel's place as soon as its
// sheets' textures are there, as faded as the panel; its alphas are put back,
// since the game takes them as they are after. The right sheet fades in from
// there on, but where a pack's chart was already in its place.
void drawOpening(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    static float before = 0.0f, bare = 0.0f; // the panel's alpha, and the last one with nothing at the right
    float alpha = 0.0f;
    load(rdram, widgetOf(rdram, kMenuOpeningList, kOpeningFaded[0]) + kWidgetAlpha, alpha);
    if (alpha < before)
    {
        bare = 0.0f; // another opening
    }
    before = alpha;
    uint8_t loaded = 0u;
    bool ready = fitting() && g_backgrounds && load(rdram, kMenuListReady, loaded) && loaded != 0u;
    std::array<uint32_t, std::size(kOpeningFaded)> faded{};
    for (size_t i = 0; ready && i < faded.size(); ++i)
    {
        const uint32_t panel = widgetOf(rdram, kMenuOpeningList, kOpeningFaded[i]);
        const uint32_t widget = widgetOf(rdram, kMainMenuList, kOpeningFaded[i]);
        ready = panel != 0u && widget != 0u;
        if (ready)
        {
            faded[i] = word(rdram, panel + kWidgetAlpha);
            g_ownAlphas[i] = {widget + kWidgetAlpha, word(rdram, widget + kWidgetAlpha)};
        }
    }
    for (const Chart &chart : kChart)
    {
        const uint32_t widget = ready ? widgetOf(rdram, kMainMenuList, chart.widget) : 0u;
        ready = widget != 0u && textureLoaded(rdram, widget);
        if (ready && chart.widget == kRightSheet)
        {
            g_ownAlphas.back() = {widget + kWidgetAlpha, word(rdram, widget + kWidgetAlpha)};
        }
    }
    if (g_trace)
    {
        std::fprintf(stderr, "[uifit] opening panel, alpha %.3f, the menu's list %s\n", alpha, ready ? "ready" : "not yet");
    }
    if (!ready)
    {
        g_widgetsOriginal(rdram, ctx, runtime);
        bare = g_panelChart ? 0.0f : alpha;
        return;
    }
    for (size_t i = 0; i < faded.size(); ++i)
    {
        store(rdram, g_ownAlphas[i].address, faded[i]);
    }
    if (bare > 0.0f && bare < 1.0f && alpha > 0.0f)
    {
        float own = 0.0f;
        load(rdram, g_ownAlphas.back().address, own);
        store(rdram, g_ownAlphas.back().address, own * std::clamp((alpha - bare) / (1.0f - bare) / alpha, 0.0f, 1.0f));
    }
    ctx->r[4] = _mm_set_epi64x(0, static_cast<int32_t>(kMainMenuList));
    rg::hooks::callThen(g_widgetsOriginal, rdram, ctx, runtime, &restoreAlphas, 0u);
}

// The Revelation Flow's scroll. Each frame the game takes the board a fifth of
// the way to its target and the cursor a quarter, on the screen: the board
// jolted at each cell, and near a side the cursor ran ahead and was taken back
// by the board when the key was let go. With the keys, here both follow their targets like
// one critically damped spring, the cursor from cell to cell on the board, so
// they speed up, slow down and stop together, where the game stops them.
struct Follower
{
    float speed; // on the screen, a frame
    float last;  // the place written, to tell one the game sets
    float target;
};
Follower g_followers[2][2] = {}; // the ground's and the cursor's, by axis
uint32_t g_followed[2] = {};     // their widgets
constexpr uint32_t kWidgetPlace = 0x14u, kWidgetTarget = 0x60u, kWidgetMotion = 0x80u;

float follow(float at, float target, float &speed)
{
    constexpr float kPace = 0.7f, kThere = 0.06f;
    const float left = at - target, pull = speed + kPace * left, fall = std::exp(-kPace);
    speed = (speed - kPace * pull) * fall;
    const float next = (left + pull) * fall;
    if (std::fabs(next) < kThere && std::fabs(speed) < kThere)
    {
        speed = 0.0f;
        return target;
    }
    return target + next;
}

// Whether the cursor is on a cell (RevelationBoardCellToPixel): with the stick
// the game moves it over the screen, and the board does not carry it.
bool cursorOnCell(uint8_t *rdram, const float (&board)[2])
{
    constexpr uint32_t kGrid = 0x0048238Cu, kCell = 0x10u, kPixel = 0x14u;
    constexpr int32_t kCellSize[] = {42, 46}, kCellCentre = 38;
    const uint32_t grid = word(rdram, kGrid);
    for (uint32_t axis = 0; grid != 0u && axis < 2u; ++axis)
    {
        const int32_t cell = static_cast<int16_t>(half(rdram, grid + kCell + axis * 2u));
        const int32_t pixel = static_cast<int16_t>(half(rdram, grid + kPixel + axis * 2u));
        if (pixel != static_cast<int32_t>(board[axis]) + cell * kCellSize[axis] + kCellCentre)
        {
            return false;
        }
    }
    return grid != 0u;
}

// With the keys, both widgets put where they go this frame, and their targets there too, so
// that the game's own update leaves them (restoreTargets after it).
bool moveBoard(uint8_t *rdram)
{
    g_followed[0] = widgetOf(rdram, kMainMenuList, kBoardGround);
    g_followed[1] = widgetOf(rdram, kMainMenuList, kBoardCursor);
    float place[2][2] = {};
    for (uint32_t i = 0; i < 2u; ++i)
    {
        if (g_followed[i] == 0u || half(rdram, g_followed[i] + kWidgetMotion) != 0u)
        {
            return false;
        }
        for (uint32_t axis = 0; axis < 2u; ++axis)
        {
            Follower &f = g_followers[i][axis];
            load(rdram, g_followed[i] + kWidgetPlace + axis * 4u, place[i][axis]);
            load(rdram, g_followed[i] + kWidgetTarget + axis * 4u, f.target);
            if (place[i][axis] != f.last)
            {
                f.speed = 0.0f;
            }
        }
    }
    // With the stick or the mouse the target runs ahead of the board, as far as
    // the board is to go fast: the game's own step.
    if (!cursorOnCell(rdram, place[0]))
    {
        for (Follower(&axes)[2] : g_followers)
        {
            axes[0].speed = axes[1].speed = 0.0f;
        }
        return false;
    }
    for (uint32_t axis = 0; axis < 2u; ++axis)
    {
        Follower &board = g_followers[0][axis];
        Follower &cursor = g_followers[1][axis];
        const float from = place[0][axis];
        float speed = cursor.speed - board.speed;
        board.last = follow(from, board.target, board.speed);
        // The game has the cursor's target from the board's whole pixel.
        cursor.last = board.last + follow(place[1][axis] - from, cursor.target - std::trunc(from), speed);
        cursor.speed = speed + board.speed;
        for (uint32_t i = 0; i < 2u; ++i)
        {
            store(rdram, g_followed[i] + kWidgetPlace + axis * 4u, g_followers[i][axis].last);
            store(rdram, g_followed[i] + kWidgetTarget + axis * 4u, g_followers[i][axis].last);
        }
    }
    return true;
}

void restoreTargets(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t)
{
    for (uint32_t i = 0; i < 2u; ++i)
    {
        for (uint32_t axis = 0; axis < 2u; ++axis)
        {
            store(rdram, g_followed[i] + kWidgetTarget + axis * 4u, g_followers[i][axis].target);
        }
    }
}

void updateWidgets(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (getRegU32(ctx, 4) == kMainMenuList && normalResident() && moveBoard(rdram))
    {
        rg::hooks::callThen(g_widgetsUpdateOriginal, rdram, ctx, runtime, &restoreTargets, 0u);
        return;
    }
    g_widgetsUpdateOriginal(rdram, ctx, runtime);
}

void drawWidgets(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    g_listMenu = !normalResident()                    ? Menu::Listed
                 : inside(kTransMenuDraw, ra)        ? Menu::Transporter
                 : inside(kSpaceMenuWidgetsDraw, ra) ? Menu::GalaxyMap
                                                     : Menu::Listed;
    if (g_listMenu == Menu::Transporter)
    {
        const uint32_t list = getRegU32(ctx, 4);
        auto drawn = std::find_if(g_transporterLists.begin(), g_transporterLists.end(),
                                  [&](const DrawnList &d) { return d.list == list; });
        if (drawn == g_transporterLists.end())
        {
            std::rotate(g_transporterLists.begin(), g_transporterLists.end() - 1, g_transporterLists.end());
            drawn = g_transporterLists.begin();
        }
        *drawn = {list, ps2PadCurrentGuestFrame()};
    }
    if (fitting() && g_backgrounds)
    {
        askForChart();
    }
    if (getRegU32(ctx, 4) == kMenuOpeningList)
    {
        drawOpening(rdram, ctx, runtime);
        return;
    }
    g_widgetsOriginal(rdram, ctx, runtime);
}

void widgetText(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_textWidget = getRegU32(ctx, getRegU32(ctx, 31) < kUiDrawWidgetsTexts ? 16 : 17);
    g_widgetTextOriginal(rdram, ctx, runtime);
}

bool inGroup(R5900Context *ctx)
{
    return g_record && g_open && getRegU32(ctx, 4) == g_packet;
}

// FontDrawGlyphOutline(style, packet, rect, uv, alpha): the copies come next,
// then the glyph. The style's first byte is the border mode.
void glyphOutline(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    int8_t mode = 0;
    if (g_record && g_open && getRegU32(ctx, 5) == g_packet && rg::typeface::enabled() &&
        rg::menuframes::scale() > 1u && load(rdram, getRegU32(ctx, 4), mode) && mode == 2)
    {
        g_shadows.push_back(g_vertices.size());
    }
    g_outlineOriginal(rdram, ctx, runtime);
}

void recordVertex(uint8_t *rdram, R5900Context *ctx)
{
    if (!inGroup(ctx))
    {
        if (g_trace && (!g_open || getRegU32(ctx, 4) != g_packet))
        {
            ++g_loose[getRegU32(ctx, 31)];
        }
        return;
    }
    const uint32_t packet = g_packet;
    uint8_t prim = 0u;
    load(rdram, packet + kPacketPrim, prim);
    g_vertices.push_back({word(rdram, packet + kPacketWrite), static_cast<int32_t>(word(rdram, packet + kPacketOffsetX)),
                          static_cast<int32_t>(word(rdram, packet + kPacketOffsetY)), g_pendingTex, g_pendingTexKind,
                          static_cast<uint8_t>(prim & 7u)});
    g_pendingTex = 0u;
    g_pendingTexKind = Tex::None;
}

template <size_t Index>
void setter(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    recordVertex(rdram, ctx);
    g_setterOriginals[Index](rdram, ctx, runtime);
}

template <size_t Index>
void texSetter(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (inGroup(ctx))
    {
        g_pendingTex = word(rdram, g_packet + kPacketWrite);
        g_pendingTexKind = kTexSetters[Index].kind;
    }
    g_texSetterOriginals[Index](rdram, ctx, runtime);
}

void writeAd(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (inGroup(ctx) && getRegU32(ctx, 5) == kRegScissor1)
    {
        g_scissors.push_back(word(rdram, g_packet + kPacketWrite));
    }
    g_writeAdOriginal(rdram, ctx, runtime);
}

void gsPktClose(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (inGroup(ctx))
    {
        if (g_fit == Fit::Screen && g_backgrounds)
        {
            const float scale = (4.0f / 3.0f) / rg::widescreen::aspect();
            extendSheets(rdram, scale);
            extendStrip(rdram, scale);
        }
        else if (g_fit == Fit::Movie)
        {
            titleSides(rdram);
        }
        g_runStart = g_vertices.size();
    }
    g_closeOriginal(rdram, ctx, runtime);
}

void setRgbaq(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (inside(kDrawListClearScreen, getRegU32(ctx, 31)))
    {
        g_clears.push_back(word(rdram, getRegU32(ctx, 4) + kPacketWrite));
    }
    g_rgbaqOriginal(rdram, ctx, runtime);
}

void mapDrawPre(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_mapDrawn = true;
    g_mapDrawPreOriginal(rdram, ctx, runtime);
}

void gfxEndFrame(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    // A group left open is fitted now, before the frame goes to the VIF1
    // thread, which reads it from then on.
    closeGroup(rdram);
    if (g_trace && !g_mapDrawn && !g_clears.empty())
    {
        static uint32_t last = 1u;
        static const char *in = nullptr;
        uint32_t rgba = 0u;
        if (load(rdram, g_clears.front(), rgba) && (rgba != last || rg::overlay::residentName() != in))
        {
            last = rgba;
            in = rg::overlay::residentName();
            std::fprintf(stderr, "[uifit] no map, clear %08X, overlay %s, menu %d\n", rgba,
                         rg::overlay::residentName(), g_menuDrawn);
        }
    }
    if (!g_mapDrawn && fitting())
    {
        for (const uint32_t address : g_clears)
        {
            uint32_t rgba = 0u;
            if (load(rdram, address, rgba))
            {
                store(rdram, address, rgba & 0xFF000000u);
            }
        }
    }
    g_frameShape.store(g_endedShape, std::memory_order_relaxed);
    g_endedShape = shapeNow();
    g_menuShown.store(g_menuDrawn && !g_mapDrawn, std::memory_order_relaxed);
    g_menuDrawn = false;
    g_asked = false;
    g_clears.clear();
    g_sheets.clear();
    g_strips.clear();
    g_boardLeft = 0;
    for (Glide &g : g_glides)
    {
        g.live = std::exchange(g.done, false);
    }
    g_boardShift[0] = g_boardShift[1] = 0;
    if (!menusFitted())
    {
        rg::menuframes::setCornerStretch(false, 1.0f);
        rg::menuframes::setCornerStretch(true, 1.0f);
        rg::menuframes::setMedalColumn(14.0f);
    }
    g_mapDrawn = false;
    g_transMenuShown = g_transMenuDrawn;
    g_transMenuDrawn = false;
    if (g_boardDrawn && !g_medalsFitted)
    {
        rg::menuframes::setMedalColumn(14.0f);
    }
    g_medalsFitted = false;
    g_boardDrawn = false;
    g_endFrameOriginal(rdram, ctx, runtime);
}

void titleMoviePlay(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    std::string path;
    for (uint32_t at = getRegU32(ctx, 4); path.size() < 128u; ++at)
    {
        char c = 0;
        if (!load(rdram, at, c) || c == 0)
        {
            break;
        }
        path += c;
    }
    if (g_trace)
    {
        std::fprintf(stderr, "[uifit] title movie %s\n", path.c_str());
    }
    g_titleMovieNext = path.find(kTitleMovieName) != std::string::npos;
    g_moviePlayOriginal(rdram, ctx, runtime);
}

// The picture's shape changes with the new movie's first frame, not while the
// old one's last is still up.
void titleMovieUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_titleMovie.store(g_titleMovieNext, std::memory_order_relaxed);
    g_movieUpdateOriginal(rdram, ctx, runtime);
}

void viewSetScreenMatrix(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t params = getRegU32(ctx, 5);
    float centre = 0.0f, compass = 0.0f;
    // The compass's own view, not the scene's put back after it.
    const uint32_t ra = getRegU32(ctx, 31);
    const bool own = ra == kModelScreenReturn || (g_transMenuShown && inside(kCompassHudRender, ra) &&
                                                  load(rdram, kCompassCentreX, compass));
    if (own && fitting() && load(rdram, params + kScreenParamsCentreX, centre) &&
        (ra == kModelScreenReturn || centre == compass))
    {
        const float scale = (4.0f / 3.0f) / rg::widescreen::aspect();
        store(rdram, params + kScreenParamsCentreX, 2048.0f + (centre - 2048.0f) * scale);
    }
    g_screenMatrixOriginal(rdram, ctx, runtime);
}

template <size_t... Index>
bool hookSetters(PS2Runtime &runtime, std::index_sequence<Index...>)
{
    return (rg::timing::hookFunction(runtime, kSetters[Index], &setter<Index>, g_setterOriginals[Index]) && ...);
}

template <size_t... Index>
bool hookTexSetters(PS2Runtime &runtime, std::index_sequence<Index...>)
{
    return (rg::timing::hookFunction(runtime, kTexSetters[Index].address, &texSetter<Index>,
                                     g_texSetterOriginals[Index]) &&
            ...);
}

} // namespace

float shownX(float x, float left, uint32_t list, uint32_t id)
{
    if (!fitting())
    {
        return x;
    }
    const bool transporter =
        std::any_of(g_transporterLists.begin(), g_transporterLists.end(), [&](const DrawnList &d) {
            return d.list == list && ps2PadCurrentGuestFrame() - d.at <= kListGone;
        });
    const Placed *p =
        placedAs(titleResident() ? Menu::Title : transporter ? Menu::Transporter : Menu::Listed, list, id);
    const Side side = p ? p->side : Side::Centre;
    const int32_t about = side == Side::Cursor  ? cursorCentre(left)
                          : side == Side::Left  ? kFrameLeft
                          : side == Side::Right ? kFrameRight
                                                : kFrameCentre;
    const float centre = static_cast<float>(about - kFrameLeft) / 16.0f;
    return centre + (x - centre) * (4.0f / 3.0f) / rg::widescreen::aspect();
}

float frameX(float x)
{
    constexpr float kCentre = (kFrameCentre - kFrameLeft) / 16.0f;
    return fitting() ? kCentre + (x - kCentre) * rg::widescreen::aspect() * 0.75f : x;
}

void install(PS2Runtime &runtime)
{
    const char *trace = std::getenv("RG_UI_FIT_TRACE");
    g_trace = trace && *trace && *trace != '0';
    if (const char *dump = std::getenv("RG_UI_FIT_DUMP"); dump && *dump)
    {
        g_dumpPath = dump;
        g_trace = true;
    }
    if (const char *enabled = std::getenv("RG_UI_FIT"); enabled && *enabled)
    {
        setMenus(*enabled == '2' ? Menus::FourThree : Menus::Fitted);
    }
    if (const char *backgrounds = std::getenv("RG_UI_FIT_BACKGROUNDS"); backgrounds && *backgrounds == '0')
    {
        g_backgrounds = false;
    }
    g_vertices.reserve(4096);
    const bool complete =
        rg::timing::hookFunction(runtime, kDrawListBeginPrim, &beginPrim, g_beginOriginal) &&
        rg::timing::hookFunction(runtime, kDrawListEndPrim, &endPrim, g_endOriginal) &&
        rg::timing::hookFunction(runtime, kUiUpdateWidgets, &updateWidgets, g_widgetsUpdateOriginal) &&
        rg::timing::hookFunction(runtime, kUiDrawWidgets.start, &drawWidgets, g_widgetsOriginal) &&
        rg::timing::hookFunction(runtime, kUiDrawWidgetText.start, &widgetText, g_widgetTextOriginal) &&
        rg::timing::hookFunction(runtime, kFontDrawText.start, &fontDrawText, g_fontOriginal) &&
        rg::timing::hookFunction(runtime, kFontDrawTextGradient.start, &fontDrawTextGradient, g_fontGradientOriginal) &&
        rg::timing::hookFunction(runtime, kFontDrawGlyphOutline, &glyphOutline, g_outlineOriginal) &&
        rg::timing::hookFunction(runtime, kGsPktWriteAD, &writeAd, g_writeAdOriginal) &&
        rg::timing::hookFunction(runtime, kGsPktClose, &gsPktClose, g_closeOriginal) &&
        rg::timing::hookFunction(runtime, kGsPktSetRGBAQ, &setRgbaq, g_rgbaqOriginal) &&
        rg::timing::hookFunction(runtime, kMapDrawPre, &mapDrawPre, g_mapDrawPreOriginal) &&
        rg::timing::hookFunction(runtime, kGfxEndFrame, &gfxEndFrame, g_endFrameOriginal) &&
        rg::overlay::hookFunction("title", kTitleMoviePlay, &titleMoviePlay, g_moviePlayOriginal) &&
        rg::overlay::hookFunction("title", kTitleMovieUpdate, &titleMovieUpdate, g_movieUpdateOriginal) &&
        rg::timing::hookFunction(runtime, kViewSetScreenMatrix, &viewSetScreenMatrix, g_screenMatrixOriginal) &&
        hookSetters(runtime, std::make_index_sequence<kSetterCount>{}) &&
        hookTexSetters(runtime, std::make_index_sequence<kTexSetterCount>{});
    if (!complete)
    {
        std::fprintf(stderr, "[rg] ui fit: some hooks are missing, see above\n");
    }
}

void setMenus(Menus menus)
{
    g_menus.store(static_cast<int>(menus), std::memory_order_relaxed);
}

bool menuInFourThree()
{
    return g_menuShown.load(std::memory_order_relaxed) &&
           g_menus.load(std::memory_order_relaxed) == static_cast<int>(Menus::FourThree);
}

int shapeNow()
{
    if (!rg::widescreen::enabled())
    {
        return 0;
    }
    if (rg::widescreen::shownWide() && menuInFourThree())
    {
        return 2;
    }
    if (rg::widescreen::wideOutsideMenus())
    {
        return 1;
    }
    return rg::widescreen::shownWide() && menusInFourThree() ? 2 : 0;
}

int frameShape()
{
    return g_frameShape.load(std::memory_order_relaxed);
}

bool menusInFourThree()
{
    return g_menus.load(std::memory_order_relaxed) == static_cast<int>(Menus::FourThree);
}

bool wideBeforeGame()
{
    return g_menus.load(std::memory_order_relaxed) == static_cast<int>(Menus::Fitted) && rg::widescreen::shownWide() &&
           (rg::loading::active() || g_titleMovie.load(std::memory_order_relaxed));
}

bool mapForFourThree()
{
    return g_transMenuShown && fitting();
}

bool titleMovieShown()
{
    return g_titleMovie.load(std::memory_order_relaxed);
}

} // namespace rg::uifit
