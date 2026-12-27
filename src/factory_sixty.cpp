#include "factory_sixty.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <vector>

#include "return_hook.h"
#include "scene_timing.h"

namespace rg::factory
{
namespace
{

// The hooks. The tasks are called through the task table; CameraModeUpdate by
// jal from the camera's task (0x1F6A00), a0 the camera. In mode 16 it runs
// FactoryCameraUpdate (0x5050C0) and then the chase and the matrices.
constexpr uint32_t kTaskStepFactory = 0x00367960u;
constexpr uint32_t kTaskDrawFactory = 0x00367930u;
constexpr uint32_t kTaskStepMenuFactory = 0x00204880u;
constexpr uint32_t kTaskDrawMenuFactory2 = 0x00204850u; // the markers over the floor
constexpr uint32_t kCameraModeUpdate = 0x00309770u;
constexpr uint32_t kPadUpdate = 0x001843A0u;
constexpr uint32_t kModelSetRot = 0x00151080u;

constexpr uint32_t kGameMode = 0x004B51A0u;
constexpr uint32_t kFactoryMode = 16u;
constexpr uint32_t kFactoryObj = 0x004830E8u; // GetFactoryObj's word, 0 outside the Factory

// The camera (RGDecomp's camera_cpp.h): what it draws from, whether it
// chases, and the function that makes its matrices from the first (toView).
constexpr uint32_t kCameraNow = 0x50u; // two vectors, at and eye
constexpr uint32_t kCameraLatch = 0x108u;
constexpr uint32_t kCameraVtable = 0xC0u;
constexpr uint32_t kVtableToView = 0x40u;
// The camera's roll, and the function that puts it in the matrices.
constexpr uint32_t kCameraRoll = 0x70u;
constexpr uint32_t kVtableRoll = 0x30u;

// The Factory's object.
constexpr uint32_t kCursorModel = 0x58u; // the arrow over the cell
constexpr uint32_t kPartGroups = 0xD4u;
constexpr uint32_t kPartGroupCount = 0xD8u;
constexpr uint32_t kMaterials = 0xE0u; // four, 0x40 each
constexpr uint32_t kCursorX = 0x360u;
constexpr uint32_t kCursorZ = 0x368u;
constexpr uint32_t kState = 0x2C8u;
constexpr int32_t kStateProducing = 14;
constexpr uint32_t kModelRot = 0x190u;

// A group of parts and one of them.
constexpr uint32_t kGroupSize = 0x68u;
constexpr uint32_t kGroupCapacity = 0x0Au;
constexpr uint32_t kGroupParts = 0x10u;
constexpr uint32_t kPartSize = 0x40u;
constexpr uint32_t kPartNode = 0x20u;
constexpr uint32_t kPartState = 0x24u; // the state it last ran
constexpr int8_t kPartHeld = 1;
constexpr int8_t kPartDropped = 2;
constexpr int8_t kPartWorking = 6;
constexpr uint32_t kNodeRot = 0x0Cu;
constexpr uint32_t kNodeScale = 0x18u;
constexpr uint32_t kNodePos = 0x24u;
constexpr uint32_t kNodeQuaternion = 0x30u; // s16: no rotation or scale at the offsets above

// The menus' four lists of widgets; a widget's place and colour.
constexpr uint32_t kWidgetLists[] = {0x004807E4u, 0x004807E8u, 0x004807ECu, 0x004807F0u};
constexpr uint32_t kWidgetNext = 0x8u;
constexpr uint32_t kWidgetPos = 0x14u;
constexpr uint32_t kWidgetFlags = 0x1Cu; // bit 0: hidden
constexpr uint32_t kWidgetColour = 0x30u;
constexpr uint32_t kMaxWidgets = 512u;

// The red flash of a failed production, stepped as it is drawn
// (FactoryProduceDrawFailFlash, 0x4F5000): its level and its step.
constexpr uint32_t kProducePanel = 0x00484A60u;
constexpr uint32_t kPanelFlash = 0x68u;

// The pad PadUpdate (0x1843A0) keeps: its last reading, moved here from the
// current one by each update, and the auto-repeat's state, which buttons are
// past the first delay and each one's count of updates held.
constexpr uint32_t kFirstPad = 0x004B2570u;
constexpr uint32_t kPadBefore = 0x5Cu;
constexpr uint32_t kPadRepeat = 0xC4u;

// A part does not move farther than this between two steps; one that did was
// another part, moved down the list as one before it was removed.
constexpr float kFarthestStep = 30.0f;
constexpr float kPi = 3.14159265f;

PS2Runtime::RecompiledFunction g_stepFactory = nullptr;
PS2Runtime::RecompiledFunction g_drawFactory = nullptr;
PS2Runtime::RecompiledFunction g_stepMenu = nullptr;
PS2Runtime::RecompiledFunction g_drawMarkers = nullptr;
PS2Runtime::RecompiledFunction g_cameraModeUpdate = nullptr;
PS2Runtime::RecompiledFunction g_padUpdate = nullptr;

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
void writeGuest(uint8_t *rdram, uint32_t address, const T &value)
{
    const uint32_t physical = address & 0x1FFFFFFFu;
    if (physical + sizeof(T) <= PS2_RAM_SIZE)
    {
        std::memcpy(rdram + physical, &value, sizeof(T));
    }
}

template <typename T>
T get(const uint8_t *rdram, uint32_t address)
{
    T value{};
    readGuest(rdram, address, value);
    return value;
}

// A number the game moves on the logic frames: where its step left it, and
// where it is drawn.
struct Value
{
    uint32_t address = 0u;
    float goal = 0.0f;
    float shown = 0.0f;
};

float angleNear(float angle, float to)
{
    return to + std::remainder(angle - to, 2.0f * kPi);
}

// A set of them, gone through once a frame: restore() before the game's step,
// and after it begin(), an add() for each number and end(); or advance() on a
// frame without one.
class Moving
{
public:
    // The step's own values back, except where the game has written since.
    void restore(uint8_t *rdram)
    {
        for (const Value &value : m_values)
        {
            if (get<float>(rdram, value.address) == value.shown)
            {
                writeGuest(rdram, value.address, value.goal);
            }
        }
    }

