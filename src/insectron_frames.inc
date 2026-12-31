// The Insectron's pieces: its battle, cages, Vs. menu and name screen. The game
// cuts its frames to many sizes, and each language's sheets have palettes and
// colour numbers of their own: a piece is known by its shape, whichever the
// language. Included by menu_frames.cpp, in its namespace.

// Each sheet's palettes: English, French, German, Spanish, Italian.
constexpr uint64_t kInsectMain[] = {0x14C4B5246A05B83Bull, 0x4A71F3C12CEE0834ull, // the battle's, the cage's
                                    0x5CCECE8A0D669C3Full, 0x7F6317AAAE8EFC03ull, 0x0956260C752B0EFEull,
                                    0xE6CD84D05B1A48D2ull, 0x3CC18AEAA9E1BF41ull, 0xB603D075BFA5E51Full,
                                    0x30C50053532139D6ull};
constexpr uint64_t kInsectVs[] = {0x1A38C4C1DD7B4CC9ull, 0x4062B8FF0EB537B4ull, // the Vs. menu's, the name screen's
                                  0xA937658C9D2A3FC3ull, 0xCFAA100349C6DFDDull, 0xC2BA4BF1452E4A26ull,
                                  0xC0218D77FE82E9F6ull};
constexpr uint64_t kInsectTitle[] = {0x398173DC56F98F81ull, 0xDF088FA98E04B262ull, 0xB07BA5D197CA4403ull,
                                     0x402C30C7D49CCA44ull, 0x71330EFD52611BECull};
constexpr uint64_t kInsectBattle[] = {0x1949A7AD12FBF993ull, 0x904C51CBBBEC949Cull, 0x35394DEE15CCAF48ull,
                                      0xF866D882BF8ADF81ull, 0xB8B886B4C673A62Bull};
// The trap's band, in the sheet of the items' numbers: English, German,
// French, Spanish, Italian.
constexpr uint64_t kInsectTrap[] = {0x76F28CA27513BCA2ull, 0x7917169B5798AC28ull, 0x20F53DC590AAFFE2ull,
                                    0xA6BA1819BB43BE7Dull, 0x343948784AC86620ull};
// The help's, the same in every language, with the Think menu's pieces.
constexpr uint64_t kInsectHelp[] = {0x4180A642426A5273ull};
enum class InsectSheet : uint8_t { Main, Vs, Title, Battle, Trap, Help };
std::optional<InsectSheet> insectSheet(uint64_t clut)
{
    const auto in = [&](const auto &palettes) { return std::find(std::begin(palettes), std::end(palettes), clut) != std::end(palettes); };
    return in(kInsectMain)     ? std::optional(InsectSheet::Main)
           : in(kInsectVs)     ? std::optional(InsectSheet::Vs)
           : in(kInsectTitle)  ? std::optional(InsectSheet::Title)
           : in(kInsectBattle) ? std::optional(InsectSheet::Battle)
           : in(kInsectTrap)   ? std::optional(InsectSheet::Trap)
           : in(kInsectHelp)   ? std::optional(InsectSheet::Help)
                               : std::nullopt;
}

// The Insectron's icons, drawn by Gemini after the game's: pictures of kFine
// pixels a texel, side by side in insectron_icons.png.
struct InsectIcon
{
    int left, top, width, height; // in the picture, in texels
    std::vector<std::array<uint8_t, 4>> pixels{};
    std::vector<Rgb> small{}; // its texels over grey, as the game's would be

    static constexpr int kFine = 12;

    Drawn at(float x, float y) const
    {
        if (x < 0.0f || y < 0.0f || x >= float(width) || y >= float(height))
        {
            return std::nullopt; // a piece may be larger than the drawing
        }
        const int across = width * kFine, down = height * kFine;
        const float px = std::clamp(x * kFine - 0.5f, 0.0f, float(across - 1)), py = std::clamp(y * kFine - 0.5f, 0.0f, float(down - 1));
        const int ix = std::min(int(px), across - 2), iy = std::min(int(py), down - 2);
        const float fx = px - float(ix), fy = py - float(iy);
        const std::array<uint8_t, 4> *p = &pixels[size_t(iy) * size_t(across) + size_t(ix)], *q = p + across;
        // Between the four pixels about the place, each by its cover.
        Rgb sum{};
        float cover = 0.0f;
        const auto add = [&](const std::array<uint8_t, 4> &from, float share) {
            share *= float(from[3]) / 255.0f;
            cover += share;
            for (size_t c = 0; c < 3u; ++c)
            {
                sum[c] += float(from[c]) * share;
            }
        };
        add(p[0], (1.0f - fx) * (1.0f - fy)), add(p[1], fx * (1.0f - fy)), add(q[0], (1.0f - fx) * fy), add(q[1], fx * fy);
        return cover > 0.004f ? Drawn{Ink{{sum[0] / cover, sum[1] / cover, sum[2] / cover}, cover}} : std::nullopt;
    }
};
// Read by the drawers as they start, as curveTop() is; none if the picture
// cannot be.
const std::vector<InsectIcon> &insectIcons()
{
    static const std::vector<InsectIcon> kIcons = [] {
        std::vector<InsectIcon> icons{
            {0, 96, 22, 22}, // sad
            {22, 96, 22, 22}, // glad
            {44, 96, 22, 22}, // calm
            {66, 96, 22, 22}, // excited
            {88, 96, 22, 22}, // in pain
            {20, 118, 18, 18}, // the king's crown
            {84, 68, 24, 24}, // a trap that caught something
            {110, 96, 20, 20}, // a ticked box
            {0, 118, 20, 20}, // the box, not ticked
            {0, 0, 44, 36}, // the controller
            {32, 36, 28, 28}, // the controller in the title band and the lists
            {60, 36, 28, 28}, // the memory card
            {88, 36, 28, 28}, // the notepad
            {54, 118, 36, 16}, // Registration's arrow
            {44, 0, 32, 32}, // the cage
            {38, 118, 16, 18}, // the beetle
            {76, 0, 32, 32}, // the yellow cage
            {0, 36, 32, 32}, // the silver cage
            {0, 68, 28, 28}, // the magnifier
            {28, 68, 28, 28}, // the trash can
            {56, 68, 28, 28}, // the small insect
            {108, 68, 24, 24}, // the crown on its medal
            {90, 118, 30, 14}, // without end, blue
            {0, 138, 30, 14}, // without end, red
        };
        int wide = 0, high = 0, channels = 0;
        uint8_t *sheet = stbi_load_from_memory(rg_insectron_icons, int(rg_insectron_icons_size), &wide, &high, &channels, 4);
        constexpr int kFine = InsectIcon::kFine;
        for (InsectIcon &icon : icons)
        {
            if (!sheet || (icon.left + icon.width) * kFine > wide || (icon.top + icon.height) * kFine > high)
            {
                icons.clear();
                break;
            }
            icon.pixels.reserve(size_t(icon.width * icon.height * kFine * kFine));
            icon.small.assign(size_t(icon.width * icon.height), Rgb{});
            for (int y = 0; y < icon.height * kFine; ++y)
            {
                for (int x = 0; x < icon.width * kFine; ++x)
                {
                    const uint8_t *p = sheet + (size_t(icon.top * kFine + y) * size_t(wide) + size_t(icon.left * kFine + x)) * 4u;
                    const float alpha = float(p[3]) / 255.0f;
                    icon.pixels.push_back({p[0], p[1], p[2], p[3]});
                    Rgb &to = icon.small[size_t(y / kFine) * size_t(icon.width) + size_t(x / kFine)];
                    for (size_t c = 0; c < 3u; ++c)
                    {
                        to[c] += (float(p[c]) * alpha + 128.0f * (1.0f - alpha)) / float(kFine * kFine);
                    }
                }
            }
        }
        stbi_image_free(sheet);
        return icons;
    }();
    return kIcons;
}

