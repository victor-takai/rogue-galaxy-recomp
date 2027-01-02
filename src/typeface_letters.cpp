#include "typeface_letters.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <climits>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <initializer_list>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "gfx/backends/sdlgpu/sdlgpu_backend.h"
#include "picture_cache.h"
#include "return_hook.h"
#include "runtime/ps2_memory.h"
#include "scene_timing.h"
#include "texture_pack.h"

// imgui's copy of stb_truetype, compiled here on its own (imgui keeps its
// own static).
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "../thirdparty/imgui/imstb_truetype.h"
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

// raylib's stb_image_write, which the runtime links in (the review sheets).
extern "C" int stbi_write_png(const char *filename, int w, int h, int comp, const void *data, int stride_in_bytes);

// The typefaces, inside the executable (cmake/embed_file.cmake).
extern const unsigned char rg_typeface_rogue_letters_regular[];
extern const size_t rg_typeface_rogue_letters_regular_size;
extern const unsigned char rg_typeface_rogue_letters_menu_regular[];
extern const size_t rg_typeface_rogue_letters_menu_regular_size;
extern const unsigned char rg_typeface_rogue_letters_names_regular[];
extern const unsigned char rg_typeface_rogue_letters_party_regular[];
extern const size_t rg_typeface_rogue_letters_party_regular_size;
extern const unsigned char rg_typeface_rogue_letters_hooded_regular[];
extern const size_t rg_typeface_rogue_letters_hooded_regular_size;
extern const unsigned char rg_typeface_rogue_letters_turn_regular[];
extern const size_t rg_typeface_rogue_letters_turn_regular_size;
extern const size_t rg_typeface_rogue_letters_names_regular_size;
extern const unsigned char rg_typeface_rogue_letters_title_regular[];
extern const size_t rg_typeface_rogue_letters_title_regular_size;
extern const unsigned char rg_typeface_rogue_letters_factory_regular[];
extern const size_t rg_typeface_rogue_letters_factory_regular_size;
extern const unsigned char rg_typeface_tex_gyre_heros_bold[];
extern const size_t rg_typeface_tex_gyre_heros_bold_size;
extern const unsigned char rg_typeface_tex_gyre_heros_regular[];
extern const size_t rg_typeface_tex_gyre_heros_regular_size;
extern const unsigned char rg_typeface_rogue_letters_digits_regular[];
extern const size_t rg_typeface_rogue_letters_digits_regular_size;
extern const unsigned char rg_typeface_tex_gyre_heros_cn_bold[];
extern const size_t rg_typeface_tex_gyre_heros_cn_bold_size;
extern const unsigned char rg_typeface_rogue_letters_story_regular[];
extern const size_t rg_typeface_rogue_letters_story_regular_size;
extern const unsigned char rg_typeface_rogue_letters_press_regular[];
extern const size_t rg_typeface_rogue_letters_press_regular_size;
extern const unsigned char rg_typeface_rogue_letters_level_regular[];
extern const size_t rg_typeface_rogue_letters_level_regular_size;
extern const unsigned char rg_typeface_rogue_letters_main_menu_regular[];
extern const size_t rg_typeface_rogue_letters_main_menu_regular_size;
extern const unsigned char rg_typeface_rogue_letters_insect_regular[];
extern const size_t rg_typeface_rogue_letters_insect_regular_size;
extern const unsigned char rg_typeface_rogue_letters_warning_regular[];
extern const size_t rg_typeface_rogue_letters_warning_regular_size;
extern const unsigned char rg_typeface_rogue_letters_attack_regular[];
extern const size_t rg_typeface_rogue_letters_attack_regular_size;
extern const unsigned char rg_typeface_rogue_letters_battle_regular[];
extern const size_t rg_typeface_rogue_letters_battle_regular_size;
extern const unsigned char rg_typeface_rogue_letters_game_over_regular[];
extern const size_t rg_typeface_rogue_letters_game_over_regular_size;
extern const unsigned char rg_typeface_rogue_letters_suggestions_regular[];
extern const size_t rg_typeface_rogue_letters_suggestions_regular_size;
extern const unsigned char rg_typeface_rogue_letters_status_regular[];
extern const size_t rg_typeface_rogue_letters_status_regular_size;
extern const unsigned char rg_typeface_rogue_letters_down_regular[];
extern const size_t rg_typeface_rogue_letters_down_regular_size;
extern const unsigned char rg_typeface_rogue_letters_shop_regular[];
extern const size_t rg_typeface_rogue_letters_shop_regular_size;
extern const unsigned char rg_typeface_rogue_letters_infinity_regular[];
extern const size_t rg_typeface_rogue_letters_infinity_regular_size;
extern const unsigned char rg_typeface_rogue_letters_money_regular[];
extern const size_t rg_typeface_rogue_letters_money_regular_size;
extern const unsigned char rg_typeface_rogue_letters_labels_regular[];
extern const size_t rg_typeface_rogue_letters_labels_regular_size;
extern const unsigned char rg_typeface_rogue_letters_big_digits_regular[];
extern const size_t rg_typeface_rogue_letters_big_digits_regular_size;
extern const unsigned char rg_typeface_rogue_letters_pause_regular[];
extern const size_t rg_typeface_rogue_letters_pause_regular_size;
extern const unsigned char rg_typeface_rogue_letters_operating_regular[];
extern const size_t rg_typeface_rogue_letters_operating_regular_size;
extern const unsigned char rg_typeface_rogue_letters_weapons_regular[];
extern const size_t rg_typeface_rogue_letters_weapons_regular_size;
extern const unsigned char rg_typeface_rogue_letters_factory_title_regular[];
extern const size_t rg_typeface_rogue_letters_factory_title_regular_size;
extern const unsigned char rg_typeface_rogue_letters_weapons_of_regular[];
extern const size_t rg_typeface_rogue_letters_weapons_of_regular_size;
extern const unsigned char rg_typeface_rogue_letters_tabs_regular[];
extern const size_t rg_typeface_rogue_letters_tabs_regular_size;
extern const unsigned char rg_typeface_rogue_letters_icons_regular[];
extern const size_t rg_typeface_rogue_letters_icons_regular_size;
extern const unsigned char rg_typeface_rogue_letters_suffix_regular[];
extern const size_t rg_typeface_rogue_letters_suffix_regular_size;
extern const unsigned char rg_typeface_rogue_letters_ex_regular[];
extern const size_t rg_typeface_rogue_letters_ex_regular_size;
extern const unsigned char rg_typeface_rogue_letters_l3_regular[];
extern const size_t rg_typeface_rogue_letters_l3_regular_size;
extern const unsigned char rg_typeface_rogue_letters_question_regular[];
extern const size_t rg_typeface_rogue_letters_question_regular_size;
extern const unsigned char rg_typeface_rogue_letters_questions_regular[];
extern const size_t rg_typeface_rogue_letters_questions_regular_size;
extern const unsigned char rg_typeface_rogue_letters_bonus_regular[];
extern const size_t rg_typeface_rogue_letters_bonus_regular_size;
extern const unsigned char rg_typeface_rogue_letters_acquired_regular[];
extern const size_t rg_typeface_rogue_letters_acquired_regular_size;
extern const unsigned char rg_typeface_rogue_letters_skills_regular[];
extern const size_t rg_typeface_rogue_letters_skills_regular_size;
extern const unsigned char rg_typeface_rogue_letters_end_exp_regular[];
extern const size_t rg_typeface_rogue_letters_end_exp_regular_size;
extern const unsigned char rg_typeface_rogue_letters_abilities_regular[];
extern const size_t rg_typeface_rogue_letters_abilities_regular_size;
extern const unsigned char rg_typeface_rogue_letters_challenge_regular[];
extern const size_t rg_typeface_rogue_letters_challenge_regular_size;
extern const unsigned char rg_typeface_rogue_letters_registered_regular[];
extern const size_t rg_typeface_rogue_letters_registered_regular_size;
extern const unsigned char rg_typeface_rogue_letters_press_start_regular[];
extern const size_t rg_typeface_rogue_letters_press_start_regular_size;
extern const unsigned char rg_typeface_rogue_letters_flow_regular[];
extern const size_t rg_typeface_rogue_letters_flow_regular_size;
extern const unsigned char rg_typeface_rogue_letters_framed_regular[];
extern const size_t rg_typeface_rogue_letters_framed_regular_size;
extern const unsigned char rg_typeface_rogue_letters_sell_regular[];
extern const size_t rg_typeface_rogue_letters_sell_regular_size;
extern const unsigned char rg_typeface_rogue_letters_damage_regular[];
extern const size_t rg_typeface_rogue_letters_damage_regular_size;
extern const unsigned char rg_typeface_rogue_letters_versus_regular[];
extern const size_t rg_typeface_rogue_letters_versus_regular_size;

namespace rg::typeface
{
namespace
{

// typeface_table.inc's rows.
struct TypefaceGlyph
{
    char character;
    uint16_t glyph;
    // Cell pixels from the console glyph's ink centre to the typeface's.
    float shift;
    // Cell pixels below the baseline (a sign set where the console's is).
    float lift;
    // Cell pixels opened between a sign's two parts (the clock's colon:
    // the console's dots are farther apart than the typeface's).
    float gap = 0.0f;
    // The glyph's code where the character alone does not find it: a
    // symbol's code in the game's width table (character 0 there: the
    // plus-minus, the times sign...); every glyph's code on a European page
    // (TypefaceFont::byCode); an accent's cell in the European menu font
    // (character 0: the table's characters are ASCII). 0 otherwise.
    uint8_t code = 0u;
};

// A row's name in the traces and the sheets' file names: its character, or
// for one the table has as 0 (a symbol, an accent) its code.
std::string glyphLabel(const TypefaceGlyph &glyph, bool forFile)
{
    char text[8];
    if (glyph.character != 0)
    {
        std::snprintf(text, sizeof(text), forFile ? "%02X" : "%c", static_cast<unsigned char>(glyph.character));
    }
    else
    {
        std::snprintf(text, sizeof(text), forFile ? "c%u" : "#%u", unsigned(glyph.code));
    }
    return text;
}
struct TypefaceFont
{
    // The game font: the middle of its pages' names (FontTex_normal_EN_0.tm2),
    // with "_eur" for the European text's (FontTex_normal_EUR_0.tm2).
    const char *name;
    uint32_t cellWidth, cellHeight;
    const char *file;
    // Cell pixels per em, across and down.
    float emX, emY;
    // The baseline's row, in cell pixels from the cell's top edge.
    float baseline;
    // The stroke growth, in the fit's steps (negative: thinner), and a step
    // in eighths of a cell pixel across and down (the fit grew the evenly
    // scaled render, which the cell then narrowed).
    int grow;
    float penX, penY;
    // The lean of a slanted set (the money's digits): cell pixels across per
    // cell pixel up from the baseline.
    float slant;
    const TypefaceGlyph *glyphs;
    size_t count;
    // Its glyphs found by their code (TypefaceGlyph::code), not by the US
    // width table's characters: a European page, whose codes past 95 hold
    // other symbols and the accents (107-170).
    bool byCode = false;
    // The steps of growth a bold draw adds (kBolderSteps), where the table
    // names another: Rogue Letters' message font keeps its dialogue's weight
    // and is a step thinner in the menus' lists, which the game draws bold
    // (tools/typeface/make_table.py, BOLDER).
    int bolder = 1;
    // The steps of growth the glyph of an all-black border takes off
    // (dq8::gfx::RegionRequest::overBlack): the message fonts' +2 was picked
    // in the dialogue, whose border has grey copies beside the glyph and
    // reads fuller on the console; over a black one (the story text at a
    // new game, measured 2026-12-06: 36% more ink than the console's with
    // them, 4% without) the console's glyph has its plain weight
    // (tools/typeface/make_table.py, OVER_BLACK).
    int overBlack = 0;
    // Tenths of a console pixel its glyphs are drawn wider than the gap
    // leaves them (g_gapOpening; a typeface not drawn after the console's):
    // Rogue Letters Digits' sets, whose digits stood narrower and farther
    // apart than the console's (the user, 2026-12-22;
    // tools/typeface/make_table.py, DIGITS_WIDEN).
    int widen = 0;
};
// A digit of the menus' pictures, or a letter of the menus' own font
// (tools/typeface/pieces.py): the game draws a menu's numbers a digit at a
// time, each from its cell of a row of digits in a picture, and the menus'
// font a letter at a time, its width wide. Known by the hash of its texels
// as the renderer hands them over (hashRgba), at the size the draw samples;
// its set (kPieceFonts), its row in the set's glyphs, the console glyph's
// ink in the sprite drawn as Ink has it, and the row of the cell the sprite
// starts at (a sign drawn from a sprite inside its cell: the small slash).
struct Piece
{
    uint64_t hash;
    uint8_t set, glyph, width, height, inkLeft, inkRight, inkBottom;
    uint8_t top = 0u;
};
// A word of the menus' pictures (tools/typeface/pieces.py WORDS), drawn
// whole: known by its picture's palette and the hash of its box's texels;
// the box's place and size in the picture, the console word's ink in the
// box (as Ink has it), the shift of the drawn word's ink centre from the
// console's, its fit (a TypefaceFont whose cell is the box), and its glyphs,
// each at its pen position (cell pixels from the word's start).
struct WordGlyph
{
    uint16_t glyph;
    float pen;
};
struct PieceWord
{
    uint64_t palette, hash;
    uint16_t x, y;
    // Up to a whole picture's (the GAME OVER's, 276 texels across).
    uint16_t width, height, inkLeft, inkRight, inkBottom;
    float shift;
    const TypefaceFont *style;
    const WordGlyph *glyphs;
    size_t count;
    // A soft dark shadow under the word instead of an edge (the battle's
    // end: Exp, Skills): the core blurred (sigma, cell pixels), moved
    // (cell pixels across and down) and faded; no shadow at strength 0.
    uint8_t shadowX = 0u, shadowY = 0u;
    float shadowSigma = 0.0f, shadowStrength = 0.0f;
    // Printed on a button's fill (the framed Player, kOnButton): the box's
    // texels are the word's and the fill's; the fill is put back under the
    // new word, each row from its colour left of the box to its colour right
    // of it. Printed on a band of colour across the box (the items' MAX,
    // kOnBar): a row of the box opaque at both ends is the band's, its
    // texels but the word's core the band; the band is put back, each such
    // row from its colour at one end to its colour at the other. Printed on
    // art (the Revelation Flow's title on the frame's wood, kOnArt): the box
    // is the word's texels', told from the art's by colour; the art is put
    // back, each run of the word's texels in a row from the art left of it
    // to the art right of it.
    uint8_t backing = 0u;
    // A shadowed word's dark edge as well, under the core and over the
    // shadow (the Battle Recorder's list words: a cell pixel of edge all
    // round, the shadow down and right of it): its strength, 0 none.
    float shadowEdge = 0.0f;
    // The dark edge's width, of a cell pixel (the briefing's "Press": the
    // console's is thinner than a pixel there).
    float edgeWidth = 1.0f;
    // On a dark label the game draws apart (the Galaxy Map's planets): the
    // edge as dark as the console's darkest there (pieceColours' onLabel).
    bool onLabel = false;
    // On a name card (NameCard): drawn with its whole card, never looked for
    // in a piece (lookupWord).
    bool onCard = false;
    // Its console letters of one colour, every row in it (flatRows).
    bool flat = false;
    // The core's first row, a bevel of the console's, in the row inside's
    // colour (pieceColours' bevel).
    bool bevel = false;
    // Its dark edge's colour the darker half of the console's edge texels, as
    // on a label (pieceColours' darkRim), not their mean (its opacity every
    // edge texel's, as without a label): the Insectron's insect
    // sheet words, whose console edges hold a few of the letters' light
    // texels where the rim is missing, which lifted the mean from 9-10 to
    // 14-26 (Satiety's grey edge beside Condition:'s). On a shape (the framed
    // S) the same, where the edge texels run wide apart, as on a button.
    bool darkEdge = false;
    // Its dark edge a square a cell pixel round each letter, and that whole
    // block again a cell pixel right and down of it ("Not enough free
    // space."), not a round pen's.
    bool block = false;
    // Its console letters in relief (the Insectron's and the Factory's
    // banners): how wide their bevelled sides are, cell pixels, 0 none, and
    // how much darker than the faces the lower and right ones (Relief).
    float relief = 0.0f, reliefShade = 0.0f;
    // A rule under it inside its own shadow, in the same piece (the
    // banners'): the box ends over the rule, and the piece's rows from there
    // down stay the game's, but where a letter's tail crosses it.
    bool ruled = false;
    // On a light glow of no colour (the Factory's ERROR): the letters read
    // without the glow's texels (haloTexel), the glow drawn as the console has
    // it, in the shadow's place. Its dark edge falls a cell pixel right and
    // down of the letters, a ring of edgeWidth round both.
    bool halo = false;
    // A relief's sides toward the light, how far to white (0 as the faces).
    float reliefShine = 0.0f;
    // Its dark edge a cell pixel deeper at the letters' feet, following their
    // outline down, and nowhere else (the battle's end's "Lv UP!": two rows
    // of edge under the word, one under the P's bowl).
    bool foot = false;
    // Inside a frame of the same piece, a clear texel from it (the Factory's
    // OPERATING, drawn with its green frame, 46 rows): the frame is kept, in
    // a piece taller than kWordRows and right beside the word.
    bool boxed = false;
    // Its dark edge's opacity given, 0 read from its texels, and its colour the
    // darkest of them (the place names' letters, each a word of its own: read
    // letter by letter, the s's edge came out half again as strong as the i's).
    // Its faces are of one colour too (flatRows): read row by row, the round
    // letters' extra row at the foot and the hyphen's dark side came out as
    // faces, and the relief darkened them again.
    float rim = 0.0f;
};

// A name card: the picture a scene shows whole as a boss or an area master
// comes in (EvCmdMenuWinCastImage), a name of one flat colour with a soft
// shadow, alone or under an epithet, and nothing else.
struct NameCard
{
    // Its picture's file, the folder left out, in lower case; a space, then
    // the next one, where several hold the same picture (the Mother's three).
    const char *files;
    uint64_t palette, hash; // the picture's, as a piece's
    uint16_t width, height;
    uint16_t word; // its first word in kWords, the others after it
    uint8_t words;
    uint8_t letters[3], shadow[3]; // its colours
};
// kOnPlate: on a plate of the word's own colour (the Factory's Complete, gold
// on a gold oval), its texels told by their lightness and the plate put back
// from its own shading. kOnPanel: on a flat dark panel inside a frame (the
// battle's "Suggestions" balloon, grey letters on its see-through dark grey,
// the frame's curl reaching into the box beside the S): the box's light
// texels joined to its border are the frame's and stay; the others are the
// word's, and they, its edge and its shadow take the panel's colour.
// kOnScreen: on one colour filling a whole picture (the GAME OVER's black,
// 512x448, drawn as one sprite): its texels of that colour are the fill, its
// light ones the core and the rest its edge and glow; the box is put back
// in the fill's colour. The only words looked for in a piece wider than
// kPieceColumns or taller than kPieceRows. kOnFrame: on its frame's metal (the
// shop's "Shop" title, lilac on the bluish grey metal, its p's tail on the
// frame's light rail): the word's texels its lilac core and those touching
// it darker than it (frameWord), the frame put back under the new word as
// art is. kOnBalloon: on a balloon of the word's own colour (the "SHOP"
// over the shopkeeper, gold on a gold oval, a tail under it), its texels
// told by their lightness (balloonTexel) and the balloon put back as a
// plate is, the ellipse its oval's (the rows at least half as wide as the
// widest), not the piece's. kOnTag: on a tag of one colour a row (the insect
// sheet's Larva and Adult), the box the tag inside its frame: each row is put
// back in its own colour (tagWord). kOnShape: on a flat shape it covers in
// part (the shop's "ALL" on a head's outline): each of the word's texels takes
// the colour both ends of its diagonal have ("Not enough free space." over a
// frame's slanted corner), or else the shape's colour, or none, as the nearest
// texel that is not the word's has it (shapeWord). kOnStrip: on a bar of the
// word's own colour (the Factory's Complete under a Blueprint, gold on gold),
// lit along its middle and so lighter there than a plate (stripTexel), each
// of its rows put back from its two ends.
constexpr uint8_t kOnButton = 1u, kOnBar = 2u, kOnArt = 3u, kOnPlate = 4u, kOnPanel = 5u, kOnScreen = 6u,
                  kOnFrame = 7u, kOnBalloon = 8u, kOnTag = 9u, kOnShape = 10u, kOnStrip = 11u;

// A texel of a word on a button (buttonWord): the word's grey core, its dark
// edge, or the button's blue fill. tools/typeface/pieces.py button_kind is
// the same.
enum class ButtonTexel
{
    Core,
    Edge,
    Fill
};
ButtonTexel buttonTexel(const uint8_t *t)
{
    const float light = (3.0f * t[0] + 6.0f * t[1] + float(t[2])) / 10.0f;
    if (light < 45.0f)
    {
        return ButtonTexel::Edge;
    }
    return int(t[2]) - int(t[0]) < 0x38 && light > 90.0f ? ButtonTexel::Core : ButtonTexel::Fill;
}

// A texel of a word on a band (the items' MAX): its pale blue core, its dark
// blue edge (and the band's), or the band's saturated blue.
// tools/typeface/pieces.py bar_kind is the same.
ButtonTexel barTexel(const uint8_t *t)
{
    const float light = (3.0f * t[0] + 6.0f * t[1] + float(t[2])) / 10.0f;
    if (light < 70.0f)
    {
        return ButtonTexel::Edge;
    }
    return int(t[2]) - int(t[0]) > 110 && light < 115.0f ? ButtonTexel::Fill : ButtonTexel::Core;
}

// A texel of a word printed on art (the Revelation Flow's title): the
// word's (its lavender core, grey bevel, black edge: blue as much as red or
// more), or the art's (the wood and the frame, red well above blue).
// tools/typeface/pieces.py art_kind is the same.
bool artWord(const uint8_t *t)
{
    return t[3] >= 0x40u && int(t[2]) + 4 >= int(t[0]);
}

// A texel of a word printed on a plate of its own colour (the Factory's
// Complete on its gold oval): the word's light gold core (131 and over; the
// oval inside its rim is 70 to 129), its dark edge (under 50), or the plate.
// tools/typeface/pieces.py plate_kind is the same.
ButtonTexel plateTexel(const uint8_t *t)
{
    const float light = (3.0f * t[0] + 6.0f * t[1] + float(t[2])) / 10.0f;
    return light < 50.0f ? ButtonTexel::Edge : light >= 131.0f ? ButtonTexel::Core : ButtonTexel::Fill;
}

// A texel of a word printed on a bar of its own colour (kOnStrip): as on a
// plate, the bar as light as 145 along its middle.
// tools/typeface/pieces.py strip_kind is the same.
ButtonTexel stripTexel(const uint8_t *t)
{
    const float light = (3.0f * t[0] + 6.0f * t[1] + float(t[2])) / 10.0f;
    return light < 50.0f ? ButtonTexel::Edge : light >= 150.0f ? ButtonTexel::Core : ButtonTexel::Fill;
}

// A texel of a word printed on a balloon of its own colour (the "SHOP" over
// the shopkeeper): the word's light gold core (131 and over), its dark edge
// (under 75: lighter than the Factory's plate's, 42 to 68), or the balloon
// (82 to 130 inside its rim, and the letters' shaded middles as dark).
// tools/typeface/pieces.py balloon_kind is the same.
ButtonTexel balloonTexel(const uint8_t *t)
{
    const float light = (3.0f * t[0] + 6.0f * t[1] + float(t[2])) / 10.0f;
    return light < 75.0f ? ButtonTexel::Edge : light >= 131.0f ? ButtonTexel::Core : ButtonTexel::Fill;
}

// A texel of the lilac core of a word printed on its frame's metal (the
// shop's "Shop" title): light and well bluer than red. The metal is as blue
// but darker; the frame's light rail under the word is as light but grey.
// tools/typeface/pieces.py frame_core is the same.
bool frameCore(const uint8_t *t)
{
    return t[3] >= 0x40u && (3.0f * t[0] + 6.0f * t[1] + float(t[2])) / 10.0f >= 150.0f &&
           int(t[2]) - int(t[0]) >= 30;
}

// A texel (`x`, `y`) of a word printed on its frame's metal, in the piece
// `full`, `width` by `height`: its core, or a texel touching the core (eight
// ways) darker than the core is, its bevel and its black edge (the rail's
// light grey beside the p's tail is the frame's).
// tools/typeface/pieces.py frame_word is the same.
bool frameWord(const uint8_t *full, uint32_t width, uint32_t height, uint32_t x, uint32_t y)
{
    const uint8_t *t = full + (size_t(y) * width + x) * 4u;
    if (frameCore(t))
    {
        return true;
    }
    if (t[3] < 0x40u || (3.0f * t[0] + 6.0f * t[1] + float(t[2])) / 10.0f >= 150.0f)
    {
        return false;
    }
    for (uint32_t ny = y > 0u ? y - 1u : 0u; ny <= y + 1u && ny < height; ++ny)
    {
        for (uint32_t nx = x > 0u ? x - 1u : 0u; nx <= x + 1u && nx < width; ++nx)
        {
            if (frameCore(full + (size_t(ny) * width + nx) * 4u))
            {
                return true;
            }
        }
    }
    return false;
}

// A light texel of a word on a panel (the "Suggestions" balloon): the word's
// grey core and bevel or the frame's, not the panel's dark grey.
// tools/typeface/pieces.py panel_light is the same.
bool panelLight(const uint8_t *t, float from = 70.0f)
{
    return t[3] >= 0x40u && (3.0f * t[0] + 6.0f * t[1] + float(t[2])) / 10.0f >= from;
}

// The frame's texels in a panel word's box (`width` by `height` at `ox`,
// `oy` of the piece `full`, `fullWidth` by `fullHeight`): its light texels
// joined (side by side) to a light texel of the piece just outside the box.
// The word's letters can reach the box's edge (the g's tails its bottom
// row), the frame's run on outside it (its top line, the curl). Joined there
// by two texels of 76 and over: the V of "Vorschläge" touches the frame's
// line by a half tone of 74.
// tools/typeface/pieces.py panel_frame is the same.
std::vector<uint8_t> panelFrame(const uint8_t *full, uint32_t fullWidth, uint32_t fullHeight, uint32_t ox,
                                uint32_t oy, uint32_t width, uint32_t height)
{
    std::vector<uint8_t> frame(size_t(width) * height, 0u);
    std::vector<uint32_t> stack;
    const auto light = [&](int64_t x, int64_t y, float from = 70.0f) {
        return x >= 0 && y >= 0 && x < int64_t(fullWidth) && y < int64_t(fullHeight) &&
               panelLight(full + (size_t(y) * fullWidth + size_t(x)) * 4u, from);
    };
    const auto clear = [&](int64_t x, int64_t y) { return light(x, y, 76.0f); };
    for (uint32_t y = 0; y < height; ++y)
    {
        for (uint32_t x = 0; x < width; ++x)
        {
            const int64_t px = int64_t(ox) + x, py = int64_t(oy) + y;
            if (clear(px, py) && ((x == 0u && clear(px - 1, py)) || (x + 1u == width && clear(px + 1, py)) ||
                                  (y == 0u && clear(px, py - 1)) || (y + 1u == height && clear(px, py + 1))))
            {
                frame[size_t(y) * width + x] = 1u;
                stack.push_back(y * width + x);
            }
        }
    }
    while (!stack.empty())
    {
        const uint32_t at = stack.back();
        stack.pop_back();
        const uint32_t x = at % width, y = at / width;
        const uint32_t next[4][2] = {{x - 1u, y}, {x + 1u, y}, {x, y - 1u}, {x, y + 1u}};
        for (const auto &n : next)
        {
            if (n[0] < width && n[1] < height && !frame[size_t(n[1]) * width + n[0]] &&
                light(int64_t(ox) + n[0], int64_t(oy) + n[1]))
            {
                frame[size_t(n[1]) * width + n[0]] = 1u;
                stack.push_back(n[1] * width + n[0]);
            }
        }
    }
    return frame;
}

// A row of a word's box (its texels, `width` of them) that is a band's:
// opaque at both ends.
bool bandRow(const uint8_t *row, uint32_t width)
{
    return width != 0u && row[3] >= 0x40u && row[(width - 1u) * 4u + 3u] >= 0x40u;
}

// Whether a texel of a word's box, in `row` of it, is its button's or band's
// (left out of the word's colours, put back under the new word).
bool backingAt(uint8_t backing, const uint8_t *row, uint32_t width, uint32_t x)
{
    const uint8_t *t = row + size_t(x) * 4u;
    return backing == kOnBar   ? bandRow(row, width) && barTexel(t) != ButtonTexel::Core
           : backing == kOnArt ? !artWord(t)
           : backing == kOnPlate ? plateTexel(t) == ButtonTexel::Fill
           : backing == kOnBalloon ? balloonTexel(t) == ButtonTexel::Fill
           : backing == kOnStrip ? stripTexel(t) == ButtonTexel::Fill
                               : buttonTexel(t) == ButtonTexel::Fill;
}

// The kind of a texel of a word on a button, a band or art (on art, a dark
// texel of the word is its edge).
ButtonTexel backingKind(uint8_t backing, const uint8_t *t)
{
    if (backing == kOnPlate)
    {
        return plateTexel(t);
    }
    if (backing == kOnBalloon)
    {
        return balloonTexel(t);
    }
    if (backing == kOnStrip)
    {
        return stripTexel(t);
    }
    if (backing == kOnArt)
    {
        const float light = (3.0f * t[0] + 6.0f * t[1] + float(t[2])) / 10.0f;
        return !artWord(t) ? ButtonTexel::Fill : light < 45.0f ? ButtonTexel::Edge : ButtonTexel::Core;
    }
    if (backing == kOnFrame)
    {
        // Which texels are the frame's is told with their neighbours
        // (frameWord); a texel alone tells only the word's edge from its core.
        return (3.0f * t[0] + 6.0f * t[1] + float(t[2])) / 10.0f < 45.0f ? ButtonTexel::Edge : ButtonTexel::Core;
    }
    return backing == kOnBar ? barTexel(t) : buttonTexel(t);
}

// The texels of a word's box on a tag or a flat shape: the word's light ones,
// its others, and what is behind it.
constexpr uint8_t kBehind = 0u, kWordDark = 1u, kWordLight = 2u;

int lightTenths(const uint8_t *t)
{
    return 3 * t[0] + 6 * t[1] + t[2];
}

// A word on a tag: which texels are the word's light ones (the rest all its
// dark ones, read against its edge), and each row's colour in `rows` (a row with
// none clean takes the clean one's above it, or the first below; one darker
// than the row below it, that row's, the tags only darkening downward), false
// when no row has one or the box holds a clear texel.
// tools/typeface/pieces.py tag_word is the same, with the numbers' reasons.
bool tagWord(const std::vector<uint8_t> &box, uint32_t width, uint32_t height, std::vector<uint8_t> &kinds,
             std::vector<uint32_t> &rows)
{
    const auto at = [&](int x, int y) { return &box[(size_t(y) * width + uint32_t(x)) * 4u]; };
    const auto core = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < int(width) && y < int(height) && lightTenths(at(x, y)) >= 1420;
    };
    kinds.assign(size_t(width) * height, kWordDark);
    rows.assign(height, 0u);
    int clean = -1; // the last row with a clean texel
    for (int y = 0; y < int(height); ++y)
    {
        int best = -1;
        for (int x = 0; x < int(width); ++x)
        {
            const uint8_t *t = at(x, y);
            if (t[3] < 0x40u)
            {
                return false;
            }
            const int light = lightTenths(t);
            if (core(x, y) ||
                (light >= 1000 && (core(x - 1, y) || core(x + 1, y) || core(x, y - 1) || core(x, y + 1))))
            {
                kinds[size_t(y) * width + uint32_t(x)] = kWordLight;
            }
            bool near = false;
            for (int n = 0; n < 9 && !near; ++n)
            {
                near = core(x + n % 3 - 1, y + n / 3 - 1);
            }
            if (!near && light > best)
            {
                best = light;
                std::memcpy(&rows[uint32_t(y)], t, 4u);
            }
        }
        if (best >= 0)
        {
            if (clean < 0)
            {
                std::fill(rows.begin(), rows.begin() + y, rows[uint32_t(y)]);
            }
            clean = y;
        }
        else if (clean >= 0)
        {
            rows[uint32_t(y)] = rows[uint32_t(clean)];
        }
    }
    const auto lightness = [&](int y) { return lightTenths(reinterpret_cast<const uint8_t *>(&rows[uint32_t(y)])); };
    for (int y = int(height) - 2; y >= 0; --y)
    {
        if (lightness(y) < lightness(y + 1))
        {
            rows[uint32_t(y)] = rows[uint32_t(y) + 1u];
        }
    }
    return clean >= 0;
}

// A word on a flat shape: its light texels, its others (those touching them,
// and the dark ones three or less away) and what is behind it, the shape's
// colour in `colour` (the commonest of those texels), false with no shape in
// the box. In a box with no clear texel (the framed S, all inside its frame)
// every texel but the shape's colour is the word's: the half tones round its
// edge stayed as specks. tools/typeface/pieces.py shape_word is the same.
bool shapeWord(const std::vector<uint8_t> &box, uint32_t width, uint32_t height, std::vector<uint8_t> &kinds,
               uint32_t &colour)
{
    const auto lit = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= int(width) || y >= int(height))
        {
            return false;
        }
        const uint8_t *t = &box[(size_t(y) * width + uint32_t(x)) * 4u];
        return t[3] >= 0x40u && lightTenths(t) >= 900;
    };
    const auto near = [&](int x, int y, int reach) {
        for (int dy = -reach; dy <= reach; ++dy)
        {
            for (int dx = -reach; dx <= reach; ++dx)
            {
                if (lit(x + dx, y + dy))
                {
                    return true;
                }
            }
        }
        return false;
    };
    kinds.assign(size_t(width) * height, kBehind);
    std::vector<uint32_t> behind;
    bool filled = true;
    for (int y = 0; y < int(height); ++y)
    {
        for (int x = 0; x < int(width); ++x)
        {
            const size_t i = size_t(y) * width + uint32_t(x);
            const uint8_t *t = &box[i * 4u];
            if (t[3] == 0u)
            {
                filled = false;
                continue;
            }
            if (lit(x, y))
            {
                kinds[i] = kWordLight;
            }
            else if (near(x, y, 1) || (lightTenths(t) < 200 && near(x, y, 3)))
            {
                kinds[i] = kWordDark;
            }
            else
            {
                std::memcpy(&behind.emplace_back(), t, 4u);
            }
        }
    }
    std::sort(behind.begin(), behind.end());
    size_t best = 0u;
    for (size_t i = 0u; i < behind.size();)
    {
        const size_t end = size_t(std::upper_bound(behind.begin(), behind.end(), behind[i]) - behind.begin());
        if (end - i > best)
        {
            best = end - i;
            colour = behind[i];
        }
        i = end;
    }
    for (size_t i = 0u; filled && best != 0u && i < kinds.size(); ++i)
    {
        if (kinds[i] == kBehind && std::memcmp(&box[i * 4u], &colour, 4u) != 0)
        {
            kinds[i] = kWordDark;
        }
    }
    return best != 0u;
}