    void begin(float share)
    {
        m_before.swap(m_values);
        m_values.clear();
        m_next = 0u;
        m_share = share;
    }

    // `count` numbers from `address` on. They move only if they were there
    // before; `farthest`, when not 0, is the most any of them may.
    void add(uint8_t *rdram, uint32_t address, uint32_t count, float farthest = 0.0f, bool angle = false)
    {
        const Value *before = find(address, count);
        bool moves = before != nullptr;
        for (uint32_t i = 0u; i < count; ++i)
        {
            const float goal = get<float>(rdram, address + 4u * i);
            moves = moves && std::isfinite(goal) &&
                    (farthest == 0.0f || std::fabs(goal - before[i].shown) <= farthest);
        }
        for (uint32_t i = 0u; i < count; ++i)
        {
            Value value;
            value.address = address + 4u * i;
            value.goal = value.shown = get<float>(rdram, value.address);
            if (moves)
            {
                const float from = angle ? angleNear(before[i].shown, value.goal) : before[i].shown;
                if (m_share < 1.0f)
                {
                    value.shown = from + (value.goal - from) * m_share;
                }
                writeGuest(rdram, value.address, value.shown);
            }
            m_values.push_back(value);
        }
    }

    void advance(uint8_t *rdram, float share)
    {
        for (Value &value : m_values)
        {
            const float now = get<float>(rdram, value.address);
            if (now != value.shown)
            {
                value.goal = value.shown = now;
                continue;
            }
            value.shown = share < 1.0f ? value.shown + (value.goal - value.shown) * share : value.goal;
            writeGuest(rdram, value.address, value.shown);
        }
    }

    void clear()
    {
        m_values.clear();
    }

private:
    // They come in much the same order each time.
    const Value *find(uint32_t address, uint32_t count)
    {
        for (size_t tried = 0u; tried < m_before.size(); ++tried)
        {
            const size_t at = (m_next + tried) % m_before.size();
            if (m_before[at].address == address && at + count <= m_before.size() &&
                m_before[at + count - 1u].address == address + 4u * (count - 1u))
            {
                m_next = at + count;
                return &m_before[at];
            }
        }
        return nullptr;
    }

    std::vector<Value> m_values, m_before;
    size_t m_next = 0u;
    float m_share = 1.0f;
};

struct Pose
{
    float v[8] = {}; // at and eye