// A piece's texels, to be read by column and row.
struct InsectArt
{
    const uint8_t *texels;
    int width, height;
    const uint8_t *at(int x, int y) const { return texels + (size_t(y) * size_t(width) + size_t(x)) * 4u; }
    bool holds(int x, int y) const { return x >= 0 && y >= 0 && x < width && y < height; }
    bool solid(int x, int y) const { return at(x, y)[3] >= 0x70u; }
    bool clear(int x, int y) const { return at(x, y)[3] < 0x40u; }
    int most(int x, int y) const { return std::max({at(x, y)[0], at(x, y)[1], at(x, y)[2]}); }
    Ink ink(int x, int y) const
    {
        const uint8_t *t = at(x, y);
        return {{float(t[0]), float(t[1]), float(t[2])}, std::min(float(t[3]) / 127.0f, 1.0f)};
    }
    // How far apart two texels are, in the channel that differs most.
    int apart(int ax, int ay, int bx, int by) const
    {
        int far = 0;
        for (int c = 0; c < 4; ++c)
        {
            far = std::max(far, std::abs(int(at(ax, ay)[c]) - int(at(bx, by)[c])));
        }
        return far;
    }
};

// What a piece is, and where in it.
struct InsectPiece
{
    enum Kind : uint8_t
    {
        Corner, // a frame's corner, the rest of the piece straight
        Gold,   // the corner of the gold frame of "Battle Start"
        Rows,   // all its columns alike: a side, a title's band
        Columns,
        Place, // sunkOf's
        Disc,
        Rail,  // a round end of the black strip under the five discs
        Face,  // the light on a chosen row, running aslant
        Box,   // a thin line, its corners round, about a face or one colour
        Arrow, // the hand's place in a list
        Triangle,
        Male, // the sign on its plate
        Female,
        Plate,  // "Larva" and "Adult", under the word
        Versus, // the diamond behind "VS"
        Curve,  // the title band's end
        Icon,   // insectIcons()'s, or a cut of one
    } kind;
    // Corner: what kind of frame, and where its metal's outer edges are.
    bool right = false, top = false, line = false, red = false;
    float x = 0.0f, y = 0.0f; // or the disc's middle, the box's upper left
    float radius = 0.0f;
    float farX = 0.0f, farY = 0.0f; // the box's lower right
    bool gradient = false;          // the box's face
    size_t icon = 0u;               // and `x`, `y`: where in it the piece starts
};

constexpr Thin kInsectThin{{{209, 207, 219}, {192, 191, 209}, {122, 121, 129}}, {{209, 207, 219}, {132, 132, 139}}, 2.0f};
constexpr Metal kInsectMetal{{209, 207, 219}, {122, 121, 129}, {209, 207, 219}, {192, 191, 209}, {132, 132, 139}};
constexpr Metal kInsectRed{{197, 129, 112}, {98, 43, 41}, {187, 114, 94}, {175, 96, 78}, {127, 60, 53}, {20, 13, 16}};

// `shown`: as it is drawn, a little less round than the console's steps: the
// game's shade under a frame reaches into its corners, and would show.
bool outsideInsectCorner(const InsectPiece &p, float a, float b, bool shown = false)
{
    return p.line ? !inCorner(a + 1.0f, b + 2.0f, shown ? 4.4f : 5.9f) : !inCorner(a + 2.0f, b + 1.0f, shown ? 4.0f : 5.3f);
}
// The metal's colours, of a corner without the inner line and of one with it.
struct InsectMetal
{
    Thin thin = kInsectThin;
    Metal lined = kInsectMetal;
};
// The dark line inside a left wall runs on under the ground it goes around,
// which starts up to half a pixel later than the piece (kThinSilver's too).
constexpr float kUnderGround = 0.6f;
// The frame's corner, `a` and `b` in from its metal's outer edges.
Drawn insectCorner(const InsectPiece &p, const InsectMetal &metal, float a, float b, bool shown = false)
{
    if (outsideInsectCorner(p, a, b, shown))
    {
        return std::nullopt;
    }
    if (!p.line)
    {
        return thinAt(metal.thin, p.right, p.top, a, b);
    }
    Small s{0u, 16u, 16u, 0u, Shape::Corner, p.right, p.top, true, 2};
    const Drawn at = cornerAt(s, metal.lined, p.right ? 14.0f - a : a + 2.0f, p.top ? b + 3.0f : 13.0f - b);
    return !at && shown && !p.right && a < 6.0f && !inCorner(a - 4.0f - kUnderGround, b - 3.0f, 1.0f) ? Drawn{metal.lined.dark} : at;
}

// Where another line of the frame meets the corner's: the bar under a sheet's
// face, and the thin wall that stands on it.
struct InsectJoint
{
    float from, to; // the bar's rows
    float wall;     // the wall's middle, or below 0
    bool below;     // the wall hangs under the bar, or stands on it
    float first;    // the first row it is drawn from
};
std::optional<InsectJoint> insectJointOf(const InsectPiece &p, int width, int height)
{
    return p.line                                     ? std::nullopt
           : height == 36 && width == 18 && p.right   ? std::optional(InsectJoint{31.0f, 32.0f, 4.0f, true, 28.0f})
           : height == 36 && width == 8 && !p.right   ? std::optional(InsectJoint{31.0f, 32.0f, -1.0f, true, 28.0f})
           : height == 8 && width == 18 && p.right    ? std::optional(InsectJoint{3.0f, 6.0f, 4.0f, false, 0.0f})
                                                      : std::nullopt;
}
Drawn insectJointAt(const InsectPiece &p, const Thin &thin, const InsectJoint &j, float x, float y)
{
    const auto joined = [](float a, float b) { // the nearer, the bend between them filled
        const float h = std::max(1.4f - std::abs(a - b), 0.0f) / 1.4f;
        return std::min(a, b) - h * h * 1.4f * 0.25f;
    };
    const float wide = p.right ? p.x - x : x - p.x, side = std::max(-wide, wide - 2.0f);
    const float bar = std::max(j.from - y, y - j.to);
    const float wall = j.wall < 0.0f ? 1e3f : std::max(std::abs(x - j.wall) - 1.0f, j.below ? j.to - y : y - j.from);
    const float metal = joined(joined(side, bar), wall);
    if (metal >= 1.0f || wide < 0.0f)
    {
        return std::nullopt;
    }
    if (metal >= 0.0f)
    {
        return kFrameDark;
    }
    if (side < 0.0f)
    {
        return thin.wall[(p.right ? 2.0f - wide : wide) < 1.0f ? 0 : 1];
    }
    if (bar < 0.0f)
    {
        return thin.bar[j.to - j.from < 2.0f ? 0u : size_t(std::clamp(y - j.from, 0.0f, 2.9f))];
    }
    return thin.wall[wall < 0.0f && x > j.wall ? 1 : 0];
}

