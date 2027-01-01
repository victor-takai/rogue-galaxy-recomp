#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "ps2_runtime.h"

// For what the game steps at the console's 30 and is drawn at 60: numbers in
// the game's memory shown on their way between two steps (the Factory,
// factory_sixty.cpp; the title's menu, title_sixty.cpp). On the game's
// thread alone.
namespace rg::between
{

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

inline float angleNear(float angle, float to)
{
    return to + std::remainder(angle - to, 2.0f * 3.14159265f);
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

// A list of the game's widgets (UiUpdateWidgets, 0x2913A0): a node's widget
// and the next node; a widget's place and colour.
constexpr uint32_t kWidgetNext = 0x8u;
constexpr uint32_t kWidgetPos = 0x14u;
constexpr uint32_t kWidgetFlags = 0x1Cu; // bit 0: hidden
constexpr uint32_t kWidgetColour = 0x30u;
constexpr uint32_t kMaxWidgets = 512u;

// The widgets of the list `list` points at. A hidden one is left out, so one
// that shows starts at its place.
inline void addWidgets(uint8_t *rdram, Moving &moving, uint32_t list)
{
    uint32_t link = list != 0u ? get<uint32_t>(rdram, list) : 0u;
    for (uint32_t seen = 0u; link != 0u && seen < kMaxWidgets; link = get<uint32_t>(rdram, link + kWidgetNext), ++seen)
    {
        const uint32_t widget = get<uint32_t>(rdram, link);
        if (widget == 0u)
        {
            break;
        }
        if ((get<uint16_t>(rdram, widget + kWidgetFlags) & 1u) == 0u)
        {
            moving.add(rdram, widget + kWidgetPos, 2u);
            moving.add(rdram, widget + kWidgetColour, 4u);
        }
    }
}

} // namespace rg::between