#include "typeface_table.inc"

// The English pages' fonts, then the European text's (their pages named EUR).
constexpr const TypefaceFont *kFonts[] = {&kNormalFont,    &kSystemFont,    &kNameFont,
                                          &kNormalEurFont, &kSystemEurFont, &kNameEurFont};

struct Typeface
{
    const char *file;
    const unsigned char *data;
    const size_t *size;
    // Drawn after the console's own glyphs (Rogue Letters): see
    // drawnAfterConsole. It holds for single glyphs; the title's and the
    // Factory's faces draw only words, each letter where the console's is.
    bool afterConsole = false;
    stbtt_fontinfo info{};
    bool tried = false, ready = false;
};
Typeface g_typefaces[] = {
    {"RogueLetters-Regular.ttf", rg_typeface_rogue_letters_regular, &rg_typeface_rogue_letters_regular_size, true},
    // The menus' own font and the pause screen's lines: Rogue Letters with
    // the menus' t, l, m and w.
    {"RogueLettersMenu-Regular.ttf", rg_typeface_rogue_letters_menu_regular, &rg_typeface_rogue_letters_menu_regular_size,
     true},
    {"RogueLettersNames-Regular.ttf", rg_typeface_rogue_letters_names_regular,
     &rg_typeface_rogue_letters_names_regular_size, true},
    // The words of the title screen and the Factory's title (their own
    // designs, tools/typeface/strokes): only words, each letter placed
    // where the console's is.
    {"RogueLettersTitle-Regular.otf", rg_typeface_rogue_letters_title_regular,
     &rg_typeface_rogue_letters_title_regular_size, true},
    {"RogueLettersFactory-Regular.ttf", rg_typeface_rogue_letters_factory_regular,
     &rg_typeface_rogue_letters_factory_regular_size, true},
    // Words the console drew with another family (pieces.py's type=): the
    // framed Player (Helvetica Bold), the briefing's Press (Rogue Letters
    // Press, TeX Gyre Heros Condensed Bold with the word's letters moved to
    // the console's pixels) and Story (Times, slanted: Rogue Letters Story,
    // TeX Gyre Termes with the word's letters traced from a drawing of the
    // console's).
    {"texgyreheros-bold.otf", rg_typeface_tex_gyre_heros_bold, &rg_typeface_tex_gyre_heros_bold_size},
    {"texgyreheroscn-bold.otf", rg_typeface_tex_gyre_heros_cn_bold, &rg_typeface_tex_gyre_heros_cn_bold_size},
    // The battle's end "Player Bonus!": a Helvetica of regular weight.
    {"texgyreheros-regular.otf", rg_typeface_tex_gyre_heros_regular, &rg_typeface_tex_gyre_heros_regular_size},
    // The digits of HP, AP and Exp, the clock, the levels (menus, battle,
    // the battle's end): Michroma's, changed to the console's
    // (tools/typeface/strokes/digits_font.py).
    {"RogueLettersDigits-Regular.ttf", rg_typeface_rogue_letters_digits_regular, &rg_typeface_rogue_letters_digits_regular_size},
    {"RogueLettersStory-Regular.otf", rg_typeface_rogue_letters_story_regular, &rg_typeface_rogue_letters_story_regular_size},
    {"RogueLettersPress-Regular.otf", rg_typeface_rogue_letters_press_regular, &rg_typeface_rogue_letters_press_regular_size},
    // The members' names in the menus, and "Hooded Man", narrower on the
    // console, in a font of its own: TeX Gyre Heros Condensed Bold with the
    // names' letters traced from drawings Gemini made of the console's
    // (tools/typeface/strokes/family_font.py).
    {"RogueLettersParty-Regular.otf", rg_typeface_rogue_letters_party_regular, &rg_typeface_rogue_letters_party_regular_size},
    {"RogueLettersHooded-Regular.otf", rg_typeface_rogue_letters_hooded_regular, &rg_typeface_rogue_letters_hooded_regular_size},
    // The battle's end "LEVEL UP !": TeX Gyre Heros Regular's, the word's
    // letters traced from a drawing of the console's
    // (tools/typeface/strokes/battle_font.py).
    {"RogueLettersLevel-Regular.otf", rg_typeface_rogue_letters_level_regular, &rg_typeface_rogue_letters_level_regular_size},
    // The menus' own words ("Items", "Save", "Blueprints", "Quarries", "Buy",
    // "Sold-out"...), in one lettering: TeX Gyre Heros Condensed Bold with
    // their 46 letters redrawn after the console's, which are heavier
    // (tools/typeface/strokes/family_font.py).
    {"RogueLettersMainMenu-Regular.otf", rg_typeface_rogue_letters_main_menu_regular, &rg_typeface_rogue_letters_main_menu_regular_size},
    // The Insectron insect sheet's words ("Condition:", "Satiety",
    // "Knockback"...): TeX Gyre Heros Condensed Bold with their 28 letters
    // traced from one drawing Gemini made of the console's ten words
    // (tools/typeface/strokes/family_font.py).
    {"RogueLettersInsect-Regular.otf", rg_typeface_rogue_letters_insect_regular, &rg_typeface_rogue_letters_insect_regular_size},
    // The Insectron's Spanish and Italian turn notices, in capitals and small
    // capitals (the font's lower case): TeX Gyre Heros Condensed Bold with
    // their letters traced from a drawing Gemini made of the console's.
    {"RogueLettersTurn-Regular.otf", rg_typeface_rogue_letters_turn_regular, &rg_typeface_rogue_letters_turn_regular_size},
    // The battle's "WARNING!!" and "ATTACK!": Rogue Letters Main Menu with
    // the word's letters traced from sharp drawings of the console's word
    // (tools/typeface/strokes/battle_font.py).
    {"RogueLettersWarning-Regular.otf", rg_typeface_rogue_letters_warning_regular, &rg_typeface_rogue_letters_warning_regular_size},
    {"RogueLettersAttack-Regular.otf", rg_typeface_rogue_letters_attack_regular, &rg_typeface_rogue_letters_attack_regular_size},
    // The Burning Strike's "Hits!", "Miss!" and "Damage", the battle's "No
    // Damage" and "PERFECT!", the attack chain's "PUSH!!": one font, each
    // letter drawn once, traced from sharp drawings of the console's words
    // (tools/typeface/strokes/family_font.py).
    {"RogueLettersBattle-Regular.otf", rg_typeface_rogue_letters_battle_regular, &rg_typeface_rogue_letters_battle_regular_size},
    // The defeat's "GAME OVER" and the battle's balloon "Suggestions": TeX
    // Gyre Heros Regular's and Condensed Bold's, the word's letters traced
    // from a drawing of the console's.
    {"RogueLettersGameOver-Regular.otf", rg_typeface_rogue_letters_game_over_regular, &rg_typeface_rogue_letters_game_over_regular_size},
    {"RogueLettersSuggestions-Regular.otf", rg_typeface_rogue_letters_suggestions_regular, &rg_typeface_rogue_letters_suggestions_regular_size},
    // The battle menu's "STATUS": TeX Gyre Heros Bold's, the word's letters
    // traced from a drawing of the console's.
    {"RogueLettersStatus-Regular.otf", rg_typeface_rogue_letters_status_regular, &rg_typeface_rogue_letters_status_regular_size},
    // The battle's red "Down..." over a fallen member's portrait: Rogue
    // Letters Main Menu's, the word's letters traced from a drawing of the
    // console's.
    {"RogueLettersDown-Regular.otf", rg_typeface_rogue_letters_down_regular, &rg_typeface_rogue_letters_down_regular_size},
    // The balloon "SHOP" over the shopkeeper: TeX Gyre Heros Condensed
    // Bold's, the word's letters traced from a drawing of the console's.
    {"RogueLettersShop-Regular.otf", rg_typeface_rogue_letters_shop_regular, &rg_typeface_rogue_letters_shop_regular_size},
    // The shop's infinity sign: two rings crossing, traced from a drawing of
    // the console's.
    {"RogueLettersInfinity-Regular.otf", rg_typeface_rogue_letters_infinity_regular,
     &rg_typeface_rogue_letters_infinity_regular_size},
    // The menus' money digits: TeX Gyre Heros Condensed Bold's, the ten
    // digits traced from a drawing of the console's.
    {"RogueLettersMoney-Regular.otf", rg_typeface_rogue_letters_money_regular,
     &rg_typeface_rogue_letters_money_regular_size},
    // The menus' list and column titles ("Settings", "Hunter", "Equipment",
    // "Item List"...), the shop's "Shop", "(Buy)" and "(Sell)" and the
    // battle's "SKIP:" and others, in one lettering: traced from drawings of
    // the console's (tools/typeface/strokes/family_font.py).
    {"RogueLettersLabels-Regular.otf", rg_typeface_rogue_letters_labels_regular,
     &rg_typeface_rogue_letters_labels_regular_size},
    // The battle's large orange digits (the suggestions' counter, the
    // damage): TeX Gyre Heros Bold's, the 2 moved to the console's.
    {"RogueLettersBigDigits-Regular.otf", rg_typeface_rogue_letters_big_digits_regular, &rg_typeface_rogue_letters_big_digits_regular_size},
    // The pause screen's "PAUSE" and the Factory's "OPERATING": TeX Gyre
    // Heros Condensed Bold's, each word's letters traced from a drawing of
    // the console's (tools/typeface/strokes/battle_font.py).
    {"RogueLettersPause-Regular.otf", rg_typeface_rogue_letters_pause_regular, &rg_typeface_rogue_letters_pause_regular_size},
    {"RogueLettersOperating-Regular.otf", rg_typeface_rogue_letters_operating_regular,
     &rg_typeface_rogue_letters_operating_regular_size},
    // Picture words alone in their design: the weapons screen's "'s Weapons"
    // and its tabs, the battle's "L3" and "Abilities", the main menu's "?",
    // the Factory's "? ? ?", the battle's end "Player Bonus!", "Acquired
    // Items", "Skills" and "Exp": TeX Gyre Heros Bold's or Condensed Bold's, each
    // word's letters traced from a drawing of the console's
    // (tools/typeface/strokes/battle_font.py).
    {"RogueLettersWeapons-Regular.otf", rg_typeface_rogue_letters_weapons_regular,
     &rg_typeface_rogue_letters_weapons_regular_size},
    // The same words in the European languages, lighter on the console.
    {"RogueLettersWeaponsOf-Regular.otf", rg_typeface_rogue_letters_weapons_of_regular,
     &rg_typeface_rogue_letters_weapons_of_regular_size},
    // The Factory's title in the European languages.
    {"RogueLettersFactoryTitle-Regular.otf", rg_typeface_rogue_letters_factory_title_regular,
     &rg_typeface_rogue_letters_factory_title_regular_size},
    {"RogueLettersTabs-Regular.otf", rg_typeface_rogue_letters_tabs_regular,
     &rg_typeface_rogue_letters_tabs_regular_size},
    {"RogueLettersIcons-Regular.otf", rg_typeface_rogue_letters_icons_regular,
     &rg_typeface_rogue_letters_icons_regular_size},
    {"RogueLettersSuffix-Regular.otf", rg_typeface_rogue_letters_suffix_regular,
     &rg_typeface_rogue_letters_suffix_regular_size},
    {"RogueLettersEx-Regular.otf", rg_typeface_rogue_letters_ex_regular,
     &rg_typeface_rogue_letters_ex_regular_size},
    {"RogueLettersL3-Regular.otf", rg_typeface_rogue_letters_l3_regular, &rg_typeface_rogue_letters_l3_regular_size},
    {"RogueLettersQuestion-Regular.otf", rg_typeface_rogue_letters_question_regular,
     &rg_typeface_rogue_letters_question_regular_size},
    {"RogueLettersQuestions-Regular.otf", rg_typeface_rogue_letters_questions_regular,
     &rg_typeface_rogue_letters_questions_regular_size},
    {"RogueLettersBonus-Regular.otf", rg_typeface_rogue_letters_bonus_regular,
     &rg_typeface_rogue_letters_bonus_regular_size},
    {"RogueLettersAcquired-Regular.otf", rg_typeface_rogue_letters_acquired_regular,
     &rg_typeface_rogue_letters_acquired_regular_size},
    {"RogueLettersSkills-Regular.otf", rg_typeface_rogue_letters_skills_regular,
     &rg_typeface_rogue_letters_skills_regular_size},
    {"RogueLettersEndExp-Regular.otf", rg_typeface_rogue_letters_end_exp_regular,
     &rg_typeface_rogue_letters_end_exp_regular_size},
    {"RogueLettersAbilities-Regular.otf", rg_typeface_rogue_letters_abilities_regular,
     &rg_typeface_rogue_letters_abilities_regular_size},
    // The battle's "CHALLENGE!": TeX Gyre Heros Condensed Bold's, the
    // word's letters traced from a drawing of the console's, its "!" as it
    // was (tools/typeface/strokes/battle_font.py).
    {"RogueLettersChallenge-Regular.otf", rg_typeface_rogue_letters_challenge_regular,
     &rg_typeface_rogue_letters_challenge_regular_size},
    // The title screen's "Press the START button": TeX Gyre Heros Bold's, the
    // word's letters traced from Gemini's drawing of the console's.
    {"RogueLettersPressStart-Regular.otf", rg_typeface_rogue_letters_press_start_regular,
     &rg_typeface_rogue_letters_press_start_regular_size},
    // The registered mark of the memory card's messages: Rogue Letters
    // Digits' R inside the ring of Andika's.
    {"RogueLettersRegistered-Regular.ttf", rg_typeface_rogue_letters_registered_regular,
     &rg_typeface_rogue_letters_registered_regular_size},
    // The Revelation screen's "Revelation Flow": TeX Gyre Heros Bold's, the
    // word's letters traced from Gemini's drawing of the console's.
    {"RogueLettersFlow-Regular.otf", rg_typeface_rogue_letters_flow_regular,
     &rg_typeface_rogue_letters_flow_regular_size},
    // The framed tab's "Player", the shop's small "Sell", the battle's damage
    // digits and the Insectron's "VS": TeX Gyre Heros Bold's or Condensed
    // Bold's, the letters traced from Gemini's drawings of the console's.
    {"RogueLettersFramed-Regular.otf", rg_typeface_rogue_letters_framed_regular,
     &rg_typeface_rogue_letters_framed_regular_size},
    {"RogueLettersSell-Regular.otf", rg_typeface_rogue_letters_sell_regular,
     &rg_typeface_rogue_letters_sell_regular_size},
    {"RogueLettersDamage-Regular.otf", rg_typeface_rogue_letters_damage_regular,
     &rg_typeface_rogue_letters_damage_regular_size},
    {"RogueLettersVersus-Regular.otf", rg_typeface_rogue_letters_versus_regular,
     &rg_typeface_rogue_letters_versus_regular_size},
};

// A draw past 0x80 alpha (dq8::gfx::RegionRequest::bold; the game's menus
// draw their letters so) doubles the alpha: the console's glyph comes out
// bolder at its texels, the picture here only at its fine edge. A step more
// of growth (about an eighth of a pixel) matches best, for the three fonts
// in Andika (measured before the message font became Rogue Letters), the
// doubled picture at 4x seen at 1x against the console's doubled glyph
// (with the measure of tools/typeface: 0.24 against 0.25 at two steps, 0.28
// at none).
constexpr int kBolderSteps = 1;
static_assert(TypefaceFont{}.bolder == kBolderSteps, "the fonts' default bold step");

// Render pixels a cell pixel: growth in sixteenths of a pixel or finer, then
// averaged down to the target's scale.
constexpr int kRender = 32;

// FontGetCharWidth's table: 4 bytes a glyph code, the character first.
constexpr uint32_t kFontTable = 0x0044E850u;
// The codes it names: ASCII and the game's symbols (the accents of the
// European fonts follow, from 107).
constexpr uint32_t kTableCodes = 106u;
// A European page's codes: the US page's and its accents and marks (107-170,
// text_language.cpp's kAccentTags).
constexpr uint32_t kEuropeanCodes = 171u;
constexpr uint32_t kArchiveFindEntryByName = 0x00181E20u; // (pack, name), an entry of a pack
constexpr uint32_t kRdramSize = 0x02000000u;

std::atomic<bool> g_enabled{false};
// RG_TYPEFACE_LETTERS, over the menu: -1 unset. Set in install(), after the
// menu has started (its thread calls setEnabled).
std::atomic<int> g_forced{-1};
std::atomic<bool> g_trace{false};
// addKeptArtDrawer's.
std::atomic<KeptArtDrawer> g_keptArtDrawers[2]{};
std::atomic<KeptArtState> g_keptArtStates[2]{};
// setPieceClaim's.
std::atomic<PieceClaim> g_pieceClaim{nullptr};
// RG_TYPEFACE_TRACE=palettes: every palette a glyph is drawn with is logged,
// and all stay asked about (finding the palettes of coloured text).
std::atomic<bool> g_tracePalettes{false};
// RG_TYPEFACE_TRACE=timing: how long a glyph takes from the renderer's first
// asking to its picture handed over, a line every two seconds with work.
std::atomic<bool> g_traceTiming{false};
// How much narrower than the console's ink each glyph is drawn (each glyph
// of a typeface not drawn after the console's, see drawnAfterConsole: the
// digits', the money's, the damage's and the registered sign's), in
// tenths of a console pixel, before its font's stroke growth (draw): half a
// pixel, picked by the user from the game's screens against one and one and
// a half (2026-11-24). A font's TypefaceFont::widen draws its glyphs that
// much wider. RG_TYPEFACE_GAP=N, 0 to 40, for comparing.
constexpr int kGapOpening = 5;
// The slash of a widened font, in tenths of a console pixel: drawn this much
// wider, and further left, where the digit after it, widened, does not cover
// its top with its edge.
constexpr int kSlashWiden = 6;
constexpr int kSlashLeft = 12;
std::atomic<int> g_gapOpening{kGapOpening};
// The "+" (the settings pages' - and + buttons, the texts' bonuses) is drawn
// with arms that come out equal on the screen, whatever its shape
// (setPixelShape): not with the even gaps' width above, nor the message
// font's own. Andika's "+", narrow in the cell as the fit draws every glyph,
// came out wider than tall once those gaps stretched it to the console's
// ink, and half as wide again on a 16:9 screen; the message font's, its arms
// equal on a 4:3 screen, a third longer across on 16:9 (the user,
// 2026-11-25). The shape a frame pixel is shown at, width over height, in
// kShapeSteps: 37 a 4:3 picture's (7/6), 50 a 16:9 one's.
constexpr int kShapeSteps = 32;
std::atomic<int> g_shapeStep{37};
// A new shape is taken once the window has shown it this many frames in a
// row: a window's edge dragged under Auto with Widescreen (or Stretch) goes
// through a shape a frame, and each would let every larger picture go
// (setPixelShape).
constexpr int kShapeSettleFrames = 10;

// A typeface drawn after the console's own glyphs (Rogue Letters, the English
// message and system fonts', Rogue Letters Menu, the menu font's, and Rogue
// Letters Names, the English names';
// Typeface::afterConsole): each glyph is already as wide as the console's
// ink, so it keeps its width and the table's place, and the gaps are the
// console's less the font's stroke growth, as the user saw and kept them in
// the game (2026-11-25). The names' gaps come out so a little wider than the
// console's (Simon's cores 2.5, 2.25, 1.75 and 2 pixels apart, the console's
// 2, 2, 1 and 1, as a 4x capture's warm fill shows them). The even gaps
// above are for the typefaces not drawn after the console's. Only
// fields never written after start are read here: no lock.
bool drawnAfterConsole(const TypefaceFont &font)
{
    for (const Typeface &face : g_typefaces)
    {
        if (std::strcmp(face.file, font.file) == 0)
        {
            return face.afterConsole;
        }
    }
    return false;
}
PS2Runtime::RecompiledFunction g_originalFindEntry = nullptr;

// Where a console glyph has ink in its cell, in cell pixels from the cell's
// left and top edges: its first and past-the-last column, and the row past
// its lowest.
struct Ink
{
    uint16_t left, right, bottom;
    float centre() const { return (left + right) * 0.5f; }
};

// A glyph of a font page the table redraws, by its pixels.
struct Cell
{
    uint8_t font;
    // Its row in the font's table; -1 when two glyphs of the pages look alike.
    int16_t glyph;
    Ink ink;
    // The rows a draw takes when fewer than the cell's: the names over heads
    // (monsters', other people's) take the name font's cells a row short.
    uint8_t rows = 0u;
};

// RG_TYPEFACE_SHEET=DIR: as each page is read, every glyph the table redraws,
// the console's (enlarged) beside the typeface's plain and bold, and the
// plain over its border and over its shadow, into
// DIR/typeface_<font>_<scale>x.png, at RG_TYPEFACE_SHEET_SCALE (4), and
// beside it typeface_<font>_<scale>x.txt, which glyph each entry is. Made
// from the game's pages: it stays on the machine.
std::string g_sheetDirectory;
uint32_t g_sheetScale = 4u;
struct SheetGlyph
{
    int16_t glyph;
    Ink ink;
    std::vector<uint8_t> alpha;
};
void writeSheet(uint8_t fontIndex, std::vector<SheetGlyph> glyphs);
std::mutex g_cellsMutex;
std::unordered_map<uint64_t, Cell> g_cells;
// The palettes whose glyphs are redrawn; the backend hashes the texels of
// those only (and of every palette when a pack or a dump asks: the others
// still stay the console's). The ones known: dq8-gfx's hashes of the three
// fonts' palettes, the same since Sharp letters in October, and the only
// ones the glyphs were seen drawn with (RG_TYPEFACE_TRACE=palettes); then
// the European pages' three (other alpha levels; the pages are the same in
// the four languages' packs), seen with the text in French. In
// case the hash ever changes, every palette is asked about from the first
// page read until a glyph matches with a known palette (a few seconds of
// boot), or, if none does, until a glyph of each font read has matched;
// meanwhile a palette a glyph turns up with is learned, when it gives all
// its levels one colour (the picture has one), up to kLearnedPalettes. A
// known palette matched drops the learned ones: the same letters redrawn
// at every run.
constexpr uint64_t kKnownPalettes[] = {0x33A2CFEFAEC9F88Bull, 0xCFBAE4E31E471D6Eull, 0x75B5F042466BE787ull,
                                       0x9DF81CD921347BF4ull, 0x397678EBC6867E16ull, 0x0CBE16E636C4943Bull};
constexpr size_t kLearnedPalettes = 16u;
std::vector<uint64_t> g_palettes(std::begin(kKnownPalettes), std::end(kKnownPalettes));
bool g_pageRead[std::size(kFonts)] = {};
bool g_matched[std::size(kFonts)] = {};
// A glyph has matched with a known palette: the hashes held.
bool g_knownHold = false;
std::atomic<bool> g_learning{false};

// Under g_cellsMutex.
void updateLearning()
{
    bool learning = g_tracePalettes;
    for (size_t i = 0; i < std::size(kFonts) && !g_knownHold; ++i)
    {
        learning = learning || (g_pageRead[i] && !g_matched[i]);
    }
    g_learning.store(learning, std::memory_order_relaxed);
}

uint64_t hashAlpha(const uint8_t *rgba, uint32_t texels)
{
    uint64_t hash = 0xcbf29ce484222325ull;
    for (uint32_t i = 0; i < texels; ++i)
    {
        hash ^= rgba[i * 4u + 3u];
        hash *= 0x100000001b3ull;
    }
    return hash;
}

// Every byte of the texels: a piece's identity (tools/typeface/pieces.py's
// hash_rgba).
uint64_t hashRgba(const uint8_t *rgba, uint32_t texels)
{
    uint64_t hash = 0xcbf29ce484222325ull;
    for (uint32_t i = 0; i < texels * 4u; ++i)
    {
        hash ^= rgba[i];
        hash *= 0x100000001b3ull;
    }
    return hash;
}

// A palette of the menus' pictures the table knows. The European text's
// pictures hold the same digits in palettes of their own (each language's)
// and a menu font of their own, which the table has apart. Of its picture
// words the table has some of the battle's (pieces.py's EUR_WORDS); the
// others stay the game's.
bool piecePalette(uint64_t clut)
{
    return std::find(std::begin(kPiecePalettes), std::end(kPiecePalettes), clut) != std::end(kPiecePalettes);
}

// Palettes our own code changed (notePaletteAlias): changed, original.
std::mutex g_aliasesMutex;
std::vector<std::pair<uint64_t, uint64_t>> g_aliases;

uint64_t unaliased(uint64_t clut)
{
    std::lock_guard<std::mutex> lock(g_aliasesMutex);
    for (const auto &[changed, original] : g_aliases)
    {
        if (changed == clut)
        {
            return original;
        }
    }
    return clut;
}

uint32_t read32(const uint8_t *p)
{
    uint32_t value = 0;
    std::memcpy(&value, p, sizeof(value));
    return value;
}

uint16_t read16(const uint8_t *p)
{
    uint16_t value = 0;
    std::memcpy(&value, p, sizeof(value));
    return value;
}

// The glyphs of a page the table knows, from a 4-bit TIM2 (white over 16
// alpha levels): each one's alpha, cell by cell, code n the nth cell.
// Whether it added any (the page was read before, at another load, or not).
bool readPage(const std::vector<uint8_t> &characters, const TypefaceFont &font, uint8_t fontIndex, const uint8_t *tim, uint32_t size,
              const char *name)
{
    if (size < 0x40u || std::memcmp(tim, "TIM2", 4) != 0)
    {
        return false;
    }
    const uint32_t at = tim[5] == 1u ? 0x80u : 0x10u; // the pictures 128-byte aligned, or 16
    if (at + 0x18u > size)
    {
        return false;
    }
    const uint32_t clutSize = read32(tim + at + 4u), imageSize = read32(tim + at + 8u);
    const uint32_t header = read16(tim + at + 12u), colours = read16(tim + at + 14u);
    const uint32_t width = read16(tim + at + 0x14u), height = read16(tim + at + 0x16u);
    if (tim[at + 0x13u] != 4u || colours < 16u || width < font.cellWidth ||
        uint64_t(at) + header + imageSize + clutSize > size || uint64_t(width) * height / 2u > imageSize ||
        clutSize < 64u)
    {
        if (g_trace)
        {
            std::fprintf(stderr, "[typeface] %s: not a 4-bit page\n", name);
        }
        return false;
    }
    const uint8_t *pixels = tim + at + header;
    const uint8_t *clut = pixels + imageSize;
    const uint32_t perRow = width / font.cellWidth;
    const uint32_t cw = font.cellWidth, ch = font.cellHeight;
    std::vector<uint8_t> rgba(size_t(cw) * ch * 4u, 0u);
    size_t added = 0;
    std::vector<SheetGlyph> sheet;
    std::lock_guard<std::mutex> lock(g_cellsMutex);
    for (uint32_t code = 0; code < (font.byCode ? kEuropeanCodes : kTableCodes); ++code)
    {
        // A character by itself, a symbol (named 0) by its code; on a
        // European page every glyph by its code.
        char character = 0;
        if (!font.byCode)
        {
            if (code >= characters.size())
            {
                break;
            }
            character = static_cast<char>(characters[code]);
        }
        int16_t glyph = -1;
        for (size_t i = 0; i < font.count; ++i)
        {
            if (font.byCode            ? font.glyphs[i].code == code
                : character != 0       ? font.glyphs[i].character == character
                                       : font.glyphs[i].character == 0 && font.glyphs[i].code == code)
            {
                glyph = static_cast<int16_t>(i);
            }
        }
        const uint32_t x0 = (code % perRow) * cw, y0 = (code / perRow) * ch;
        if (glyph < 0 || y0 + ch > height)
        {
            continue;
        }
        int inkLeft = int(cw), inkRight = -1, inkBottom = 0;
        for (uint32_t y = 0; y < ch; ++y)
        {
            for (uint32_t x = 0; x < cw; ++x)
            {
                const size_t texel = size_t(y0 + y) * width + x0 + x;
                const uint8_t index = (pixels[texel / 2u] >> ((texel & 1u) * 4u)) & 15u;
                const uint8_t alpha = clut[index * 4u + 3u];
                rgba[(size_t(y) * cw + x) * 4u + 3u] = alpha;
                if (alpha)
                {
                    inkLeft = std::min(inkLeft, int(x));
                    inkRight = std::max(inkRight, int(x));
                    inkBottom = int(y) + 1;
                }
            }
        }
        if (inkRight < 0)
        {
            continue;
        }
        const uint64_t key = hashAlpha(rgba.data(), cw * ch);
        const Cell cell{fontIndex, glyph,
                        Ink{static_cast<uint8_t>(inkLeft), static_cast<uint8_t>(inkRight + 1),
                            static_cast<uint8_t>(inkBottom)}};
        const auto [it, inserted] = g_cells.emplace(key, cell);
        if (!inserted && (it->second.font != cell.font || it->second.glyph != cell.glyph))
        {
            it->second.glyph = -1;
        }
        // The cell a row short too, when its last row is clear (the console's
        // glyphs leave it so): the names over heads are drawn that way.
        if (inkBottom < int(ch))
        {
            Cell shorter = cell;
            shorter.rows = static_cast<uint8_t>(ch - 1u);
            const auto [at, fresh] = g_cells.emplace(hashAlpha(rgba.data(), cw * (ch - 1u)), shorter);
            if (!fresh && (at->second.font != shorter.font || at->second.glyph != shorter.glyph ||
                           at->second.rows != shorter.rows))
            {
                at->second.glyph = -1;
            }
        }
        added += inserted ? 1u : 0u;
        if (inserted && !g_sheetDirectory.empty())
        {
            SheetGlyph entry{glyph, cell.ink, std::vector<uint8_t>(size_t(cw) * ch)};
            for (size_t i = 0; i < entry.alpha.size(); ++i)
            {
                entry.alpha[i] = rgba[i * 4u + 3u];
            }
            sheet.push_back(std::move(entry));
        }
    }
    if (added != 0u)
    {
        g_pageRead[fontIndex] = true;
        updateLearning();
    }
    if (!sheet.empty())
    {
        std::thread(writeSheet, fontIndex, std::move(sheet)).detach();
    }
    if (g_trace)
    {
        std::fprintf(stderr, "[typeface] %s: %zu glyphs of %s (%ux%u)\n", name, added, font.name, width, height);
    }
    return added != 0u;
}

// Every larger picture the renderer holds let go (rg::texturePack::refresh),
// and so the "+" pictures it was handed (g_shapesHanded): a shape change
// after it has none to refresh.
void refreshPictures();

// The pages this run and the ones before read, of one text (the European or
// not), kept for the next run (rg::pictureCache::fontPages).
std::mutex g_pagesMutex;
std::vector<rg::pictureCache::FontPage> g_pages;

bool europeanPage(const std::string &name)
{
    return name.size() > 10u && name.compare(name.size() - 10u, 10u, "_eur_0.tm2") == 0;
}

void keepPage(rg::pictureCache::FontPage &&page)
{
    std::lock_guard<std::mutex> lock(g_pagesMutex);
    const auto last = std::find_if(g_pages.begin(), g_pages.end(), [&](const auto &p) { return p.name == page.name; });
    if (last != g_pages.end() && last->characters == page.characters && last->picture == page.picture)
    {
        return;
    }
    std::erase_if(g_pages, [&](const auto &p) {
        return p.name == page.name || europeanPage(p.name) != europeanPage(page.name);
    });
    g_pages.push_back(std::move(page));
    rg::pictureCache::keepFontPages(g_pages);
}

// The font a page is of, by its file's name in small letters; -1 for none.
int fontOfPage(const std::string &lower)
{
    constexpr const char kPrefix[] = "fonttex_";
    constexpr size_t kPrefixLength = sizeof(kPrefix) - 1u;
    const bool european = europeanPage(lower);
    if (lower.rfind(kPrefix, 0) != 0 ||
        !(european || (lower.size() > 9u && lower.compare(lower.size() - 9u, 9u, "_en_0.tm2") == 0)))
    {
        return -1;
    }
    const std::string font =
        lower.substr(kPrefixLength, lower.find('_', kPrefixLength) - kPrefixLength) + (european ? "_eur" : "");
    for (size_t i = 0; i < std::size(kFonts); ++i)
    {
        if (font == kFonts[i]->name)
        {
            return int(i);
        }
    }
    return -1;
}

// After ArchiveFindEntryByName: a font's first page (FontTex_normal_EN_0.tm2),
// read where the pack lies; with the European text (src/text_language.cpp
// asks for the EUR pages: FontTex_normal_EUR_0.tm2) the European font's.
void afterFindEntry(uint8_t *rdram, R5900Context *ctx, PS2Runtime *, uint32_t)
{
    const uint32_t entry = getRegU32(ctx, 2);
    const uint32_t offset = entry & 0x1FFFFFFFu;
    if (entry == 0u || offset + 0x50u > kRdramSize)
    {
        return;
    }
    const uint8_t *e = getConstMemPtr(rdram, entry);
    if (!e)
    {
        return;
    }
    char name[0x41] = {};
    std::memcpy(name, e, 0x40);
    std::string lower;
    for (const char *p = name; *p; ++p)
    {
        lower += static_cast<char>(std::tolower(static_cast<unsigned char>(*p)));
    }
    const int font = fontOfPage(lower);
    if (font < 0)
    {
        return;
    }
    const uint32_t dataOffset = read32(e + 0x40u), size = read32(e + 0x44u);
    if (uint64_t(offset) + dataOffset + size > kRdramSize)
    {
        return;
    }
    const uint8_t *tim = getConstMemPtr(rdram, entry + dataOffset);
    if (!tim)
    {
        return;
    }
    rg::pictureCache::FontPage page{lower, {}, {tim, tim + size}};
    for (uint32_t code = 0; code < kTableCodes; ++code)
    {
        const uint8_t *character = getConstMemPtr(rdram, kFontTable + 4u * code);
        if (!character)
        {
            break;
        }
        page.characters.push_back(character[0]);
    }
    // Regions answered before the page was read are asked again. Only
    // when it brought glyphs and the letters are on: every larger
    // picture is let go (a pack's too), and the game looks the pages
    // up again at every overlay load.
    if (readPage(page.characters, *kFonts[font], uint8_t(font), tim, size, name) &&
        g_enabled.load(std::memory_order_relaxed))
    {
        refreshPictures();
    }
    keepPage(std::move(page));
}

void archiveFindEntryByName(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    rg::hooks::callThen(g_originalFindEntry, rdram, ctx, runtime, &afterFindEntry, 0u);
}