    bool equals(const Pose &other) const
    {
        return std::equal(std::begin(v), std::end(v), std::begin(other.v));
    }
};

// The camera and the cursor on the floor, which goes with it.
struct Camera
{
    uint32_t object = 0u; // 0: nothing kept
    Pose now;             // as the step left it
    Pose shown;
    float cursor[2] = {}, cursorShown[2] = {};
} g_camera;

Moving g_parts, g_widgets, g_materials;
// The cursor's arrow turns by a fixed angle a step.
uint32_t g_arrow = 0u;
float g_arrowGoal = 0.0f, g_arrowShown = 0.0f;
float g_share = 1.0f;
// Each pad: whether its last update came before a frame without a step, and
// what that update started from.
struct PadBefore
{
    bool unread = false;
    std::array<uint8_t, 0x58> reading{};
    std::array<uint8_t, 0x84> repeat{};
} g_pads[2];
Pose g_heldPose;
bool g_heldPoseSet = false;
bool g_cameraWasKept = false;
float g_flash[2] = {};

uint32_t factoryObject(const uint8_t *rdram)
{
    return get<uint32_t>(rdram, kGameMode) == kFactoryMode ? get<uint32_t>(rdram, kFactoryObj) : 0u;
}

float mix(float from, float to, float share)
{
    return share < 1.0f ? from + (to - from) * share : to;
}

// The game's function at `entry`, run to its end.
void callGame(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t entry, uint32_t a0,
              uint32_t a1 = 0u, float f12 = 0.0f)
{
    PS2Runtime::RecompiledFunction function = runtime->lookupFunction(entry);
    if (!function)
    {
        return;
    }
    R5900Context local = *ctx;
    local.r[4] = _mm_set_epi64x(0, static_cast<int32_t>(a0));
    local.r[5] = _mm_set_epi64x(0, static_cast<int32_t>(a1));
    local.f[12] = f12;
    // Below what the arguments point at.
    local.r[29] = _mm_set_epi64x(0, static_cast<int32_t>(getRegU32(ctx, 29) - 0x100u));
    if (!rg::hooks::runToEnd(function, entry, rdram, local, runtime))
    {
        std::fprintf(stderr, "[rg] the Factory: 0x%08X stopped at 0x%08X\n", entry, local.pc);
    }
}

// --- the camera -----------------------------------------------------------

bool cameraKept(const uint8_t *rdram, uint32_t camera)
{
    // As last shown: neither moved by the game since nor another camera. A
    // pause, which stops the steps, keeps it.
    return g_camera.object == camera && camera != 0u &&
           get<Pose>(rdram, camera + kCameraNow).equals(g_camera.shown);
}

void showCamera(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, float share)
{
    const uint32_t camera = g_camera.object;
    for (size_t i = 0; i < std::size(g_camera.shown.v); ++i)
    {
        g_camera.shown.v[i] = mix(g_camera.shown.v[i], g_camera.now.v[i], share);
    }
    for (size_t i = 0; i < 2u; ++i)
    {
        g_camera.cursorShown[i] = mix(g_camera.cursorShown[i], g_camera.cursor[i], share);
    }
    writeGuest(rdram, camera + kCameraNow, g_camera.shown);
    // As the chase ends (CameraChaseStep, 0x161B60).
    const uint32_t vtable = get<uint32_t>(rdram, camera + kCameraVtable);
    callGame(rdram, ctx, runtime, get<uint32_t>(rdram, vtable + kVtableToView), camera);
    const float roll = get<float>(rdram, camera + kCameraRoll);
    if (roll != 0.0f)
    {
        callGame(rdram, ctx, runtime, get<uint32_t>(rdram, vtable + kVtableRoll), camera, 0u, roll);
    }
}

void afterCamera(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t camera)
{
    // Whether it was before the step, which has moved it since.
    const bool kept = g_cameraWasKept;
    const uint32_t object = factoryObject(rdram);
    g_camera.now = get<Pose>(rdram, camera + kCameraNow);
    g_camera.cursor[0] = get<float>(rdram, object + kCursorX);
    g_camera.cursor[1] = get<float>(rdram, object + kCursorZ);
    if (!kept || object == 0u || get<uint32_t>(rdram, camera + kCameraLatch) == 0u)
    {
        g_camera.shown = g_camera.now;
        std::copy(std::begin(g_camera.cursor), std::end(g_camera.cursor), g_camera.cursorShown);
    }
    else
    {
        showCamera(rdram, ctx, runtime, g_share);
    }
    g_camera.object = object != 0u ? camera : 0u;
}

void restoreScaleAfterCamera(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t camera)
{
    rg::timing::setSceneScale(rdram, ctx, rg::timing::frameScale());
    afterCamera(rdram, ctx, runtime, camera);
}

void cameraModeUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t camera = getRegU32(ctx, 4);
    const rg::timing::LogicFrame frame =
        factoryObject(rdram) != 0u ? rg::timing::logicFrame(rdram, ctx) : rg::timing::LogicFrame::AsIs;
    const bool kept = cameraKept(rdram, camera);
    if (frame == rg::timing::LogicFrame::AsIs)
    {
        if (kept)
        {
            writeGuest(rdram, camera + kCameraNow, g_camera.now);
        }
        g_camera.object = 0u;
        g_cameraModeUpdate(rdram, ctx, runtime);
        return;
    }
    g_share = rg::timing::logicShare(rdram, ctx);
    if (frame == rg::timing::LogicFrame::Skip && kept)
    {
        showCamera(rdram, ctx, runtime, g_share);
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    if (kept)
    {
        writeGuest(rdram, camera + kCameraNow, g_camera.now);
    }
    rg::timing::setSceneScale(rdram, ctx, 1.0f);
    g_cameraWasKept = kept;
    rg::hooks::callThen(g_cameraModeUpdate, rdram, ctx, runtime, &restoreScaleAfterCamera, camera);
}

// --- the floor --------------------------------------------------------------

// A part is drawn between two steps only through the states that move it.
void addParts(uint8_t *rdram, uint32_t object)
{
    const uint32_t groups = get<uint32_t>(rdram, object + kPartGroups);
    const int32_t count = std::clamp(get<int32_t>(rdram, object + kPartGroupCount), 0, 64);
    for (int32_t g = 0; groups != 0u && g < count; ++g)
    {
        const uint32_t group = groups + kGroupSize * static_cast<uint32_t>(g);
        const uint32_t parts = get<uint32_t>(rdram, group + kGroupParts);
        const int16_t capacity = get<int16_t>(rdram, group + kGroupCapacity);
        for (int16_t p = 0; parts != 0u && p < capacity; ++p)
        {
            const uint32_t part = parts + kPartSize * static_cast<uint32_t>(p);
            const uint32_t node = get<uint32_t>(rdram, part + kPartNode);
            const int8_t state = get<int8_t>(rdram, part + kPartState);
            if (node == 0u)
            {
                continue;
            }
            const bool plain = get<int16_t>(rdram, node + kNodeQuaternion) == 0;
            if (state == kPartHeld || state == kPartDropped)
            {
                if (plain && state == kPartHeld)
                {
                    g_parts.add(rdram, node + kNodeRot, 3u, 0.0f, true);
                }
                g_parts.add(rdram, node + kNodePos, 3u, kFarthestStep);
            }
            else if (state == kPartWorking && plain)
            {
                g_parts.add(rdram, node + kNodeScale, 3u);
            }
        }
    }
}

void turnArrow(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, float share)
{
    if (g_arrow == 0u)
    {
        return;
    }
    g_arrowShown = mix(angleNear(g_arrowShown, g_arrowGoal), g_arrowGoal, share);
    const uint32_t vector = getRegU32(ctx, 29) - 0x40u;
    const float rot[4] = {0.0f, g_arrowShown, 0.0f, 0.0f};
    writeGuest(rdram, vector, rot);
    callGame(rdram, ctx, runtime, kModelSetRot, g_arrow, vector);
}

void afterStep(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t object)
{
    rg::timing::setSceneScale(rdram, ctx, rg::timing::frameScale());
    // Back to the one shown, unless the step moved the camera itself.
    if (g_heldPoseSet && get<Pose>(rdram, g_camera.object + kCameraNow).equals(g_camera.now))
    {
        writeGuest(rdram, g_camera.object + kCameraNow, g_heldPose);
    }
    g_heldPoseSet = false;
    g_parts.begin(g_share);
    addParts(rdram, object);
    g_materials.begin(g_share);
    if (get<int32_t>(rdram, object + kState) == kStateProducing)
    {
        for (uint32_t i = 0u; i < 4u; ++i)
        {
            const uint32_t material = object + kMaterials + 0x40u * i;
            // On its way: its group (+0x4) and its place on the route (+0x12).
            if (get<int16_t>(rdram, material + 0x4u) >= 0 && get<int16_t>(rdram, material + 0x12u) >= 0)
            {
                g_materials.add(rdram, material + 0x20u, 3u, kFarthestStep);
            }
        }
    }
    const uint32_t arrow = get<uint32_t>(rdram, object + kCursorModel);
    if (arrow != 0u)
    {
        g_arrowGoal = get<float>(rdram, arrow + kModelRot + 4u);
        if (arrow != g_arrow)
        {
            g_arrowShown = g_arrowGoal;
        }
        g_arrow = arrow;
        turnArrow(rdram, ctx, runtime, g_share);
    }
}

void taskStepFactory(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t object = factoryObject(rdram);
    const rg::timing::LogicFrame frame =
        object != 0u ? rg::timing::logicFrame(rdram, ctx) : rg::timing::LogicFrame::AsIs;
    if (frame == rg::timing::LogicFrame::Skip)
    {
        // Not set in a pause, whose own code reads every update.
        g_pads[0].unread = g_pads[1].unread = true;
        const float share = rg::timing::logicShare(rdram, ctx);
        g_parts.advance(rdram, share);
        g_materials.advance(rdram, share);
        turnArrow(rdram, ctx, runtime, share);
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    g_parts.restore(rdram);
    g_materials.restore(rdram);
    if (frame == rg::timing::LogicFrame::AsIs)
    {
        g_parts.clear();
        g_materials.clear();
        g_arrow = 0u;
        g_stepFactory(rdram, ctx, runtime);
        return;
    }
    // The stick's direction on the floor is the camera's: the step's own.
    if (cameraKept(rdram, g_camera.object))
    {
        g_heldPose = get<Pose>(rdram, g_camera.object + kCameraNow);
        g_heldPoseSet = true;
        writeGuest(rdram, g_camera.object + kCameraNow, g_camera.now);
    }
    g_share = rg::timing::logicShare(rdram, ctx);
    rg::timing::setSceneScale(rdram, ctx, 1.0f);
    rg::hooks::callThen(g_stepFactory, rdram, ctx, runtime, &afterStep, object);
}

// FactoryDraw (0x50A710) places the arrow, and the frames of the cells it is
// over, by the cursor's place.
void restoreCursor(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t object)
{
    writeGuest(rdram, object + kCursorX, g_camera.cursor[0]);
    writeGuest(rdram, object + kCursorZ, g_camera.cursor[1]);
}

void taskDrawFactory(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t object = factoryObject(rdram);
    if (object == 0u || !cameraKept(rdram, g_camera.object) ||
        get<float>(rdram, object + kCursorX) != g_camera.cursor[0] ||
        get<float>(rdram, object + kCursorZ) != g_camera.cursor[1])
    {
        g_drawFactory(rdram, ctx, runtime);
        return;
    }
    writeGuest(rdram, object + kCursorX, g_camera.cursorShown[0]);
    writeGuest(rdram, object + kCursorZ, g_camera.cursorShown[1]);
    rg::hooks::callThen(g_drawFactory, rdram, ctx, runtime, &restoreCursor, object);
}

// --- the menus ----------------------------------------------------------------

void afterMenuStep(uint8_t *rdram, R5900Context *ctx, PS2Runtime *, uint32_t)
{
    rg::timing::setSceneScale(rdram, ctx, rg::timing::frameScale());
    g_widgets.begin(g_share);
    uint32_t seen = 0u;
    for (const uint32_t list : kWidgetLists)
    {
        uint32_t link = get<uint32_t>(rdram, get<uint32_t>(rdram, list));
        for (; link != 0u && seen < kMaxWidgets; link = get<uint32_t>(rdram, link + kWidgetNext), ++seen)
        {
            const uint32_t widget = get<uint32_t>(rdram, link);
            if (widget == 0u)
            {
                break;
            }
            // A hidden one is left out, so one that shows starts at its place.
            if ((get<uint16_t>(rdram, widget + kWidgetFlags) & 1u) == 0u)
            {
                g_widgets.add(rdram, widget + kWidgetPos, 2u);
                g_widgets.add(rdram, widget + kWidgetColour, 4u);
            }
        }
    }
}

void taskStepMenuFactory(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const rg::timing::LogicFrame frame =
        factoryObject(rdram) != 0u ? rg::timing::logicFrame(rdram, ctx) : rg::timing::LogicFrame::AsIs;
    if (frame == rg::timing::LogicFrame::Skip)
    {
        g_widgets.advance(rdram, rg::timing::logicShare(rdram, ctx));
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    g_widgets.restore(rdram);
    if (frame == rg::timing::LogicFrame::AsIs)
    {
        g_widgets.clear();
        g_stepMenu(rdram, ctx, runtime);
        return;
    }
    g_share = rg::timing::logicShare(rdram, ctx);
    rg::timing::setSceneScale(rdram, ctx, 1.0f);
    rg::hooks::callThen(g_stepMenu, rdram, ctx, runtime, &afterMenuStep, 0u);
}

void restoreFlash(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t panel)
{
    writeGuest(rdram, panel + kPanelFlash, g_flash);
}

void taskDrawMarkers(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t panel = factoryObject(rdram) != 0u ? get<uint32_t>(rdram, kProducePanel) : 0u;
    if (panel == 0u || rg::timing::logicFrame(rdram, ctx) != rg::timing::LogicFrame::Skip)
    {
        g_drawMarkers(rdram, ctx, runtime);
        return;
    }
    readGuest(rdram, panel + kPanelFlash, g_flash);
    rg::hooks::callThen(g_drawMarkers, rdram, ctx, runtime, &restoreFlash, panel);
}

// --- the pad --------------------------------------------------------------------

// The step reads the pad as if it were updated once a step, as on the
// console: the repeat counts updates, and at each repeat it reports the
// button up for one of them, which the floor's cursor waits for. An update
// that no step read is done over by the next one: that starts from the same
// repeat state, and its edges are against the reading the last step saw. A
// button that goes down runs a step at once (logicFrame), so none is lost.
void afterPadUpdate(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t pad)
{
    writeGuest(rdram, pad + kPadBefore, g_pads[pad == kFirstPad ? 0u : 1u].reading);
}

void padUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t pad = getRegU32(ctx, 4);
    PadBefore &before = g_pads[pad == kFirstPad ? 0u : 1u];
    if (factoryObject(rdram) == 0u)
    {
        // Out of it, by whatever way: nothing kept is there any more. Here,
        // since the pads are updated in every mode and through a pause.
        g_parts.clear();
        g_materials.clear();
        g_widgets.clear();
        g_arrow = 0u;
        g_camera.object = 0u;
        before.unread = false;
        g_padUpdate(rdram, ctx, runtime);
        return;
    }
    if (before.unread)
    {
        before.unread = false;
        writeGuest(rdram, pad + kPadRepeat, before.repeat);
        rg::hooks::callThen(g_padUpdate, rdram, ctx, runtime, &afterPadUpdate, pad);
        return;
    }
    // The update makes the reading of now the one before.
    readGuest(rdram, pad + 0x4u, before.reading);
    readGuest(rdram, pad + kPadRepeat, before.repeat);
    g_padUpdate(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (!rg::timing::sixtyFps() || !rg::timing::stepFix(rg::timing::StepFix::Factory))
    {
        return;
    }
    using rg::timing::hookFunction;
    bool complete = hookFunction(runtime, kTaskStepFactory, &taskStepFactory, g_stepFactory);
    complete &= hookFunction(runtime, kTaskDrawFactory, &taskDrawFactory, g_drawFactory);
    complete &= hookFunction(runtime, kTaskStepMenuFactory, &taskStepMenuFactory, g_stepMenu);
    complete &= hookFunction(runtime, kTaskDrawMenuFactory2, &taskDrawMarkers, g_drawMarkers);
    complete &= hookFunction(runtime, kCameraModeUpdate, &cameraModeUpdate, g_cameraModeUpdate);
    complete &= hookFunction(runtime, kPadUpdate, &padUpdate, g_padUpdate);
    if (!complete)
    {
        std::fprintf(stderr, "[rg] 60 fps: some of the Factory's hooks are missing, see above\n");
    }
}

} // namespace rg::factory