// How many texels round the bend are not what the frame's corner `p` has there
// (dark, metal or clear); nothing past `slack`.
std::optional<int> insectCornerIs(const InsectArt &art, const InsectPiece &p, int slack)
{
    const int darkest = p.red ? 50 : 62;
    int wrong = 0, seen = 0;
    const int across = p.line ? 11 : 5, down = 5;
    const InsectMetal metal{kInsectThin, p.red ? kInsectRed : kInsectMetal};
    for (int j = -2; j < down; ++j)
    {
        for (int i = -2; i < across; ++i)
        {
            const float a = float(i) + 0.5f, b = float(j) + 0.5f;
            const int tx = int(std::floor(p.right ? p.x - a : p.x + a)), ty = int(std::floor(p.top ? p.y + b : p.y - b));
            const bool needed = i >= -1 && i < 3 && j >= -1 && j < 3;
            if (!art.holds(tx, ty))
            {
                if (needed)
                {
                    return std::nullopt;
                }
                continue;
            }
            const Drawn at = insectCorner(p, metal, a, b);
            bool same = true;
            if (at)
            {
                const bool dark = std::max({at->rgb[0], at->rgb[1], at->rgb[2]}) < darkest;
                same = art.solid(tx, ty) && (art.most(tx, ty) < darkest) == dark;
            }
            else if (outsideInsectCorner(p, a, b))
            {
                same = art.clear(tx, ty);
            }
            ++seen;
            if (!same && ++wrong > slack)
            {
                return std::nullopt;
            }
        }
    }
    if (seen < 25)
    {
        return std::nullopt;
    }
    // Red or silver, by a texel of the bar.
    const int tx = int(std::floor(p.right ? p.x - 2.5f : p.x + 2.5f)), ty = int(std::floor(p.top ? p.y + 0.5f : p.y - 0.5f));
    const uint8_t *t = art.at(tx, ty);
    return (p.red ? int(t[0]) - int(t[2]) > 40 : std::abs(int(t[0]) - int(t[2])) < 30) ? std::optional(wrong) : std::nullopt;
}

// A corner's metal in the colours of its piece's own straight ends, which the
// pieces beside it go on with.
InsectMetal insectMetalOf(const InsectArt &art, const InsectPiece &p)
{
    InsectMetal out{kInsectThin, p.red ? kInsectRed : kInsectMetal};
    const auto take = [&](Rgb &colour, float x, float y) {
        constexpr float kNear = 30.0f;
        const int tx = int(std::floor(x)), ty = int(std::floor(y));
        if (!art.holds(tx, ty) || !art.solid(tx, ty))
        {
            return;
        }
        const Rgb own = art.ink(tx, ty).rgb;
        if (std::abs(own[0] - colour[0]) < kNear && std::abs(own[1] - colour[1]) < kNear && std::abs(own[2] - colour[2]) < kNear)
        {
            colour = own;
        }
    };
    const float endX = p.right ? 0.5f : float(art.width) - 0.5f;
    const float endY = p.top ? std::min(p.y + 10.5f, float(art.height) - 0.5f) : std::max(p.y - 10.5f, 0.5f);
    const auto wall = [&](Rgb &colour, float fromLeft, float wide) { take(colour, (p.right ? p.x - wide : p.x) + fromLeft, endY); };
    const auto bar = [&](Rgb &colour, float fromTop, float high) { take(colour, endX, (p.top ? p.y : p.y - high) + fromTop); };
    wall(out.thin.wall[0], 0.5f, 2.0f), wall(out.thin.wall[1], 1.5f, 2.0f);
    bar(out.thin.bar[0], 0.5f, 3.0f), bar(out.thin.bar[1], 1.5f, 3.0f), bar(out.thin.bar[2], 2.5f, 3.0f);
    wall(out.lined.wallLight, 0.5f, 3.0f), wall(out.lined.wallMiddle, 1.5f, 3.0f), wall(out.lined.wallShade, 2.5f, 3.0f);
    bar(out.lined.barLight, 0.5f, 2.0f), bar(out.lined.barShade, 1.5f, 2.0f);
    return out;
}

// The gold frame: a dark line, three of gold, a dark one, lit from the upper left.
constexpr Rgb kGoldLit[] = {{30, 30, 30}, {239, 218, 153}, {200, 152, 72}, {252, 234, 164}, {124, 90, 26}};
constexpr Rgb kGoldSide[] = {{30, 30, 30}, {185, 167, 99}, {154, 105, 24}, {174, 158, 94}, {124, 90, 26}};
constexpr Rgb kGoldFoot[] = {{30, 30, 30}, {134, 119, 69}, {134, 91, 21}, {134, 119, 69}, {124, 90, 26}};
Drawn insectGold(const InsectPiece &p, float x, float y)
{
    const float a = p.right ? 15.0f - x : x - 1.0f, b = p.top ? y - 1.0f : 15.0f - y;
    if (!inCorner(a, b, 1.8f))
    {
        return std::nullopt;
    }
    const float in = std::min(a, b);
    if (in >= 5.0f)
    {
        return std::nullopt;
    }
    const Rgb(&side)[5] = p.right ? kGoldSide : kGoldLit, (&level)[5] = p.top ? kGoldLit : kGoldFoot;
    return Drawn{a < b ? side[size_t(in)] : level[size_t(in)]};
}

// The light on a chosen row: the game's texels are the steps of its palette,
// here a plane fitted about each, which runs on past the piece's sides so
// that two pieces of it meet.
class InsectFace
{
public:
    InsectFace(const InsectArt &art, int left, int top, int right, int bottom)
        : m_left(left), m_top(top), m_across(right - left + 2), m_faces(size_t(m_across) * size_t(bottom - top + 2))
    {
        for (int row = 0; row < bottom - top + 2; ++row)
        {
            for (int column = 0; column < m_across; ++column)
            {
                m_faces[size_t(row) * size_t(m_across) + size_t(column)] =
                    fitted(art, left, top, right, bottom, left + column - 1, top + row - 1);
            }
        }
    }
    Rgb at(float x, float y) const
    {
        const float fx = std::clamp(x - float(m_left) + 0.5f, 0.0f, float(m_across) - 1.001f);
        const float fy = std::clamp(y - float(m_top) + 0.5f, 0.0f, float(m_faces.size() / size_t(m_across)) - 1.001f);
        const size_t cx = size_t(fx), cy = size_t(fy);
        const auto face = [&](size_t i, size_t j) { return m_faces[(cy + j) * size_t(m_across) + cx + i]; };
        const float ax = fx - float(cx), ay = fy - float(cy);
        return mixed(mixed(face(0, 0), face(1, 0), ax), mixed(face(0, 1), face(1, 1), ax), ay);
    }

private:
    static Rgb fitted(const InsectArt &art, int left, int top, int right, int bottom, int column, int row)
    {
        constexpr int kReach = 4;
        constexpr double kSpread = 2.0 * 1.9 * 1.9;
        double n = 0, sx = 0, sy = 0, xx = 0, xy = 0, yy = 0;
        std::array<std::array<double, 3>, 3> c{};
        for (int y = std::max(top, row - kReach); y <= std::min(bottom - 1, row + kReach); ++y)
        {
            for (int x = std::max(left, column - kReach); x <= std::min(right - 1, column + kReach); ++x)
            {
                const double dx = x - column, dy = y - row, w = std::exp(-(dx * dx + dy * dy) / kSpread);
                n += w, sx += w * dx, sy += w * dy, xx += w * dx * dx, xy += w * dx * dy, yy += w * dy * dy;
                for (size_t i = 0; i < 3u; ++i)
                {
                    const double v = w * art.at(x, y)[i];
                    c[i][0] += v, c[i][1] += v * dx, c[i][2] += v * dy;
                }
            }
        }
        const double a = xx * yy - xy * xy, b = xy * sy - sx * yy, d = sx * xy - xx * sy, whole = n * a + sx * b + sy * d;
        Rgb out{};
        for (size_t i = 0; i < 3u; ++i)
        {
            const double level = std::abs(whole) > 1e-6 ? (c[i][0] * a + c[i][1] * b + c[i][2] * d) / whole : c[i][0] / n;
            out[i] = float(std::clamp(level, 0.0, 255.0));
        }
        return out;
    }

    int m_left, m_top, m_across;
    std::vector<Rgb> m_faces; // a texel more on each side
};