// FontDrawGlyphOutline(style, packet, rect, uv, alpha) draws a glyph's
// border before the glyph, as copies of it, by the style's first byte:
// 1, four black copies a pixel up, down, right and left; 4, twelve (those,
// the diagonals and two pixels out); 5, black on the four diagonals, then
// dark grey (0x20) on the four sides (the dialogue); 6, black on all
// eight; 2, a shadow: a grey copy a pixel down and right, then a black one
// two; 3, the black one alone. Copies of a smooth glyph a pixel apart show
// each its own outline (the dialogue's came out a grey ring with black
// corners), so they are marked for the backend (setRegionReplacements): a
// border's copies a sixteenth of a pixel up (three when the first is a
// diagonal), mode 2's shadow copies two. The backend then draws the border
// from one picture, the glyph ringed (lookup's border version), and leaves
// the other copies out; a shadow copy from the glyph swept back toward the
// one before it. Mode 3's lone copy two pixels away stays as it is: swept,
// it would fill the pixel between it and the glyph that the console leaves
// clear. At a pixel's centre, where the GS samples, the marks move no
// pixel and no texel (Sharp letters marked them so, October 2026,
// src/sharp_letters.cpp at b55f0ea).
constexpr uint32_t kFontDrawGlyphOutline = 0x0026E450u;
constexpr uint32_t kPacketOffsetY = 0x124u; // the packet's y offset, the GS's 12.4
PS2Runtime::RecompiledFunction g_originalOutline = nullptr;

// Once FontDrawGlyphOutline has returned, even when unwound and resumed:
// the marks taken off the packet's offset are put back. `packetAndMarks` is
// the packet's address (a multiple of 4) with the marks in its two low
// bits, so each call undoes its own, whatever ran between.
void afterOutline(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t packetAndMarks)
{
    if (uint8_t *offset = getMemPtr(rdram, (packetAndMarks & ~3u) + kPacketOffsetY))
    {
        int32_t value = 0;
        std::memcpy(&value, offset, sizeof(value));
        value += static_cast<int32_t>(packetAndMarks & 3u);
        std::memcpy(offset, &value, sizeof(value));
    }
}

void drawGlyphOutline(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint8_t *style = getConstMemPtr(rdram, getRegU32(ctx, 4));
    uint8_t *offset = getMemPtr(rdram, getRegU32(ctx, 5) + kPacketOffsetY);
    const int8_t mode = style ? static_cast<int8_t>(style[0]) : 0;
    if (g_trace && style)
    {
        static std::mutex seenMutex;
        static std::unordered_set<uint64_t> seen;
        std::lock_guard<std::mutex> lock(seenMutex);
        if (seen.insert(uint64_t(getRegU32(ctx, 4)) << 8u | uint8_t(mode)).second)
        {
            std::fprintf(stderr, "[typeface] style 0x%08X border mode %d (caller 0x%06X)\n", getRegU32(ctx, 4),
                         mode, getRegU32(ctx, 31));
        }
    }
    const uint32_t marks = mode == 1 || mode == 4 ? 1u : mode == 5 || mode == 6 ? 3u : mode == 2 ? 2u : 0u;
    const uint32_t packet = getRegU32(ctx, 5);
    if (!g_enabled.load(std::memory_order_relaxed) || !offset || marks == 0u || (packet & 3u) != 0u)
    {
        g_originalOutline(rdram, ctx, runtime);
        return;
    }
    int32_t value = 0;
    std::memcpy(&value, offset, sizeof(value));
    value -= static_cast<int32_t>(marks);
    std::memcpy(offset, &value, sizeof(value));
    rg::hooks::callThen(g_originalOutline, rdram, ctx, runtime, &afterOutline, packet | marks);
}

// --- Drawing, on a thread of its own ---

// The pictures of a glyph: itself, its border (the glyph ringed by a round
// pen a cell pixel wide, drawn where the glyph goes, in the colour of the
// border's first copy), its shadow (the glyph swept a cell pixel back up and
// left, drawn at each shadow copy's place, so the copies join as the
// console's blocks do). The border's and the shadow's have
// dq8::gfx::kRegionBorderMargin cell pixels of margin each side.
enum class Version : uint8_t
{
    Glyph,
    Border,
    Shadow,
};

// A piece's colours, from its own texels (pieceColours): its edge's, how
// opaque the edge is, and its core's row by row (a digit is often shaded
// from top to bottom). The tallest piece: the Revelation Flow's title is
// drawn with its frame's wood, 46 rows. The widest: a word drawn with its
// picture's whole width (the Insectron's Vs. menu titles, 384 by 28).
constexpr uint32_t kPieceRows = 64u;
constexpr uint32_t kPieceColumns = 384u;
// How much darker the big battle digits' core is along its lower edges (the
// console's, its last row there: about half as light, draw()).
constexpr float kDigitShade = 0.5f;
// A relief (Relief), measured on the banners' and the TURN words' console
// letters: the way the light falls (degrees from the right toward down; a
// side facing it is full dark up to 60 degrees off, under half dark at 90, lit
// from about 107), the blur that takes the pixels' steps out of a side's direction (cell
// pixels), and, on a word with a shadow, where its edge begins to fade and
// where it is gone (cell pixels from the letter).
constexpr float kReliefFall = 60.0f, kReliefBlur = 0.45f, kReliefEdgeFrom = 0.25f, kReliefEdgeTo = 2.1f;
// A word is redrawn in a piece up to this tall, but on art (the title's).
constexpr uint32_t kWordRows = 32u;
struct PieceColours
{
    uint8_t edge[3] = {};
    uint8_t edgeAlpha = 0u; // 0x80 opaque
    uint8_t rows[kPieceRows][3] = {};
    // The piece's row rows[0] is: 0, but for a word in a whole picture (the
    // GAME OVER), whose rows run past kPieceRows: its box's top, the colours
    // read from the box alone. A row outside takes the nearest one's.
    uint16_t rowsFrom = 0u;
    // A word with an edge and a shadow of another colour (the briefing's
    // "Story": a black edge, a blue glow behind it): the shadow's.
    uint8_t shadow[3] = {};
    bool ownShadow = false;
};

struct Job
{
    uint64_t key;
    const TypefaceFont *font;
    int16_t glyph;
    Ink ink;
    uint32_t scale;
    bool bold;
    Version version;
    uint8_t colour[3];
    // The glyph of an all-black border (TypefaceFont::overBlack).
    bool overBlack = false;
    // A piece of a menu picture: the size its draw samples, and its colours.
    bool piece = false;
    uint16_t regionWidth = 0u, regionHeight = 0u;
    PieceColours colours{};
    // With RG_TYPEFACE_SHEET, the piece's console texels (writePieceSheet).
    std::vector<uint8_t> console;
    // A word: drawn over its whole piece (regionWidth x regionHeight), the
    // console word's box at this place in it (ink holds the console word's
    // ink in the piece).
    const PieceWord *word = nullptr;
    uint16_t offsetX = 0u, offsetY = 0u;
    // A piece drawn from a sprite starting this many rows into its cell
    // (Piece::top): the baseline, a cell's row, is that much higher in it.
    uint16_t spriteTop = 0u;
    // A word with a glow of its own colour behind it (PieceColours::ownShadow):
    // the glow's alpha a texel of the piece (0x80 opaque), as the console has
    // it, filled in under the letters (wordGlow).
    std::vector<uint8_t> glow;
    // The piece holds other art away from the word (console holds the
    // piece): kept as the game draws it, under the word; the piece's palette
    // and its place in its picture, for g_keptArtDrawers.
    bool keep = false;
    uint64_t clut = 0u;
    uint32_t regionX = 0u, regionY = 0u;
    // With the timing trace: when it was queued.
    std::chrono::steady_clock::time_point asked{};
    // g_generation when it was queued: made after the pictures were
    // forgotten, it is dropped.
    uint64_t generation = 0u;
    // With RG_TYPEFACE_SHEET, the piece's texels as the game has them, where
    // console has a word's backing put back (writePieceSheet).
    std::vector<uint8_t> sheetConsole;
    // A font's "+": the screen shape it is drawn for (g_shapeStep's steps);
    // 0 for every other glyph.
    int shapeStep = 0;
    // A word on a whole picture's fill (kOnScreen: the GAME OVER, 512x448):
    // drawn in a box of the picture around it (the region, at screenX,
    // screenY), then put into the whole picture (screenWidth x screenHeight,
    // its texels screen) as it is handed over (Picture::screen).
    uint16_t screenWidth = 0u, screenHeight = 0u, screenX = 0u, screenY = 0u;
    std::vector<uint8_t> screen;
    // A name card's words (cardJob), each a job of its own in a box of the
    // card around it (at screenX, screenY); or the two lines of a tag's word,
    // each in the whole piece (lookupWord).
    std::vector<Job> parts;
};

// The screen shape a font's glyph is drawn for: the current one for the "+"
// (g_shapeStep), 0 for the others.
int shapeStepFor(const TypefaceFont &font, int16_t glyph)
{
    return glyph >= 0 && size_t(glyph) < font.count && font.glyphs[glyph].character == '+'
               ? g_shapeStep.load(std::memory_order_relaxed)
               : 0;
}
struct Picture
{
    uint32_t width = 0u, height = 0u;
    // RGBA, or for a font's glyph its coverage alone (the GS's alpha, a byte
    // a texel), its colour given when it is handed over.
    std::vector<uint8_t> rgba;
    bool coverage = false;
    // When it was last handed over or made (g_readyClock).
    uint64_t used = 0u;
    // Handed over at least once (drawn ahead, it may never be).
    bool handed = false;
    // A word on a whole picture's fill (Job::screen): rgba is the word's box
    // alone, at (screenX, screenY) in the picture; the picture's texels
    // (screenWidth x screenHeight) are kept beside it, and the whole picture
    // is put together only as it is handed over (answer). Kept whole, at 8x
    // it would be 59 MB, past the budget: every other picture dropped.
    std::vector<uint8_t> screen;
    uint32_t screenWidth = 0u, screenHeight = 0u, screenX = 0u, screenY = 0u, scale = 0u;
    size_t bytes() const { return rgba.size() + screen.size(); }
};

// The timing trace's sums since its last line (under g_jobsMutex): the jobs
// drawn, their time in the queue and drawing, the pictures handed over and
// their time from asking to handover, the longest queue.
struct Timing
{
    std::chrono::steady_clock::time_point since = std::chrono::steady_clock::now();
    unsigned drawn = 0u, ahead = 0u, handed = 0u;
    double queuedMs = 0.0, queuedMaxMs = 0.0, drawMs = 0.0, drawMaxMs = 0.0, handedMs = 0.0, handedMaxMs = 0.0;
    size_t queueMax = 0u;
};
Timing g_timing;

double millisecondsSince(std::chrono::steady_clock::time_point from, std::chrono::steady_clock::time_point to)
{
    return std::chrono::duration<double, std::milli>(to - from).count();
}

// Under g_jobsMutex: the line, every two seconds with work, then the sums
// started again.
void reportTiming(std::chrono::steady_clock::time_point now)
{
    if (!g_traceTiming || now - g_timing.since < std::chrono::seconds(2))
    {
        return;
    }
    if (g_timing.drawn != 0u || g_timing.handed != 0u)
    {
        std::fprintf(stderr,
                     "[typeface] timing %.1f s: %u drawn, %u of them ahead (the others queued %.1f ms mean, %.1f "
                     "most; drawing %.2f ms mean, %.2f most), %u handed over %.1f ms mean after the asking, %.1f "
                     "most; queue up to %zu\n",
                     millisecondsSince(g_timing.since, now) / 1000.0, g_timing.drawn, g_timing.ahead,
                     g_timing.drawn > g_timing.ahead ? g_timing.queuedMs / (g_timing.drawn - g_timing.ahead) : 0.0,
                     g_timing.queuedMaxMs,
                     g_timing.drawn ? g_timing.drawMs / g_timing.drawn : 0.0, g_timing.drawMaxMs, g_timing.handed,
                     g_timing.handed ? g_timing.handedMs / g_timing.handed : 0.0, g_timing.handedMaxMs,
                     g_timing.queueMax);
    }
    g_timing = Timing{};
    g_timing.since = now;
}

// The jobs, drawn by a few threads (drawer): the renderer's first, then the
// glyphs drawn ahead (drawAhead). Until a picture is made the renderer draws
// the console's glyph, so a new screen's letters changed a moment after it
// showed: with one thread, a third of a second on average and up to 0.6 s
// (93 glyphs at 4x, 7 to 11 ms each, RG_TYPEFACE_TRACE=timing, 2026-11-24).
std::mutex g_jobsMutex;
std::condition_variable g_wake;
std::deque<Job> g_queue, g_ahead;
// Queued or being drawn; and of them, those still in g_ahead.
std::unordered_set<uint64_t> g_asked, g_aheadKeys;
// Made, and kept once handed over: the renderer asks again when its copy is
// let go (its budget, a switch of the letters), and the same shape in another
// colour is the same picture. Up to kKeptBytes (some 1,800 glyphs with their
// border's margin at 8x), the least recently used going first.
std::unordered_map<uint64_t, Picture> g_ready;
size_t g_readyBytes = 0u;
uint64_t g_readyClock = 0u;
constexpr size_t kKeptBytes = size_t(64u) << 20u;
// The fonts' styles drawn ahead (drawAhead's style: the font, scale,
// version, bold draw and rows).
std::unordered_set<uint64_t> g_aheadStyles;
// Pictures drawn ahead and let go by the budget before they were ever handed
// over: made again only when asked, or past the budget each eviction would
// have every style asked draw its unused glyphs again, evicting others'.
std::unordered_set<uint64_t> g_notAhead;
// The screen shapes of the "+" pictures handed over since the renderer last
// let its copies go: one drawn for another shape asks it to (setPixelShape).
std::unordered_set<int> g_shapesHanded;
// Counts forgetPicturesLocked: a job queued before it is dropped when made.
uint64_t g_generation = 0u;
// With the timing trace: when each picture not ready was first and last
// asked for (the renderer asks again at each draw while it waits).
struct Waiting
{
    std::chrono::steady_clock::time_point first, last;
};
std::unordered_map<uint64_t, Waiting> g_waiting;
// RG_TYPEFACE_AHEAD=0 (for the timing trace's comparisons): no glyphs drawn
// ahead.
std::atomic<bool> g_drawAhead{true};

// The name card whose file a scene asked for last, until the renderer asks
// for its picture (cardRequested, lookupCard).
const NameCard *g_awaitedCard = nullptr;
void queueAwaitedCard();

// Every picture made or asked for is forgotten: what is asked again is made
// again (under g_jobsMutex).
void forgetPicturesLocked()
{
    g_queue.clear();
    g_ahead.clear();
    g_asked.clear();
    g_aheadKeys.clear();
    g_ready.clear();
    g_readyBytes = 0u;
    g_aheadStyles.clear();
    g_notAhead.clear();
    g_waiting.clear();
    g_shapesHanded.clear();
    ++g_generation;
}

// Room for `adding` bytes more within kKeptBytes: the least recently used
// pictures dropped, down to three quarters of it (under g_jobsMutex).
void keepWithinBudget(size_t adding)
{
    if (g_readyBytes + adding <= kKeptBytes)
    {
        return;
    }
    std::vector<std::pair<uint64_t, uint64_t>> byUse; // when used, key
    byUse.reserve(g_ready.size());
    for (const auto &[key, picture] : g_ready)
    {
        byUse.emplace_back(picture.used, key);
    }
    std::sort(byUse.begin(), byUse.end());
    for (const auto &[used, key] : byUse)
    {
        if (g_readyBytes + adding <= kKeptBytes / 4u * 3u)
        {
            break;
        }
        const auto found = g_ready.find(key);
        g_readyBytes -= found->second.bytes();
        if (!found->second.handed)
        {
            g_notAhead.insert(key);
        }
        g_ready.erase(found);
    }
    // Some styles lost pictures: drawn ahead again when next asked
    // (drawAhead passes over the pictures still kept, and those never shown).
    g_aheadStyles.clear();
}

// The drawings' own traces, sheets and trials draw every picture (install).
bool g_keepPictures = true;

// The key a job's picture is kept by between runs, or 0: the job's, and the
// state of the makers of the art it keeps.
uint64_t keptKey(const Job &job)
{
    if (!g_keepPictures)
    {
        return 0u;
    }
    uint64_t key = job.key;
    for (size_t i = 0; job.keep && i < std::size(g_keptArtStates); ++i)
    {
        const KeptArtState state = g_keptArtStates[i].load(std::memory_order_relaxed);
        const int now = state ? state(job.clut) : 0;
        if (now == kArtNotKept)
        {
            return 0u;
        }
        key ^= uint64_t(now) * (0x9E3779B97F4A7C15ull << i);
    }
    return key;
}

bool isKept(const Job &job)
{
    const uint64_t key = keptKey(job);
    return key != 0u && rg::pictureCache::has(rg::pictureCache::Maker::Letters, key);
}

// A word's box made to be handed over with its whole picture (Picture::screen).
void putOnScreen(Picture &picture, const Job &job, std::vector<uint8_t> screen)
{
    if (job.screenWidth && !picture.rgba.empty() && picture.width == uint32_t(job.regionWidth) * job.scale &&
        picture.height == uint32_t(job.regionHeight) * job.scale &&
        screen.size() == size_t(job.screenWidth) * job.screenHeight * 4u)
    {
        picture.screen = std::move(screen);
        picture.screenWidth = job.screenWidth;
        picture.screenHeight = job.screenHeight;
        picture.screenX = job.screenX;
        picture.screenY = job.screenY;
        picture.scale = job.scale;
    }
}

// Under g_jobsMutex.
std::unordered_map<uint64_t, Picture>::iterator makeReady(uint64_t key, Picture &&picture)
{
    keepWithinBudget(picture.bytes());
    picture.used = ++g_readyClock;
    const auto at = g_ready.try_emplace(key).first;
    g_readyBytes -= at->second.bytes();
    g_readyBytes += picture.bytes();
    at->second = std::move(picture);
    return at;
}

void forgetPictures()
{
    std::lock_guard<std::mutex> lock(g_jobsMutex);
    forgetPicturesLocked();
    queueAwaitedCard();
}

void refreshPictures()
{
    // Cleared first: a "+" handed between the two is let go too, and at
    // worst asks one refresh more of a later shape change.
    {
        std::lock_guard<std::mutex> lock(g_jobsMutex);
        g_shapesHanded.clear();
    }
    rg::texturePack::refresh();
}

// The drawer's thread and the sheets' open the typefaces.
std::mutex g_typefacesMutex;

Typeface *typefaceFor(const char *file)
{
    std::lock_guard<std::mutex> lock(g_typefacesMutex);
    for (Typeface &face : g_typefaces)
    {
        if (std::strcmp(face.file, file) != 0)
        {
            continue;
        }
        if (!face.tried)
        {
            face.tried = true;
            const int start = stbtt_GetFontOffsetForIndex(face.data, 0);
            face.ready = start >= 0 && stbtt_InitFont(&face.info, face.data, start) != 0;
            if (!face.ready)
            {
                std::fprintf(stderr, "[rg] typeface letters: %s did not open\n", face.file);
            }
        }
        return face.ready ? &face : nullptr;
    }
    return nullptr;
}

// Along one axis (alongY: down the columns), each texel takes the largest
// (keepLeast: the smallest) value within `radius` texels of it, by a running
// window whatever the radius. Across then down, it is the rectangular pen the
// fit grew strokes with (a square one in the evenly scaled render).
void spread(std::vector<uint8_t> &image, int width, int height, bool alongY, int radius, bool keepLeast)
{
    if (radius <= 0)
    {
        return;
    }
    // A pen of a few pixels (a word's growth, over a canvas of millions): the
    // window's pixels compared a whole row at a time.
    if (radius <= 16)
    {
        const std::vector<uint8_t> source = image;
        for (int y = 0; y < height; ++y)
        {
            uint8_t *to = image.data() + size_t(y) * width;
            for (int t = -radius; t <= radius; ++t)
            {
                if (alongY && (y + t < 0 || y + t >= height))
                {
                    continue;
                }
                const uint8_t *from = source.data() + size_t(alongY ? y + t : y) * width;
                const int shift = alongY ? 0 : t, first = std::max(0, -shift), end = std::min(width, width - shift);
                if (keepLeast)
                {
                    for (int x = first; x < end; ++x)
                    {
                        to[x] = std::min(to[x], from[x + shift]);
                    }
                }
                else
                {
                    for (int x = first; x < end; ++x)
                    {
                        to[x] = std::max(to[x], from[x + shift]);
                    }
                }
            }
        }
        return;
    }
    const int lines = alongY ? width : height, length = alongY ? height : width;
    const size_t step = alongY ? size_t(width) : 1u, stride = alongY ? 1u : size_t(width);
    std::vector<uint8_t> line(static_cast<size_t>(length));
    std::deque<int> window; // indices into line, their values from best to worst
    for (int n = 0; n < lines; ++n)
    {
        uint8_t *start = image.data() + size_t(n) * stride;
        for (int i = 0; i < length; ++i)
        {
            line[size_t(i)] = start[size_t(i) * step];
        }
        window.clear();
        int next = 0;
        for (int i = 0; i < length; ++i)
        {
            for (; next <= std::min(length - 1, i + radius); ++next)
            {
                const uint8_t value = line[size_t(next)];
                while (!window.empty() &&
                       (keepLeast ? value <= line[size_t(window.back())] : value >= line[size_t(window.back())]))
                {
                    window.pop_back();
                }
                window.push_back(next);
            }
            while (window.front() < i - radius)
            {
                window.pop_front();
            }
            start[size_t(i) * step] = line[size_t(window.front())];
        }
    }
}

// The width of a glyph's strokes across, in render pixels: the median of its
// rows' runs of ink at least half covered; alongY, their height down: the
// median of its columns' runs in the rows from `from` on.
int strokeWidth(const std::vector<uint8_t> &image, int width, int height, bool alongY = false, int from = 0)
{
    std::vector<int> runs;
    const int lines = alongY ? width : height, length = alongY ? height : width;
    for (int n = 0; n < lines; ++n)
    {
        int run = 0;
        for (int i = alongY ? std::max(0, from) : 0; i <= length; ++i)
        {
            if (i < length && image[alongY ? size_t(i) * width + n : size_t(n) * width + i] >= 128u)
            {
                ++run;
            }
            else if (run > 0)
            {
                runs.push_back(run);
                run = 0;
            }
        }
    }
    if (runs.empty())
    {
        return 0;
    }
    std::nth_element(runs.begin(), runs.begin() + runs.size() / 2u, runs.end());
    return runs[runs.size() / 2u];
}

// A box filter from `from` texels down to `to`: each output texel's first
// source texel and the share of each source texel it covers.
struct Taps
{
    int first;
    std::vector<float> weights;
};
std::vector<Taps> boxTaps(int from, int to)
{
    const double span = double(from) / to;
    std::vector<Taps> taps(static_cast<size_t>(to));
    for (int o = 0; o < to; ++o)
    {
        const double a = o * span, b = a + span;
        taps[size_t(o)].first = int(std::floor(a));
        for (int s = int(std::floor(a)); s < std::min(from, int(std::ceil(b))); ++s)
        {
            taps[size_t(o)].weights.push_back(float((std::min(b, double(s + 1)) - std::max(a, double(s))) / span));
        }
    }
    return taps;
}

// The lines [from, to) of an image along y (rows) or x (columns), squeezed
// toward `pivot` by `factor` (below 1): the line at pivot + d takes what lay
// from pivot + d / factor to pivot + (d + 1) / factor, each source line by
// its share. The other lines stay.
void squeeze(std::vector<uint8_t> &image, int width, int height, bool alongY, double pivot, double factor, int from,
             int to)
{
    const std::vector<uint8_t> source = image;
    const int lines = alongY ? height : width, across = alongY ? width : height;
    auto at = [&](int line, int i) -> size_t {
        return alongY ? size_t(line) * width + i : size_t(i) * width + line;
    };
    for (int line = std::max(from, 0); line < std::min(to, lines); ++line)
    {
        const double start = pivot + (line - pivot) / factor, end = pivot + (line + 1 - pivot) / factor;
        for (int i = 0; i < across; ++i)
        {
            double sum = 0.0;
            for (int s = std::max(0, int(std::floor(start))); s < std::min(lines, int(std::ceil(end))); ++s)
            {
                sum += (std::min(end, double(s + 1)) - std::max(start, double(s))) * source[at(s, i)];
            }
            image[at(line, i)] = static_cast<uint8_t>(std::min(255.0, sum * factor + 0.5));
        }
    }
}

// A glyph's bitmap stretched (factor above 1) or squeezed across about its
// ink centre, in room made each side first; then `back` render pixels taken
// off each side of its strokes (stretched) or put back on (squeezed), so they
// keep their width. The ink's columns found again, and its place on the
// canvas (`left`) kept. False when no ink is left.
bool scaleAcross(std::vector<uint8_t> &bitmap, int &gw, int gh, int &inkLeft, int &inkRight, int &left,
                 double factor, int back, int r)
{
    const double inkWidth = inkRight + 1 - inkLeft;
    const int extra = int(std::ceil(std::max(0.0, inkWidth * (factor - 1.0)) / 2.0)) + r;
    std::vector<uint8_t> wider(size_t(gw + 2 * extra) * gh, 0u);
    for (int y = 0; y < gh; ++y)
    {
        std::copy_n(bitmap.begin() + size_t(y) * gw, gw, wider.begin() + size_t(y) * (gw + 2 * extra) + extra);
    }
    bitmap = std::move(wider);
    gw += 2 * extra;
    inkLeft += extra;
    inkRight += extra;
    squeeze(bitmap, gw, gh, false, (inkLeft + inkRight + 1) * 0.5, factor, 0, gw);
    spread(bitmap, gw, gh, false, back, factor > 1.0);
    inkLeft = gw, inkRight = -1;
    for (int y = 0; y < gh; ++y)
    {
        for (int x = 0; x < gw; ++x)
        {
            if (bitmap[size_t(y) * gw + x])
            {
                inkLeft = std::min(inkLeft, x);
                inkRight = std::max(inkRight, x);
            }
        }
    }
    if (inkRight < 0)
    {
        return false;
    }
    left -= extra;
    return true;
}

// The squared distance of each texel of a line to the nearest of `f`'s
// zeros (f holds 0 or kFar), by the lower envelope of parabolas
// (Felzenszwalb and Huttenlocher's distance transform).
constexpr float kFar = 1e20f;
void distanceLine(const float *f, int n, float *d, int *v, float *z)
{
    int k = 0;
    v[0] = 0;
    z[0] = -kFar;
    z[1] = kFar;
    for (int q = 1; q < n; ++q)
    {
        float s = ((f[q] + float(q) * q) - (f[v[k]] + float(v[k]) * v[k])) / (2.0f * (q - v[k]));
        while (s <= z[k])
        {
            --k;
            s = ((f[q] + float(q) * q) - (f[v[k]] + float(v[k]) * v[k])) / (2.0f * (q - v[k]));
        }
        ++k;
        v[k] = q;
        z[k] = s;
        z[k + 1] = kFar;
    }
    k = 0;
    for (int q = 0; q < n; ++q)
    {
        while (z[k + 1] < q)
        {
            ++k;
        }
        d[q] = float(q - v[k]) * (q - v[k]) + f[v[k]];
    }
}

// The glyph ringed: every texel within `radius` of its half-covered shape
// covered, the ring's edge smoothed over a texel.
void ring(std::vector<uint8_t> &image, int width, int height, float radius)
{
    // Down the columns a row at a time (over a banner's canvas of millions, a
    // column at a time took most of the drawing), then across the rows.
    std::vector<float> distance(image.size());
    const size_t columns = size_t(width);
    constexpr float kNone = 1e9f;
    for (size_t i = 0; i < image.size(); ++i)
    {
        const float above = i < columns ? kNone : distance[i - columns] + 1.0f;
        distance[i] = image[i] >= 128u ? 0.0f : above;
    }
    for (size_t i = image.size(); i-- > 0u;)
    {
        const float below = i + columns < image.size() ? distance[i + columns] : kNone;
        distance[i] = std::min(distance[i], below + 1.0f);
    }
    for (float &d : distance)
    {
        d = d >= kNone ? kFar : d * d;
    }
    std::vector<float> f(columns), d(columns), z(columns + 1u);
    std::vector<int> v(columns);
    for (int y = 0; y < height; ++y)
    {
        float *line = distance.data() + size_t(y) * width;
        std::copy(line, line + width, f.begin());
        distanceLine(f.data(), width, d.data(), v.data(), z.data());
        std::copy(d.begin(), d.begin() + width, line);
    }
    for (size_t i = 0; i < image.size(); ++i)
    {
        const float cover = std::clamp(radius + 0.5f - std::sqrt(distance[i]), 0.0f, 1.0f);
        image[i] = std::max(image[i], static_cast<uint8_t>(cover * 255.0f + 0.5f));
    }
}

// The glyph swept `length` texels back up and left: each texel takes the
// most covered of those from it to `length` down and right of it.
void sweep(std::vector<uint8_t> &image, int width, int height, int length)
{
    const std::vector<uint8_t> source = image;
    for (int t = 1; t <= length; ++t)
    {
        for (int y = 0; y + t < height; ++y)
        {
            const uint8_t *from = source.data() + size_t(y + t) * width + t;
            uint8_t *to = image.data() + size_t(y) * width;
            for (int x = 0; x + t < width; ++x)
            {
                to[x] = std::max(to[x], from[x]);
            }
        }
    }
}

// A texel of a light glow (PieceWord::halo), or one between it and the letters'
// dark edge: see-through and of no colour, as tools/typeface/pieces.py's
// halo_texel tells it. From kHaloLight up it is the glow's own.
constexpr uint8_t kHaloLight = 0xE0u;
bool haloTexel(const uint8_t *t)
{
    return t[3] != 0u && t[3] <= 0x60u && 3u * t[0] + 6u * t[1] + t[2] >= 900u &&
           std::max({t[0], t[1], t[2]}) - std::min({t[0], t[1], t[2]}) < 48;
}

// A word's glow (the briefing's "Story": a wide soft patch of blue behind the
// whole word, no shadow of its letters): the alpha of its clear texels a
// texel of the piece, the letters' texels (opaque, or dark or light where the
// glow is of one middle colour) filled in from the glow around them, then
// smoothed once. Of a light glow (`halo`) only the light texels are taken: the
// greyer ones beside the letters are part their edge.
std::vector<uint8_t> wordGlow(const uint8_t *rgba, uint32_t width, uint32_t height, bool halo = false)
{
    const size_t count = size_t(width) * height;
    std::vector<float> value(count, 0.0f);
    std::vector<uint8_t> known(count, 0u);
    for (size_t i = 0; i < count; ++i)
    {
        const uint8_t *t = rgba + i * 4u;
        // Clear, or the glow's blue itself where it is thick (inside the o).
        if (halo ? t[3] == 0u || (haloTexel(t) && t[1] >= kHaloLight)
                 : t[3] < 0x30u || (int(t[2]) > int(t[0]) + 60 && int(t[2]) > int(t[1]) + 30))
        {
            value[i] = float(t[3]);
            known[i] = 1u;
        }
    }
    for (int pass = 0; pass < 64; ++pass)
    {
        std::vector<uint8_t> next = known;
        std::vector<float> filled = value;
        bool left = false;
        for (uint32_t y = 0; y < height; ++y)
        {
            for (uint32_t x = 0; x < width; ++x)
            {
                const size_t i = size_t(y) * width + x;
                if (known[i])
                {
                    continue;
                }
                float sum = 0.0f;
                int n = 0;
                const auto take = [&](uint32_t ax, uint32_t ay) {
                    const size_t j = size_t(ay) * width + ax;
                    if (known[j])
                    {
                        sum += value[j];
                        ++n;
                    }
                };
                if (x > 0u) take(x - 1u, y);
                if (x + 1u < width) take(x + 1u, y);
                if (y > 0u) take(x, y - 1u);
                if (y + 1u < height) take(x, y + 1u);
                if (n)
                {
                    filled[i] = sum / float(n);
                    next[i] = 1u;
                }
                else
                {
                    left = true;
                }
            }
        }
        value.swap(filled);
        known.swap(next);
        if (!left)
        {
            break;
        }
    }
    std::vector<uint8_t> out(count, 0u);
    for (uint32_t y = 0; y < height; ++y)
    {
        for (uint32_t x = 0; x < width; ++x)
        {
            float sum = 0.0f;
            int n = 0;
            for (int dy = -1; dy <= 1; ++dy)
            {
                for (int dx = -1; dx <= 1; ++dx)
                {
                    const int ax = int(x) + dx, ay = int(y) + dy;
                    if (ax >= 0 && ay >= 0 && ax < int(width) && ay < int(height))
                    {
                        sum += value[size_t(ay) * width + ax];
                        ++n;
                    }
                }
            }
            out[size_t(y) * width + x] = static_cast<uint8_t>(std::min(128.0f, sum / float(n) + 0.5f));
        }
    }
    return out;
}

// A coverage (ow x oh) blurred by a Gaussian of `sigma` pixels.
std::vector<float> blurred(const std::vector<float> &cover, int ow, int oh, float sigma)
{
    const int radius = int(std::ceil(sigma * 3.0f));
    std::vector<float> kernel(size_t(2 * radius + 1));
    float total = 0.0f;
    for (int k = -radius; k <= radius; ++k)
    {
        kernel[size_t(k + radius)] = std::exp(-0.5f * float(k * k) / (sigma * sigma));
        total += kernel[size_t(k + radius)];
    }
    for (float &k : kernel)
    {
        k /= total;
    }
    // Each tap over the whole row at once, in the kernel's order: the sums are
    // a pixel-by-pixel loop's, and the compiler takes several pixels a step
    // (a name card at 8x, 3000 pixels wide: 340 ms the other way round).
    std::vector<float> across(cover.size(), 0.0f), down(cover.size(), 0.0f);
    for (int y = 0; y < oh; ++y)
    {
        const float *from = cover.data() + size_t(y) * ow;
        float *to = across.data() + size_t(y) * ow;
        for (int k = -radius; k <= radius; ++k)
        {
            const float weight = kernel[size_t(k + radius)];
            for (int x = std::max(0, -k), end = std::min(ow, ow - k); x < end; ++x)
            {
                to[x] += weight * from[x + k];
            }
        }
    }
    for (int y = 0; y < oh; ++y)
    {
        float *to = down.data() + size_t(y) * ow;
        for (int k = std::max(-radius, -y), last = std::min(radius, oh - 1 - y); k <= last; ++k)
        {
            const float weight = kernel[size_t(k + radius)];
            const float *from = across.data() + size_t(y + k) * ow;
            for (int x = 0; x < ow; ++x)
            {
                to[x] += weight * from[x];
            }
        }
    }
    return down;
}