// Rows or columns all alike, as one line of colours: a band's many steps run
// into each other, the few of a frame's side stay as they are.
std::vector<Ink> insectRun(const InsectArt &art, bool rows, uint32_t fine)
{
    constexpr int kStep = 34, kLeast = 4;
    const int length = rows ? art.height : art.width, across = rows ? art.width : art.height;
    std::vector<std::array<float, 4>> line(size_t(length), std::array<float, 4>{});
    for (int i = 0; i < length; ++i)
    {
        for (int j = 0; j < across; ++j)
        {
            const Ink ink = rows ? art.ink(j, i) : art.ink(i, j);
            line[size_t(i)][0] += ink.rgb[0] / float(across), line[size_t(i)][1] += ink.rgb[1] / float(across);
            line[size_t(i)][2] += ink.rgb[2] / float(across), line[size_t(i)][3] += ink.alpha / float(across);
        }
    }
    struct Run
    {
        int from, to;
    };
    const auto apart = [&](int a, int b) {
        float far = 0.0f;
        for (size_t c = 0; c < 4u; ++c)
        {
            far = std::max(far, std::abs(line[size_t(a)][c] - line[size_t(b)][c]) * (c == 3u ? 255.0f : 1.0f));
        }
        return far;
    };
    std::vector<Run> runs;
    for (int i = 0; i < length; ++i)
    {
        if (!runs.empty() && apart(runs.back().from, i) < 1.0f)
        {
            runs.back().to = i + 1;
        }
        else
        {
            runs.push_back({i, i + 1});
        }
    }
    std::vector<Ink> out(size_t(length) * fine, Ink{{0, 0, 0}, 0.0f});
    const auto ink = [&](const Run &r) {
        const auto &l = line[size_t(r.from)];
        return Ink{{l[0], l[1], l[2]}, l[3]};
    };
    for (size_t first = 0; first < runs.size();)
    {
        size_t last = first;
        while (last + 1u < runs.size() && line[size_t(runs[last].from)][3] > 0.5f && apart(runs[last].from, runs[last + 1u].from) <= kStep)
        {
            ++last;
        }
        const bool band = last - first + 1u >= size_t(kLeast) || runs[last].to - runs[first].from >= 20;
        for (size_t r = first; r <= last; ++r)
        {
            for (size_t k = size_t(runs[r].from) * fine; k < size_t(runs[r].to) * fine; ++k)
            {
                Ink at = ink(runs[r]);
                const float place = (float(k) + 0.5f) / float(fine), middle = float(runs[r].from + runs[r].to) * 0.5f;
                const bool on = place > middle;
                if (band && (on ? r < last : r > first))
                {
                    const Run &other = runs[on ? r + 1u : r - 1u];
                    const float far = std::abs(float(other.from + other.to) * 0.5f - middle);
                    at.rgb = mixed(at.rgb, ink(other).rgb, std::abs(place - middle) / far);
                }
                out[k] = at;
            }
        }
        first = last + 1u;
    }
    // A left wall, three texels of metal and its dark line: kUnderGround.
    for (int i = 4; !rows && i + 1 < length; ++i)
    {
        const auto bright = [&](int at) { return std::max({line[size_t(at)][0], line[size_t(at)][1], line[size_t(at)][2]}) >= 50.0f; };
        const auto solid = [&](int at) { return line[size_t(at)][3] > 0.5f; };
        if (!solid(i) && !solid(i + 1) && solid(i - 1) && !bright(i - 1) && solid(i - 2) && bright(i - 2) && solid(i - 3) &&
            bright(i - 3) && solid(i - 4) && bright(i - 4))
        {
            std::fill_n(out.begin() + ptrdiff_t(size_t(i) * fine), size_t(float(fine) * kUnderGround), out[size_t(i) * fine - 1u]);
        }
    }
    return out;
}

// The Insectron's own shapes, as lines through the middles of the game's.
using Line = std::vector<Point>;
float toLine(const Line &line, float x, float y)
{
    float nearest = 1e9f;
    for (size_t i = 1; i < line.size(); ++i)
    {
        nearest = std::min(nearest, toSegment(line[i - 1u], line[i], x, y));
    }
    return nearest;
}
// How far inside an outline; negative outside.
float insideOutline(const Line &outline, float x, float y) { return -outOf(outline.data(), outline.size(), x, y); }
// A curve through every point.
Line through(const Line &points)
{
    constexpr int kSteps = 4;
    Line out;
    for (size_t i = 0; i + 1u < points.size(); ++i)
    {
        const Point &a = points[i ? i - 1u : 0u], &b = points[i], &c = points[i + 1u], &d = points[std::min(i + 2u, points.size() - 1u)];
        for (int k = 0; k < kSteps; ++k)
        {
            const float t = float(k) / kSteps, t2 = t * t, t3 = t2 * t;
            const auto at = [&](float p, float q, float r, float s) {
                return 0.5f * (2.0f * q + (r - p) * t + (2.0f * p - 5.0f * q + 4.0f * r - s) * t2 + (3.0f * q - p - 3.0f * r + s) * t3);
            };
            out.push_back({at(a.x, b.x, c.x, d.x), at(a.y, b.y, c.y, d.y)});
        }
    }
    out.push_back(points.back());
    return out;
}
// How far under a curve that runs to the right a place is; negative above it.
// Kept as a grid: the pixels are many.
class Slope
{
public:
    explicit Slope(const Line &points) : m_under(size_t(kAcross) * size_t(kDown))
    {
        const Line line = through(points);
        for (int row = 0; row < kDown; ++row)
        {
            for (int column = 0; column < kAcross; ++column)
            {
                const float x = float(column) / kFine, y = float(row) / kFine;
                size_t i = 1;
                while (i + 1u < line.size() && line[i].x < x)
                {
                    ++i;
                }
                const float along = (x - line[i - 1u].x) / std::max(line[i].x - line[i - 1u].x, 0.001f);
                const bool above = y < line[i - 1u].y + (line[i].y - line[i - 1u].y) * along;
                m_under[size_t(row) * size_t(kAcross) + size_t(column)] = (above ? -1.0f : 1.0f) * toLine(line, x, y);
            }
        }
    }
    float under(float x, float y) const
    {
        const float fx = std::clamp(x * kFine, 0.0f, float(kAcross) - 1.001f), fy = std::clamp(y * kFine, 0.0f, float(kDown) - 1.001f);
        const size_t cx = size_t(fx), cy = size_t(fy), at = cy * size_t(kAcross) + cx;
        const float ax = fx - float(cx), ay = fy - float(cy);
        return (m_under[at] * (1.0f - ax) + m_under[at + 1u] * ax) * (1.0f - ay) +
               (m_under[at + size_t(kAcross)] * (1.0f - ax) + m_under[at + size_t(kAcross) + 1u] * ax) * ay;
    }

private:
    static constexpr int kFine = 3, kAcross = 36 * kFine + 1, kDown = 56 * kFine + 1;
    std::vector<float> m_under;
};
const Line kInsectArrow{{1.4f, 0.9f}, {17.7f, 8.9f}, {1.4f, 16.0f}, {3.3f, 8.8f}}, kInsectArrowSmall{{0.9f, 0.8f}, {13.4f, 8.9f}, {0.9f, 17.2f}, {2.4f, 8.9f}};
const Line kInsectTriangle{{0.9f, 1.0f}, {29.1f, 1.0f}, {29.1f, 4.8f}, {15.4f, 18.3f}, {14.6f, 18.3f}, {0.9f, 4.8f}},
    kInsectTriangleIn{{6.5f, 4.0f}, {23.5f, 4.0f}, {15.0f, 12.5f}}, kInsectTriangleTip{{15.0f, 11.6f}, {18.6f, 13.8f}, {15.0f, 17.2f}, {11.4f, 13.8f}};