// The distance from each pixel to the nearest one where `inside` is `to`,
// pixels between their centres: down the columns, then across the rows.
std::vector<float> distanceTo(const std::vector<uint8_t> &inside, int width, int height, uint8_t to)
{
    const float far = float(width + height);
    const size_t columns = size_t(width);
    std::vector<float> out(inside.size());
    for (size_t i = 0; i < out.size(); ++i)
    {
        const float above = i < columns ? far : out[i - columns] + 1.0f;
        out[i] = inside[i] == to ? 0.0f : std::min(far, above);
    }
    for (size_t i = out.size() - columns; i-- > 0u;)
    {
        out[i] = std::min(out[i], out[i + columns] + 1.0f);
    }
    // (distanceLine's envelope, in doubles: over the thousands of samples of a
    // banner's row, a float's squares lose the crossings.)
    std::vector<double> square(columns), from(columns + 1u);
    std::vector<int> at(columns);
    for (int y = 0; y < height; ++y)
    {
        float *line = out.data() + size_t(y) * columns;
        for (size_t x = 0; x < columns; ++x)
        {
            square[x] = double(line[x]) * line[x];
        }
        const auto cross = [&](int x, int v) {
            return (square[size_t(x)] + double(x) * x - square[size_t(v)] - double(v) * v) / (2.0 * (x - v));
        };
        size_t last = 0;
        at[0] = 0;
        from[0] = -1e20;
        for (int x = 1; x < width; ++x)
        {
            double s = cross(x, at[last]);
            while (s <= from[last])
            {
                s = cross(x, at[--last]);
            }
            at[++last] = x;
            from[last] = s;
        }
        from[last + 1u] = 1e20;
        for (int x = 0, k = 0; x < width; ++x)
        {
            while (from[size_t(k) + 1u] < x)
            {
                ++k;
            }
            const double dx = x - at[size_t(k)];
            line[x] = float(std::sqrt(dx * dx + square[size_t(at[size_t(k)])]));
        }
    }
    return out;
}

// A word's letters in relief (PieceWord::relief) at the picture's scale: the
// light on them, 1 on their faces, and the cover of a dark edge that fades
// away from them, 0-255. Their sides are a bevel of one width along every
// edge, those the light falls toward in one darker tone and the others as
// light as the faces, or nearer white (PieceWord::reliefShine, 0-1 here).
struct Relief
{
    std::vector<float> light, edge, shine;
};
Relief reliefOf(const std::vector<uint8_t> &canvas, int width, int left, int top, int across, int down, int ow, int oh,
                const PieceWord &word, uint32_t scale)
{
    // Worked out at `fine` samples a picture pixel each way, eight or more a
    // cell pixel, and averaged; the distances at twice that, so a slanted
    // side's steps are finer than its blur.
    const int fine = std::max(1, int((8u + scale - 1u) / scale)), w = ow * fine, h = oh * fine;
    const float unit = float(scale) * float(fine);
    std::vector<uint8_t> inside(size_t(w) * h * 4u);
    for (int y = 0; y < 2 * h; ++y)
    {
        const uint8_t *line = canvas.data() + size_t(top + int((y + 0.5) * down / (2 * h))) * width + left;
        for (int x = 0; x < 2 * w; ++x)
        {
            inside[size_t(y) * 2u * w + x] = line[int((x + 0.5) * across / (2 * w))] >= 128u ? 1u : 0u;
        }
    }
    // Above 0 inside the letters, below outside, in samples from the edge.
    std::vector<float> signedDepth(size_t(w) * h);
    {
        const std::vector<float> in = distanceTo(inside, 2 * w, 2 * h, 0u), out = distanceTo(inside, 2 * w, 2 * h, 1u);
        for (size_t i = 0; i < inside.size(); ++i)
        {
            const size_t y = i / (2u * w), x = i % (2u * w);
            const float one = in[i] > 0.0f ? in[i] - 0.5f : 0.5f - out[i];
            signedDepth[y / 2u * w + x / 2u] += one / 8.0f;
        }
    }
    const std::vector<float> height = blurred(signedDepth, w, h, kReliefBlur * unit);
    const float fallX = std::cos(kReliefFall * 3.14159265f / 180.0f), fallY = std::sin(kReliefFall * 3.14159265f / 180.0f);
    Relief out;
    out.light.assign(size_t(ow) * oh, 1.0f);
    out.edge.assign(size_t(ow) * oh, 0.0f);
    out.shine.assign(size_t(ow) * oh, 0.0f);
    for (int y = 0; y < oh; ++y)
    {
        for (int x = 0; x < ow; ++x)
        {
            // (A pixel barely covered, all its samples outside, takes the
            // light beside it from them.)
            float dark = 0.0f, edge = 0.0f, shine = 0.0f, weights = 0.0f;
            for (int n = 0; n < fine * fine; ++n)
            {
                const int fx = x * fine + n % fine, fy = y * fine + n / fine;
                const size_t i = size_t(fy) * w + fx;
                const float depth = signedDepth[i], weight = depth > 0.0f ? 1.0f : 0.001f;
                const size_t l = fx > 0 ? i - 1u : i, r = fx + 1 < w ? i + 1u : i;
                const size_t u = fy > 0 ? i - size_t(w) : i, d = fy + 1 < h ? i + size_t(w) : i;
                const float toward = ((height[l] - height[r]) * fallX + (height[u] - height[d]) * fallY) * 0.5f;
                const float side = std::clamp(word.relief + 0.5f - depth / unit, 0.0f, 1.0f);
                dark += weight * side * std::clamp((toward + 0.3f) / 0.8f, 0.0f, 1.0f);
                shine += weight * side * std::clamp((-toward - 0.1f) / 0.6f, 0.0f, 1.0f);
                weights += weight;
                edge += std::clamp((kReliefEdgeTo + depth / unit) / (kReliefEdgeTo - kReliefEdgeFrom), 0.0f, 1.0f);
            }
            const size_t o = size_t(y) * ow + x;
            out.light[o] = 1.0f - word.reliefShade * dark / weights;
            out.edge[o] = 255.0f * edge / float(fine * fine);
            out.shine[o] = word.reliefShine * shine / weights;
        }
    }
    return out;
}

// A shadowed word's shadow at the picture's scale: its core (coverage
// 0-255, ow x oh) blurred by a Gaussian, moved down and right and faded,
// 0-255, as tools/typeface/pieces.py's shadow_core fitted it.
std::vector<float> softShadow(const std::vector<float> &cover, int ow, int oh, const PieceWord &word,
                              uint32_t scale)
{
    const std::vector<float> down = blurred(cover, ow, oh, std::max(0.3f, word.shadowSigma * float(scale)));
    const int dx = int(word.shadowX) * int(scale), dy = int(word.shadowY) * int(scale);
    std::vector<float> out(cover.size(), 0.0f);
    for (int y = dy; y < oh; ++y)
    {
        for (int x = dx; x < ow; ++x)
        {
            out[size_t(y) * ow + x] = std::min(255.0f, down[size_t(y - dy) * ow + x - dx] * word.shadowStrength);
        }
    }
    return out;
}

// The glyph at `scale` host pixels a cell pixel, as the fit placed it: drawn
// at kRender pixels a cell pixel, grown, and averaged down (or its border or
// shadow, with their margin; or a word, its glyphs drawn together, its box
// as the cell).
Picture draw(const Job &job)
{
    Picture picture;
    const TypefaceFont &font = *job.font;
    // A word is drawn over its whole piece (its edge may reach past the
    // console word's box into the clear around it): its baseline, a row of
    // its box, moved down to the box's place.
    const TypefaceGlyph wordGlyph{' ', 0u, job.word ? job.word->shift : 0.0f, float(job.offsetY)};
    const TypefaceGlyph &glyph = job.word ? wordGlyph : font.glyphs[job.glyph];
    Typeface *face = typefaceFor(font.file);
    if (!face)
    {
        return picture;
    }
    const int r = kRender;
    // The pen, in render pixels across and down: the fit's steps of growth
    // (and the bold draw's), each penX and penY eighths of a cell pixel.
    const int steps = font.grow + (job.bold ? font.bolder : 0) + (job.overBlack ? font.overBlack : 0);
    const int growX = int(std::lround(steps * font.penX * r / 8.0f));
    const int growY = int(std::lround(steps * font.penY * r / 8.0f));
    const float scaleX = stbtt_ScaleForMappingEmToPixels(&face->info, font.emX * float(r));
    const float scaleY = stbtt_ScaleForMappingEmToPixels(&face->info, font.emY * float(r));
    // The glyphs drawn, each at its pen position (cell pixels; one at 0 for
    // a letter), on one baseline: the bitmap spans them all, its top row
    // `by0` render pixels from the baseline.
    std::vector<std::pair<int, int>> drawn; // glyph, render pixels across
    if (job.word)
    {
        for (size_t i = 0; i < job.word->count; ++i)
        {
            drawn.emplace_back(int(job.word->glyphs[i].glyph), int(std::lround(job.word->glyphs[i].pen * float(r))));
        }
    }
    else
    {
        drawn.emplace_back(glyph.glyph, 0);
    }
    int minX = INT32_MAX, minY = INT32_MAX, maxX = INT32_MIN, maxY = INT32_MIN;
    for (const auto &[index, at] : drawn)
    {
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetGlyphBitmapBox(&face->info, index, scaleX, scaleY, &x0, &y0, &x1, &y1);
        if (x1 > x0 && y1 > y0)
        {
            minX = std::min(minX, at + x0), maxX = std::max(maxX, at + x1);
            minY = std::min(minY, y0), maxY = std::max(maxY, y1);
        }
    }
    if (maxX <= minX || maxY <= minY)
    {
        return picture;
    }
    int gw = maxX - minX, gh = maxY - minY, by0 = minY;
    std::vector<uint8_t> bitmap(size_t(gw) * gh, 0u);
    std::vector<uint8_t> one;
    for (const auto &[index, at] : drawn)
    {
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetGlyphBitmapBox(&face->info, index, scaleX, scaleY, &x0, &y0, &x1, &y1);
        const int w = x1 - x0, h = y1 - y0;
        if (w <= 0 || h <= 0)
        {
            continue;
        }
        one.assign(size_t(w) * h, 0u);
        stbtt_MakeGlyphBitmap(&face->info, one.data(), w, h, w, scaleX, scaleY, index);
        for (int y = 0; y < h; ++y)
        {
            uint8_t *to = bitmap.data() + size_t(y + y0 - minY) * gw + (at + x0 - minX);
            for (int x = 0; x < w; ++x)
            {
                to[x] = std::max(to[x], one[size_t(y) * w + x]);
            }
        }
    }
    if (glyph.gap > 0.0f)
    {
        // The rows below the middle of the widest clear band between the
        // sign's parts moved down by the gap, those above it up by half, so
        // its centre stays.
        std::vector<bool> inked(static_cast<size_t>(gh), false);
        for (int y = 0; y < gh; ++y)
        {
            for (int x = 0; x < gw && !inked[size_t(y)]; ++x)
            {
                inked[size_t(y)] = bitmap[size_t(y) * gw + x] != 0u;
            }
        }
        int split = -1, widest = 0;
        for (int y = 0; y < gh;)
        {
            if (inked[size_t(y)])
            {
                ++y;
                continue;
            }
            int end = y;
            while (end < gh && !inked[size_t(end)])
            {
                ++end;
            }
            if (y > 0 && end < gh && end - y > widest)
            {
                widest = end - y, split = (y + end) / 2;
            }
            y = end;
        }
        const int add = int(std::lround(glyph.gap * float(r)));
        if (split > 0 && add > 0)
        {
            std::vector<uint8_t> opened(size_t(gw) * (gh + add), 0u);
            std::copy(bitmap.begin(), bitmap.begin() + size_t(split) * gw, opened.begin());
            std::copy(bitmap.begin() + size_t(split) * gw, bitmap.end(), opened.begin() + size_t(split + add) * gw);
            bitmap = std::move(opened);
            gh += add;
            by0 -= add / 2;
        }
    }
    if (font.slant != 0.0f)
    {
        // Leant: each row moved across by the slant times its height above
        // the baseline (row -by0), split between the two pixels it falls on.
        const int base = -by0;
        const int extra = int(std::ceil(std::abs(font.slant) * float(std::max(base, gh - base)))) + 1;
        const int wide = gw + 2 * extra;
        std::vector<float> leant(size_t(wide) * gh, 0.0f);
        for (int y = 0; y < gh; ++y)
        {
            const float shift = font.slant * float(base - y) + float(extra);
            const int whole = int(std::floor(shift));
            const float part = shift - float(whole);
            for (int x = 0; x < gw; ++x)
            {
                const float value = bitmap[size_t(y) * gw + x];
                const int to = x + whole;
                if (value == 0.0f || to < 0 || to + 1 >= wide)
                {
                    continue;
                }
                leant[size_t(y) * wide + to] += value * (1.0f - part);
                leant[size_t(y) * wide + to + 1] += value * part;
            }
        }
        bitmap.assign(size_t(wide) * gh, 0u);
        for (size_t i = 0; i < bitmap.size(); ++i)
        {
            bitmap[i] = static_cast<uint8_t>(std::min(255.0f, leant[i] + 0.5f));
        }
        gw = wide;
    }
    int inkLeft = gw, inkRight = -1, inkTop = gh, inkEnd = 0;
    for (int y = 0; y < gh; ++y)
    {
        for (int x = 0; x < gw; ++x)
        {
            if (bitmap[size_t(y) * gw + x])
            {
                inkLeft = std::min(inkLeft, x);
                inkRight = std::max(inkRight, x);
                inkTop = std::min(inkTop, y);
                inkEnd = y + 1;
            }
        }
    }
    if (inkRight < 0)
    {
        return picture;
    }
    // The cell at r, with room for the pen past its edges, and for a border
    // or shadow version its margin; the cell's corner at (offX, offY).
    const int marginX = std::abs(growX), marginY = std::abs(growY);
    const int pad = job.version == Version::Glyph ? 0 : int(dq8::gfx::kRegionBorderMargin) * r;
    const int offX = marginX + pad, offY = marginY + pad;
    // The picture's texels: the font's cell (a row short for the names over
    // heads), or the size a piece's draw samples (its cell, up to two texels
    // narrower or one wider, a row less or more; a word's whole piece).
    const uint32_t outW = job.regionWidth ? job.regionWidth : font.cellWidth;
    const uint32_t outH = job.regionHeight ? job.regionHeight : font.cellHeight;
    const int cw = int(std::max(font.cellWidth, outW)) * r, ch = int(std::max(font.cellHeight, outH)) * r;
    const int width = cw + 2 * offX, height = ch + 2 * offY;
    std::vector<uint8_t> canvas(size_t(width) * height, 0u);
    // The ink centre on the console glyph's (and the table's shift), the
    // baseline on the table's row (and the sign's lift).
    int left =
        int(std::lround((job.ink.centre() + glyph.shift) * float(r) - (inkLeft + inkRight + 1) * 0.5f)) + offX;
    int top = int(std::lround((font.baseline + glyph.lift - float(job.spriteTop)) * float(r))) + by0 + offY;
    // What reaches past the console glyph is brought in, so nothing is cut
    // flat at the cell's edge and nothing runs into the next letter (in
    // bitmap rows and columns; canvas = bitmap + left or top):
    // - a descender longer than the console's (the typeface's g, j, p, q, y)
    //   ends where the console's does, the rows below the baseline squeezed,
    //   as the console's short descenders are;
    // - a glyph past the console's ink by more than half a pixel a side, or
    //   past the cell's last shown column, is moved back inside when it is
    //   no wider than that room; one wider (the W) is centred in the room
    //   and narrowed to it, its strokes keeping their width (narrowed where
    //   the fit's shift put it, the W came out a pixel off, a gap after it);
    // - one past the cell's top (the tall signs: / [ ] { }) has the rows
    //   above the baseline squeezed down to it.
    // Half a pixel past the console's ink is let be (a round letter's
    // overshoot); the console's ascenders are lower than the typeface's, and
    // those are let be too.
    const int baseRow = -by0;
    // A glyph's last row is never shown, as its last column (below): drawn a
    // row short (the names over heads), the console's descenders reach it,
    // and the typeface's end a row above, with no overshoot let be. The name
    // font is drawn so over heads while its edge's copies take whole cells:
    // its descenders end there in every draw, so the glyph, its edge and its
    // shadow agree (an edge ringing a longer g left a black band below it).
    const uint32_t shownEnd = job.piece                ? 0u
                              : &font == &kNameFont || &font == &kNameEurFont ? font.cellHeight - 2u
                              : job.ink.bottom >= outH ? outH - 1u
                                                       : 0u;
    const bool lastRow = shownEnd != 0u && job.ink.bottom > shownEnd;
    const int endRow = int(lastRow ? shownEnd : job.ink.bottom) * r + offY - top;
    // (A word over a rule has the console's tails cut by its window's end: ours
    // cross the rule as those do, drawer.)
    const bool crosses = job.word && job.word->ruled;
    if (!crosses && baseRow >= 0 && inkEnd > endRow + (lastRow ? 0 : r / 2) && endRow > baseRow + 1)
    {
        // The whole glyph squeezed from its top, as the console's pixel fonts
        // draw a descender letter's bowl shorter than the others' (the names'
        // g ends its bowl two rows above the a's): the top stays on the
        // letters', and the bowl, the gap and the tail keep their proportions
        // (squeezed below the baseline alone, the names' tail touched the
        // bowl). Its strokes across are then widened back by what the
        // squeeze took, as the narrowed W's: squeezed a little further first,
        // so it still ends at endRow. A word (a whole word is one glyph here)
        // has only its rows below the baseline squeezed, its letters' tops
        // and bottoms staying on the console word's.
        const int from = job.word ? baseRow : inkTop;
        const double room = endRow - from, depth = inkEnd - from;
        const double stroke = std::min(double(strokeWidth(bitmap, gw, gh, true, from)), room / 2.0);
        const double factor = (room - stroke / 2.0) / (depth - stroke / 2.0);
        squeeze(bitmap, gw, gh, true, from, factor, from, gh);
        // Widened from the squeezed rows only: a word's letters above its
        // baseline would otherwise reach down past it.
        std::vector<uint8_t> thick = bitmap;
        std::fill(thick.begin(), thick.begin() + size_t(from) * gw, uint8_t(0));
        spread(thick, gw, gh, true, int(std::lround(stroke * (1.0 - factor) / 2.0)), false);
        std::copy(thick.begin() + size_t(from) * gw, thick.end(), bitmap.begin() + size_t(from) * gw);
    }
    // The cell's last column is never shown (a glyph's sprite spans a texel
    // past its pixels, and the backend clears that one in the picture): the
    // right edge is the column before it, the stroke's growth inside it. A
    // word's piece is clear around the word: its edges are the console
    // word's ink, the growth inside them too.
    double leftLimit = std::max(0.0, job.ink.left - 0.5) * r + (job.word ? std::max(0, growX) : 0) + offX;
    double rightLimit =
        (job.word ? (job.ink.right + 0.5) * r - std::max(0, growX)
                  : std::min((double(std::min(font.cellWidth, outW)) - 1.0) * r - std::max(0, growX),
                             (job.ink.right + 0.5) * r)) +
        offX;
    if (job.piece && !job.word)
    {
        // A digit's or a menu letter's dark edge, a cell pixel wide, is shown
        // whole where the console's is: the glyph stays a pixel short of the
        // columns shown (half its edge fell on the column never shown: the
        // right of FILE 09's 9), or on the console's ink where that is nearer.
        const double shown = double(std::min(font.cellWidth, outW)) - 1.0;
        // (Not at a widened font's slash's left: kSlashLeft puts it there, out
        // of the next digit's edge.)
        if (font.widen == 0 || glyph.character != '/')
        {
            leftLimit = std::max(leftLimit, std::min(double(job.ink.left), 1.0) * r + std::max(0, growX) + offX);
        }
        rightLimit =
            std::min(rightLimit, std::max(double(job.ink.right), shown - 1.0) * r - std::max(0, growX) + offX);
    }
    const double room = rightLimit - leftLimit;
    if (job.shapeStep != 0)
    {
        // The "+" (g_shapeStep): its ink as wide as it is tall once shown,
        // each with the growth both ways (below), stretched or squeezed
        // across about its ink centre, its stem with it (scaled with the
        // arms, it keeps to the bar on the screen what it has in the font).
        // The table's shift stays: it puts the stem on the console's.
        const double shape = double(job.shapeStep) / kShapeSteps;
        const double inkWidth = inkRight + 1 - inkLeft;
        double wanted = std::max(double(r), double(inkEnd - inkTop + 2 * growY) / shape - 2.0 * growX);
        if (room > double(r) && wanted > room)
        {
            // Wider than its room (a pixel shown narrow: Stretch in a window
            // near square), it is as wide as the room and as much shorter,
            // squeezed down about its bar: narrowed across alone, by the
            // room's fit below, it stood taller than wide.
            const double height = inkEnd - inkTop;
            const double fits = std::max(double(r), (room + 2.0 * growX) * shape - 2.0 * growY);
            if (fits < height)
            {
                squeeze(bitmap, gw, gh, true, (inkTop + inkEnd) * 0.5, fits / height, 0, gh);
                inkTop = gh, inkEnd = 0;
                for (int y = 0; y < gh; ++y)
                {
                    if (std::any_of(bitmap.begin() + size_t(y) * gw, bitmap.begin() + size_t(y + 1) * gw,
                                    [](uint8_t v) { return v != 0u; }))
                    {
                        inkTop = std::min(inkTop, y);
                        inkEnd = y + 1;
                    }
                }
            }
            wanted = room;
        }
        if (std::abs(wanted - inkWidth) > r / 8.0 &&
            !scaleAcross(bitmap, gw, gh, inkLeft, inkRight, left, wanted / inkWidth, 0, r))
        {
            return picture;
        }
    }
    else if (!job.word && !drawnAfterConsole(font))
    {
        // Every glyph of a typeface not drawn after the console's
        // (drawnAfterConsole) as wide as the console's ink less kGapOpening,
        // so the gaps between letters
        // are the console's, all opened by it: placed
        // on the console's ink centres with the typeface's own widths, the
        // gaps came out uneven (the menus' digits, narrower than the
        // console's, stood apart). Stretched or squeezed about its ink
        // centre, a little further first and its strokes then thinned or
        // widened back across, so they keep their width. The width is the
        // ink's before the font's stroke growth (below), which widens every
        // glyph of the font alike. Its ink centre is the console's: the
        // table's shift was fitted at the typeface's own width.
        left -= int(std::lround(glyph.shift * float(r)));
        const double inkWidth = inkRight + 1 - inkLeft;
        const double consoleWidth = double(job.ink.right - job.ink.left) * r;
        const bool slash = font.widen != 0 && glyph.character == '/';
        if (slash)
        {
            left -= int(std::lround(kSlashLeft / 10.0 * r));
        }
        const int widen = slash ? kSlashWiden : font.widen;
        const int opening = g_gapOpening.load(std::memory_order_relaxed) - widen;
        const double wanted = consoleWidth - opening / 10.0 * r;
        const double rawStroke = strokeWidth(bitmap, gw, gh);
        const double stroke = std::min(rawStroke, inkWidth / 2.0);
        // A lone stem or dot (l, i, 1, the colon's dots) keeps its width:
        // stretched, it would stand bolder than the other letters' stems.
        const bool stem = rawStroke >= inkWidth * 0.75;
        if (!stem && std::abs(wanted - inkWidth) > r / 4.0 && inkWidth > stroke && wanted > stroke)
        {
            // Stretched by the factor, then its strokes thinned back.
            const double factor = (wanted - stroke) / (inkWidth - stroke);
            if (!scaleAcross(bitmap, gw, gh, inkLeft, inkRight, left, factor,
                             int(std::lround(stroke * std::abs(factor - 1.0) / 2.0)), r))
            {
                return picture;
            }
        }
    }
    const double centre = (inkLeft + inkRight + 1) * 0.5;
    const double half = (inkRight + 1 - inkLeft) * 0.5;
    const double canvasCentre = left + centre;
    // (A word over a rule has clear room at both sides: it stays where the
    // table puts it. 2P WINS!'s 2, wider than the console's, moved the whole
    // word a pixel right.)
    const bool roomy = job.word && job.word->ruled;
    if (!roomy && room > 0.0 && (canvasCentre - half < leftLimit - 0.5 || canvasCentre + half > rightLimit + 0.5))
    {
        const double wanted = 2.0 * half <= room ? std::clamp(canvasCentre, leftLimit + half, rightLimit - half)
                                                 : (leftLimit + rightLimit) * 0.5;
        left += int(std::lround(wanted - canvasCentre));
        if (2.0 * half > room + 1.0)
        {
            // Narrowed to the room, its strokes would come out thinner than
            // the other letters' (the menus' W): narrowed a little further,
            // its strokes then widened back across by what that took, so they
            // keep their width and the glyph its room.
            const double stroke = std::min(double(strokeWidth(bitmap, gw, gh)), room / 2.0);
            const double factor = (room - stroke) / (2.0 * half - stroke);
            squeeze(bitmap, gw, gh, false, centre, factor, 0, gw);
            spread(bitmap, gw, gh, false, int(std::lround(stroke * (1.0 - factor) / 2.0)), false);
        }
    }
    const int topRow = offY - top;
    if (baseRow > topRow && inkTop < topRow - r / 4)
    {
        squeeze(bitmap, gw, gh, true, baseRow, double(baseRow - topRow) / double(baseRow - inkTop), 0, baseRow);
    }
    // A piece's edge rings the glyph inside the piece: the glyph and its
    // growth stay a cell pixel inside the piece's top and bottom, or the edge
    // is cut flat there (Slot 1's bottom, the battle's slash). Moved into the
    // room the other side has, and squeezed down its rows if that is short.
    if (job.piece && !(job.word && job.word->shadowStrength > 0.0f && job.word->shadowEdge <= 0.0f))
    {
        int first = gh, end = 0;
        for (int y = 0; y < gh; ++y)
        {
            for (int x = 0; x < gw; ++x)
            {
                if (bitmap[size_t(y) * gw + x] >= 128u)
                {
                    first = std::min(first, y);
                    end = y + 1;
                    break;
                }
            }
        }
        const int lowest = offY + r + std::max(0, growY), highest = offY + int(outH) * r - r - std::max(0, growY);
        if (end > first && highest > lowest)
        {
            const int over = top + end - highest, under = lowest - (top + first);
            if (over > 0 && under < 0)
            {
                top -= std::min(over, -under);
            }
            else if (under > 0 && over < 0)
            {
                top += std::min(under, -over);
            }
            const int from = lowest - top, to = highest - top;
            if (first < from || end > to)
            {
                if (job.word)
                {
                    const double factor = double(to - from) / double(end - first);
                    squeeze(bitmap, gw, gh, true, (from - first * factor) / (1.0 - factor), factor, 0, gh);
                }
                else
                {
                    // A single glyph (the attributes' slash) squeezed whole,
                    // across as well about its ink's centre, so it keeps its
                    // slope (squeezed down only, the slash lay flatter than
                    // the console's); its strokes then widened back by what
                    // the squeeze took, as the narrowed W's, so a little more
                    // squeezed first to end within the room.
                    int left0 = gw, right0 = 0;
                    for (int y = 0; y < gh; ++y)
                    {
                        for (int x = 0; x < gw; ++x)
                        {
                            if (bitmap[size_t(y) * gw + x] >= 128u)
                            {
                                left0 = std::min(left0, x);
                                right0 = std::max(right0, x + 1);
                            }
                        }
                    }
                    const double room = to - from, depth = end - first;
                    const double stroke = std::min(double(strokeWidth(bitmap, gw, gh)), room / 2.0);
                    const double factor = (room - stroke) / (depth - stroke);
                    squeeze(bitmap, gw, gh, true, (from + stroke * (1.0 - factor) / 2.0 - first * factor) / (1.0 - factor),
                            factor, 0, gh);
                    if (right0 > left0)
                    {
                        squeeze(bitmap, gw, gh, false, (left0 + right0) * 0.5, factor, 0, gw);
                    }
                    const int back = int(std::lround(stroke * (1.0 - factor) / 2.0));
                    spread(bitmap, gw, gh, false, back, false);
                    spread(bitmap, gw, gh, true, back, false);
                }
            }
        }
    }
    for (int y = 0; y < gh; ++y)
    {
        const int cy = top + y;
        if (cy < 0 || cy >= height)
        {
            continue;
        }
        for (int x = 0; x < gw; ++x)
        {
            const int cx = left + x;
            if (cx >= 0 && cx < width)
            {
                canvas[size_t(cy) * width + cx] = bitmap[size_t(y) * gw + x];
            }
        }
    }
    spread(canvas, width, height, false, marginX, growX < 0);
    spread(canvas, width, height, true, marginY, growY < 0);
    // A piece's dark edge: the glyph ringed by a round pen a cell pixel wide,
    // under the glyph (the console's digits have the same).
    std::vector<uint8_t> edge;
    const bool shadowed = job.word && job.word->shadowStrength > 0.0f;
    // (A shadowed relief's edge is its own, reliefOf: the ring, most of the time
    // a banner takes, is not drawn.)
    const bool onHalo = job.word && job.word->halo;
    const bool inRelief = job.word && job.word->relief > 0.0f, ownEdge = inRelief && shadowed && !onHalo;
    if (job.piece && !ownEdge && (!shadowed || job.word->shadowEdge > 0.0f))
    {
        edge = canvas;
        if (job.word && job.word->block)
        {
            spread(edge, width, height, false, r, false);
            spread(edge, width, height, true, r, false);
            const std::vector<uint8_t> square = edge;
            for (int y = r; y < height; ++y)
            {
                const uint8_t *from = square.data() + size_t(y - r) * width;
                uint8_t *to = edge.data() + size_t(y) * width + r;
                for (int x = 0; x + r < width; ++x)
                {
                    to[x] = std::max(to[x], from[x]);
                }
            }
            // The slits left inside a letter or between two, under two
            // thirds of a cell pixel wide, filled: the console has none.
            const int slit = r / 3;
            spread(edge, width, height, false, slit, false);
            spread(edge, width, height, true, slit, false);
            spread(edge, width, height, false, slit, true);
            spread(edge, width, height, true, slit, true);
        }
        else
        {
            for (int t = 1; onHalo && t <= r; ++t)
            {
                for (int y = t; y < height; ++y)
                {
                    const uint8_t *from = canvas.data() + size_t(y - t) * width;
                    uint8_t *to = edge.data() + size_t(y) * width + t;
                    for (int x = 0; x + t < width; ++x)
                    {
                        to[x] = std::max(to[x], from[x]);
                    }
                }
            }
            ring(edge, width, height, float(r) * (job.word ? job.word->edgeWidth : 1.0f));
        }
        if (job.word && job.word->foot)
        {
            // From two cell pixels over the baseline to its foot, a pixel under
            // it, the edge is stretched to end a pixel lower, so it follows the
            // letters' outline down (the U's and the v's).
            const std::vector<uint8_t> ringed = edge;
            const int from = std::max(top - by0 - 2 * r, 0);
            for (int y = from; y < height; ++y)
            {
                const float at = float(from) + float(y - from) * 0.75f;
                const int row = int(at);
                const float part = at - float(row);
                const uint8_t *upper = ringed.data() + size_t(row) * width;
                const uint8_t *lower = ringed.data() + size_t(std::min(row + 1, height - 1)) * width;
                uint8_t *to = edge.data() + size_t(y) * width;
                for (int x = 0; x < width; ++x)
                {
                    const float value = float(upper[x]) * (1.0f - part) + float(lower[x]) * part;
                    to[x] = std::max(to[x], uint8_t(value + 0.5f));
                }
            }
        }
    }
    else if (job.version == Version::Border)
    {
        ring(canvas, width, height, float(r));
    }
    else if (job.version == Version::Shadow)
    {
        sweep(canvas, width, height, r);
    }
    // Averaged down to the scale, across then down, each host pixel the mean
    // of the render pixels it covers: the texels drawn, and the margin a
    // version has.
    const uint32_t margin = job.version == Version::Glyph ? 0u : 2u * dq8::gfx::kRegionBorderMargin;
    picture.width = (outW + margin) * job.scale;
    picture.height = (outH + margin) * job.scale;
    const int ow = int(picture.width), oh = int(picture.height);
    // The render pixels averaged, from (marginX, marginY).
    const int sw = int(outW) * r + 2 * pad, sh = int(outH) * r + 2 * pad;
    const std::vector<Taps> across = boxTaps(sw, ow), down = boxTaps(sh, oh);
    auto average = [&](const std::vector<uint8_t> &image) {
        std::vector<float> rows(size_t(ow) * sh), out(size_t(ow) * oh);
        for (int y = 0; y < sh; ++y)
        {
            const uint8_t *line = image.data() + size_t(y + marginY) * width + marginX;
            for (int x = 0; x < ow; ++x)
            {
                const Taps &t = across[size_t(x)];
                float sum = 0.0f;
                for (size_t i = 0; i < t.weights.size(); ++i)
                {
                    sum += t.weights[i] * line[t.first + int(i)];
                }
                rows[size_t(y) * ow + x] = sum;
            }
        }
        for (int y = 0; y < oh; ++y)
        {
            const Taps &t = down[size_t(y)];
            for (int x = 0; x < ow; ++x)
            {
                float sum = 0.0f;
                for (size_t i = 0; i < t.weights.size(); ++i)
                {
                    sum += t.weights[i] * rows[size_t(t.first + int(i)) * ow + x];
                }
                out[size_t(y) * ow + x] = sum;
            }
        }
        return out;
    };
    const std::vector<float> cover = average(canvas);
    picture.rgba.assign(size_t(ow) * oh * 4u, 0u);
    if (!job.piece)
    {
        for (size_t i = 0; i < cover.size(); ++i)
        {
            uint8_t *out = &picture.rgba[i * 4u];
            out[0] = job.colour[0];
            out[1] = job.colour[1];
            out[2] = job.colour[2];
            // Coverage 0-255 to the GS's alpha, 0x80 opaque.
            out[3] = static_cast<uint8_t>(std::min(128.0f, cover[i] * 128.0f / 255.0f + 0.5f));
        }
        return picture;
    }
    const Relief relief =
        inRelief ? reliefOf(canvas, width, marginX, marginY, sw, sh, ow, oh, *job.word, job.scale) : Relief();
    // A piece: the core in its row's colour over the edge (or over a
    // shadowed word's shadow: the core blurred, moved and faded).
    std::vector<float> edgeCover = shadowed ? softShadow(cover, ow, oh, *job.word, job.scale) : average(edge);
    if (shadowed && job.glow.size() == size_t(outW) * outH)
    {
        // The console's glow, a texel of the piece, read between its texels.
        for (int y = 0; y < oh; ++y)
        {
            const float fy = std::clamp((float(y) + 0.5f) / float(job.scale) - 0.5f, 0.0f, float(outH - 1u));
            const int y0 = int(fy), y1 = std::min(y0 + 1, int(outH) - 1);
            for (int x = 0; x < ow; ++x)
            {
                const float fx = std::clamp((float(x) + 0.5f) / float(job.scale) - 0.5f, 0.0f, float(outW - 1u));
                const int x0 = int(fx), x1 = std::min(x0 + 1, int(outW) - 1);
                const float tx = fx - float(x0), ty = fy - float(y0);
                const auto at = [&](int ax, int ay) { return float(job.glow[size_t(ay) * outW + ax]); };
                const float top = at(x0, y0) * (1.0f - tx) + at(x1, y0) * tx;
                const float bottom = at(x0, y1) * (1.0f - tx) + at(x1, y1) * tx;
                edgeCover[size_t(y) * ow + x] = (top * (1.0f - ty) + bottom * ty) * 255.0f / 128.0f;
            }
        }
    }
    // With a shadow of its own colour: the edge's share of the dark layer
    // at each pixel (the edge over the shadow), the rest the shadow's.
    std::vector<float> edgeShare;
    if (shadowed && (ownEdge ? job.word->shadowEdge > 0.0f : !edge.empty()))
    {
        // (A relief's edge fades away from its letters.)
        const std::vector<float> ringCover = ownEdge ? relief.edge : average(edge);
        if (job.colours.ownShadow)
        {
            edgeShare.resize(edgeCover.size());
            for (size_t i = 0; i < edgeCover.size(); ++i)
            {
                const float r = std::min(1.0f, ringCover[i] * job.word->shadowEdge / 255.0f);
                const float sh = std::min(1.0f, edgeCover[i] / 255.0f);
                const float both = r + sh * (1.0f - r);
                edgeShare[i] = both > 0.0f ? r / both : 0.0f;
                edgeCover[i] = both * 255.0f;
            }
        }
        else
        {
            // Both: the darker of the edge and the shadow at each pixel.
            for (size_t i = 0; i < edgeCover.size(); ++i)
            {
                edgeCover[i] = std::max(edgeCover[i], ringCover[i] * job.word->shadowEdge);
            }
        }
    }
    // (A card's shadow is never quite opaque: cardJob.)
    const float strength = shadowed && !job.word->onCard ? 1.0f : job.colours.edgeAlpha / 128.0f;
    // The big battle digits (the suggestions' counter, the damage) are
    // shaded on the console: the core's last row above each lower edge about
    // half as light as the row above it (its 3: 89 under 188 at the foot, 75
    // under 154 below the middle bar, 58 under 118 below the top bar), and
    // the dark edge two texels wide down and right, one up and left (the
    // user, 2026-12-09: "faltando o sombreado"). Here the core darkens by
    // how much of it is clear a cell pixel below, and the edge is copied a
    // cell pixel down and right under itself.
    // The damage's chrome digits take that edge too, with no darker core
    // (the user, 2026-12-27, of a sheet).
    const bool shaded = !job.word && job.font == &kBattlebigFont;
    const bool dropped = shaded || (!job.word && job.font == &kDamageFont);
    const int step = int(job.scale);
    if (dropped)
    {
        const std::vector<float> ringed = edgeCover;
        for (int y = step; y < oh; ++y)
        {
            for (int x = step; x < ow; ++x)
            {
                float &e = edgeCover[size_t(y) * ow + x];
                e = std::max(e, ringed[size_t(y - step) * ow + x - step]);
            }
        }
    }
    for (int y = 0; y < oh; ++y)
    {
        const float at = std::clamp((float(y) + 0.5f) / float(job.scale) - 0.5f, 0.0f, float(outH - 1u));
        const int row = std::min(int(at), int(outH) - 1), next = std::min(row + 1, int(outH) - 1);
        const float part = at - float(row);
        float core[3];
        const auto colourRow = [&](int y) {
            return job.colours.rows[std::clamp(y - int(job.colours.rowsFrom), 0, int(kPieceRows) - 1)];
        };
        for (int c = 0; c < 3; ++c)
        {
            core[c] = colourRow(row)[c] * (1.0f - part) + colourRow(next)[c] * part;
        }
        for (int x = 0; x < ow; ++x)
        {
            const size_t i = size_t(y) * ow + x;
            const float c = std::min(1.0f, cover[i] / 255.0f);
            const float e = std::min(1.0f, edgeCover[i] / 255.0f) * strength * (1.0f - c);
            const float a = c + e;
            if (a <= 0.0f)
            {
                continue;
            }
            uint8_t *out = &picture.rgba[i * 4u];
            const float share = edgeShare.empty() ? 1.0f : edgeShare[i];
            float lit = inRelief ? relief.light[i] : 1.0f;
            const float shine = inRelief ? relief.shine[i] : 0.0f;
            if (shaded && c > 0.0f)
            {
                const float below = y + step < oh ? std::min(1.0f, cover[i + size_t(step) * ow] / 255.0f) : 0.0f;
                lit = 1.0f - kDigitShade * std::max(0.0f, c - below) / c;
            }
            for (int k = 0; k < 3; ++k)
            {
                const float dark =
                    float(job.colours.edge[k]) * share + float(job.colours.shadow[k]) * (1.0f - share);
                out[k] = static_cast<uint8_t>(std::min(255.0f, ((core[k] + (255.0f - core[k]) * shine) * lit * c + dark * e) / a + 0.5f));
            }
            out[3] = static_cast<uint8_t>(std::min(128.0f, a * 128.0f + 0.5f));
        }
    }
    return picture;
}