// The title band's end. The drawers make both as they start (12 ms each, too
// long for the renderer's thread, which recognises the piece).
const Slope &curveTop()
{
    static const Slope slope({{-6.0f, 45.0f}, {0.0f, 45.0f}, {3.5f, 44.5f}, {8.7f, 42.5f}, {12.0f, 40.5f}, {16.3f, 36.5f},
                                {19.0f, 33.0f}, {20.5f, 30.6f}, {22.5f, 28.5f}, {24.4f, 27.3f}, {27.0f, 26.2f}, {30.0f, 26.0f}, {42.0f, 26.0f}});
    return slope;
}
const Slope &curveFoot()
{
    static const Slope slope({{-6.0f, 50.5f}, {0.0f, 50.4f}, {4.5f, 49.6f}, {9.0f, 48.3f}, {14.0f, 46.0f}, {18.5f, 42.8f}, {21.0f, 40.4f},
                                 {24.0f, 36.5f}, {26.2f, 32.5f}, {27.4f, 30.4f}, {29.0f, 28.7f}, {32.0f, 27.7f}, {36.0f, 27.5f}, {42.0f, 27.5f}});
    return slope;
}

// From the middle of the sign's lines, in texels.
float insectSign(bool male, float x, float y)
{
    static const Line maleShaft{{19.4f, 10.6f}, {32.4f, 7.2f}}, maleBarb{{24.2f, 4.2f}, {32.6f, 7.4f}, {26.3f, 15.2f}};
    static const Line femaleStem{{22.0f, 11.9f}, {7.0f, 15.0f}}, femaleBar{{12.6f, 8.0f}, {15.0f, 18.2f}};
    const float ring = male ? std::abs(std::hypot(x - 13.0f, y - 12.0f) - 6.1f) : std::abs(std::hypot(x - 27.8f, y - 9.8f) - 5.9f);
    return std::min({ring, toLine(male ? maleShaft : femaleStem, x, y), toLine(male ? maleBarb : femaleBar, x, y)});
}
constexpr float kSignHalf = 1.05f, kSignDark = 2.1f;

// The diamond behind "VS" and the strip it stands on: in from their edge.
float insectVersus(float x, float y)
{
    const float diamond = (25.6f - std::abs(x - 18.0f) - std::abs(y - 26.0f)) / 1.4142f;
    const float strip = std::min(y - 17.0f, 35.0f - y);
    const float side = x < 18.0f ? x : 36.0f - x;
    const float wing = std::min(y - 9.0f, (15.0f - side - y) / 1.4142f);
    return std::max({diamond, strip, wing});
}

// The dark there is in a piece, and the light: whether they are a shape's.
template <typename Shape>
bool insectShapeIs(const InsectArt &art, int slack, const Shape &shape)
{
    int wrong = 0;
    for (int i = 0; i < art.width * art.height; ++i)
    {
        const std::optional<bool> want = shape(float(i % art.width) + 0.5f, float(i / art.width) + 0.5f);
        wrong += want && *want != art.solid(i % art.width, i / art.width) ? 1 : 0;
    }
    return wrong <= slack;
}

std::optional<Sunk> insectPlace(const InsectArt &art)
{
    constexpr uint8_t kFaintest = 24u;
    const std::optional<Sunk> sunk = sunkOf(art.texels, uint32_t(art.width), uint32_t(art.height), kFaintest);
    return sunk && (!sunk->bar || art.width == 8) ? sunk : std::nullopt;
}

// The icon a piece shows, by its colours: whole, cut at a side, or in a
// rectangle a little larger or smaller than the drawing's.
std::optional<InsectPiece> insectIconOf(const InsectArt &art)
{
    std::optional<InsectPiece> nearest;
    float least = 18.0f; // the mean difference, of 255
    const std::vector<InsectIcon> &icons = insectIcons();
    for (size_t i = 0; i < icons.size(); ++i)
    {
        const InsectIcon &icon = icons[i];
        constexpr int kSlack = 4;
        const int wider = icon.width - art.width, higher = icon.height - art.height;
        if (std::abs(higher) > kSlack || wider < -kSlack || art.width * 2 < icon.width)
        {
            continue;
        }
        const int across = std::abs(wider) + 1;
        for (int place = 0; place < across * (std::abs(higher) + 1); ++place)
        {
            const int left = std::min(wider, 0) + place % across, top = std::min(higher, 0) + place / across;
            const float most = least * float(art.width * art.height * 3);
            float apart = 0.0f, plain = 0.0f; // from the piece, from the plain grey
            for (int y = 0; y < art.height && apart < most; ++y)
            {
                for (int x = 0; x < art.width; ++x)
                {
                    const Ink t = art.ink(x, y);
                    const int ix = left + x, iy = top + y;
                    const bool in = ix >= 0 && iy >= 0 && ix < icon.width && iy < icon.height;
                    const Rgb ours = in ? icon.small[size_t(iy) * size_t(icon.width) + size_t(ix)] : Rgb{128.0f, 128.0f, 128.0f};
                    for (size_t c = 0; c < 3u; ++c)
                    {
                        apart += std::abs(t.rgb[c] * t.alpha + 128.0f * (1.0f - t.alpha) - ours[c]);
                        plain += std::abs(128.0f - ours[c]);
                    }
                }
            }
            // An icon thin on its ground is near an empty piece too.
            if (apart < most && apart * 2.0f < plain)
            {
                least = apart / float(art.width * art.height * 3);
                nearest = InsectPiece{InsectPiece::Icon};
                nearest->icon = i, nearest->x = float(left), nearest->y = float(top);
            }
        }
    }
    return nearest;
}