void writeSheet(uint8_t fontIndex, std::vector<SheetGlyph> glyphs)
{
    const auto started = std::chrono::steady_clock::now();
    const TypefaceFont &font = *kFonts[fontIndex];
    const uint32_t s = g_sheetScale, cw = font.cellWidth * s, ch = font.cellHeight * s;
    constexpr uint32_t kColumns = 8u, kGap = 6u;
    // A glyph's pictures side by side: the console's, plain, bold, then the
    // plain over its border and over its shadow (two copies, grey then
    // black, as the field's prompts draw them), with the versions' margin.
    const uint32_t m = dq8::gfx::kRegionBorderMargin * s, vw = cw + 2u * m;
    const uint32_t entryWidth = 3u * cw + 2u * vw + 4u * kGap + 4u * kGap, entryHeight = ch + 2u * m + 2u * kGap;
    const uint32_t rows = uint32_t((glyphs.size() + kColumns - 1u) / kColumns);
    const uint32_t width = kColumns * entryWidth + kGap, height = rows * entryHeight + kGap;
    std::vector<uint8_t> image(size_t(width) * height * 3u);
    for (size_t i = 0; i < image.size(); i += 3u)
    {
        image[i] = 28u, image[i + 1u] = 38u, image[i + 2u] = 66u;
    }
    auto paint = [&](uint32_t x0, uint32_t y0, auto alphaAt) {
        for (uint32_t y = 0; y < ch; ++y)
        {
            for (uint32_t x = 0; x < cw; ++x)
            {
                const float a = std::min(1.0f, alphaAt(x, y) / 128.0f);
                uint8_t *p = &image[(size_t(y0 + y) * width + x0 + x) * 3u];
                p[0] = static_cast<uint8_t>(20.0f + (255.0f - 20.0f) * a);
                p[1] = static_cast<uint8_t>(28.0f + (255.0f - 28.0f) * a);
                p[2] = static_cast<uint8_t>(52.0f + (255.0f - 52.0f) * a);
            }
        }
    };
    for (size_t n = 0; n < glyphs.size(); ++n)
    {
        const SheetGlyph &g = glyphs[n];
        const uint32_t x0 = kGap + uint32_t(n % kColumns) * entryWidth, y0 = kGap + uint32_t(n / kColumns) * entryHeight;
        paint(x0, y0 + m, [&](uint32_t x, uint32_t y) { return float(g.alpha[(y / s) * font.cellWidth + x / s]); });
        auto sheetJob = [&](bool bold, Version version) {
            Job job{0u, &font, g.glyph, g.ink, s, bold, version, {255u, 255u, 255u}};
            job.shapeStep = shapeStepFor(font, g.glyph);
            return job;
        };
        Picture plain;
        for (int bold = 0; bold < 2; ++bold)
        {
            Picture picture = draw(sheetJob(bold != 0, Version::Glyph));
            paint(x0 + (1u + uint32_t(bold)) * (cw + kGap), y0 + m, [&](uint32_t x, uint32_t y) {
                return picture.rgba.empty() ? 0.0f : float(picture.rgba[(size_t(y) * picture.width + x) * 4u + 3u]);
            });
            if (bold == 0)
            {
                plain = std::move(picture);
            }
        }
        // Layers of (picture, its offset in sheet pixels, grey level) over
        // the background, the glyph last, white.
        auto alphaOf = [](const Picture &p, int x, int y) {
            return p.rgba.empty() || x < 0 || y < 0 || x >= int(p.width) || y >= int(p.height)
                       ? 0.0f
                       : std::min(1.0f, p.rgba[(size_t(y) * p.width + x) * 4u + 3u] / 128.0f);
        };
        auto layered = [&](uint32_t tx, std::initializer_list<std::tuple<const Picture *, int, float>> layers) {
            for (uint32_t y = 0; y < ch + 2u * m; ++y)
            {
                for (uint32_t x = 0; x < vw; ++x)
                {
                    float c[3] = {20.0f, 28.0f, 52.0f};
                    for (const auto &[p, at, grey] : layers)
                    {
                        const float a = alphaOf(*p, int(x) - at, int(y) - at);
                        for (float &channel : c)
                        {
                            channel += (grey - channel) * a;
                        }
                    }
                    const float a = alphaOf(plain, int(x) - int(m), int(y) - int(m));
                    uint8_t *px = &image[(size_t(y0 + y) * width + tx + x) * 3u];
                    for (int i = 0; i < 3; ++i)
                    {
                        px[i] = static_cast<uint8_t>(c[i] + (255.0f - c[i]) * a);
                    }
                }
            }
        };
        const Picture border = draw(sheetJob(false, Version::Border));
        const Picture shadow = draw(sheetJob(false, Version::Shadow));
        const uint32_t bx = x0 + 3u * (cw + kGap) + kGap;
        layered(bx, {{&border, 0, 0.0f}});
        layered(bx + vw + kGap, {{&shadow, int(s), 128.0f}, {&shadow, 2 * int(s), 0.0f}});
    }
    const std::string path = g_sheetDirectory + "/typeface_" + font.name + "_" + std::to_string(s) + "x.png";
    const bool written = stbi_write_png(path.c_str(), int(width), int(height), 3, image.data(), int(width * 3u)) != 0;
    // Beside it, which glyph each entry is (row by row, kColumns a row), for
    // tools that read the sheet: the character's hex code or c and its code.
    // Only with the sheet written: a list beside an older sheet would misname it.
    std::FILE *list = written ? std::fopen((path.substr(0, path.size() - 4u) + ".txt").c_str(), "w") : nullptr;
    if (list)
    {
        std::fprintf(list, "# entry %ux%u, columns %u, gap %u, margin %u, scale %u\n", entryWidth, entryHeight,
                     kColumns, kGap, m, s);
        for (size_t n = 0; n < glyphs.size(); ++n)
        {
            std::fprintf(list, "%zu %s\n", n, glyphLabel(font.glyphs[glyphs[n].glyph], true).c_str());
        }
        std::fclose(list);
    }
    const long long ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
    std::fprintf(stderr, "[typeface] sheet of %s at %ux: %s%s (%zu glyphs, four pictures each, in %lld ms)\n", font.name,
                 s, path.c_str(), written ? "" : " (not written)", glyphs.size(), ms);
}

// RG_TYPEFACE_SHEET, for the menus' pieces (they are known as they are
// drawn, not from pages read): each piece as it is first made, the
// console's enlarged beside the picture made, over the menus' blue, into
// DIR/piece_<set>_<character code>_<size>_<scale>x.png. From the game's
// pictures: it stays on the machine.
void writePieceSheet(const Job &job, const Picture &picture)
{
    const uint32_t w = job.regionWidth, h = job.regionHeight, s = job.scale;
    const std::vector<uint8_t> &console = job.sheetConsole.empty() ? job.console : job.sheetConsole;
    if (picture.rgba.empty() || console.size() != size_t(w) * h * 4u || picture.width != w * s ||
        picture.height != h * s)
    {
        return;
    }
    constexpr uint32_t kGap = 4u;
    const uint32_t width = 2u * w * s + 3u * kGap, height = h * s + 2u * kGap;
    std::vector<uint8_t> image(size_t(width) * height * 3u);
    for (size_t i = 0; i < image.size(); i += 3u)
    {
        image[i] = 63u, image[i + 1u] = 104u, image[i + 2u] = 160u;
    }
    auto put = [&](uint32_t x0, auto texel) {
        for (uint32_t y = 0; y < h * s; ++y)
        {
            for (uint32_t x = 0; x < w * s; ++x)
            {
                const uint8_t *t = texel(x, y);
                const float a = std::min(1.0f, t[3] / 128.0f);
                uint8_t *p = &image[(size_t(kGap + y) * width + x0 + x) * 3u];
                for (int c = 0; c < 3; ++c)
                {
                    p[c] = static_cast<uint8_t>(p[c] + (float(t[c]) - p[c]) * a);
                }
            }
        }
    };
    put(kGap, [&](uint32_t x, uint32_t y) { return &console[(size_t(y / s) * w + x / s) * 4u]; });
    put(2u * kGap + w * s, [&](uint32_t x, uint32_t y) { return &picture.rgba[(size_t(y) * picture.width + x) * 4u]; });
    char name[128];
    if (job.word)
    {
        std::string text = job.font->name;
        std::replace_if(text.begin(), text.end(), [](char c) { return !std::isalnum(static_cast<unsigned char>(c)); },
                        '-');
        // Named by its place in its picture too: a picture may hold a word
        // twice (main_menu_top's AP and Lv).
        std::snprintf(name, sizeof(name), "/piece_word_%s_%u-%u_%ux%u_%ux.png", text.c_str(), unsigned(job.word->x),
                      unsigned(job.word->y), w, h, s);
    }
    else
    {
        // With its key's low bits: each European language's copy of a digit
        // is the same set, character and size.
        std::snprintf(name, sizeof(name), "/piece_%s_%s_%ux%u_%ux_%08X.png", job.font->name,
                      glyphLabel(job.font->glyphs[job.glyph], true).c_str(), w, h, s, uint32_t(job.key));
    }
    // One at a time: two drawers can make the same word with other art beside
    // it (two keys, one file).
    static std::mutex writing;
    std::lock_guard<std::mutex> lock(writing);
    stbi_write_png((g_sheetDirectory + name).c_str(), int(width), int(height), 3, image.data(), int(width * 3u));
}

// A name card: its words, each drawn in its box, laid on a clear picture of
// the card's size. Where the shadow of one reaches the other word, the
// lighter stays in front: no letter is darkened by its neighbour's shadow.
Picture drawCard(const Job &job)
{
    Picture card;
    const uint32_t s = job.scale;
    card.width = uint32_t(job.regionWidth) * s;
    card.height = uint32_t(job.regionHeight) * s;
    card.rgba.assign(size_t(card.width) * card.height * 4u, 0u);
    const auto light = [](const uint8_t *t) { return 3 * t[0] + 6 * t[1] + t[2]; };
    for (const Job &part : job.parts)
    {
        const Picture word = draw(part);
        if (word.width != uint32_t(part.regionWidth) * s || word.height != uint32_t(part.regionHeight) * s ||
            word.rgba.size() != size_t(word.width) * word.height * 4u)
        {
            return Picture{};
        }
        for (uint32_t y = 0; y < word.height; ++y)
        {
            for (uint32_t x = 0; x < word.width; ++x)
            {
                const uint8_t *t = &word.rgba[(size_t(y) * word.width + x) * 4u];
                uint8_t *to = &card.rgba[(size_t(part.screenY * s + y) * card.width + part.screenX * s + x) * 4u];
                if (t[3] == 0u)
                {
                    continue;
                }
                if (to[3] == 0u)
                {
                    std::memcpy(to, t, 4u);
                    continue;
                }
                const bool over = light(t) > light(to);
                const uint8_t *front = over ? t : to, *back = over ? to : t;
                const float a = front[3] / 128.0f, b = back[3] / 128.0f * (1.0f - a), sum = a + b;
                uint8_t mixed[4];
                for (int c = 0; c < 3; ++c)
                {
                    mixed[c] = static_cast<uint8_t>((front[c] * a + back[c] * b) / sum + 0.5f);
                }
                mixed[3] = static_cast<uint8_t>(std::min(128.0f, sum * 128.0f + 0.5f));
                std::memcpy(to, mixed, 4u);
            }
        }
    }
    return card;
}

void drawer()
{
    for (;;)
    {
        Job job;
        {
            std::unique_lock<std::mutex> lock(g_jobsMutex);
            g_wake.wait(lock, [] { return !g_queue.empty() || !g_ahead.empty(); });
            std::deque<Job> &from = g_queue.empty() ? g_ahead : g_queue;
            job = std::move(from.front());
            from.pop_front();
            if (&from == &g_ahead)
            {
                g_aheadKeys.erase(job.key);
            }
        }
        const auto started = g_traceTiming ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
        const uint64_t keptAs = keptKey(job);
        Picture picture = job.parts.empty() ? draw(job) : drawCard(job);
        if (job.keep && job.word && !picture.rgba.empty() &&
            job.console.size() == size_t(job.regionWidth) * job.regionHeight * 4u)
        {
            // The piece's other art, enlarged as the game shows it (each
            // texel a block), under the word: the word's box cleared of the
            // game's word (on a button, its fill put back there). Art another
            // maker knows drawn by it (g_keptArtDrawers: the loading screen's
            // button).
            const uint32_t s = job.scale;
            // Over a rule (ruled): the rule's first row, the first under the
            // box lit across a quarter of the piece or more. A letter's tail
            // lit above it (the g of Erfolg!, the turned mark of ¡Lo has
            // conseguido!) crosses the rule: `tail` marks its columns and its
            // edge's, where the console's rows from the box's end down are
            // put back from the columns beside them, for the new letter's.
            const uint32_t boxEnd = uint32_t(job.offsetY) + job.word->height;
            const int columns = job.regionWidth;
            uint32_t ruleRow = boxEnd;
            std::vector<uint8_t> tail;
            for (; job.word->ruled && ruleRow < job.regionHeight; ++ruleRow)
            {
                std::vector<uint8_t> lit(static_cast<size_t>(columns));
                int count = 0;
                for (int x = 0; x < columns; ++x)
                {
                    const uint8_t *t = &job.console[(size_t(ruleRow) * columns + x) * 4u];
                    lit[size_t(x)] = t[3] >= 0x40u && std::max({t[0], t[1], t[2]}) >= 0x50u ? 1u : 0u;
                    count += lit[size_t(x)];
                }
                if (4 * count >= columns)
                {
                    break;
                }
                if (count)
                {
                    tail.resize(size_t(columns));
                    std::transform(tail.begin(), tail.end(), lit.begin(), tail.begin(),
                                   [](uint8_t a, uint8_t b) { return std::max(a, b); });
                }
            }
            if (!tail.empty())
            {
                constexpr int kTailEdge = 7;
                spread(tail, columns, 1, false, kTailEdge, false);
                if (!g_sheetDirectory.empty() && job.sheetConsole.empty())
                {
                    job.sheetConsole = job.console;
                }
                for (int x = 0; x < columns; ++x)
                {
                    if (!tail[size_t(x)])
                    {
                        continue;
                    }
                    const int from = x - 1;
                    while (x < columns && tail[size_t(x)])
                    {
                        ++x;
                    }
                    for (uint32_t y = boxEnd; y < job.regionHeight; ++y)
                    {
                        uint8_t *row = &job.console[size_t(y) * columns * 4u];
                        const int first = from >= 0 ? from : x, last = x < columns ? x : from;
                        for (int at = from + 1; at < x && first < columns && last >= 0; ++at)
                        {
                            const float t = last > first ? float(at - first) / float(last - first) : 0.0f;
                            for (int c = 0; c < 4; ++c)
                            {
                                row[at * 4 + c] = static_cast<uint8_t>(
                                    row[first * 4 + c] + (float(row[last * 4 + c]) - row[first * 4 + c]) * t + 0.5f);
                            }
                        }
                    }
                }
            }
            std::vector<uint8_t> kept;
            if (g_keptArtDrawers[0].load(std::memory_order_relaxed) && picture.width == uint32_t(job.regionWidth) * s &&
                picture.height == uint32_t(job.regionHeight) * s)
            {
                kept.resize(size_t(picture.width) * picture.height * 4u);
                for (uint32_t y = 0; y < picture.height; ++y)
                {
                    for (uint32_t x = 0; x < picture.width; ++x)
                    {
                        std::memcpy(&kept[(size_t(y) * picture.width + x) * 4u],
                                    &job.console[(size_t(y / s) * job.regionWidth + x / s) * 4u], 4u);
                    }
                }
                for (const auto &drawer : g_keptArtDrawers)
                {
                    if (const KeptArtDrawer keptDrawer = drawer.load(std::memory_order_relaxed))
                    {
                        keptDrawer(job.clut, job.regionX, job.regionY, job.regionWidth, job.regionHeight, s,
                                   job.console.data(), kept);
                    }
                }
            }
            // Over a rule (ruled), from the box's end to the rule itself, the
            // console letters' shadow and the rule's are one. The rule's alone
            // is wide and even, a letter's a patch a letter across: each row
            // loses its patches narrower than kLetter texels each way (its
            // least alpha that near, then the most of those), and the new
            // letters' edge and shadow go over that.
            constexpr int kLetter = 14;
            std::vector<uint8_t> ruleShadow;
            for (uint32_t y = boxEnd; y < ruleRow; ++y)
            {
                std::vector<uint8_t> alpha(static_cast<size_t>(columns));
                for (int x = 0; x < columns; ++x)
                {
                    alpha[size_t(x)] = job.console[(size_t(y) * columns + x) * 4u + 3u];
                }
                spread(alpha, columns, 1, false, kLetter, true);
                spread(alpha, columns, 1, false, kLetter, false);
                ruleShadow.insert(ruleShadow.end(), alpha.begin(), alpha.end());
            }
            for (uint32_t y = 0; y < picture.height; ++y)
            {
                for (uint32_t x = 0; x < picture.width; ++x)
                {
                    const uint32_t tx = x / s, ty = y / s;
                    if (!job.word->backing && tx >= job.offsetX && tx < uint32_t(job.offsetX) + job.word->width &&
                        ty >= job.offsetY && ty < uint32_t(job.offsetY) + job.word->height)
                    {
                        continue;
                    }
                    const uint8_t *under = kept.empty() ? &job.console[(size_t(ty) * job.regionWidth + tx) * 4u]
                                                        : &kept[(size_t(y) * picture.width + x) * 4u];
                    uint8_t *over = &picture.rgba[(size_t(y) * picture.width + x) * 4u];
                    if (job.word->ruled && ty >= ruleRow && (tail.empty() || !tail[tx]))
                    {
                        std::memcpy(over, under, 4u);
                        continue;
                    }
                    // A word's shadow ends at the frame about it (FUNZIONANTE's
                    // last E reached over it), two texels from its box. In the
                    // one between, what is solid is left of the console's word.
                    const bool framed = job.word->boxed && job.word->shadowStrength > 0.0f;
                    if (framed && tx + 1u >= job.offsetX && tx <= uint32_t(job.offsetX) + job.word->width &&
                        ty + 1u >= job.offsetY && ty <= boxEnd &&
                        job.console[(size_t(ty) * job.regionWidth + tx) * 4u + 3u] >= 0x70u)
                    {
                        continue;
                    }
                    if (framed && under[3] >= 0x70u)
                    {
                        std::memcpy(over, under, 4u);
                        continue;
                    }
                    const uint8_t underAlpha =
                        ty >= boxEnd && ty < ruleRow ? ruleShadow[size_t(ty - boxEnd) * columns + tx] : under[3];
                    const float a = over[3] / 128.0f, b = underAlpha / 128.0f * (1.0f - a), sum = a + b;
                    if (sum <= 0.0f)
                    {
                        if (job.word->backing == kOnShape || job.word->backing == kOnTag)
                        {
                            std::memcpy(over, under, 3u);
                        }
                        continue;
                    }
                    for (int c = 0; c < 3; ++c)
                    {
                        over[c] = static_cast<uint8_t>((over[c] * a + under[c] * b) / sum + 0.5f);
                    }
                    over[3] = static_cast<uint8_t>(std::min(128.0f, sum * 128.0f + 0.5f));
                }
            }
        }
        if (job.piece && !job.console.empty() && !g_sheetDirectory.empty())
        {
            writePieceSheet(job, picture);
        }
        if (g_trace)
        {
            const TypefaceFont &font = *job.font;
            // A symbol or an accent (character 0) by its code; a word's style
            // has no glyphs.
            std::string shown = " ";
            if (!job.word)
            {
                shown = glyphLabel(font.glyphs[job.glyph], false);
            }
            if (!job.piece && job.regionHeight)
            {
                // A font's glyph drawn short (the names over heads).
                shown += " " + std::to_string(job.regionWidth) + "x" + std::to_string(job.regionHeight);
            }
            std::fprintf(stderr, "[typeface] made %s '%s' at %ux%s%s%s\n", font.name, shown.c_str(), job.scale,
                         job.bold ? ", bold" : job.overBlack ? ", over black" : "",
                         job.version == Version::Border   ? ", border"
                         : job.version == Version::Shadow ? ", shadow"
                                                          : "",
                         picture.rgba.empty() ? " (empty)" : "");
        }
        if (!job.piece)
        {
            // A font's glyph is drawn in one colour: its coverage is kept.
            for (size_t i = 0; i * 4u < picture.rgba.size(); ++i)
            {
                picture.rgba[i] = picture.rgba[i * 4u + 3u];
            }
            picture.rgba.resize(picture.rgba.size() / 4u);
            picture.rgba.shrink_to_fit();
            picture.coverage = true;
        }
        rg::pictureCache::Picture kept;
        if (keptAs != 0u)
        {
            kept = {picture.width, picture.height, picture.coverage, picture.rgba};
        }
        putOnScreen(picture, job, std::move(job.screen));
        std::unique_lock<std::mutex> lock(g_jobsMutex);
        if (job.generation != g_generation)
        {
            // The pictures were forgotten while it was drawn (the letters
            // turned off or on): what is asked again is made again.
            continue;
        }
        if (g_traceTiming)
        {
            // A glyph drawn ahead has no asking: its wait is not counted.
            const auto now = std::chrono::steady_clock::now();
            const bool asked = job.asked != std::chrono::steady_clock::time_point{};
            const double queued = asked ? millisecondsSince(job.asked, started) : 0.0;
            const double drawing = millisecondsSince(started, now);
            ++g_timing.drawn;
            g_timing.ahead += asked ? 0u : 1u;
            g_timing.queuedMs += queued;
            g_timing.queuedMaxMs = std::max(g_timing.queuedMaxMs, queued);
            g_timing.drawMs += drawing;
            g_timing.drawMaxMs = std::max(g_timing.drawMaxMs, drawing);
            reportTiming(now);
        }
        g_asked.erase(job.key);
        makeReady(job.key, std::move(picture));
        lock.unlock();
        // (The art's state changed meanwhile: which of the two it shows is
        // not known.)
        if (keptAs != 0u && keptAs == keptKey(job))
        {
            if (kept.bytes.empty())
            {
                kept.width = kept.height = 0u;
            }
            rg::pictureCache::keep(rg::pictureCache::Maker::Letters, keptAs, job.scale, kept);
        }
    }
}

// --- What the renderer asks ---

bool wantedPalette(uint64_t clut)
{
    if (!g_enabled.load(std::memory_order_relaxed))
    {
        return false;
    }
    if (g_learning.load(std::memory_order_relaxed) || piecePalette(unaliased(clut)))
    {
        return true;
    }
    std::lock_guard<std::mutex> lock(g_cellsMutex);
    return std::find(g_palettes.begin(), g_palettes.end(), clut) != g_palettes.end();
}

// The picture made for a job, once a drawer has it (a font's glyph in the
// job's colour), or the job queued once (one drawn ahead and not yet made
// moved to the front).
// `ahead`: no draw waits for it (RegionRequest::ahead).
int answer(const Job &job, bool ahead, uint32_t &width, uint32_t &height, std::vector<uint8_t> &rgba)
{
    std::lock_guard<std::mutex> lock(g_jobsMutex);
    if (!g_enabled.load(std::memory_order_relaxed))
    {
        // Turned off since the renderer asked (after forgetPictures): as
        // lookup answers then, nothing queued.
        return dq8::gfx::kRegionNone;
    }
    if (job.shapeStep != 0 && job.shapeStep != g_shapeStep.load(std::memory_order_relaxed))
    {
        // A "+" for the screen's shape before (setPixelShape changed it since
        // lookup read it): the renderer asks again at its next draw, for
        // the shape now. Never handed over, so no copy of it is left drawn.
        return dq8::gfx::kRegionPending;
    }
    const auto now = g_traceTiming ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    auto ready = g_ready.find(job.key);
    if (ready == g_ready.end())
    {
        // From the runs before, or let go by the budget.
        const uint64_t keptAs = keptKey(job);
        if (ahead && g_readyBytes > kKeptBytes / 2u && keptAs != 0u &&
            rg::pictureCache::has(rg::pictureCache::Maker::Letters, keptAs))
        {
            // Unpacked when it shows: here it would take the place of others
            // made ahead, some of them kept nowhere else.
            return dq8::gfx::kRegionReady;
        }
        if (rg::pictureCache::Picture kept;
            keptAs != 0u && rg::pictureCache::find(rg::pictureCache::Maker::Letters, keptAs, kept))
        {
            Picture picture;
            picture.width = kept.width;
            picture.height = kept.height;
            picture.coverage = kept.coverage;
            picture.rgba = std::move(kept.bytes);
            putOnScreen(picture, job, job.screen);
            ready = makeReady(job.key, std::move(picture));
        }
    }
    if (ahead)
    {
        if (ready != g_ready.end())
        {
            return ready->second.rgba.empty() ? dq8::gfx::kRegionNone : dq8::gfx::kRegionReady;
        }
        if (g_asked.insert(job.key).second)
        {
            g_aheadKeys.insert(job.key);
            g_ahead.push_back(job);
            g_ahead.back().generation = g_generation;
            g_wake.notify_one();
        }
        return dq8::gfx::kRegionPending;
    }
    if (ready != g_ready.end())
    {
        Picture &picture = ready->second;
        picture.used = ++g_readyClock;
        if (!picture.handed)
        {
            picture.handed = true;
            g_notAhead.erase(job.key);
        }
        if (g_traceTiming)
        {
            // Every first handover of a glyph on the screen: at once (drawn
            // ahead, or the same shape in another colour), or after the wait
            // since its first asking. One whose text went before it was made
            // (not asked for the last quarter second) is not counted.
            double handed = 0.0;
            bool shown = true;
            if (const auto waited = g_waiting.find(job.key); waited != g_waiting.end())
            {
                handed = millisecondsSince(waited->second.first, now);
                shown = millisecondsSince(waited->second.last, now) < 250.0;
                g_waiting.erase(waited);
            }
            if (shown)
            {
                ++g_timing.handed;
                g_timing.handedMs += handed;
                g_timing.handedMaxMs = std::max(g_timing.handedMaxMs, handed);
            }
            reportTiming(now);
        }
        if (picture.rgba.empty())
        {
            return dq8::gfx::kRegionNone;
        }
        if (job.shapeStep != 0)
        {
            g_shapesHanded.insert(job.shapeStep);
        }
        width = picture.width;
        height = picture.height;
        if (!picture.screen.empty())
        {
            // The whole picture: its texels enlarged (each texel a block),
            // the word's box drawn over them.
            const uint32_t s = picture.scale, w = picture.screenWidth * s, h = picture.screenHeight * s;
            width = w;
            height = h;
            rgba.resize(size_t(w) * h * 4u);
            for (uint32_t y = 0; y < h; ++y)
            {
                for (uint32_t x = 0; x < w; ++x)
                {
                    std::memcpy(&rgba[(size_t(y) * w + x) * 4u],
                                &picture.screen[(size_t(y / s) * picture.screenWidth + x / s) * 4u], 4u);
                }
            }
            for (uint32_t y = 0; y < picture.height; ++y)
            {
                std::memcpy(&rgba[(size_t(picture.screenY * s + y) * w + size_t(picture.screenX) * s) * 4u],
                            &picture.rgba[size_t(y) * picture.width * 4u], size_t(picture.width) * 4u);
            }
        }
        else if (picture.coverage)
        {
            rgba.resize(picture.rgba.size() * 4u);
            for (size_t i = 0; i < picture.rgba.size(); ++i)
            {
                uint8_t *out = &rgba[i * 4u];
                out[0] = job.colour[0];
                out[1] = job.colour[1];
                out[2] = job.colour[2];
                out[3] = picture.rgba[i];
            }
        }
        else
        {
            rgba = picture.rgba;
        }
        return dq8::gfx::kRegionReady;
    }
    if (g_traceTiming)
    {
        g_waiting.try_emplace(job.key, Waiting{now, now}).first->second.last = now;
    }
    if (g_asked.insert(job.key).second)
    {
        g_queue.push_back(job);
        g_queue.back().asked = now;
        g_queue.back().generation = g_generation;
        g_timing.queueMax = std::max(g_timing.queueMax, g_queue.size() + g_ahead.size());
        g_wake.notify_one();
    }
    else if (g_aheadKeys.erase(job.key) != 0u)
    {
        const auto early = std::find_if(g_ahead.begin(), g_ahead.end(), [&](const Job &queued) { return queued.key == job.key; });
        if (early != g_ahead.end())
        {
            g_queue.push_back(std::move(*early));
            g_queue.back().asked = now;
            g_ahead.erase(early);
        }
    }
    return dq8::gfx::kRegionPending;
}

// A font glyph's job: its picture known by the cell's alpha (its hash), the
// scale, the version, the bold draw and for the "+" the screen's shape, not
// by its colour (given at the handover).
Job glyphJob(uint64_t alpha, const Cell &cell, uint32_t scale, Version version, bool bold, const uint8_t *colour,
             bool overBlack = false)
{
    // Only where the font draws it another way: the same picture otherwise.
    overBlack = overBlack && version == Version::Glyph && kFonts[cell.font]->overBlack != 0;
    const int shape = shapeStepFor(*kFonts[cell.font], cell.glyph);
    uint64_t key = alpha;
    key ^= uint64_t(scale) << 3u | uint64_t(version) << 1u | (bold ? 1u : 0u) | uint64_t(shape) << 40u |
           uint64_t(overBlack ? 1u : 0u) << 30u;
    key *= 0x100000001b3ull;
    Job job{key, kFonts[cell.font], cell.glyph, cell.ink, scale, bold, version, {colour[0], colour[1], colour[2]}};
    job.shapeStep = shape;
    job.overBlack = overBlack;
    if (cell.rows)
    {
        // Drawn a row short, as the draw takes it.
        job.regionWidth = static_cast<uint16_t>(kFonts[cell.font]->cellWidth);
        job.regionHeight = cell.rows;
    }
    return job;
}

// The first time a glyph of a font is asked in a style (its scale, version,
// bold draw, the cell a row short or whole), the font's other glyphs in that
// style are queued behind the renderer's jobs: the rest of the screen's text,
// and the dialogue's next letters, are made by the time they show.
void drawAhead(const Cell &asked, uint32_t scale, Version version, bool bold, bool overBlack = false)
{
    overBlack = overBlack && version == Version::Glyph && kFonts[asked.font]->overBlack != 0;
    const uint64_t style = uint64_t(asked.font) | uint64_t(scale) << 8u | uint64_t(version) << 16u |
                           uint64_t(bold ? 1u : 0u) << 24u | uint64_t(overBlack ? 1u : 0u) << 25u |
                           uint64_t(asked.rows) << 32u;
    if (!g_drawAhead)
    {
        return;
    }
    uint64_t generation = 0u;
    {
        std::lock_guard<std::mutex> lock(g_jobsMutex);
        if (!g_aheadStyles.insert(style).second)
        {
            return;
        }
        generation = g_generation;
    }
    std::vector<Job> jobs;
    {
        std::lock_guard<std::mutex> lock(g_cellsMutex);
        const uint8_t white[3] = {0x80u, 0x80u, 0x80u};
        for (const auto &[alpha, cell] : g_cells)
        {
            if (cell.font == asked.font && cell.glyph >= 0 && cell.rows == asked.rows)
            {
                jobs.push_back(glyphJob(alpha, cell, scale, version, bold, white, overBlack));
            }
        }
    }
    std::lock_guard<std::mutex> lock(g_jobsMutex);
    if (generation != g_generation || !g_enabled.load(std::memory_order_relaxed))
    {
        // The pictures were forgotten meanwhile (the letters turned off).
        return;
    }
    // In front of the glyphs still waiting to be drawn ahead, which may be of
    // another scale (the internal resolution changed; an effect's target is
    // drawn at a scale of its own) and would only delay these.
    std::vector<Job> queued;
    queued.reserve(jobs.size());
    for (Job &job : jobs)
    {
        if (g_ready.count(job.key) == 0u && g_notAhead.count(job.key) == 0u && !isKept(job) &&
            g_asked.insert(job.key).second)
        {
            g_aheadKeys.insert(job.key);
            job.generation = generation;
            queued.push_back(std::move(job));
        }
    }
    g_ahead.insert(g_ahead.begin(), std::make_move_iterator(queued.begin()), std::make_move_iterator(queued.end()));
    g_wake.notify_all();
}

// The rows `at`, their colours the nearest gradient to `value` that only rises
// or only falls, each channel its own way, evened with the two rows above and
// below; a row counts by its `weight`.
void oneWayRows(const std::vector<uint32_t> &at, const std::vector<float> (&value)[3], const std::vector<float> &weight,
                PieceColours &out)
{
    const int count = int(at.size());
    for (int c = 0; c < 3; ++c)
    {
        // Which way it goes: the lower half's mean against the upper's.
        float sum[2] = {}, total[2] = {};
        for (int i = 0; i < count; ++i)
        {
            sum[i * 2 >= count] += value[c][size_t(i)] * weight[size_t(i)];
            total[i * 2 >= count] += weight[size_t(i)];
        }
        const float way = sum[1] * total[0] >= sum[0] * total[1] ? 1.0f : -1.0f;
        // The nearest such gradient: neighbours out of order take their mean.
        struct Run
        {
            float mean, weight;
            int length;
        };
        std::vector<Run> runs;
        for (int i = 0; i < count; ++i)
        {
            runs.push_back({value[c][size_t(i)] * way, weight[size_t(i)], 1});
            while (runs.size() > 1u && runs[runs.size() - 2u].mean > runs.back().mean)
            {
                const Run last = runs.back();
                runs.pop_back();
                Run &to = runs.back();
                to.mean = (to.mean * to.weight + last.mean * last.weight) / (to.weight + last.weight);
                to.weight += last.weight;
                to.length += last.length;
            }
        }
        std::vector<float> even;
        for (const Run &run : runs)
        {
            even.insert(even.end(), size_t(run.length), run.mean * way);
        }
        for (int i = 0; i < count; ++i)
        {
            float mean = 0.0f;
            for (int d = -2; d <= 2; ++d)
            {
                mean += even[size_t(std::clamp(i + d, 0, count - 1))] * float(3 - std::abs(d)) / 9.0f;
            }
            out.rows[at[size_t(i)]][c] = static_cast<uint8_t>(mean + 0.5f);
        }
    }
}

// A relief's rows of colour, those of `has`: each the median of its faces,
// told by their brightest channel (their hue changes along a row, BATTLE
// START's from orange to red, and their sides are half as bright). Then a
// gradient that only rises or only falls, as the console's does down the word:
// the lit upper sides of some letters (Failure...'s small ones) are lighter
// than the row's faces, and gave the others bands. The rows evened with the
// two above and below.
void reliefFaces(const uint8_t *rgba, uint32_t width, uint32_t rows, const bool *has, PieceColours &out)
{
    std::vector<uint32_t> at;
    std::vector<float> value[3], weight;
    for (uint32_t y = 0; y < rows; ++y)
    {
        const uint8_t *row = rgba + size_t(y) * width * 4u;
        const auto channel = [&](uint32_t x) { return std::max({row[x * 4u], row[x * 4u + 1u], row[x * 4u + 2u]}); };
        uint8_t brightest = 0u;
        for (uint32_t x = 0; has[y] && x < width; ++x)
        {
            brightest = row[x * 4u + 3u] >= 0x70u ? std::max(brightest, channel(x)) : brightest;
        }
        std::vector<uint8_t> faces[3];
        for (uint32_t x = 0; has[y] && x < width; ++x)
        {
            for (int c = 0; row[x * 4u + 3u] >= 0x70u && channel(x) >= 0.9f * brightest && c < 3; ++c)
            {
                faces[c].push_back(row[x * 4u + c]);
            }
        }
        if (faces[0].empty())
        {
            continue;
        }
        at.push_back(y);
        weight.push_back(float(faces[0].size()));
        for (int c = 0; c < 3; ++c)
        {
            const auto middle = faces[c].begin() + faces[c].size() / 2u;
            std::nth_element(faces[c].begin(), middle, faces[c].end());
            value[c].push_back(float(*middle));
        }
    }
    oneWayRows(at, value, weight, out);
}

// A piece's colours from its texels (the GS's alpha): the edge's, the mean
// of the texels with ink next to a clear one (a shadowed word's shadow's,
// of its dark texels, black without any); the core's per row, the mean of
// the opaque texels at least two thirds of the way from the edge's
// lightness to the row's lightest (`coreShare` of the way, where given).
// Rows without core (and a bevel's darker
// first or last row) take the nearest row's. On a dark label (`onLabel`) the
// edge is the darker half of its texels, the others being the letters' own
// half tones: their mean, up to 26 on a label of 9, ringed the planets'
// names in grey. A first or last row of half tones alone (the tops of Ghost
// Ship's G and S, the tail of Mariglenn's g) takes the row inside sooner
// there. With `topBevel`, the core's first row left after that takes the row
// inside's too. So do the letters' tops under an accent, when darker than
// both rows beside them. With `darkRim` the edge's colour is that darker half
// too, its opacity every edge texel's, the rest as without a label. False
// when it has no edge or no core.
bool pieceColours(const uint8_t *rgba, uint32_t width, uint32_t height, PieceColours &out, bool shadowed = false,
                  float coreShare = 0.65f, bool onLabel = false, bool topBevel = false, bool darkRim = false,
                  int reliefRows = 0)
{
    auto at = [&](uint32_t x, uint32_t y) { return rgba + (size_t(y) * width + x) * 4u; };
    auto light = [](const uint8_t *t) { return (3.0f * t[0] + 6.0f * t[1] + float(t[2])) / 10.0f; };
    float edge[3] = {};
    uint32_t edges = 0u;
    uint8_t edgeAlpha = 0u;
    float top = 0.0f;
    std::vector<const uint8_t *> rim;
    for (uint32_t i = 0; i < width * height && shadowed; ++i)
    {
        if (rgba[i * 4u + 3u] != 0u)
        {
            top = std::max(top, light(rgba + i * 4u));
        }
    }
    for (uint32_t y = 0; y < height; ++y)
    {
        for (uint32_t x = 0; x < width; ++x)
        {
            const uint8_t *t = at(x, y);
            // A shadowed word's shadow: its dark texels, however clear. An
            // edged one's edge: the texels with ink next to a clear one.
            const bool counted =
                shadowed ? t[3] != 0u && light(t) < 0.35f * top
                         : t[3] >= 0x40u && (x == 0 || y == 0 || x + 1 == width || y + 1 == height ||
                                             at(x - 1, y)[3] < 0x20u || at(x + 1, y)[3] < 0x20u ||
                                             at(x, y - 1)[3] < 0x20u || at(x, y + 1)[3] < 0x20u);
            if (counted && (onLabel || darkRim))
            {
                rim.push_back(t);
                if (darkRim)
                {
                    // Its opacity from every edge texel: the darker half
                    // can be the half-clear fringe alone (the insect
                    // sheet's Cut, 0x5D of 0x80).
                    edgeAlpha = std::max(edgeAlpha, t[3]);
                }
            }
            else if (counted)
            {
                for (int c = 0; c < 3; ++c)
                {
                    edge[c] += t[c];
                }
                ++edges;
                edgeAlpha = std::max(edgeAlpha, t[3]);
            }
        }
    }
    if (!rim.empty())
    {
        std::sort(rim.begin(), rim.end(), [&](const uint8_t *a, const uint8_t *b) { return light(a) < light(b); });
        rim.resize((rim.size() + 1u) / 2u);
        for (const uint8_t *t : rim)
        {
            for (int c = 0; c < 3; ++c)
            {
                edge[c] += t[c];
            }
            ++edges;
            edgeAlpha = std::max(edgeAlpha, t[3]);
        }
    }
    if (edges == 0u && !shadowed)
    {
        return false;
    }
    edges = std::max(edges, 1u);
    for (int c = 0; c < 3; ++c)
    {
        out.edge[c] = static_cast<uint8_t>(edge[c] / float(edges) + 0.5f);
    }
    out.edgeAlpha = std::min<uint8_t>(edgeAlpha, 0x80u);
    const float dark = light(out.edge);
    const uint32_t rows = std::min(height, kPieceRows);
    float rise[kPieceRows] = {};
    int first = -1, last = -1;
    for (uint32_t y = 0; y < rows; ++y)
    {
        for (uint32_t x = 0; x < width; ++x)
        {
            if (at(x, y)[3] >= 0x70u)
            {
                rise[y] = std::max(rise[y], light(at(x, y)) - dark);
            }
        }
        if (rise[y] >= 24.0f)
        {
            first = first < 0 ? int(y) : first;
            last = int(y);
        }
    }
    // A bevel: the core's first or last row much darker than the next row
    // in (the menus' words' tops and bottoms). The typeface's letters, taller
    // or lower than the console's, would carry it over more rows (a shade
    // on Allies' l): those rows take the colour inside. A gradient (Press,
    // Story) darkens row by row and stays.
    const float bevel = onLabel ? 0.8f : 0.6f;
    auto inner = [&](int y, int step) {
        for (int i = y + step; i >= first && i <= last; i += step)
        {
            if (rise[i] >= 24.0f)
            {
                return i;
            }
        }
        return -1;
    };
    if (const int next = first >= 0 ? inner(first, 1) : -1; next >= 0 && rise[first] < bevel * rise[next])
    {
        rise[first] = 0.0f;
    }
    if (const int next = last >= 0 ? inner(last, -1) : -1; next >= 0 && rise[last] < bevel * rise[next])
    {
        rise[last] = 0.0f;
    }
    // A word's top bevel (PieceWord::bevel) the rule above passed by, a
    // row of stray texels over it having been the first: the core's first
    // row left takes the row inside's colour (the battle's CHALLENGE!: its
    // flat letters' tops a dark olive, its round ones' a pale gold; their
    // mean spread a grey band over the new letters' tops, the user,
    // 2026-12-18).
    for (int y = std::max(first, 0); topBevel && first >= 0 && y <= last; ++y)
    {
        if (rise[y] >= 24.0f)
        {
            if (inner(y, 1) >= 0)
            {
                rise[y] = 0.0f;
            }
            break;
        }
    }
    // A relief's last rows are its dark lower sides, not its faces: they take
    // the last face's row, and the sides' shade is drawn over it.
    // A first row of half tones takes the row inside's too.
    if (reliefRows > 0 && first >= 0 && last - first > 4 * reliefRows)
    {
        if (rise[first] < 0.95f * rise[first + 1])
        {
            rise[first] = 0.0f;
        }
        for (int i = 0; i < reliefRows; ++i)
        {
            rise[last - i] = 0.0f;
        }
        // Rows about half as light as one above and one below hold no face, nor
        // the darkish ones beside them: an accent's foot and the dark letters'
        // tops under it (the À of "À L'ENNEMI", which came out green, its
        // rows' colours fitted to them).
        float under[kPieceRows + 1u] = {}; // the lightest from each row down
        for (uint32_t y = rows; y-- > 0u;)
        {
            under[y] = std::max(under[y + 1u], rise[y]);
        }
        float over = 0.0f;
        for (uint32_t y = 0; y < rows; ++y)
        {
            uint32_t end = y;
            bool deep = false;
            for (; end < rows && rise[end] < 0.7f * std::min(over, under[end + 1u]); ++end)
            {
                deep = deep || rise[end] < 0.55f * std::min(over, under[end + 1u]);
            }
            if (deep)
            {
                std::fill(rise + y, rise + end, 0.0f);
            }
            y = std::max(y, end > 0u ? end - 1u : 0u);
            over = std::max(over, rise[y]);
        }
    }
    bool has[kPieceRows] = {};
    uint32_t texels[kPieceRows] = {};
    bool any = false;
    for (uint32_t y = 0; y < rows; ++y)
    {
        if (rise[y] < 24.0f)
        {
            continue;
        }
        const float lightest = dark + rise[y];
        float sum[3] = {};
        uint32_t count = 0u;
        for (uint32_t x = 0; x < width; ++x)
        {
            const uint8_t *t = at(x, y);
            if (t[3] >= 0x70u && light(t) >= dark + (lightest - dark) * coreShare)
            {
                for (int c = 0; c < 3; ++c)
                {
                    sum[c] += t[c];
                }
                ++count;
            }
        }
        for (int c = 0; c < 3; ++c)
        {
            out.rows[y][c] = static_cast<uint8_t>(sum[c] / float(count) + 0.5f);
        }
        texels[y] = count;
        has[y] = any = true;
    }
    // The top bevel of the letters under an accent (¡DESAFÍO!): the accent's
    // tip was the word's first row, so the letters' tops (the row with many
    // more texels than the accent's over it), darker than both that row and
    // the row inside, take the row inside's colour.
    for (uint32_t y = 1; topBevel && y + 1u < rows; ++y)
    {
        if (has[y - 1u] && has[y] && has[y + 1u] && texels[y] >= 4u * texels[y - 1u] &&
            light(out.rows[y]) < 0.9f * std::min(light(out.rows[y - 1u]), light(out.rows[y + 1u])))
        {
            std::memcpy(out.rows[y], out.rows[y + 1u], 3u);
        }
    }
    if (reliefRows > 0 && any)
    {
        reliefFaces(rgba, width, rows, has, out);
    }
    if (!any)
    {
        return false;
    }
    for (uint32_t y = 0; y < rows; ++y)
    {
        if (has[y])
        {
            continue;
        }
        int nearest = -1;
        for (uint32_t d = 1; d < rows && nearest < 0; ++d)
        {
            if (y >= d && has[y - d])
            {
                nearest = int(y - d);
            }
            else if (y + d < rows && has[y + d])
            {
                nearest = int(y + d);
            }
        }
        std::memcpy(out.rows[y], out.rows[nearest], 3u);
    }
    return true;
}

// A word of one colour (PieceWord::flat): every row in its lightest opaque
// texel's. A row's mean (pieceColours) counts the letters' half tones too:
// where a bar of theirs is thinner than a texel (the e's), the whole row came
// out darker, a grey band across the word (the Insectron's titles, 174 to 209
// where the console's letters have 209 in every row; the menus' older words
// of one colour too, Hunting Record's rows 33 levels apart).
void flatRows(const uint8_t *rgba, size_t texels, PieceColours &out)
{
    const auto light = [](const uint8_t *t) { return 3 * t[0] + 6 * t[1] + t[2]; };
    const uint8_t *lightest = nullptr;
    for (size_t i = 0; i < texels; ++i)
    {
        const uint8_t *t = rgba + i * 4u;
        if (t[3] >= 0x70u && (!lightest || light(t) > light(lightest)))
        {
            lightest = t;
        }
    }
    for (uint32_t y = 0; lightest && y < kPieceRows; ++y)
    {
        std::memcpy(out.rows[y], lightest, 3u);
    }
}

// The rows of a word on a light glow (PieceWord::halo) from its faces: each
// row's middle opaque texel by lightness, then a gradient of one way
// (oneWayRows). A row's lightest are its relief's light sides, a bar's top all
// along it (ERROR's E and R: a pale band over the gradient). A first row
// darker than the next is the letters' half tones, not their faces.
void faceRows(const uint8_t *rgba, uint32_t width, uint32_t height, PieceColours &out)
{
    const auto light = [](const uint8_t *t) { return 3 * t[0] + 6 * t[1] + t[2]; };
    const auto lighter = [&](const uint8_t *a, const uint8_t *b) { return light(a) < light(b); };
    const int edge = light(out.edge);
    std::vector<uint32_t> at;
    std::vector<float> value[3], weight;
    std::vector<const uint8_t *> middles;
    for (uint32_t y = 0; y < std::min(height, kPieceRows); ++y)
    {
        std::vector<const uint8_t *> texels;
        for (uint32_t x = 0; x < width; ++x)
        {
            const uint8_t *t = rgba + (size_t(y) * width + x) * 4u;
            if (t[3] >= 0x70u && std::max({t[0], t[1], t[2]}) >= 0x60u && light(t) > edge)
            {
                texels.push_back(t);
            }
        }
        // (A row of a few half tones, the round letters' tops, is no face.)
        if (texels.size() < 16u)
        {
            continue;
        }
        const auto middle = texels.begin() + texels.size() / 2u;
        std::nth_element(texels.begin(), middle, texels.end(), lighter);
        at.push_back(y);
        weight.push_back(float(texels.size()));
        middles.push_back(*middle);
    }
    if (middles.size() > 1u && light(middles[0]) < 0.95f * light(middles[1]))
    {
        at.erase(at.begin());
        weight.erase(weight.begin());
        middles.erase(middles.begin());
    }
    if (at.empty())
    {
        return;
    }
    for (const uint8_t *t : middles)
    {
        for (int c = 0; c < 3; ++c)
        {
            value[c].push_back(float(t[c]));
        }
    }
    oneWayRows(at, value, weight, out);
    for (uint32_t y = 0, i = 0; y < kPieceRows; ++y)
    {
        // (The rows between take the one above's, those over the first its.)
        i += i + 1u < at.size() && at[i + 1u] <= y ? 1u : 0u;
        if (y != at[i])
        {
            std::memcpy(out.rows[y], out.rows[at[i]], 3u);
        }
    }
}

// The internal scale last asked for a picture at (lookup), for a card drawn
// before the renderer asks for it.
std::atomic<uint32_t> g_lastScale{0u};

// A name card's job at a scale, the same whether the renderer asks for it or
// the card is drawn ahead: all of it is the table's.
Job cardJob(const NameCard &card, uint32_t scale)
{
    const PieceWord &first = kWords[card.word];
    uint64_t key = card.hash;
    for (const uint64_t value : {card.palette, uint64_t(scale) << 3u | 0x400u})
    {
        key ^= value;
        key *= 0x100000001b3ull;
    }
    Job job{key, first.style, 0, Ink{}, scale, false, Version::Glyph, {0u, 0u, 0u}};
    job.piece = true;
    job.word = &first;
    job.regionWidth = card.width;
    job.regionHeight = card.height;
    PieceColours colours;
    // The most the cards' shadow covers of the scene on the console, 0.84.
    colours.edgeAlpha = 0x6Cu;
    std::memcpy(colours.edge, card.shadow, 3u);
    for (auto &row : colours.rows)
    {
        std::memcpy(row, card.letters, 3u);
    }
    for (uint32_t i = 0; i < card.words; ++i)
    {
        const PieceWord &word = kWords[card.word + i];
        // Drawn in a box of kCardRoom texels around the word, for its shadow.
        constexpr uint32_t kCardRoom = 4u;
        const uint32_t x0 = word.x > kCardRoom ? word.x - kCardRoom : 0u;
        const uint32_t y0 = word.y > kCardRoom ? word.y - kCardRoom : 0u;
        const uint32_t x1 = std::min<uint32_t>(card.width, word.x + word.width + kCardRoom);
        const uint32_t y1 = std::min<uint32_t>(card.height, word.y + word.height + kCardRoom);
        const uint32_t ox = word.x - x0, oy = word.y - y0;
        Job part{key, word.style, 0,
                 Ink{static_cast<uint16_t>(word.inkLeft + ox), static_cast<uint16_t>(word.inkRight + ox),
                     static_cast<uint16_t>(word.inkBottom + oy)},
                 scale, false, Version::Glyph, {0u, 0u, 0u}};
        part.piece = true;
        part.word = &word;
        part.regionWidth = static_cast<uint16_t>(x1 - x0);
        part.regionHeight = static_cast<uint16_t>(y1 - y0);
        part.screenX = static_cast<uint16_t>(x0);
        part.screenY = static_cast<uint16_t>(y0);
        part.offsetX = static_cast<uint16_t>(ox);
        part.offsetY = static_cast<uint16_t>(oy);
        part.colours = colours;
        job.parts.push_back(std::move(part));
    }
    return job;
}

// lookupCard's and lookupWord's answer when the table knows nothing there.
constexpr int kNoWord = -1;

// A name card drawn, its whole picture: ours, or kNoWord.
int lookupCard(const dq8::gfx::RegionRequest &request, uint64_t clut, uint32_t &width, uint32_t &height,
               std::vector<uint8_t> &rgba)
{
    uint64_t hash = 0u;
    for (const NameCard &card : kNameCards)
    {
        if (!card.files || card.palette != clut || request.x != 0u || request.y != 0u ||
            card.width != request.width || card.height != request.height)
        {
            continue;
        }
        hash = hash ? hash : hashRgba(request.full, request.width * request.height);
        if (card.hash != hash)
        {
            continue;
        }
        if (!request.ahead)
        {
            std::lock_guard<std::mutex> lock(g_jobsMutex);
            g_awaitedCard = g_awaitedCard == &card ? nullptr : g_awaitedCard;
        }
        Job job = cardJob(card, request.scale);
        if (!g_sheetDirectory.empty())
        {
            job.console.assign(request.full, request.full + size_t(request.width) * request.height * 4u);
        }
        if (g_trace)
        {
            static std::mutex loggedMutex;
            static std::unordered_set<uint64_t> logged;
            std::lock_guard<std::mutex> lock(loggedMutex);
            if (logged.insert(job.key).second)
            {
                std::fprintf(stderr, "[typeface] card %s (%ux%u), %u words\n", card.files, request.width,
                             request.height, unsigned(card.words));
            }
        }
        return answer(job, request.ahead, width, height, rgba);
    }
    return kNoWord;
}

// PathLocalize(to, path) writes a file's name as it is in the game's
// language ("event/boss_name/?/e002_bn_?.img", each ? an EN); the loader calls
// it for every file asked for. A scene asks for its name card as it starts,
// seconds before it shows it, at full strength at once (EvCmdMenuWinCastImage
// comes a frame or two before): drawn from here on, or the console's letters
// would show first, for as long as ours take (a third of a second for the
// widest at 8x).
constexpr uint32_t kPathLocalize = 0x001C28C0u;
PS2Runtime::RecompiledFunction g_originalPathLocalize = nullptr;

// The awaited card queued ahead of the glyphs, unless it is made or queued:
// as its file is asked for, and again when the pictures are forgotten before
// it shows (under g_jobsMutex).
void queueAwaitedCard()
{
    const uint32_t scale = g_lastScale.load(std::memory_order_relaxed);
    // The sheets show the console's card beside ours, which only the
    // renderer's asking brings: not ahead with them.
    if (!g_awaitedCard || scale == 0u || !g_enabled.load(std::memory_order_relaxed) ||
        !g_drawAhead.load(std::memory_order_relaxed) || !g_sheetDirectory.empty())
    {
        return;
    }
    Job job = cardJob(*g_awaitedCard, scale);
    if (g_ready.count(job.key) == 0u && !isKept(job) && g_asked.insert(job.key).second)
    {
        g_aheadKeys.insert(job.key);
        job.generation = g_generation;
        g_ahead.push_front(std::move(job));
        g_wake.notify_one();
    }
}