std::optional<InsectPiece> insectPieceOf(InsectSheet sheet, const InsectArt &art)
{
    const int w = art.width, h = art.height;
    if (w < 1 || h < 1 || w > 128 || h > 64 || (sheet == InsectSheet::Battle && h > 8) || (sheet == InsectSheet::Help && (w != 20 || h != 20)) ||
        (sheet == InsectSheet::Trap && (w > 8 || h != 36) && (w != 24 || h != 24) && (w != 16 || h != 18)))
    {
        return std::nullopt;
    }
    if (const std::optional<InsectPiece> icon = insectIconOf(art); icon || sheet == InsectSheet::Help || (sheet == InsectSheet::Trap && h != 36))
    {
        return icon;
    }
    const auto all = [&](int left, int top, int right, int bottom, const auto &is) {
        for (int y = top; y < bottom; ++y)
        {
            for (int x = left; x < right; ++x)
            {
                if (!is(x, y))
                {
                    return false;
                }
            }
        }
        return true;
    };
    // A shape's texels solid inside its outline, clear outside.
    const auto outlined = [&](const Line &outline) {
        return insectShapeIs(art, 10, [&](float x, float y) {
            const float in = insideOutline(outline, x, y);
            return in > 1.0f ? std::optional(true) : in < -0.8f ? std::optional(false) : std::nullopt;
        });
    };
    if ((w == 18 || w == 14) && h == 18 && (sheet == InsectSheet::Vs) && outlined(w == 18 ? kInsectArrow : kInsectArrowSmall))
    {
        return InsectPiece{InsectPiece::Arrow};
    }
    if (sheet == InsectSheet::Title && w == 30 && h == 20 && outlined(kInsectTriangle))
    {
        return InsectPiece{InsectPiece::Triangle};
    }
    if (sheet == InsectSheet::Title && w == 36 && h == 56 && insectShapeIs(art, 40, [&](float x, float y) {
            const float below = curveFoot().under(x, y);
            return y < 1.0f || std::abs(below) < 8.0f ? std::nullopt : std::optional(below < 0.0f);
        }))
    {
        return InsectPiece{InsectPiece::Curve};
    }
    if (sheet == InsectSheet::Main && w == 36 && h == 52 && insectShapeIs(art, 10, [&](float x, float y) {
            // Clear past the diamond, faint in it but for the letters.
            return insectVersus(x, y) < -0.8f ? std::optional(false) : std::nullopt;
        }) && std::abs(int(art.at(18, 4)[3]) - 49) < 12 && art.at(18, 48)[3] < 64u && art.at(18, 48)[3] > 32u)
    {
        return InsectPiece{InsectPiece::Versus};
    }
    if (sheet == InsectSheet::Main && w == 42 && h == 22 && art.solid(20, 1) && art.solid(1, 10) && !art.solid(0, 0))
    {
        for (const bool male : {true, false})
        {
            int wrong = 0;
            for (int i = 0; i < w * h; ++i)
            {
                const int x = i % w, y = i / w;
                if (x < 2 || y < 2 || x >= w - 2 || y >= h - 2)
                {
                    continue;
                }
                const uint8_t *t = art.at(x, y);
                const bool light = std::min({t[0], t[1], t[2]}) >= 140;
                const float off = insectSign(male, float(x) + 0.5f, float(y) + 0.5f);
                wrong += off < 0.5f ? !light : off > 1.8f ? light : 0;
            }
            if (wrong <= 14)
            {
                return InsectPiece{male ? InsectPiece::Male : InsectPiece::Female};
            }
        }
        return std::nullopt;
    }
    constexpr int kAlike = 16, kAlikeThin = 32; // a band's cut is a narrow one
    if (h >= 2 && w <= 64 && all(0, 0, w, h, [&](int x, int y) { return art.apart(x, y, 0, y) <= (w <= 8 ? kAlikeThin : kAlike); }))
    {
        const bool one = all(0, 0, 1, h, [&](int x, int y) { return art.apart(x, y, 0, 0) == 0; });
        return one ? std::nullopt : std::optional(InsectPiece{InsectPiece::Rows});
    }
    if (w >= 6 && all(0, 0, w, h, [&](int x, int y) { return art.apart(x, y, x, 0) <= (h <= 4 ? kAlikeThin : kAlike); }))
    {
        return InsectPiece{InsectPiece::Columns};
    }
    if (sheet == InsectSheet::Title && w == 16 && h == 16)
    {
        for (const bool right : {false, true})
        {
            for (const bool top : {false, true})
            {
                const InsectPiece p{InsectPiece::Gold, right, top};
                int wrong = 0;
                for (int i = 0; i < w * h; ++i)
                {
                    const Drawn at = insectGold(p, float(i % w) + 0.5f, float(i / w) + 0.5f);
                    const uint8_t *t = art.at(i % w, i / w);
                    const bool same = at ? t[3] >= 0x20u && std::abs(at->rgb[0] - t[0]) < 60.0f && std::abs(at->rgb[2] - t[2]) < 60.0f
                                         : t[3] < 0x40u;
                    wrong += same ? 0 : 1;
                }
                if (wrong <= 6)
                {
                    return p;
                }
            }
        }
        return std::nullopt;
    }
    if ((sheet == InsectSheet::Main || sheet == InsectSheet::Vs) && w <= 20)
    {
        std::optional<InsectPiece> nearest;
        int slack = 4;
        for (int i = 0; i < 16; ++i)
        {
            InsectPiece p{InsectPiece::Corner, (i & 1) != 0, (i & 2) != 0, (i & 4) != 0, (i & 8) != 0};
            if (p.red && !p.line)
            {
                continue;
            }
            for (int y = p.top ? 1 : h - 1; y >= 0 && y <= h; y += p.top ? 1 : -1)
            {
                if (p.top ? y > 4 : y < h - 4)
                {
                    break;
                }
                for (int off = 0; off <= 4; ++off)
                {
                    p.x = float(p.right ? w - off : off);
                    p.y = float(y);
                    if (const std::optional<int> wrong = insectCornerIs(art, p, slack))
                    {
                        nearest = p;
                        slack = *wrong - 1;
                    }
                }
            }
        }
        if (nearest)
        {
            return nearest;
        }
        if (insectPlace(art))
        {
            return InsectPiece{InsectPiece::Place};
        }
        if (w == 14 && h == 28 && all(0, 0, w, h, [&](int x, int y) { return art.at(x, y)[3] == 0u || art.most(x, y) <= 12; }) &&
            art.solid(w / 2, h / 2) && !art.solid(0, 0) && !art.solid(w - 1, 0))
        {
            InsectPiece p{InsectPiece::Rail, art.solid(0, 2)};
            p.x = p.right ? 0.0f : 14.0f;
            return p;
        }
    }
    int left = w, top = h, right = 0, bottom = 0;
    for (int y = 0; y < h; ++y)
    {
        for (int x = 0; x < w; ++x)
        {
            if (art.at(x, y)[3] >= 4u)
            {
                left = std::min(left, x), top = std::min(top, y);
                right = std::max(right, x + 1), bottom = std::max(bottom, y + 1);
            }
        }
    }
    const int wide = right - left, high = bottom - top;
    if (wide < 3 || high < 3)
    {
        return std::nullopt;
    }
    const auto smooth = [&](int l, int t, int r, int b) {
        constexpr int kStep = 34;
        return all(l, t, r, b, [&](int x, int y) {
            return art.solid(x, y) && (x + 1 >= r || art.apart(x, y, x + 1, y) <= kStep) && (y + 1 >= b || art.apart(x, y, x, y + 1) <= kStep);
        });
    };
    if (wide == w && high == h && w >= 3 && h >= 10 && smooth(0, 0, w, h))
    {
        return InsectPiece{InsectPiece::Face};
    }
    if (wide == high && wide >= 8 && wide <= 22 && left > 0 && top > 0 && right < w && bottom < h)
    {
        const float cx = float(left + right) * 0.5f, cy = float(top + bottom) * 0.5f, radius = float(wide) * 0.5f;
        int wrong = 0;
        const bool rows = all(left, top, right, bottom, [&](int x, int y) {
            const float off = std::hypot(float(x) + 0.5f - cx, float(y) + 0.5f - cy) - radius;
            wrong += off < -0.6f ? !art.solid(x, y) : off > 0.6f ? art.solid(x, y) : 0;
            // Nothing on its face but the light from above.
            return off > -3.0f || art.apart(x, y, int(cx), y) <= (wide < 20 ? 255 : 90);
        });
        if (rows && wrong * 25 <= wide * high)
        {
            InsectPiece p{InsectPiece::Disc};
            p.x = cx, p.y = cy, p.radius = radius;
            return p;
        }
    }
    // A line about a box: the same all along, its four corners missing.
    const int cx = (left + right) / 2;
    const auto corner = [&](int x, int y) { return !art.solid(x, y); };
    if (left == 1 && top == 1 && right == w - 1 && bottom == h - 1 && high >= 4 && wide >= 8 && corner(left, top) && corner(right - 1, top) &&
        corner(left, bottom - 1) && corner(right - 1, bottom - 1))
    {
        const bool lined = all(left + 1, top, right - 1, top + 1, [&](int x, int y) { return art.apart(x, y, cx, top) <= kAlike; }) &&
                           all(left + 1, bottom - 1, right - 1, bottom, [&](int x, int y) { return art.apart(x, y, cx, top) <= kAlike; }) &&
                           all(left, top + 1, left + 1, bottom - 1, [&](int x, int y) { return art.apart(x, y, cx, top) <= kAlike; }) &&
                           all(right - 1, top + 1, right, bottom - 1, [&](int x, int y) { return art.apart(x, y, cx, top) <= kAlike; });
        const bool plain = all(left + 1, top + 1, right - 1, bottom - 1, [&](int x, int y) { return art.apart(x, y, cx, y) <= kAlike; });
        const bool face = !plain && smooth(left + 1, top + 1, right - 1, bottom - 1);
        if (lined && art.solid(cx, top) && (plain || face))
        {
            InsectPiece p{InsectPiece::Box};
            p.x = float(left), p.y = float(top), p.farX = float(right), p.farY = float(bottom), p.gradient = face;
            return p;
        }
    }
    return std::nullopt;
}