void cardRequested(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t path)
{
    constexpr size_t kLongest = 0x80u; // the loader's own buffer
    path &= kRdramSize - 1u;
    if (path + kLongest > kRdramSize)
    {
        return;
    }
    const char *text = reinterpret_cast<const char *>(getConstMemPtr(rdram, path));
    std::string file(text, strnlen(text, kLongest));
    file.erase(0u, file.find_last_of('/') + 1u);
    std::transform(file.begin(), file.end(), file.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    rg::texturePack::gameFileRequested(file);
    const std::string asked = ' ' + file + ' ';
    for (const NameCard &card : kNameCards)
    {
        if (!card.files || (' ' + std::string(card.files) + ' ').find(asked) == std::string::npos)
        {
            continue;
        }
        std::lock_guard<std::mutex> lock(g_jobsMutex);
        g_awaitedCard = &card;
        queueAwaitedCard();
        return;
    }
}

void pathLocalize(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    rg::hooks::callThen(g_originalPathLocalize, rdram, ctx, runtime, &cardRequested, getRegU32(ctx, 4));
}

// The buttons' picture (gaiji2.img): its letters (the framed S, a weapon's
// last sign) are icons of a set with drawings, so a texture pack's picture of
// one goes before ours, as for the button icons (docs/TEXTURE_PACKS.md). The
// European text's picture has a palette of its own, one for its languages.
constexpr uint64_t kIconsPalettes[] = {0x844F1E0969532C9Dull, 0xABC297AD9E59B826ull};

bool isIcon(const PieceWord &word)
{
    return word.palette == kIconsPalettes[0] || word.palette == kIconsPalettes[1];
}

// A word of the menus' pictures in the piece drawn: its box inside the
// piece and its texels the table's. Redrawn when the piece holds the word on
// a clear background, other art two texels or more away kept; a word the
// table marks as printed on a button (the framed Player) with the button's
// fill put back under it; any other word printed on art stays the game's.
// kNoWord when no word of the table is there. With `onlyWord`, that word alone is
// looked for, and its job goes to `line` instead of being drawn: the second
// line of a tag's word (the German "Erwach-", "sen").
int lookupWord(const dq8::gfx::RegionRequest &request, uint64_t clut, uint32_t &width, uint32_t &height,
               std::vector<uint8_t> &rgba, const PieceWord *onlyWord = nullptr, Job *line = nullptr)
{
    // A word is redrawn in a piece up to kWordRows tall, but on art: the
    // Revelation Flow's title is drawn with its frame's wood, 46 rows; and a
    // word in relief: the place names' letters, each its whole cell of 50. A piece
    // wider than kPieceColumns or taller than kPieceRows: only a word on a
    // screen's fill (the GAME OVER).
    const bool whole = request.width > kPieceColumns || request.height > kPieceRows;
    for (const PieceWord &word : kWords)
    {
        if ((onlyWord && &word != onlyWord) || !word.style || word.onCard || word.palette != clut || word.x < request.x ||
            word.y < request.y ||
            word.x + word.width > request.x + request.width || word.y + word.height > request.y + request.height ||
            (whole && (word.backing != kOnScreen || word.height > kPieceRows)) ||
            (request.height > kWordRows && !word.ruled && !word.halo && !word.boxed && word.relief <= 0.0f && word.backing != kOnArt && word.backing != kOnPlate &&
             word.backing != kOnScreen && word.backing != kOnFrame && word.backing != kOnBalloon &&
             word.backing != kOnShape))
        {
            continue;
        }
        const uint32_t ox = word.x - request.x, oy = word.y - request.y;
        std::vector<uint8_t> box(size_t(word.width) * word.height * 4u);
        for (uint32_t y = 0; y < word.height; ++y)
        {
            std::memcpy(&box[size_t(y) * word.width * 4u], request.full + (size_t(oy + y) * request.width + ox) * 4u,
                        size_t(word.width) * 4u);
        }
        if (hashRgba(box.data(), uint32_t(word.width) * word.height) != word.hash)
        {
            continue;
        }
        if (isIcon(word) && rg::texturePack::hasPicture(request))
        {
            return dq8::gfx::kRegionNone;
        }
        // The piece holds the word alone (clear around its box), or other art
        // too, wordRoom texels or more from the box (the story screen's
        // "Press" and its button): that art is kept as the game draws it.
        // (None for a word marked as inside its frame: PieceWord::boxed.)
        const uint32_t wordRoom = word.boxed ? 0u : 2u;
        // A rule wider than its word (ruled): its shadow's first rows, beside
        // the box's last ones, are the game's too.
        constexpr uint32_t kRuleShadow = 4u;
        const uint32_t nearEnd = word.ruled ? oy + word.height - std::min<uint32_t>(word.height, kRuleShadow)
                                            : oy + word.height + wordRoom;
        bool alone = true, roomy = true;
        for (uint32_t y = 0; y < request.height && roomy; ++y)
        {
            for (uint32_t x = 0; x < request.width && roomy; ++x)
            {
                const bool inside = x >= ox && x < ox + word.width && y >= oy && y < oy + word.height;
                const bool near = x + wordRoom >= ox && x < ox + word.width + wordRoom && y + wordRoom >= oy &&
                                  y < nearEnd;
                if (!inside && request.full[(size_t(y) * request.width + x) * 4u + 3u] != 0u)
                {
                    alone = false;
                    roomy = !near;
                }
            }
        }
        // A word on a button: the button around it is kept, its fill put
        // back under the word from the texels left and right of the box. On
        // a band, the band put back from its own texels in the box; on art,
        // the art from beside each run of the word's texels.
        const bool buttonLike = word.backing == kOnButton || word.backing == kOnPlate || word.backing == kOnBalloon ||
                                word.backing == kOnStrip;
        const bool onButton = buttonLike && ox >= 1u && ox + word.width < request.width;
        const bool backed = onButton || word.backing == kOnBar || word.backing == kOnArt || word.backing == kOnPanel ||
                            word.backing == kOnScreen || word.backing == kOnFrame || word.backing == kOnTag ||
                            word.backing == kOnShape;
        // On a tag or a shape: whose each texel of the box is, and the colours
        // put back.
        const bool mapped = word.backing == kOnTag || word.backing == kOnShape;
        std::vector<uint8_t> kinds;
        std::vector<uint32_t> tagRows;
        uint32_t shapeColour = 0u;
        if (mapped && !(word.backing == kOnTag ? tagWord(box, word.width, word.height, kinds, tagRows)
                                               : shapeWord(box, word.width, word.height, kinds, shapeColour)))
        {
            return dq8::gfx::kRegionNone;
        }
        // On a panel: the frame's texels in the box and the panel's own
        // (see-through dark: the panel, and the console word's soft shadow on
        // it), left out of the word's colours; its opaque dark texels (alpha
        // 0x78 and over, of the console's 0x80) are its edge.
        const std::vector<uint8_t> frame =
            word.backing == kOnPanel
                ? panelFrame(request.full, request.width, request.height, ox, oy, word.width, word.height)
                : std::vector<uint8_t>();
        // The panel's colour: the commonest of its see-through dark texels in
        // the box, or, on an opaque panel (Team Command's, in every
        // language), of all its dark ones.
        uint32_t panelColour = 0u;
        bool panelFound = false, panelOpaque = false;
        for (int pass = 0; word.backing == kOnPanel && pass < 2 && !panelFound; ++pass)
        {
            std::vector<std::pair<uint32_t, uint32_t>> seen;
            for (size_t i = 0; i < box.size(); i += 4u)
            {
                const uint8_t *t = &box[i];
                if (t[3] == 0u || (pass == 0 && t[3] >= 0x78u) || panelLight(t))
                {
                    continue;
                }
                uint32_t colour;
                std::memcpy(&colour, t, 4u);
                auto at = std::find_if(seen.begin(), seen.end(), [&](const auto &s) { return s.first == colour; });
                if (at == seen.end())
                {
                    seen.emplace_back(colour, 0u);
                    at = seen.end() - 1;
                }
                ++at->second;
            }
            const auto most =
                std::max_element(seen.begin(), seen.end(), [](const auto &a, const auto &b) { return a.second < b.second; });
            if (most != seen.end())
            {
                panelColour = most->first;
                panelFound = true;
                panelOpaque = pass == 1;
            }
        }
        // On a screen: the fill is the box's commonest colour.
        uint32_t fill = 0u;
        if (word.backing == kOnScreen)
        {
            std::vector<uint32_t> colours(box.size() / 4u);
            std::memcpy(colours.data(), box.data(), box.size());
            std::sort(colours.begin(), colours.end());
            size_t best = 0u;
            for (size_t i = 0u; i < colours.size();)
            {
                size_t end = i;
                while (end < colours.size() && colours[end] == colours[i])
                {
                    ++end;
                }
                if (end - i > best)
                {
                    best = end - i;
                    fill = colours[i];
                }
                i = end;
            }
        }
        const auto kindHere = [&](const uint8_t *t) {
            if (mapped)
            {
                // Its edge the texels under 45 of lightness, the darker of
                // its shading on what is behind it.
                const uint8_t kind = kinds[size_t(t - box.data()) / 4u];
                return kind == kWordLight                          ? ButtonTexel::Core
                       : kind == kWordDark && lightTenths(t) < 450 ? ButtonTexel::Edge
                                                                   : ButtonTexel::Fill;
            }
            if (word.backing == kOnScreen)
            {
                return std::memcmp(t, &fill, 4u) == 0 ? ButtonTexel::Fill
                       : panelLight(t)                ? ButtonTexel::Core
                                                      : ButtonTexel::Edge;
            }
            return word.backing != kOnPanel ? backingKind(word.backing, t)
                   : panelLight(t)          ? ButtonTexel::Core
                   : t[3] >= 0x78u && !(panelOpaque && std::memcmp(t, &panelColour, 4u) == 0) ? ButtonTexel::Edge
                                                                                              : ButtonTexel::Fill;
        };
        const auto backingHere = [&](uint32_t x, uint32_t y) {
            const uint8_t *row = &box[size_t(y) * word.width * 4u];
            if (mapped)
            {
                return kinds[size_t(y) * word.width + x] == kBehind;
            }
            if (word.backing == kOnFrame)
            {
                return !frameWord(request.full, request.width, request.height, ox + x, oy + y);
            }
            return word.backing == kOnPanel || word.backing == kOnScreen
                       ? (word.backing == kOnPanel && frame[size_t(y) * word.width + x] != 0u) ||
                             kindHere(row + size_t(x) * 4u) == ButtonTexel::Fill
                       : backingAt(word.backing, row, word.width, x);
        };
        if (buttonLike && !onButton)
        {
            // No fill beside the box to put back under it: left the game's
            // (redrawn plainly, the fill would be read as its colours and the
            // button left with a hole).
            return dq8::gfx::kRegionNone;
        }
        if (backed)
        {
            alone = false;
            roomy = true;
        }
        // On a button, a band or art the core meets the fill here and there,
        // and the texels next to the cleared fill are not all edge: the
        // edge's colour is its dark texels' (those of the word's own). On a
        // screen, those beside the core alone: the GAME OVER's bright blue
        // rim, not its glow, dark blue fading into the black.
        const auto rimAt = [&](uint32_t x, uint32_t y) {
            if (word.backing != kOnScreen)
            {
                return true;
            }
            const auto core = [&](uint32_t cx, uint32_t cy) {
                return cx < word.width && cy < word.height &&
                       kindHere(&box[(size_t(cy) * word.width + cx) * 4u]) == ButtonTexel::Core;
            };
            return core(x - 1u, y) || core(x + 1u, y) || core(x, y - 1u) || core(x, y + 1u);
        };
        float sum[3] = {};
        uint32_t count = 0u;
        for (uint32_t y = 0; y < word.height && backed; ++y)
        {
            const uint8_t *row = &box[size_t(y) * word.width * 4u];
            for (uint32_t x = 0; x < word.width; ++x)
            {
                const uint8_t *t = row + size_t(x) * 4u;
                if (kindHere(t) == ButtonTexel::Edge && t[3] >= 0x40u && !backingHere(x, y) && rimAt(x, y))
                {
                    for (int c = 0; c < 3; ++c)
                    {
                        sum[c] += t[c];
                    }
                    ++count;
                }
            }
        }
        uint8_t edge[4] = {0u, 0u, 0u, 0x7Fu};
        for (int c = 0; c < 3 && count; ++c)
        {
            edge[c] = static_cast<uint8_t>(sum[c] / float(count) + 0.5f);
        }
        if ((word.backing == kOnButton || word.backing == kOnStrip || (word.backing == kOnShape && word.darkEdge)) && count)
        {
            // On a button (and on a shape for a word marked so: the framed S, 10
            // to 42) the dark texels can run from the edge's own near
            // black to its blends with the fill (the Factory's "Incomplete":
            // 10 to 44, their mean 27, and the word came out ringed in dark
            // grey where the console's reads black): the edge is then the
            // darker half of them. Where they run close together (the framed
            // "Player", 30 to 43) the mean stands.
            const auto light = [](const uint8_t *t) { return 3u * t[0] + 6u * t[1] + t[2]; };
            std::vector<uint32_t> lights;
            for (uint32_t y = 0; y < word.height; ++y)
            {
                const uint8_t *row = &box[size_t(y) * word.width * 4u];
                for (uint32_t x = 0; x < word.width; ++x)
                {
                    const uint8_t *t = row + size_t(x) * 4u;
                    if (kindHere(t) == ButtonTexel::Edge && t[3] >= 0x40u && !backingHere(x, y))
                    {
                        lights.push_back(light(t));
                    }
                }
            }
            std::nth_element(lights.begin(), lights.begin() + lights.size() / 2, lights.end());
            const uint32_t median = lights[lights.size() / 2];
            const auto [lowest, highest] = std::minmax_element(lights.begin(), lights.end());
            // Twenty grey levels, in light()'s tenths.
            const bool wide = *highest - *lowest > 200u;
            float darker[3] = {};
            uint32_t darkerCount = 0u;
            for (uint32_t y = 0; y < word.height; ++y)
            {
                const uint8_t *row = &box[size_t(y) * word.width * 4u];
                for (uint32_t x = 0; x < word.width; ++x)
                {
                    const uint8_t *t = row + size_t(x) * 4u;
                    if (kindHere(t) == ButtonTexel::Edge && t[3] >= 0x40u && !backingHere(x, y) &&
                        light(t) <= median)
                    {
                        for (int c = 0; c < 3; ++c)
                        {
                            darker[c] += t[c];
                        }
                        ++darkerCount;
                    }
                }
            }
            for (int c = 0; c < 3 && wide; ++c)
            {
                edge[c] = static_cast<uint8_t>(darker[c] / float(darkerCount) + 0.5f);
            }
        }
        // The colours from the word alone, its rows the piece's: on a button
        // or art, the fill's texels left out; on a band, they take the edge's
        // colour, so the core is read against its own edge as the table's fit
        // read it (pieces.py load_words).
        std::vector<uint8_t> only(size_t(request.width) * request.height * 4u, 0u);
        for (uint32_t y = 0; y < word.height; ++y)
        {
            std::memcpy(&only[(size_t(oy + y) * request.width + ox) * 4u], &box[size_t(y) * word.width * 4u],
                        size_t(word.width) * 4u);
            for (uint32_t x = 0; x < word.width && backed; ++x)
            {
                if (mapped && count && kinds[size_t(y) * word.width + x] == kWordDark)
                {
                    // Read against its own edge, as pieces.py load_words does.
                    std::memcpy(&only[(size_t(oy + y) * request.width + ox + x) * 4u], edge, 4u);
                }
                else if (backingHere(x, y))
                {
                    uint8_t *t = &only[(size_t(oy + y) * request.width + ox + x) * 4u];
                    if (word.backing == kOnBar && count)
                    {
                        std::memcpy(t, edge, 4u);
                    }
                    else
                    {
                        std::memset(t, 0, 4u);
                    }
                }
            }
        }
        // On a light glow, the letters alone: the glow is the lightest there.
        std::vector<uint8_t> letters;
        float glow[3] = {}, glowWeight = 0.0f;
        if (word.halo)
        {
            letters = only;
            for (size_t i = 0; i < letters.size(); i += 4u)
            {
                if (uint8_t *t = &letters[i]; haloTexel(t))
                {
                    for (int c = 0; c < 3; ++c)
                    {
                        glow[c] += t[1] >= kHaloLight ? float(t[c]) * t[3] : 0.0f;
                    }
                    glowWeight += t[1] >= kHaloLight ? float(t[3]) : 0.0f;
                    std::memset(t, 0, 4u);
                }
            }
        }
        const std::vector<uint8_t> &read = word.halo ? letters : only;
        PieceColours colours;
        bool coloured = false;
        if (whole)
        {
            // Its rows run past kPieceRows: the colours from the word's box
            // alone, its rows from the box's top.
            std::vector<uint8_t> inBox(size_t(word.width) * word.height * 4u);
            for (uint32_t y = 0; y < word.height; ++y)
            {
                std::memcpy(&inBox[size_t(y) * word.width * 4u], &only[(size_t(oy + y) * request.width + ox) * 4u],
                            size_t(word.width) * 4u);
            }
            coloured = roomy && pieceColours(inBox.data(), word.width, word.height, colours, word.shadowStrength > 0.0f,
                                             0.65f, false, false, word.darkEdge);
            colours.rowsFrom = static_cast<uint16_t>(oy);
            // The rows below the box, the box's last one's.
            for (uint32_t y = word.height; coloured && y < kPieceRows; ++y)
            {
                std::memcpy(colours.rows[y], colours.rows[word.height - 1u], 3u);
            }
        }
        else
        {
            coloured = roomy && pieceColours(read.data(), request.width, request.height, colours,
                                             word.shadowStrength > 0.0f, 0.65f, word.onLabel, word.bevel,
                                             word.darkEdge, int(std::ceil(word.relief)));
            // (A small one keeps its rows from reliefFaces, as a word without a glow:
            // in strokes of two or three texels the middle one is a half tone,
            // and the Insectron's turns came out dull.)
            if (coloured && word.halo && word.height > 24u)
            {
                faceRows(read.data(), request.width, request.height, colours);
            }
            if (coloured && (word.flat || word.rim > 0.0f))
            {
                flatRows(only.data(), only.size() / 4u, colours);
            }
        }
        if (coloured && backed && count)
        {
            std::memcpy(colours.edge, edge, 3u);
        }
        if (coloured && word.rim > 0.0f)
        {
            const uint8_t *darkest = nullptr;
            for (size_t i = 0; i < read.size(); i += 4u)
            {
                const uint8_t *t = &read[i];
                if (t[3] >= 0x40u && (!darkest || t[0] + t[1] + t[2] < darkest[0] + darkest[1] + darkest[2]))
                {
                    darkest = t;
                }
            }
            if (darkest)
            {
                std::copy(darkest, darkest + 3, colours.edge);
            }
            colours.edgeAlpha = static_cast<uint8_t>(word.rim * 128.0f + 0.5f);
        }
        if (coloured && !backed && word.shadowStrength > 0.0f && word.shadowEdge > 0.0f)
        {
            // An edge and a shadow: where the word's solid dark texels (its
            // edge) and its clear ones (its shadow) are of two colours, each
            // keeps its own (the briefing's "Story": black, and a blue glow).
            // Of one colour, as the Settings' words, the mean of both stands.
            const auto light = [](const uint8_t *t) { return (3.0f * t[0] + 6.0f * t[1] + float(t[2])) / 10.0f; };
            float top = 0.0f;
            for (size_t i = 0; i < read.size(); i += 4u)
            {
                if (read[i + 3u] != 0u)
                {
                    top = std::max(top, light(&read[i]));
                }
            }
            float solid[3] = {}, clear[3] = {}, clearWeight = 0.0f;
            uint32_t solids = 0u;
            for (size_t i = 0; i < read.size(); i += 4u)
            {
                const uint8_t *t = &read[i];
                if (t[3] == 0u || light(t) >= 0.5f * top)
                {
                    continue;
                }
                // A relief's dark sides are not its edge: told by their
                // brightest channel (BATTLE START's, dark red).
                if (t[3] >= 0x60u && light(t) < 0.35f * top &&
                    (word.relief <= 0.0f || std::max({t[0], t[1], t[2]}) < 0.3f * top))
                {
                    for (int c = 0; c < 3; ++c)
                    {
                        solid[c] += t[c];
                    }
                    ++solids;
                }
                else if (t[3] < 0x30u)
                {
                    for (int c = 0; c < 3; ++c)
                    {
                        clear[c] += float(t[c]) * t[3];
                    }
                    clearWeight += t[3];
                }
            }
            if (word.halo)
            {
                std::copy(glow, glow + 3, clear);
                clearWeight = glowWeight;
            }
            if (solids >= 8u && clearWeight >= 8.0f * 0x20)
            {
                int apart = 0;
                for (int c = 0; c < 3; ++c)
                {
                    solid[c] /= float(solids);
                    clear[c] /= clearWeight;
                    apart = std::max(apart, std::abs(int(solid[c]) - int(clear[c])));
                }
                if (apart >= 48 || word.relief > 0.0f)
                {
                    for (int c = 0; c < 3; ++c)
                    {
                        colours.edge[c] = static_cast<uint8_t>(solid[c] + 0.5f);
                        colours.shadow[c] = static_cast<uint8_t>(clear[c] + 0.5f);
                    }
                    colours.ownShadow = true;
                    if (g_trace)
                    {
                        std::fprintf(stderr, "[typeface] word '%s': edge %d %d %d, shadow %d %d %d\n", word.style->name,
                                     colours.edge[0], colours.edge[1], colours.edge[2], colours.shadow[0],
                                     colours.shadow[1], colours.shadow[2]);
                    }
                }
            }
        }
        if (g_trace)
        {
            static std::mutex loggedMutex;
            static std::unordered_set<uint64_t> logged;
            std::lock_guard<std::mutex> lock(loggedMutex);
            if (logged.insert(word.hash ^ (uint64_t(request.width) << 48u | uint64_t(request.height) << 40u |
                                           (request.bold ? 1u : 0u)))
                    .second)
            {
                std::fprintf(stderr, "[typeface] word '%s' (%ux%u at %u,%u%s)%s\n", word.style->name, request.width,
                             request.height, request.x, request.y, request.bold ? ", bold" : "",
                             !roomy     ? ": art next to it in its piece, left as it is"
                             : !coloured ? ": no colours read"
                             : !alone    ? ", the rest of its piece kept"
                                         : "");
            }
        }
        if (!coloured)
        {
            return dq8::gfx::kRegionNone;
        }
        // The picture is the word's, and with other art in the piece that
        // art's too (the button beside "Press" changes with the controller).
        uint64_t key = word.hash;
        for (const uint64_t value :
             {uint64_t(request.scale) << 3u | 0x200u,
              uint64_t(ox) << 48u | uint64_t(oy) << 32u | uint64_t(request.width) << 16u | request.height,
              alone ? 0u : hashRgba(request.full, request.width * request.height)})
        {
            key ^= value;
            key *= 0x100000001b3ull;
        }
        // The console word's ink in the piece.
        const Ink ink{static_cast<uint16_t>(word.inkLeft + ox), static_cast<uint16_t>(word.inkRight + ox),
                      static_cast<uint16_t>(word.inkBottom + oy)};
        Job job{key, word.style, 0, ink, request.scale, false, Version::Glyph, {0u, 0u, 0u}};
        job.piece = true;
        job.word = &word;
        job.regionWidth = static_cast<uint16_t>(request.width);
        job.regionHeight = static_cast<uint16_t>(request.height);
        job.offsetX = static_cast<uint16_t>(ox);
        job.offsetY = static_cast<uint16_t>(oy);
        job.colours = colours;
        // (A relief's shadow is its letters' own, softShadow: read as a glow it
        // came out pale inside them, and black under blue ones.)
        if (colours.ownShadow && (word.relief <= 0.0f || word.halo))
        {
            job.glow = wordGlow(only.data(), request.width, request.height, word.halo);
        }
        job.keep = !alone;
        job.clut = request.clut;
        job.regionX = request.x;
        job.regionY = request.y;
        if (job.keep || !g_sheetDirectory.empty())
        {
            job.console.assign(request.full, request.full + size_t(request.width) * request.height * 4u);
        }
        if (backed && !g_sheetDirectory.empty())
        {
            // The sheet shows the game's piece, not the backing put back.
            job.sheetConsole = job.console;
        }
        if (onButton)
        {
            // The kept art's box: each row the fill from the nearest fill
            // texel left of the box to the nearest right of it (the fill
            // shades across; a texel of the word's edge just outside the box
            // is passed over), within three texels, or the one next to it.
            // The lightest of those fill texels: one beside the word's edge
            // is a blend with it, still blue enough to pass for fill, and
            // left a dark streak across the row (2026-11-29, the user: a
            // smudge behind the e and the r of the Helvetica Player, whose
            // letters no longer cover it). The texels passed over on the
            // way to it are the console word's edge outside the box, and take
            // the fill's colour too (a dark dot stayed right of the r).
            struct SideFill
            {
                const uint8_t *texel = nullptr;
                int at = 0; // texels passed over on the way to it
            };
            const auto fillAt = [&](uint32_t y, uint32_t from, int step, bool pure) {
                SideFill best;
                int bestLight = -1;
                for (int n = 0; n < 3; ++n)
                {
                    const int x = int(from) + n * step;
                    if (x < 0 || x >= int(request.width))
                    {
                        break;
                    }
                    const uint8_t *t = &request.full[(size_t(y) * request.width + uint32_t(x)) * 4u];
                    const int light = 3 * t[0] + 6 * t[1] + t[2];
                    if (backingKind(word.backing, t) == ButtonTexel::Fill && light > bestLight &&
                        (!pure || int(t[1]) - int(t[0]) >= 0x18))
                    {
                        best = {t, n};
                        bestLight = light;
                    }
                }
                return best;
            };
            // Each row's fill on a side of the box, a colour a row. Where the
            // button's blue has its green well over its red (the framed
            // Player's), only such texels: a frame's dark gold and a purple
            // blend with the word's edge pass for fill too. Where no row has
            // one (the Factory's Incomplete), any fill.
            const auto fillsOf = [&](uint32_t from, int step) {
                using Colour = std::array<uint8_t, 4>;
                const auto consoleAt = [&](uint32_t row, int n) {
                    return &job.console[(size_t(oy + row) * request.width + uint32_t(int(from) + n * step)) * 4u];
                };
                const auto fullAt = [&](uint32_t y) { return &request.full[(size_t(y) * request.width + from) * 4u]; };
                std::vector<Colour> colours(word.height);
                if (word.backing != kOnButton)
                {
                    return colours;
                }
                std::vector<SideFill> side(word.height);
                bool found = false, blue = false;
                for (const bool pure : {true, false})
                {
                    for (uint32_t row = 0; row < word.height && !found; ++row)
                    {
                        side[row] = fillAt(oy + row, from, step, pure);
                    }
                    found = std::any_of(side.begin(), side.end(), [](const SideFill &f) { return f.texel != nullptr; });
                    blue = blue || (pure && found);
                }
                // The fill only darkens or only lightens down the button: a
                // row darker than one above it and than one below it is a
                // blend with the word's edge (beside the Italian
                // "Giocatore"'s G, a violet and a dark band across the fill).
                const std::vector<SideFill> read = side;
                const auto lighter = [&](uint32_t a, uint32_t b) {
                    return read[a].texel && int(read[a].texel[1]) > int(read[b].texel[1]) + 6;
                };
                for (uint32_t row = 0; row < word.height && blue; ++row)
                {
                    bool above = false, below = false;
                    for (uint32_t other = 0; other < word.height && read[row].texel; ++other)
                    {
                        (other < row ? above : below) |= other != row && lighter(other, row);
                    }
                    if (above && below)
                    {
                        side[row] = {};
                    }
                }
                for (uint32_t row = 0; row < word.height; ++row)
                {
                    if (side[row].texel)
                    {
                        std::memcpy(colours[row].data(), side[row].texel, 4u);
                        for (int n = 0; n < side[row].at; ++n)
                        {
                            std::memcpy(consoleAt(row, n), side[row].texel, 4u);
                        }
                        continue;
                    }
                    // A row with no fill on this side, the word's edge
                    // reaching the button's frame there ("Giocatore" again):
                    // between the fills of the nearest rows that have one, or
                    // the nearest's. The texel next to the box is that edge,
                    // and takes the colour too; past the last row with fill,
                    // only on a blue button and unless it is the frame's
                    // corner, of the colour of the frame's line beyond the box.
                    const uint8_t *above = nullptr, *below = nullptr;
                    uint32_t up = 0u, down = 0u;
                    for (uint32_t n = 1u; n <= row && !above; ++n)
                    {
                        above = side[row - n].texel;
                        up = n;
                    }
                    for (uint32_t n = 1u; row + n < word.height && !below; ++n)
                    {
                        below = side[row + n].texel;
                        down = n;
                    }
                    const uint8_t *beside = fullAt(oy + row);
                    if (!above && !below)
                    {
                        std::memcpy(colours[row].data(), beside, 4u);
                        continue;
                    }
                    for (int c = 0; c < 4; ++c)
                    {
                        colours[row][c] = !above   ? below[c]
                                          : !below ? above[c]
                                                   : static_cast<uint8_t>((above[c] * down + below[c] * up + (up + down) / 2u) / (up + down));
                    }
                    bool wipe = above && below;
                    if (!wipe && blue)
                    {
                        const uint32_t beyond = above ? oy + word.height : oy - 1u; // (oy 0: wraps past the piece)
                        const uint8_t *frame = beyond < request.height ? fullAt(beyond) : nullptr;
                        wipe = frame && (std::abs(int(beside[0]) - int(frame[0])) > 2 || std::abs(int(beside[1]) - int(frame[1])) > 2 ||
                                         std::abs(int(beside[2]) - int(frame[2])) > 2);
                    }
                    if (wipe)
                    {
                        std::memcpy(consoleAt(row, 0), colours[row].data(), 4u);
                    }
                }
                return colours;
            };
            const auto lefts = fillsOf(ox - 1u, -1), rights = fillsOf(ox + word.width, 1);
            for (uint32_t y = oy; y < oy + word.height && word.backing == kOnButton; ++y)
            {
                const auto &left = lefts[y - oy];
                const auto &right = rights[y - oy];
                for (uint32_t x = 0; x < word.width; ++x)
                {
                    const float t = float(x + 1u) / float(word.width + 1u);
                    uint8_t *to = &job.console[(size_t(y) * request.width + ox + x) * 4u];
                    for (int c = 0; c < 4; ++c)
                    {
                        to[c] = static_cast<uint8_t>(float(left[c]) + (float(right[c]) - float(left[c])) * t + 0.5f);
                    }
                }
            }
            // On a bar: each row of the box, and of the console's edge round
            // it, from the bar's texel a little left of it to the one right.
            if (word.backing == kOnStrip)
            {
                constexpr uint32_t kClear = 5u;
                const uint32_t left = ox - std::min(ox, kClear), right = std::min(request.width - 1u, ox + word.width + kClear - 1u);
                for (uint32_t y = oy - std::min(oy, 1u); y < std::min(request.height, oy + word.height + 2u); ++y)
                {
                    const uint8_t *from = &request.full[(size_t(y) * request.width + left) * 4u];
                    const uint8_t *towards = &request.full[(size_t(y) * request.width + right) * 4u];
                    for (uint32_t x = left + 1u; x < right; ++x)
                    {
                        const float t = float(x - left) / float(right - left);
                        uint8_t *to = &job.console[(size_t(y) * request.width + x) * 4u];
                        for (int c = 0; c < 4; ++c)
                        {
                            to[c] = static_cast<uint8_t>(float(from[c]) + (float(towards[c]) - float(from[c])) * t + 0.5f);
                        }
                    }
                }
            }
            // On a plate: the plate put back from its own shading. The piece
            // is the plate (an oval lit from its middle, a rim round it), so a
            // texel's colour follows its distance from the piece's middle, as
            // an ellipse the piece's size measures it: the colour at each
            // distance is read from the plate's clean texels (nothing but
            // plate two texels round them: one beside the console word's edge
            // is a blend with it), and given to the box and to a margin round
            // it (the console's edge and shadow outside the box), short of
            // the rim. (Each row put back from the plate at its two ends, as
            // a button's fill, left bands across the oval and a lighter patch
            // under the word: "ainda tem, melhore", the user, 2026-12-02.)
            if (word.backing == kOnPlate || word.backing == kOnBalloon)
            {
                constexpr int kBins = 32;
                const bool balloon = word.backing == kOnBalloon;
                const auto texel = [&](int x, int y) {
                    return &request.full[(size_t(y) * request.width + uint32_t(x)) * 4u];
                };
                const auto kindOf = [&](const uint8_t *t) { return balloon ? balloonTexel(t) : plateTexel(t); };
                // The ellipse: the piece's; a balloon's, its oval's, the rows
                // at least half as wide (in opaque texels) as the widest, its
                // tail left out. A side of the oval the piece cuts (opaque
                // down a third of the oval's rows at the piece's edge): the
                // other side's reach from the word's middle, both ways.
                float cx = float(request.width - 1u) / 2.0f, cy = float(request.height - 1u) / 2.0f;
                float rx = float(request.width) / 2.0f, ry = float(request.height) / 2.0f;
                if (balloon)
                {
                    std::vector<uint32_t> widths(request.height, 0u);
                    for (uint32_t y = 0; y < request.height; ++y)
                    {
                        for (uint32_t x = 0; x < request.width; ++x)
                        {
                            widths[y] += texel(int(x), int(y))[3] >= 0x40u ? 1u : 0u;
                        }
                    }
                    const uint32_t widest = *std::max_element(widths.begin(), widths.end());
                    int top = -1, bottom = -1, left = int(request.width), right = -1, cutLeft = 0, cutRight = 0;
                    for (uint32_t y = 0; y < request.height && widest; ++y)
                    {
                        if (2u * widths[y] < widest)
                        {
                            continue;
                        }
                        top = top < 0 ? int(y) : top;
                        bottom = int(y);
                        for (uint32_t x = 0; x < request.width; ++x)
                        {
                            if (texel(int(x), int(y))[3] >= 0x40u)
                            {
                                left = std::min(left, int(x));
                                right = std::max(right, int(x));
                            }
                        }
                        cutLeft += texel(0, int(y))[3] >= 0x40u ? 1 : 0;
                        cutRight += texel(int(request.width) - 1, int(y))[3] >= 0x40u ? 1 : 0;
                    }
                    if (top >= 0 && right >= left)
                    {
                        const int rows = bottom - top + 1;
                        cy = float(top + bottom) / 2.0f;
                        ry = float(rows) / 2.0f;
                        cx = float(left + right) / 2.0f;
                        rx = float(right - left + 1) / 2.0f;
                        if (3 * cutLeft > rows || 3 * cutRight > rows)
                        {
                            const float middle = float(ox) + float(word.width - 1u) / 2.0f;
                            const float reach = 3 * cutLeft > rows ? float(right) + 0.5f - middle
                                                                   : middle - (float(left) - 0.5f);
                            cx = middle;
                            rx = std::max(1.0f, reach);
                        }
                    }
                }
                const auto radiusAt = [&](int x, int y) {
                    const float dx = (float(x) - cx) / rx;
                    const float dy = (float(y) - cy) / ry;
                    return std::sqrt(dx * dx + dy * dy);
                };
                const auto plateAt = [&](int x, int y) {
                    return x >= 0 && y >= 0 && x < int(request.width) && y < int(request.height) &&
                           texel(x, y)[3] >= 0x40u && kindOf(texel(x, y)) == ButtonTexel::Fill;
                };
                float sums[kBins][4] = {};
                uint32_t counts[kBins] = {};
                // The margin put back with the box: the console's edge and
                // shadow reach outside it.
                const auto inMargin = [&](int x, int y) {
                    return x >= int(ox) - 4 && x < int(ox + word.width) + 4 && y >= int(oy) - 1 &&
                           y < int(oy + word.height) + 2;
                };
                // The rim: the nearest light texel outside the box and its
                // margin (the console word's own reach a texel out of the box).
                float rim = 1.0f;
                // A clean texel has only the plate two texels round it; one,
                // where the word leaves none (the shop's "Geschäft").
                bool found = false;
                for (int reach = 2; reach >= 1 && !found; --reach)
                {
                    for (int y = 0; y < int(request.height); ++y)
                    {
                        for (int x = 0; x < int(request.width); ++x)
                        {
                            const uint8_t *t = texel(x, y);
                            if (t[3] >= 0x40u && !inMargin(x, y) && kindOf(t) == ButtonTexel::Core)
                            {
                                rim = std::min(rim, radiusAt(x, y));
                            }
                            bool clean = true;
                            for (int dy = -reach; dy <= reach && clean; ++dy)
                            {
                                for (int dx = -reach; dx <= reach && clean; ++dx)
                                {
                                    clean = plateAt(x + dx, y + dy);
                                }
                            }
                            if (clean)
                            {
                                const int bin = std::min(kBins - 1, int(radiusAt(x, y) * float(kBins)));
                                for (int c = 0; c < 4; ++c)
                                {
                                    sums[bin][c] += float(t[c]);
                                }
                                ++counts[bin];
                                found = true;
                            }
                        }
                    }
                }
                // A distance with no clean texel (the middle, under the word)
                // takes its colour from the nearest ones either side.
                float model[kBins][4] = {};
                bool any = false;
                for (int bin = 0; bin < kBins; ++bin)
                {
                    int lo = bin, hi = bin;
                    while (lo >= 0 && !counts[lo])
                    {
                        --lo;
                    }
                    while (hi < kBins && !counts[hi])
                    {
                        ++hi;
                    }
                    if (lo < 0 && hi >= kBins)
                    {
                        break;
                    }
                    any = true;
                    lo = lo < 0 ? hi : lo;
                    hi = hi >= kBins ? lo : hi;
                    const float t = hi > lo ? float(bin - lo) / float(hi - lo) : 0.0f;
                    for (int c = 0; c < 4; ++c)
                    {
                        const float from = sums[lo][c] / float(counts[lo]), towards = sums[hi][c] / float(counts[hi]);
                        model[bin][c] = from + (towards - from) * t;
                    }
                }
                for (int y = 0; any && y < int(request.height); ++y)
                {
                    for (int x = 0; x < int(request.width); ++x)
                    {
                        if (!inMargin(x, y))
                        {
                            continue;
                        }
                        const float r = radiusAt(x, y);
                        if (r >= rim - 0.04f || texel(x, y)[3] < 0x40u)
                        {
                            // The rim darkened by a letter's edge (the g of the
                            // oval's "Vollständig"): from the rim's same place
                            // over or under the word, if lighter there.
                            const int across = int(std::lround(2.0f * cy)) - y;
                            if (word.backing == kOnPlate && across >= 0 && across < int(request.height) &&
                                !inMargin(x, across) && kindOf(texel(x, y)) == ButtonTexel::Edge &&
                                texel(x, y)[3] >= 0x40u && texel(x, across)[3] >= 0x40u &&
                                kindOf(texel(x, across)) != ButtonTexel::Edge)
                            {
                                std::memcpy(&job.console[(size_t(y) * request.width + uint32_t(x)) * 4u],
                                            texel(x, across), 4u);
                            }
                            continue;
                        }
                        const float at = r * float(kBins) - 0.5f;
                        const int bin = std::max(0, std::min(kBins - 2, int(at)));
                        const float t = std::max(0.0f, std::min(1.0f, at - float(bin)));
                        uint8_t *to = &job.console[(size_t(y) * request.width + uint32_t(x)) * 4u];
                        for (int c = 0; c < 4; ++c)
                        {
                            to[c] = static_cast<uint8_t>(model[bin][c] + (model[bin + 1][c] - model[bin][c]) * t + 0.5f);
                        }
                    }
                }
            }
        }
        else if (word.backing == kOnArt || word.backing == kOnFrame)
        {
            // What is taken away: the word's texels, and its shadow, the dark
            // texels (lightness below 40, darker than the wood ever is away
            // from the letters) within two texels of them, in the box's rows
            // and the row below it (the shadow's alone there). Each run of it
            // in a row is filled from the texel left of it to the one right of
            // it (the wood's grain runs along the rows; the frame's metal and
            // rail run along them too), or from the one side that has art in
            // the piece.
            const uint32_t rows = std::min(request.height, oy + word.height + 1u);
            const auto lightAt = [&](uint32_t x, uint32_t y) {
                const uint8_t *t = &request.full[(size_t(y) * request.width + x) * 4u];
                return (3.0f * t[0] + 6.0f * t[1] + float(t[2])) / 10.0f;
            };
            const auto wordAt = [&](uint32_t x, uint32_t y) {
                return word.backing == kOnFrame ? frameWord(request.full, request.width, request.height, x, y)
                                                : artWord(&request.full[(size_t(y) * request.width + x) * 4u]);
            };
            std::vector<uint8_t> taken(size_t(request.width) * rows, 0u);
            for (uint32_t y = oy; y < rows; ++y)
            {
                for (uint32_t x = 0; x < request.width; ++x)
                {
                    const bool inBox = y < oy + word.height && x >= ox && x < ox + word.width;
                    if (wordAt(x, y))
                    {
                        taken[size_t(y) * request.width + x] = inBox ? 1u : 0u;
                        continue;
                    }
                    if (lightAt(x, y) >= 40.0f)
                    {
                        continue;
                    }
                    bool near = false;
                    for (int dy = -2; dy <= 2 && !near; ++dy)
                    {
                        for (int dx = -2; dx <= 2 && !near; ++dx)
                        {
                            const int nx = int(x) + dx, ny = int(y) + dy;
                            near = nx >= int(ox) && nx < int(ox + word.width) && ny >= int(oy) &&
                                   ny < int(oy + word.height) && wordAt(uint32_t(nx), uint32_t(ny));
                        }
                    }
                    taken[size_t(y) * request.width + x] = near ? 2u : 0u;
                }
            }
            for (uint32_t y = oy; y < rows; ++y)
            {
                const uint8_t *row = &request.full[size_t(y) * request.width * 4u];
                const uint8_t *flags = &taken[size_t(y) * request.width];
                for (uint32_t x = 0; x < request.width;)
                {
                    if (!flags[x])
                    {
                        ++x;
                        continue;
                    }
                    uint32_t end = x;
                    while (end < request.width && flags[end])
                    {
                        ++end;
                    }
                    // Not from another word's texels (the frame's outline):
                    // with no art either side, left as the game draws it.
                    const uint8_t *left = x > 0u && !wordAt(x - 1u, y) ? row + size_t(x - 1u) * 4u : nullptr;
                    const uint8_t *right = end < request.width && !wordAt(end, y) ? row + size_t(end) * 4u : nullptr;
                    for (uint32_t at = x; at < end && (left || right); ++at)
                    {
                        uint8_t *to = &job.console[(size_t(y) * request.width + at) * 4u];
                        const uint8_t *from = left ? left : right, *towards = right ? right : left;
                        const float t = float(at + 1u - x) / float(end + 1u - x);
                        for (int c = 0; c < 4; ++c)
                        {
                            to[c] = static_cast<uint8_t>(float(from[c]) + (float(towards[c]) - float(from[c])) * t +
                                                         0.5f);
                        }
                    }
                    x = end;
                }
            }
        }
        else if (word.backing == kOnScreen)
        {
            // The kept art's box: all of it the fill's colour.
            for (uint32_t y = 0; y < word.height; ++y)
            {
                for (uint32_t x = 0; x < word.width; ++x)
                {
                    std::memcpy(&job.console[(size_t(oy + y) * request.width + ox + x) * 4u], &fill, 4u);
                }
            }
        }
        else if (word.backing == kOnPanel)
        {
            // The kept art's box: the panel put back over the console word
            // (its light texels, its edge and its soft shadow), in the
            // panel's colour (panelColour, above). The frame's texels stay, and so do the opaque dark
            // texels no texel of the word touches (the frame's outline: the
            // curl's inner side) and the rows the panel is not in (the line
            // under the frame's top).
            const auto wordAt = [&](int x, int y) {
                return x >= 0 && y >= 0 && x < int(word.width) && y < int(word.height) &&
                       panelLight(&box[(size_t(y) * word.width + uint32_t(x)) * 4u]) &&
                       !frame[size_t(y) * word.width + uint32_t(x)];
            };
            // Only in the panel's rows (those holding its colour): the dark
            // line under the frame's top is the frame's.
            const auto panelRow = [&](int y) {
                for (uint32_t x = 0; x < word.width; ++x)
                {
                    if (std::memcmp(&box[(size_t(y) * word.width + x) * 4u], &panelColour, 4u) == 0)
                    {
                        return true;
                    }
                }
                return false;
            };
            // From the first to the last: one between may hold only letters
            // and their edge ("Sugerencias").
            int top = 0, bottom = int(word.height) - 1;
            while (top <= bottom && !panelRow(top))
            {
                ++top;
            }
            while (bottom > top && !panelRow(bottom))
            {
                --bottom;
            }
            for (int y = top; y <= bottom && panelFound; ++y)
            {
                for (int x = 0; x < int(word.width); ++x)
                {
                    const uint8_t *t = &box[(size_t(y) * word.width + uint32_t(x)) * 4u];
                    if (t[3] == 0u || frame[size_t(y) * word.width + uint32_t(x)])
                    {
                        continue;
                    }
                    bool touched = wordAt(x, y);
                    for (int dy = -1; dy <= 1 && !touched; ++dy)
                    {
                        for (int dx = -1; dx <= 1 && !touched; ++dx)
                        {
                            touched = wordAt(x + dx, y + dy);
                        }
                    }
                    if (t[3] >= 0x78u && !touched)
                    {
                        continue;
                    }
                    std::memcpy(&job.console[(size_t(oy + uint32_t(y)) * request.width + ox + uint32_t(x)) * 4u],
                                &panelColour, 4u);
                }
            }
        }
        else if (word.backing == kOnTag)
        {
            // The kept art's box: each row its colour.
            for (uint32_t y = 0; y < word.height; ++y)
            {
                for (uint32_t x = 0; x < word.width; ++x)
                {
                    std::memcpy(&job.console[(size_t(oy + y) * request.width + ox + x) * 4u], &tagRows[y], 4u);
                }
            }
        }
        else if (word.backing == kOnShape)
        {
            // The kept art's box: each of the word's texels as the first ones
            // not the word's up right and down left of it, when those two are
            // alike (a corner cut at 45 degrees and its rim, under "Not enough
            // free space."; not behind a relief, the Insectron's VS, whose box's
            // far corners both lie on the diamond's rim). Else as the nearest
            // one of the box that is not the word's, the shape's where that is
            // opaque (its rim's half tones not spread), clear where it is
            // clear, the shape's when two are as near.
            const auto along = [&](int x, int y, int step) -> const uint8_t * {
                for (; x >= 0 && y >= 0 && x < int(word.width) && y < int(word.height); x += step, y -= step)
                {
                    const size_t i = size_t(y) * word.width + uint32_t(x);
                    if (kinds[i] == kBehind)
                    {
                        return &box[i * 4u];
                    }
                }
                return nullptr;
            };
            const auto alike = [](const uint8_t *a, const uint8_t *b) {
                bool same = a && b;
                for (int c = 0; same && c < 4; ++c)
                {
                    same = std::abs(int(a[c]) - int(b[c])) <= 8;
                }
                return same;
            };
            for (int y = 0; y < int(word.height); ++y)
            {
                for (int x = 0; x < int(word.width); ++x)
                {
                    if (kinds[size_t(y) * word.width + uint32_t(x)] == kBehind)
                    {
                        continue;
                    }
                    uint8_t *to = &job.console[(size_t(oy + uint32_t(y)) * request.width + ox + uint32_t(x)) * 4u];
                    if (const uint8_t *up = along(x, y, 1); word.relief <= 0.0f && alike(up, along(x, y, -1)))
                    {
                        std::memcpy(to, up, 4u);
                        continue;
                    }
                    // Looked for in a square that grows until it holds it (the
                    // box holds one: shapeWord).
                    int nearest = INT_MAX;
                    bool onShape = false;
                    for (int reach = 4; nearest > reach * reach / 4; reach *= 2)
                    {
                        for (int by = std::max(0, y - reach); by <= std::min(int(word.height) - 1, y + reach); ++by)
                        {
                            for (int bx = std::max(0, x - reach); bx <= std::min(int(word.width) - 1, x + reach); ++bx)
                            {
                                const size_t i = size_t(by) * word.width + uint32_t(bx);
                                const int away = (bx - x) * (bx - x) + (by - y) * (by - y);
                                if (kinds[i] != kBehind || away > nearest)
                                {
                                    continue;
                                }
                                const bool opaque = box[i * 4u + 3u] != 0u;
                                onShape = opaque || (away == nearest && onShape);
                                nearest = away;
                            }
                        }
                    }
                    std::memset(to, 0, 4u);
                    if (onShape)
                    {
                        std::memcpy(to, &shapeColour, 4u);
                    }
                }
            }
        }
        else if (word.backing == kOnBar)
        {
            // The kept art's box: each of the band's rows its colour from one
            // end of the box to the other, the rest clear (the word's edge
            // above and below the band).
            for (uint32_t y = 0; y < word.height; ++y)
            {
                const uint8_t *row = &box[size_t(y) * word.width * 4u];
                const bool band = bandRow(row, word.width);
                const uint8_t *left = row, *right = row + size_t(word.width - 1u) * 4u;
                for (uint32_t x = 0; x < word.width; ++x)
                {
                    uint8_t *to = &job.console[(size_t(oy + y) * request.width + ox + x) * 4u];
                    if (!band)
                    {
                        std::memset(to, 0, 4u);
                        continue;
                    }
                    const float t = word.width > 1u ? float(x) / float(word.width - 1u) : 0.0f;
                    for (int c = 0; c < 4; ++c)
                    {
                        to[c] = static_cast<uint8_t>(float(left[c]) + (float(right[c]) - float(left[c])) * t + 0.5f);
                    }
                }
            }
        }
        if (word.backing == kOnTag || word.backing == kOnShape)
        {
            // The clear texels touching the shape, or the tag's frame, take
            // its colour, still clear: black, they drew a thin dark line round
            // the enlarged art once filtered (2026-12-22).
            const std::vector<uint8_t> art = job.console;
            for (int y = 0; y < int(request.height); ++y)
            {
                for (int x = 0; x < int(request.width); ++x)
                {
                    uint8_t *to = &job.console[(size_t(y) * request.width + uint32_t(x)) * 4u];
                    // Those beside it, or the diagonal ones when there are none.
                    uint32_t sum[3] = {}, count = 0u;
                    bool beside = false;
                    for (int by = std::max(0, y - 1); to[3] == 0u && by <= std::min(int(request.height) - 1, y + 1); ++by)
                    {
                        for (int bx = std::max(0, x - 1); bx <= std::min(int(request.width) - 1, x + 1); ++bx)
                        {
                            const uint8_t *from = &art[(size_t(by) * request.width + uint32_t(bx)) * 4u];
                            const bool side = bx == x || by == y;
                            if (from[3] == 0u || (beside && !side))
                            {
                                continue;
                            }
                            if (side && !beside)
                            {
                                beside = true;
                                count = sum[0] = sum[1] = sum[2] = 0u;
                            }
                            for (int c = 0; c < 3; ++c)
                            {
                                sum[c] += from[c];
                            }
                            ++count;
                        }
                    }
                    for (int c = 0; count != 0u && c < 3; ++c)
                    {
                        to[c] = static_cast<uint8_t>(sum[c] / count);
                    }
                }
            }
        }
        if (word.backing == kOnScreen && whole)
        {
            // Drawn whole at kRender, the picture's canvas would be
            // 16384x14336, over a gigabyte with the edge's and the ring's
            // copies, for a word of 273x26: drawn in a box of kScreenRoom
            // texels around the word instead, and put into the whole picture
            // when handed over (Picture::screen). The colours' rows run from the
            // word's top (PieceColours::rowsFrom), in the box now.
            constexpr uint32_t kScreenRoom = 4u;
            const uint32_t x0 = ox > kScreenRoom ? ox - kScreenRoom : 0u;
            const uint32_t y0 = oy > kScreenRoom ? oy - kScreenRoom : 0u;
            const uint32_t x1 = std::min<uint32_t>(request.width, ox + word.width + kScreenRoom);
            const uint32_t y1 = std::min<uint32_t>(request.height, oy + word.height + kScreenRoom);
            const auto cropped = [&](const std::vector<uint8_t> &from, uint32_t bytes) {
                if (from.size() != size_t(request.width) * request.height * bytes)
                {
                    return from;
                }
                std::vector<uint8_t> out(size_t(x1 - x0) * (y1 - y0) * bytes);
                for (uint32_t y = y0; y < y1; ++y)
                {
                    std::memcpy(&out[size_t(y - y0) * (x1 - x0) * bytes],
                                &from[(size_t(y) * request.width + x0) * bytes], size_t(x1 - x0) * bytes);
                }
                return out;
            };
            job.screen.assign(request.full, request.full + size_t(request.width) * request.height * 4u);
            job.screenWidth = static_cast<uint16_t>(request.width);
            job.screenHeight = static_cast<uint16_t>(request.height);
            job.screenX = static_cast<uint16_t>(x0);
            job.screenY = static_cast<uint16_t>(y0);
            job.console = cropped(job.console, 4u);
            job.sheetConsole = cropped(job.sheetConsole, 4u);
            job.glow = cropped(job.glow, 1u);
            job.ink = Ink{static_cast<uint16_t>(job.ink.left - x0), static_cast<uint16_t>(job.ink.right - x0),
                          static_cast<uint16_t>(job.ink.bottom - y0)};
            job.offsetX = static_cast<uint16_t>(ox - x0);
            job.offsetY = static_cast<uint16_t>(oy - y0);
            job.regionWidth = static_cast<uint16_t>(x1 - x0);
            job.regionHeight = static_cast<uint16_t>(y1 - y0);
            job.regionX = request.x + x0;
            job.regionY = request.y + y0;
            job.colours.rowsFrom = job.offsetY;
        }
        if (line)
        {
            *line = std::move(job);
            return dq8::gfx::kRegionReady;
        }
        // A tag's word in two lines, a row of the table each, the second right
        // under the first: the game draws the tag whole, so both are drawn in
        // its piece, as a name card's words are.
        const PieceWord *under = &word + 1;
        if (Job second{}; word.backing == kOnTag && under != std::end(kWords) && under->backing == kOnTag &&
                          under->x == word.x && under->y == word.y + word.height &&
                          lookupWord(request, clut, width, height, rgba, under, &second) == dq8::gfx::kRegionReady)
        {
            const size_t from = size_t(under->y - request.y) * request.width * 4u;
            std::copy_n(second.console.begin() + from, size_t(under->height) * request.width * 4u,
                        job.console.begin() + from);
            Job first = job;
            job.parts.push_back(std::move(first));
            job.parts.push_back(std::move(second));
        }
        const int answered = answer(job, request.ahead, width, height, rgba);
        // An icon handed over with its frame: unfiltered, as the game draws
        // the frame. Filtered, half a pixel off, each of the frame's lines
        // blended into its neighbours and a dark seam parted it from the
        // panel's own border.
        const bool framed = isIcon(word) && word.backing == kOnShape;
        return framed && answered == dq8::gfx::kRegionReady ? answered | dq8::gfx::kRegionNearest : answered;
    }
    return kNoWord;
}

void traceUnknown(const dq8::gfx::RegionRequest &request);

// A region drawn with a palette of the menus' digit pictures or font: a
// digit or letter the table knows, redrawn in its own colours, or else a
// word of the table (lookupWord).
int lookupPiece(const dq8::gfx::RegionRequest &request, uint64_t clut, uint32_t &width, uint32_t &height,
                std::vector<uint8_t> &rgba)
{
    if (!request.border && !request.shadow && request.height >= kPieceRows)
    {
        if (const int answered = lookupCard(request, clut, width, height, rgba); answered != kNoWord)
        {
            return answered;
        }
    }
    if (!request.border && !request.shadow && (request.width > kPieceColumns || request.height > kPieceRows))
    {
        // A whole picture: a word of the table on its fill (the GAME OVER).
        if (const int answered = lookupWord(request, clut, width, height, rgba); answered != kNoWord)
        {
            return answered;
        }
    }
    if (request.border || request.shadow || request.height > kPieceRows)
    {
        if (g_tracePalettes && request.height > kWordRows)
        {
            // Taller than a piece: logged too when looking for text the
            // letters miss (a word drawn with the art around it).
            traceUnknown(request);
        }
        return dq8::gfx::kRegionNone;
    }
    const uint64_t hash = hashRgba(request.full, request.width * request.height);
    const Piece *piece = std::lower_bound(std::begin(kPieces), std::end(kPieces), hash,
                                          [](const Piece &p, uint64_t value) { return p.hash < value; });
    const bool known = piece != std::end(kPieces) && piece->hash == hash && piece->width == request.width &&
                       piece->height == request.height;
    if (!known)
    {
        if (const int answered = lookupWord(request, clut, width, height, rgba); answered != kNoWord)
        {
            return answered;
        }
        if (g_tracePalettes && request.height > kWordRows)
        {
            // Taller than a word's piece and no word of the table's art.
            traceUnknown(request);
        }
    }
    PieceColours colours;
    // The menus' own letters have a lit column and a greyer one beside it in
    // each stem: the i and the l, two texels wide, came out half grey beside
    // the wider letters (the user, 2026-12-06: "porque o i ta sombreado?").
    // Theirs is the lit colour alone.
    const bool menuLetter = known && (kPieceFonts[piece->set] == &kMenuFont || kPieceFonts[piece->set] == &kMenuEurFont);
    const bool coloured = known && pieceColours(request.full, request.width, request.height, colours, false,
                                                menuLetter ? 0.9f : 0.65f);
    uint32_t menuLit = 0u, menuEdge = 0u;
    if (coloured && menuLetter)
    {
        // One colour for every letter and row of a palette: the lightest any
        // of its letters has shown. A letter's own lit colour depends on how
        // its stems fall on the texels (196 to 212 in one word, the i's dot
        // greyer: "o branco é até diferente", the user, 2026-12-06). When a
        // letter raises it by more than the eye tells (kTold), the regions
        // are asked again, so the letters already drawn in the palette take
        // it too: a letter a level or two lighter than those shown so far
        // (the L's edge against the I's) would otherwise blink every menu
        // letter back to the console's and read a texture pack's pictures
        // again, for nothing seen.
        constexpr uint32_t kTold = 60u; // six levels of grey, in light()'s tenths
        static std::mutex litMutex;
        static std::unordered_map<uint64_t, uint32_t> lit;
        // And one edge: the darkest any has shown, at the fullest alpha (a
        // letter's is the mean of its edge texels, lighter where they blend
        // with the core: the U's ring stood greyer than the i's).
        static std::unordered_map<uint64_t, uint32_t> edges;
        const auto light = [](uint32_t c) { return 3u * (c & 0xFFu) + 6u * (c >> 8u & 0xFFu) + (c >> 16u & 0xFFu); };
        uint32_t mine = 0u;
        for (uint32_t y = 0; y < std::min<uint32_t>(request.height, kPieceRows); ++y)
        {
            const uint32_t c = uint32_t(colours.rows[y][0]) | uint32_t(colours.rows[y][1]) << 8u |
                               uint32_t(colours.rows[y][2]) << 16u;
            mine = light(c) > light(mine) ? c : mine;
        }
        bool raised = false;
        {
            std::lock_guard<std::mutex> lock(litMutex);
            const auto [it, fresh] = lit.try_emplace(clut, mine);
            if (!fresh && light(mine) > light(it->second) + kTold)
            {
                it->second = mine;
                raised = true;
            }
            menuLit = it->second;
            const uint32_t edge = uint32_t(colours.edge[0]) | uint32_t(colours.edge[1]) << 8u |
                                  uint32_t(colours.edge[2]) << 16u | uint32_t(colours.edgeAlpha) << 24u;
            const auto [at, first] = edges.try_emplace(clut, edge);
            if (!first)
            {
                uint32_t held = at->second;
                if (light(edge & 0xFFFFFFu) + kTold < light(held & 0xFFFFFFu))
                {
                    held = (held & 0xFF000000u) | (edge & 0xFFFFFFu);
                }
                if ((edge >> 24u) > (held >> 24u) + 6u)
                {
                    held = (held & 0xFFFFFFu) | (edge & 0xFF000000u);
                }
                raised = raised || held != at->second;
                at->second = held;
            }
            menuEdge = at->second;
        }
        colours.edge[0] = static_cast<uint8_t>(menuEdge);
        colours.edge[1] = static_cast<uint8_t>(menuEdge >> 8u);
        colours.edge[2] = static_cast<uint8_t>(menuEdge >> 16u);
        colours.edgeAlpha = static_cast<uint8_t>(menuEdge >> 24u);
        for (uint32_t y = 0; y < kPieceRows; ++y)
        {
            colours.rows[y][0] = static_cast<uint8_t>(menuLit);
            colours.rows[y][1] = static_cast<uint8_t>(menuLit >> 8u);
            colours.rows[y][2] = static_cast<uint8_t>(menuLit >> 16u);
        }
        if (raised)
        {
            refreshPictures();
        }
    }
    if (coloured && (kPieceFonts[piece->set] == &kRegisteredFont || kPieceFonts[piece->set] == &kRegisteredbigFont))
    {
        // The registered sign is one flat colour: its strokes are a texel
        // wide, so a row's lightest texel is a blend with the edge wherever
        // the ring crosses the row aslant, and the row by row colours came
        // out as grey bands (2026-11-29, the user: the R's top darkened).
        // Every row takes the lightest row's.
        const auto light = [](const uint8_t *t) { return 3 * t[0] + 6 * t[1] + t[2]; };
        uint32_t lightest = 0u;
        for (uint32_t y = 1; y < std::min<uint32_t>(request.height, kPieceRows); ++y)
        {
            if (light(colours.rows[y]) > light(colours.rows[lightest]))
            {
                lightest = y;
            }
        }
        for (uint32_t y = 0; y < kPieceRows; ++y)
        {
            if (y != lightest)
            {
                std::memcpy(colours.rows[y], colours.rows[lightest], 3u);
            }
        }
        // Its edge is the text's beside it, black and opaque (the same dark
        // on the console): the mean of its dark texels, blended with strokes
        // a texel wide, came out dark grey and faint (the user, 2027-01-02).
        std::fill(std::begin(colours.edge), std::end(colours.edge), uint8_t(0));
        colours.edgeAlpha = 0x80u;
    }
    if (coloured && kPieceFonts[piece->set] == &kBattlebigFont)
    {
        // The big battle digits (the suggestions' counter): under the
        // console's core are its dark edge and a grey shadow, three rows
        // lighter than the edge, read as core rows; the digit drawn a texel
        // lower than the console's core took their grey at its foot (the
        // user, 2026-12-09: "uma sombra aparecendo na parte de baixo de
        // alguns numeros"), and the 2 at its top. Past a sharp fall at
        // either end (a row under 0.6 of the lift above the edge of the row
        // inside it), the rows take the row inside's colour.
        const auto light = [](const uint8_t *t) { return (3.0f * t[0] + 6.0f * t[1] + float(t[2])) / 10.0f; };
        const float edge = light(colours.edge);
        const auto lift = [&](uint32_t y) { return light(colours.rows[y]) - edge; };
        const uint32_t rows = std::min<uint32_t>(request.height, kPieceRows);
        for (uint32_t y = rows / 2u + 1u; y < rows; ++y)
        {
            if (lift(y) < 0.6f * lift(y - 1u))
            {
                for (uint32_t below = y; below < kPieceRows; ++below)
                {
                    std::memcpy(colours.rows[below], colours.rows[y - 1u], 3u);
                }
                break;
            }
        }
        for (uint32_t y = rows / 2u; y-- > 0u;)
        {
            if (lift(y) < 0.6f * lift(y + 1u))
            {
                for (uint32_t above = 0u; above <= y; ++above)
                {
                    std::memcpy(colours.rows[above], colours.rows[y + 1u], 3u);
                }
                break;
            }
        }
    }
    if (g_trace)
    {
        static std::mutex loggedMutex;
        static std::unordered_set<uint64_t> logged;
        std::lock_guard<std::mutex> lock(loggedMutex);
        if (logged.insert(hash ^ (request.bold ? 1u : 0u)).second)
        {
            if (coloured)
            {
                const TypefaceFont &font = *kPieceFonts[piece->set];
                std::fprintf(stderr, "[typeface] %s piece '%s' (%ux%u at %u,%u%s)\n", font.name,
                             glyphLabel(font.glyphs[piece->glyph], false).c_str(), request.width, request.height,
                             request.x, request.y, request.bold ? ", bold" : "");
            }
            else
            {
                std::fprintf(stderr, "[typeface] piece %ux%u at %u,%u of palette %016llX: %s\n", request.width,
                             request.height, request.x, request.y, static_cast<unsigned long long>(request.clut),
                             known ? "no colours read" : "not one the table knows");
            }
        }
    }
    if (!coloured)
    {
        return dq8::gfx::kRegionNone;
    }
    // A menu font's "+" is drawn for the screen's shape too (setPixelShape).
    const int shape = shapeStepFor(*kPieceFonts[piece->set], piece->glyph);
    uint64_t key = hash;
    key ^= uint64_t(request.scale) << 3u | 0x100u | uint64_t(shape) << 40u;
    key *= 0x100000001b3ull;
    // A menu letter's picture is of its palette's colours.
    key ^= (uint64_t(menuLit) | uint64_t(menuEdge) << 24u) * 0x9E3779B97F4A7C15ull;
    Job job{key, kPieceFonts[piece->set], piece->glyph, Ink{piece->inkLeft, piece->inkRight, piece->inkBottom},
            request.scale, false, Version::Glyph, {0u, 0u, 0u}};
    job.shapeStep = shape;
    job.piece = true;
    job.regionWidth = static_cast<uint16_t>(request.width);
    job.regionHeight = static_cast<uint16_t>(request.height);
    job.spriteTop = piece->top;
    job.colours = colours;
    if (!g_sheetDirectory.empty())
    {
        job.console.assign(request.full, request.full + size_t(request.width) * request.height * 4u);
    }
    return answer(job, request.ahead, width, height, rgba);
}

// With the palettes trace (for finding text the letters miss): a region of
// a text's height that is no glyph of the pages read, or of a piece picture
// taller than a piece, its palette and alpha levels logged, and with
// RG_TYPEFACE_SHEET its texels written as
// DIR/nocell_<palette>_<x>-<y>_<size>.png. The first 400.
void traceUnknown(const dq8::gfx::RegionRequest &request)
{
    static std::mutex loggedMutex;
    static std::unordered_set<uint64_t> logged;
    std::lock_guard<std::mutex> lock(loggedMutex);
    if (logged.size() >= 400u ||
        !logged.insert(request.clut ^ (uint64_t(request.width) << 56u | uint64_t(request.height) << 48u |
                                       uint64_t(request.x) << 16u | request.y))
             .second)
    {
        return;
    }
    const uint32_t texels = request.width * request.height;
    if (!g_sheetDirectory.empty())
    {
        char file[160];
        std::snprintf(file, sizeof(file), "/nocell_%016llX_%u-%u_%ux%u.png",
                      static_cast<unsigned long long>(request.clut), request.x, request.y, request.width,
                      request.height);
        std::vector<uint8_t> shown(request.full, request.full + size_t(texels) * 4u);
        for (uint32_t i = 0; i < texels; ++i)
        {
            shown[i * 4u + 3u] = static_cast<uint8_t>(std::min(255, shown[i * 4u + 3u] * 2));
        }
        stbi_write_png((g_sheetDirectory + file).c_str(), int(request.width), int(request.height), 4, shown.data(),
                       int(request.width * 4u));
    }
    bool seen[256] = {};
    std::string levels;
    for (uint32_t i = 0; i < texels; ++i)
    {
        const uint8_t a = request.full[i * 4u + 3u];
        if (!seen[a])
        {
            seen[a] = true;
            levels += " " + std::to_string(a);
        }
    }
    std::fprintf(stderr, "[typeface] %ux%u at %u,%u of palette %016llX: no glyph (alpha%s)\n", request.width,
                 request.height, request.x, request.y, static_cast<unsigned long long>(request.clut), levels.c_str());
}

int lookup(const dq8::gfx::RegionRequest &request, uint32_t &width, uint32_t &height, std::vector<uint8_t> &rgba)
{
    if (!g_enabled.load(std::memory_order_relaxed) || request.whole || !request.full || request.scale < 2u ||
        request.scale > 8u)
    {
        return dq8::gfx::kRegionNone;
    }
    g_lastScale.store(request.scale, std::memory_order_relaxed);
    if (const uint64_t clut = unaliased(request.clut); piecePalette(clut))
    {
        if (const PieceClaim claim = g_pieceClaim.load(std::memory_order_relaxed);
            claim && claim(request.clut, request.x, request.y, request.width, request.height, request.ahead))
        {
            return dq8::gfx::kRegionNone;
        }
        return lookupPiece(request, clut, width, height, rgba);
    }
    // The border's version for the first of a glyph's marked border copies,
    // the shadow's for a marked shadow copy (drawGlyphOutline).
    const Version version = request.border   ? Version::Border
                            : request.shadow ? Version::Shadow
                                             : Version::Glyph;
    // A font's cell, or its cell a row short (the names over heads).
    bool sized = false;
    for (const TypefaceFont *font : kFonts)
    {
        sized = sized || (request.width == font->cellWidth &&
                          (request.height == font->cellHeight || request.height + 1u == font->cellHeight));
    }
    if (!sized)
    {
        if (g_tracePalettes && request.height >= 8u && request.height <= 32u)
        {
            traceUnknown(request);
        }
        return dq8::gfx::kRegionNone;
    }
    const uint32_t texels = request.width * request.height;
    const uint64_t alpha = hashAlpha(request.full, texels);
    // Its colour: the most opaque texel's; and whether every texel with ink
    // has it (the picture is drawn in one).
    const uint8_t *colour = request.full;
    for (uint32_t i = 0; i < texels; ++i)
    {
        if (request.full[i * 4u + 3u] > colour[3])
        {
            colour = request.full + i * 4u;
        }
    }
    bool oneColour = true;
    for (uint32_t i = 0; i < texels && oneColour; ++i)
    {
        const uint8_t *texel = request.full + i * 4u;
        for (int c = 0; c < 3 && texel[3] != 0u; ++c)
        {
            oneColour = oneColour && std::abs(int(texel[c]) - int(colour[c])) <= 8;
        }
    }
    Cell cell{};
    {
        std::lock_guard<std::mutex> lock(g_cellsMutex);
        const auto found = g_cells.find(alpha);
        if (found == g_cells.end() || found->second.glyph < 0 ||
            kFonts[found->second.font]->cellWidth != request.width ||
            (found->second.rows ? found->second.rows : kFonts[found->second.font]->cellHeight) != request.height)
        {
            if (g_tracePalettes && found == g_cells.end())
            {
                traceUnknown(request);
            }
            return dq8::gfx::kRegionNone;
        }
        cell = found->second;
        const bool seed = std::find(std::begin(kKnownPalettes), std::end(kKnownPalettes), request.clut) !=
                          std::end(kKnownPalettes);
        bool listed = std::find(g_palettes.begin(), g_palettes.end(), request.clut) != g_palettes.end();
        const char *note = "";
        if (!listed)
        {
            // Reached through a pack's or a dump's asking, or while learning.
            if (!g_learning.load(std::memory_order_relaxed))
            {
                note = " (not redrawn)";
            }
            else if (!oneColour)
            {
                note = " (not of one colour: not redrawn)";
            }
            else if (g_palettes.size() >= std::size(kKnownPalettes) + kLearnedPalettes)
            {
                note = " (too many palettes: not redrawn)";
            }
            else
            {
                g_palettes.push_back(request.clut);
                listed = true;
                note = " (new)";
            }
        }
        if (g_tracePalettes || (g_trace && (!listed || !g_matched[cell.font])))
        {
            // Every time with the palettes trace (it is for finding them);
            // otherwise a font's first match, and those the letters skip.
            static std::unordered_set<uint64_t> logged;
            if (logged.insert(request.clut ^ (uint64_t(cell.font) << 62u)).second)
            {
                std::fprintf(stderr, "[typeface] %s glyphs drawn with palette %016llX%s\n", kFonts[cell.font]->name,
                             static_cast<unsigned long long>(request.clut), note);
            }
        }
        if (!listed)
        {
            return dq8::gfx::kRegionNone;
        }
        if (!g_matched[cell.font] || (seed && !g_knownHold))
        {
            g_matched[cell.font] = true;
            if (seed && !g_knownHold)
            {
                g_knownHold = true;
                if (!g_tracePalettes)
                {
                    g_palettes.assign(std::begin(kKnownPalettes), std::end(kKnownPalettes));
                }
            }
            updateLearning();
        }
    }
    // The glyph asked for queued first, ahead of its font's others.
    const Job job = glyphJob(alpha, cell, request.scale, version, request.bold, colour, request.overBlack);
    const int answered = answer(job, request.ahead, width, height, rgba);
    drawAhead(cell, request.scale, version, request.bold, request.overBlack);
    return answered;
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (const char *trace = std::getenv("RG_TYPEFACE_TRACE"); trace && *trace && *trace != '0')
    {
        // "timing" alone: the timing lines, not the glyphs.
        g_traceTiming = std::strcmp(trace, "timing") == 0;
        g_trace = !g_traceTiming;
        g_tracePalettes = std::strcmp(trace, "palettes") == 0;
        g_learning.store(g_tracePalettes, std::memory_order_relaxed);
    }
    if (const char *sheet = std::getenv("RG_TYPEFACE_SHEET"); sheet && *sheet)
    {
        g_sheetDirectory = sheet;
        std::error_code error;
        std::filesystem::create_directories(g_sheetDirectory, error);
        if (const char *scale = std::getenv("RG_TYPEFACE_SHEET_SCALE"); scale && *scale)
        {
            g_sheetScale = std::clamp(uint32_t(std::strtoul(scale, nullptr, 10)), 2u, 8u);
        }
    }
    if (const char *ahead = std::getenv("RG_TYPEFACE_AHEAD"); ahead && *ahead)
    {
        g_drawAhead = *ahead != '0';
    }
    if (const char *gap = std::getenv("RG_TYPEFACE_GAP"); gap && *gap)
    {
        g_gapOpening = std::clamp(int(std::strtol(gap, nullptr, 10)), 0, 40);
    }
    g_keepPictures = !g_trace && g_sheetDirectory.empty() && g_gapOpening == kGapOpening;
    if (const char *enabled = std::getenv("RG_TYPEFACE_LETTERS"); enabled && *enabled)
    {
        g_forced = *enabled != '0' ? 1 : 0;
        g_enabled.store(g_forced == 1, std::memory_order_relaxed);
    }
    if (!rg::timing::hookFunction(runtime, kArchiveFindEntryByName, &archiveFindEntryByName, g_originalFindEntry))
    {
        std::fprintf(stderr, "[rg] typeface letters: the font pages cannot be read, the letters stay the game's\n");
    }
    if (!rg::timing::hookFunction(runtime, kPathLocalize, &pathLocalize, g_originalPathLocalize))
    {
        std::fprintf(stderr, "[rg] typeface letters: the name cards show the console's letters first\n");
    }
    if (!rg::timing::hookFunction(runtime, kFontDrawGlyphOutline, &drawGlyphOutline, g_originalOutline))
    {
        std::fprintf(stderr, "[rg] typeface letters: the borders stay copies of the glyph\n");
    }
}

void installRenderer(dq8::gfx::SdlGpuBackend &)
{
    // A quarter of the processors, two to four: the game's own threads keep
    // theirs (four here on 16, two on a Steam Deck's 8).
    // RG_TYPEFACE_DRAWERS=N, for the timing trace's comparisons. (Read
    // here: the renderer is set up before install().)
    unsigned drawers = std::clamp(std::thread::hardware_concurrency() / 4u, 2u, 4u);
    if (const char *count = std::getenv("RG_TYPEFACE_DRAWERS"); count && *count)
    {
        drawers = std::clamp(unsigned(std::strtoul(count, nullptr, 10)), 1u, 16u);
    }
    for (unsigned n = 0; n < drawers; ++n)
    {
        std::thread(drawer).detach();
    }
    // The font pages of the runs before (not for the sheets, which are
    // written as the game loads each; read here for the same reason).
    if (const char *sheet = std::getenv("RG_TYPEFACE_SHEET"); !sheet || !*sheet)
    {
        std::lock_guard<std::mutex> lock(g_pagesMutex);
        g_pages = rg::pictureCache::fontPages();
        for (const rg::pictureCache::FontPage &page : g_pages)
        {
            if (const int font = fontOfPage(page.name); font >= 0)
            {
                readPage(page.characters, *kFonts[font], uint8_t(font), page.picture.data(),
                         uint32_t(page.picture.size()), page.name.c_str());
            }
        }
    }
    rg::texturePack::addFirstSource(&lookup, &wantedPalette);
}

uint64_t paletteHash256(const uint8_t *clut)
{
    // GsTextureCache::hashClutWindow: the palette's format and storage (CT32,
    // CSM1: 0, 0), then each colour in index order, eight bytes each.
    uint64_t hash = 1469598103934665603ull;
    const auto step = [&](uint64_t value) {
        for (int byte = 0; byte < 8; ++byte)
        {
            hash ^= (value >> (byte * 8)) & 0xffull;
            hash *= 1099511628211ull;
        }
    };
    step(0u);
    step(0u);
    for (uint32_t index = 0; index < 256u; ++index)
    {
        // CSM1 keeps entries 8-15 and 16-23 of every 32 swapped.
        const uint32_t stored = (index & ~0x18u) | ((index & 0x08u) << 1u) | ((index & 0x10u) >> 1u);
        uint32_t colour = 0;
        std::memcpy(&colour, clut + stored * 4u, sizeof(colour));
        step(colour);
    }
    return hash;
}

void notePaletteAlias(uint64_t changed, uint64_t original)
{
    if (changed == original)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(g_aliasesMutex);
    for (auto &alias : g_aliases)
    {
        if (alias.first == changed)
        {
            alias.second = original;
            return;
        }
    }
    g_aliases.emplace_back(changed, original);
}

void addKeptArtDrawer(KeptArtDrawer drawer, KeptArtState state)
{
    for (size_t i = 0; i < std::size(g_keptArtDrawers); ++i)
    {
        KeptArtDrawer none = nullptr;
        if (g_keptArtDrawers[i].compare_exchange_strong(none, drawer))
        {
            g_keptArtStates[i].store(state, std::memory_order_relaxed);
            return;
        }
    }
}

void keptArtChanged()
{
    forgetPictures();
    refreshPictures();
}

void setPieceClaim(PieceClaim claim)
{
    g_pieceClaim.store(claim, std::memory_order_relaxed);
}

void forgetDrawn()
{
    std::lock_guard<std::mutex> lock(g_jobsMutex);
    // The renderer may still draw the "+" it has (setPixelShape).
    const std::unordered_set<int> shapes = g_shapesHanded;
    forgetPicturesLocked();
    g_shapesHanded = shapes;
    queueAwaitedCard();
}

void setEnabled(bool on)
{
    if (g_forced >= 0)
    {
        on = g_forced == 1;
    }
    if (g_enabled.exchange(on, std::memory_order_relaxed) != on)
    {
        forgetPictures();
        rg::texturePack::refresh();
    }
}

bool enabled()
{
    return g_enabled.load(std::memory_order_relaxed);
}

void setPixelShape(double widthOverHeight)
{
    const int step =
        std::clamp(int(std::lround(widthOverHeight * kShapeSteps)), kShapeSteps / 2, kShapeSteps * 4);
    // Called by the window's thread alone (graphics.cpp's pump, a frame).
    static int pending = 0, frames = 0;
    if (step == g_shapeStep.load(std::memory_order_relaxed))
    {
        pending = 0;
        return;
    }
    frames = step == pending ? frames + 1 : 1;
    pending = step;
    if (frames < kShapeSettleFrames)
    {
        return;
    }
    g_shapeStep.store(step, std::memory_order_relaxed);
    pending = 0;
    // A "+" the renderer holds was drawn for another shape: its copies let
    // go, the "+" is asked again (the others come back from g_ready). Only
    // then: a change with no "+" handed since the last refresh refreshes
    // nothing. Going to the loading screen's 4:3 after a "+" was shown at
    // 16:9 refreshes, unless the load reading the font pages did first
    // (readPage, refreshPictures); coming back only if a "+" was drawn
    // meanwhile.
    bool stale = false;
    {
        std::lock_guard<std::mutex> lock(g_jobsMutex);
        for (const int handed : g_shapesHanded)
        {
            stale = stale || handed != step;
        }
        if (stale)
        {
            g_shapesHanded.clear();
        }
    }
    if (stale)
    {
        rg::texturePack::refresh();
    }
}

bool forced()
{
    return g_forced >= 0;
}

} // namespace rg::typeface