// A piece whose word Typeface letters draws: what is under it.
std::optional<InsectPiece> insectWordless(const InsectArt &art)
{
    if (art.width == 42 && art.height == 22 && art.solid(20, 1) && art.solid(1, 10) && !art.solid(0, 0))
    {
        return InsectPiece{InsectPiece::Plate};
    }
    return art.width == 36 && art.height == 52 ? insectPieceOf(InsectSheet::Main, art) : std::nullopt;
}

// `larger`: the picture's scale, when not the usual one (sampled()'s).
std::vector<uint8_t> insectPicture(const InsectPiece &p, const std::vector<uint8_t> &texels, uint32_t width, uint32_t height, uint32_t scale,
                                   uint32_t larger = 0u)
{
    const InsectArt art{texels.data(), int(width), int(height)};
    const auto texel = [&](float x, float y) -> Drawn {
        const int tx = std::min(int(x), art.width - 1), ty = std::min(int(y), art.height - 1);
        return art.at(tx, ty)[3] ? Drawn{art.ink(tx, ty)} : std::nullopt;
    };
    const auto picture = [&](const auto &at) { return sampled(width, height, scale, kFrameDark, false, at, larger); };
    switch (p.kind)
    {
    case InsectPiece::Corner:
    {
        const InsectMetal metal = insectMetalOf(art, p);
        const std::optional<InsectJoint> joint = insectJointOf(p, art.width, art.height);
        return picture([&](float x, float y) -> Drawn {
            const float a = p.right ? p.x - x : x - p.x, b = p.top ? y - p.y : p.y - y;
            if (joint && a > 0.0f && (b >= 6.0f || a >= 6.0f) && y >= joint->first)
            {
                const Drawn at = insectJointAt(p, metal.thin, *joint, x, y);
                const Drawn under = at ? at : texel(x, y);
                if (at || !under || std::max({under->rgb[0], under->rgb[1], under->rgb[2]}) < 24.0f)
                {
                    return under;
                }
                // Past the lines, the scroll bar's black groove or nothing.
                const bool groove = joint->wall > 0.0f && x > joint->wall && (joint->below ? y > joint->to : y < joint->from);
                return groove ? Drawn{Rgb{20, 20, 20}} : std::nullopt;
            }
            if (a >= (p.line ? 12.0f : 6.0f) || b >= 6.0f)
            {
                if (p.line && !p.right && b >= 6.0f && a >= 4.0f && a < 4.0f + kUnderGround)
                {
                    return metal.lined.dark;
                }
                return texel(x, y);
            }
            const Drawn at = insectCorner(p, metal, a, b, true);
            return at || outsideInsectCorner(p, a, b, true) ? at
                   : !p.line && a > 3.0f && b > 3.0f  ? blended(texels, width, height, x, y, [&](uint32_t tx, uint32_t ty) {
                         const float in = p.right ? p.x - float(tx) - 0.5f : float(tx) + 0.5f - p.x;
                         const float under = p.top ? float(ty) + 0.5f - p.y : p.y - float(ty) - 0.5f;
                         return in > 4.0f && under > 4.0f && art.most(int(tx), int(ty)) < 28;
                     })
                                                      : std::nullopt;
        });
    }
    case InsectPiece::Gold: return picture([&](float x, float y) { return insectGold(p, x, y); });
    case InsectPiece::Rows:
    case InsectPiece::Columns:
    {
        constexpr uint32_t kFine = 16u;
        const bool rows = p.kind == InsectPiece::Rows;
        const std::vector<Ink> run = insectRun(art, rows, kFine);
        return picture([&](float x, float y) -> Drawn {
            const Ink &at = run[std::min(size_t((rows ? y : x) * float(kFine)), run.size() - 1u)];
            return at.alpha > 0.0f ? Drawn{at} : std::nullopt;
        });
    }
    case InsectPiece::Place:
    {
        const std::optional<Sunk> sunk = insectPlace(art);
        return picture([&](float x, float y) { return sunk ? sunkAt(*sunk, texels, width, height, x, y) : std::nullopt; });
    }
    case InsectPiece::Rail:
        return picture([&](float x, float y) -> Drawn {
            const float off = std::hypot(x - p.x, y - 14.0f);
            return off <= 13.1f ? Drawn{Rgb{0, 0, 0}} : std::nullopt;
        });
    case InsectPiece::Face:
    {
        const InsectFace face(art, 0, 0, art.width, art.height);
        return picture([&](float x, float y) -> Drawn { return face.at(x, y); });
    }
    case InsectPiece::Disc:
    {
        const auto off = [&](float x, float y) { return std::hypot(x - p.x, y - p.y); };
        // The rim's colour: its solid texels'.
        std::array<float, 4> rim{};
        for (int i = 0; i < art.width * art.height; ++i)
        {
            const float at = off(float(i % art.width) + 0.5f, float(i / art.width) + 0.5f);
            if (at > p.radius - 1.0f && at < p.radius && art.at(i % art.width, i / art.width)[3] >= 0x7Cu)
            {
                const uint8_t *t = art.at(i % art.width, i / art.width);
                rim = {rim[0] + t[0], rim[1] + t[1], rim[2] + t[2], rim[3] + 1.0f};
            }
        }
        const Rgb line = rim[3] > 0.0f ? Rgb{rim[0] / rim[3], rim[1] / rim[3], rim[2] / rim[3]} : kFrameDark;
        // Its face: the middle column's light, and by the way out from the
        // middle how much lighter or darker, more so above or below.
        const int column = std::min(int(p.x), art.width - 1), first = int(p.y - p.radius) + 1, last = int(std::ceil(p.y + p.radius)) - 2;
        std::vector<uint8_t> strip;
        for (int y = 0; y < art.height; ++y)
        {
            const uint8_t *t = art.at(column, std::clamp(y, std::min(first + 2, last), std::max(first, last - 2)));
            strip.insert(strip.end(), t, t + 4);
        }
        constexpr uint32_t kFine = 16u;
        const std::vector<Ink> face = insectRun({strip.data(), 1, art.height}, true, kFine);
        struct Ring
        {
            std::array<double, 3> all{}, tilted{};
            double seen = 0.0, tilt = 0.0;
        };
        std::vector<Ring> rings(size_t(p.radius) + 2u);
        for (int y = 0; y < art.height; ++y)
        {
            for (int x = 0; x < art.width; ++x)
            {
                const float dx = float(x) + 0.5f - p.x, dy = float(y) + 0.5f - p.y, out = std::hypot(dx, dy);
                if (out > p.radius - 1.4f || !art.solid(x, y))
                {
                    continue;
                }
                Ring &ring = rings[size_t(out)];
                const double tilt = dy / std::max(out, 0.5f);
                ring.seen += 1.0, ring.tilt += tilt * tilt;
                for (size_t c = 0; c < 3u; ++c)
                {
                    const double by = double(art.at(x, y)[c]) - strip[size_t(y) * 4u + c];
                    ring.all[c] += by, ring.tilted[c] += by * tilt;
                }
            }
        }
        for (size_t i = 1; i < rings.size(); ++i)
        {
            if (rings[i].seen == 0.0)
            {
                rings[i] = rings[i - 1u];
            }
        }
        return sampled(width, height, scale, line, false, [&](float x, float y) -> Drawn {
            const float at = off(x, y);
            if (at > p.radius)
            {
                return std::nullopt;
            }
            if (at > p.radius - 1.15f)
            {
                return Drawn{line};
            }
            const float place = std::max(at - 0.5f, 0.0f), tilt = (y - p.y) / std::max(at, 0.5f);
            const size_t ring = std::min(size_t(place), rings.size() - 2u);
            Rgb out = face[std::min(size_t(y * float(kFine)), face.size() - 1u)].rgb;
            const auto by = [&](const Ring &r, size_t c) {
                return r.seen > 0.0 ? float(r.all[c] / r.seen + r.tilted[c] / std::max(r.tilt, 1.0) * tilt) : 0.0f;
            };
            for (size_t c = 0; c < 3u; ++c)
            {
                const float part = place - float(ring);
                out[c] = std::clamp(out[c] + by(rings[ring], c) * (1.0f - part) + by(rings[ring + 1u], c) * part, 0.0f, 255.0f);
            }
            return Drawn{out};
        }, larger);
    }
    case InsectPiece::Arrow:
    {
        const Line &outline = width == 18u ? kInsectArrow : kInsectArrowSmall;
        const float edge = width == 18u ? 1.3f : 1.6f;
        return picture([&](float x, float y) -> Drawn {
            const float in = insideOutline(outline, x, y);
            return in < 0.0f ? Drawn{} : in < edge ? Drawn{width == 18u ? Ink{kFrameDark} : Ink{{20, 20, 20}, 0.6f}}
                                                   : blended(texels, width, height, x, y, [&](uint32_t tx, uint32_t ty) {
                                                         return insideOutline(outline, float(tx) + 0.5f, float(ty) + 0.5f) > edge + 0.5f;
                                                     });
        });
    }
    case InsectPiece::Triangle:
    {
        const auto part = [](float px, float py) {
            return insideOutline(kInsectTriangleIn, px, py) > 0.0f ? 1 : insideOutline(kInsectTriangleTip, px, py) > 0.0f ? 2 : 0;
        };
        std::vector<int> parts(size_t(width) * height, -1); // the texels'
        for (size_t i = 0; i < parts.size(); ++i)
        {
            const float cx = float(i % width) + 0.5f, cy = float(i / width) + 0.5f;
            parts[i] = insideOutline(kInsectTriangle, cx, cy) > 1.6f ? part(cx, cy) : -1;
        }
        return picture([&](float x, float y) -> Drawn {
            const float in = insideOutline(kInsectTriangle, x, y);
            if (in < 1.2f)
            {
                return in < 0.0f ? Drawn{} : Drawn{Rgb{209, 207, 221}};
            }
            const int here = part(x, y);
            return blended(texels, width, height, x, y, [&](uint32_t tx, uint32_t ty) { return parts[size_t(ty) * width + tx] == here; });
        });
    }
    case InsectPiece::Male:
    case InsectPiece::Female:
    case InsectPiece::Plate:
    {
        const bool male = p.kind == InsectPiece::Male;
        // The plate's face by its second column, clear of the sign.
        std::vector<uint8_t> strip;
        for (int y = 0; y < art.height; ++y)
        {
            strip.insert(strip.end(), art.at(2, std::clamp(y, 2, art.height - 3)), art.at(2, std::clamp(y, 2, art.height - 3)) + 4);
        }
        constexpr uint32_t kFine = 16u;
        const std::vector<Ink> face = insectRun({strip.data(), 1, art.height}, true, kFine);
        const Ink line = art.ink(20, 1);
        return picture([&](float x, float y) -> Drawn {
            const float off = offBox(x, y, 1.0f, 1.0f, float(width) - 1.0f, float(height) - 1.0f, 1.6f).distance;
            if (off > -1.0f)
            {
                return off > 0.0f ? Drawn{} : Drawn{line};
            }
            const float sign = p.kind == InsectPiece::Plate ? 9.0f : insectSign(male, x, y);
            return sign < kSignHalf   ? Drawn{Rgb{215, 215, 215}}
                   : sign < kSignDark ? Drawn{male ? Rgb{40, 56, 80} : Rgb{74, 44, 56}}
                                      : Drawn{face[std::min(size_t(y * float(kFine)), face.size() - 1u)]};
        });
    }
    case InsectPiece::Versus:
        return picture([&](float x, float y) -> Drawn {
            // The letters are the game's.
            const int tx = std::min(int(x), art.width - 1), ty = std::min(int(y), art.height - 1);
            if (y > 14.0f && y < 38.0f && art.at(tx, ty)[3] > 51u)
            {
                return texel(x, y);
            }
            const float in = insectVersus(x, y);
            const bool slant = y > 1.0f && (y < 9.0f || y > 36.0f); // the diamond's own line is fainter
            return in < 0.0f ? Drawn{} : in < (slant ? 0.7f : 0.85f) ? Drawn{Ink{{184, 183, 199}, slant ? 0.26f : 0.385f}} : Drawn{Ink{{5, 5, 5}, 0.385f}};
        });
    case InsectPiece::Icon:
        return picture([&, &icon = insectIcons()[p.icon]](float x, float y) { return icon.at(x + p.x, y + p.y); });
    case InsectPiece::Curve:
    {
        // The band's rows, each the mean of its texels clear of the curve.
        std::vector<uint8_t> strip;
        for (int y = 0; y < art.height; ++y)
        {
            std::array<int, 3> sum{};
            int seen = 0;
            for (int x = 0; x < art.width; ++x)
            {
                if (y >= 1 && curveTop().under(float(x) + 0.5f, float(y) + 0.5f) < -2.2f)
                {
                    const uint8_t *t = art.at(x, y);
                    sum = {sum[0] + t[0], sum[1] + t[1], sum[2] + t[2]}, ++seen;
                }
            }
            const size_t before = strip.size();
            for (size_t c = 0; c < 4u; ++c)
            {
                strip.push_back(seen ? c < 3u ? uint8_t(sum[c] / seen) : 127u : before && y > 1 ? strip[before - 4u + c] : 0u);
            }
        }
        constexpr uint32_t kFine = 16u;
        const std::vector<Ink> band = insectRun({strip.data(), 1, art.height}, true, kFine);
        return picture([&](float x, float y) -> Drawn {
            constexpr Rgb kShade{41, 63, 84};
            const float top = curveTop().under(x, y), foot = curveFoot().under(x, y);
            if (y < 1.0f)
            {
                return std::nullopt;
            }
            return top < -0.9f   ? Drawn{band[std::min(size_t(y * float(kFine)), band.size() - 1u)]}
                   : top < 0.0f  ? Drawn{kShade}
                   : foot < 0.0f ? Drawn{mixed(Rgb{219, 217, 224}, Rgb{209, 207, 221}, std::min(top / 1.5f, 1.0f))}
                   : foot < 1.5f ? Drawn{Rgb{38, 58, 80}}
                   : foot < 2.5f ? Drawn{Rgb{45, 94, 157}}
                   : foot < 3.5f ? Drawn{Rgb{28, 56, 96}}
                   : foot < 4.5f ? Drawn{Ink{{26, 26, 26}, 0.46f}}
                                 : std::nullopt;
        });
    }
    case InsectPiece::Box:
    {
        const int middleX = int(p.x + p.farX) / 2;
        const Ink line = art.ink(middleX, int(p.y));
        const InsectFace face(art, int(p.x) + 1, int(p.y) + 1, int(p.farX) - 1, int(p.farY) - 1);
        return picture([&](float x, float y) -> Drawn {
            const float off = offBox(x, y, p.x, p.y, p.farX, p.farY, 1.6f).distance;
            return off > 0.0f ? Drawn{} : off > -1.0f ? Drawn{line} : p.gradient ? Drawn{face.at(x, y)} : texel(float(middleX), std::clamp(y, p.y + 1.0f, p.farY - 1.01f));
        });
    }
    }
    return {};
}
