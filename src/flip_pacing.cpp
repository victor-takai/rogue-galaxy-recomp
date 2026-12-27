#include "flip_pacing.h"

#include "native_effects.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <optional>

#include "ps2_runtime.h"
#include "return_hook.h"
#include "runtime/ee_scheduler.h"
#include "runtime/gs/gs_backend.h"
#include "scene_timing.h"
#include "ui_fit.h"

#if defined(RG_HAS_SDLGPU)
#include "gfx/backends/sdlgpu/sdlgpu_backend.h"
#include "gfx/native/native_pipeline.h"
#include "native_producer.h"
#endif

namespace rg::graphics
{
namespace
{

using Clock = std::chrono::steady_clock;

// GfxFlipBuffersMaybe: waits for the vsync interval, then copies the frame
// into the display buffer through the GIF; once it returns, that copy is in
// the GS stream.
constexpr uint32_t kGfxFlipBuffers = 0x00143650u;
// Without a flip for this long the game is not drawing frames of its own.
constexpr auto kFlipTimeout = std::chrono::milliseconds(200);

// Set on the presenter thread when it was handed no frame: the frontend
// then falls back to Flush, Sync and Present, which would drain the worker
// queue for nothing.
thread_local bool t_nothingToPresent = false;

class FlipPacedBackend final : public GSRasterBackend
{
public:
    explicit FlipPacedBackend(std::unique_ptr<GSRasterBackend> inner) : m_inner(std::move(inner)) {}

    // The game's thread, after each flip.
    void onGuestFlip()
    {
        const Clock::time_point flipped = Clock::now();
        GSPresentationRequest request;
        {
            std::lock_guard lock(m_mutex);
            if (!m_haveRequest)
            {
                return;
            }
            request = m_lastRequest;
        }
        // Queued behind the flip's copy: it shows exactly that frame.
        GSPresentationTicket ticket = m_inner->PreparePresentation(request);
        std::lock_guard lock(m_mutex);
        m_flips.push_back({std::move(ticket), flipped});
        prune();
        m_lastFlip = Clock::now();
        m_hasPending.store(!m_flips.empty(), std::memory_order_release);
    }

    // A flip waits for the presenter to take it. Every pass of the presenter
    // asks, so without the lock.
    bool hasPending() const { return m_hasPending.load(std::memory_order_acquire); }

    void Initialize(uint8_t *vram, uint32_t vramSize) override { m_inner->Initialize(vram, vramSize); }
    void Reset() override
    {
        {
            std::lock_guard lock(m_mutex);
            m_flips.clear();
            m_hasPending.store(false, std::memory_order_release);
        }
        m_inner->Reset();
    }
    void SubmitNativeMesh(const GSNativeMesh &mesh, const GSDrawState &state) override
    {
        m_inner->SubmitNativeMesh(mesh, state);
    }
    void Submit(const GSPrimitiveBatch &batch) override { m_inner->Submit(batch); }
    void SubmitMany(const GSPrimitiveBatch *const *batches, size_t count) override
    {
        m_inner->SubmitMany(batches, count);
    }
    void BeginTransfer(const GSTransferCommand &command) override { m_inner->BeginTransfer(command); }
    void UploadImage(const uint8_t *data, uint32_t sizeBytes) override { m_inner->UploadImage(data, sizeBytes); }
    void Flush() override
    {
        if (!t_nothingToPresent)
        {
            m_inner->Flush();
        }
    }
    void TextureFlush() override { m_inner->TextureFlush(); }
    void Sync(GSSyncReason reason) override
    {
        if (!(t_nothingToPresent && reason == GSSyncReason::Presentation))
        {
            m_inner->Sync(reason);
        }
    }
    PresentationFrame Present(const GSPresentationRequest &request) override
    {
        if (t_nothingToPresent)
        {
            t_nothingToPresent = false;
            return {};
        }
        return m_inner->Present(request);
    }
    bool ClearFramebuffer(const GSContext &context, uint32_t rgba) override
    {
        return m_inner->ClearFramebuffer(context, rgba);
    }
    uint32_t ConsumeLocalToHostBytes(uint8_t *dst, uint32_t maxBytes) override
    {
        return m_inner->ConsumeLocalToHostBytes(dst, maxBytes);
    }
    uint32_t ReadVram(uint32_t psm, uint32_t base, uint32_t bw, uint32_t x, uint32_t y) const override
    {
        return m_inner->ReadVram(psm, base, bw, x, y);
    }
    void WriteVram(uint32_t psm, uint32_t base, uint32_t bw, uint32_t x, uint32_t y, uint32_t value) override
    {
        m_inner->WriteVram(psm, base, bw, x, y, value);
    }
    void SnapshotVram(std::vector<uint8_t> &out) const override { m_inner->SnapshotVram(out); }
    GSTransferSnapshot GetTransferSnapshot() const override { return m_inner->GetTransferSnapshot(); }
    bool SupportsPreparedPresentation() const override { return m_inner->SupportsPreparedPresentation(); }
    bool QueuesPreparedPresentation() const override { return m_inner->QueuesPreparedPresentation(); }

    // The presenter thread, at each new guest vblank, and between them for a
    // flip that landed after the tick's look (showLateFlip).
    GSPresentationTicket PreparePresentation(const GSPresentationRequest &request) override
    {
        {
            std::lock_guard lock(m_mutex);
            m_lastRequest = request;
            m_haveRequest = true;
            const Clock::time_point now = Clock::now();
            if (now - m_lastFlip < kFlipTimeout)
            {
                GSPresentationTicket ticket;
                Clock::time_point flipped{};
                if (!m_flips.empty())
                {
                    // The newest flip already done, so a steady 60 shows
                    // each flip at the next vblank; when none is, the oldest,
                    // nearest to done (waiting on the newest locked the
                    // display to half rate once the worker ran a frame
                    // behind). The older ones are passed over.
                    const size_t take = newestReady().value_or(0u);
                    ticket = std::move(m_flips[take].ticket);
                    flipped = m_flips[take].flipped;
                    m_flips.erase(m_flips.begin(), m_flips.begin() + static_cast<std::ptrdiff_t>(take) + 1);
                }
                m_hasPending.store(!m_flips.empty(), std::memory_order_release);
                t_nothingToPresent = !ticket;
#if defined(RG_HAS_SDLGPU)
                if (ticket)
                {
                    dq8::gfx::notePresentationFlip(flipped, now);
                }
#endif
                return ticket;
            }
            m_flips.clear();
            m_hasPending.store(false, std::memory_order_release);
        }
        return m_inner->PreparePresentation(request);
    }
    PresentationFrame DisplayPreparedPresentation(const GSPresentationTicket &ticket) override
    {
        return m_inner->DisplayPreparedPresentation(ticket);
    }
    void CancelPreparedPresentations() noexcept override
    {
        {
            std::lock_guard lock(m_mutex);
            m_flips.clear();
            m_hasPending.store(false, std::memory_order_release);
        }
        m_inner->CancelPreparedPresentations();
    }

private:
    struct HeldFlip
    {
        GSPresentationTicket ticket;
        // When the flip returned: the present log's note.
        Clock::time_point flipped{};
    };

    std::unique_ptr<GSRasterBackend> m_inner;
    std::mutex m_mutex;
    GSPresentationRequest m_lastRequest{};
    bool m_haveRequest = false;
    // The flips not presented yet, oldest first, at most kHeldFlips: each
    // holds one of the backend's three presentation slots once prepared,
    // and the presenter holds a third.
    std::deque<HeldFlip> m_flips;
    Clock::time_point m_lastFlip{};
    std::atomic<bool> m_hasPending{false};

    static constexpr size_t kHeldFlips = 2u;

    // Under m_mutex.
    std::optional<size_t> newestReady() const
    {
        for (size_t i = m_flips.size(); i-- > 0u;)
        {
            if (m_inner->IsPresentationReady(m_flips[i].ticket))
            {
                return i;
            }
        }
        return std::nullopt;
    }

    // Under m_mutex: a flip older than one already done is never taken, and
    // past kHeldFlips the oldest (which the presenter would wait on) and the
    // newest stay.
    void prune()
    {
        if (const std::optional<size_t> ready = newestReady(); ready && *ready > 0u)
        {
            m_flips.erase(m_flips.begin(), m_flips.begin() + static_cast<std::ptrdiff_t>(*ready));
        }
        // RG_PRESENT_LATEST=1: only the newest flip is held, as before.
        static const bool latestOnly = [] {
            const char *value = std::getenv("RG_PRESENT_LATEST");
            return value && *value && std::strcmp(value, "0") != 0;
        }();
        const size_t held = latestOnly ? 1u : kHeldFlips;
        while (m_flips.size() > held)
        {
            m_flips.erase(m_flips.begin() + static_cast<std::ptrdiff_t>(held - 1u));
        }
    }
};

FlipPacedBackend *g_paced = nullptr;
PS2Runtime::RecompiledFunction g_originalFlip = nullptr;
PS2Runtime *g_runtime = nullptr;
std::atomic<uint64_t> g_flips{0u};
// Those the main thread did (mainThreadFlips).
std::atomic<uint64_t> g_mainThreadFlips{0u};
// When the last flip returned, in steady_clock ticks: the native pipeline's
// note for the present log (lastFlipTime).
std::atomic<Clock::rep> g_lastFlipAt{0};

// flipShape's answers, by flip number.
constexpr size_t kFlipShapes = 16u;
std::atomic<int> g_flipShape[kFlipShapes] = {};

// The native pipeline's producer for the frame's end (docs/NATIVE-PIPELINE.md):
// a Present of the scene target at each flip. The target itself is the
// game's frame, declared where the game names it (native_producer.h); the
// renderer takes 640x448 until then.
bool presentNative(uint64_t frame)
{
#if defined(RG_HAS_SDLGPU)
    namespace native = dq8::gfx::native;
    if (!native::enabled())
        return false;
    native::Present present;
    present.target = rg::nativeproducer::kSceneTarget;
    present.rect = {0, 0, 640u, 448u};
    present.frame = frame;
    native::push(std::move(present));
    return true;
#else
    (void)frame;
    return false;
#endif
}

// `thread`: the guest thread that called the flip, taken before it, since
// this may run where no thread is current (return_hook.h).
void afterFlip(uint8_t *, R5900Context *, PS2Runtime *, uint32_t thread)
{
    rg::nativefx::endFlip();
    if (thread == static_cast<uint32_t>(EeScheduler::kMainThreadId))
    {
        g_mainThreadFlips.fetch_add(1u, std::memory_order_relaxed);
    }
    // Under the pipeline the presenting thread shows the frame the Present
    // record closed (graphics.cpp's presentHook, step 7d), not the GS's
    // display: nothing is prepared on the GS queue to pace.
    const uint64_t flip = g_flips.load(std::memory_order_relaxed) + 1u;
    g_flipShape[flip % kFlipShapes].store(rg::uifit::frameShape(), std::memory_order_release);
    const bool native = presentNative(flip);
    g_lastFlipAt.store(Clock::now().time_since_epoch().count(), std::memory_order_relaxed);
    g_flips.fetch_add(1u, std::memory_order_release);
    if (g_paced && !native)
    {
        g_paced->onGuestFlip();
    }
}

void flipHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    // The vsync interval this flip waits for (RG_FPS=60).
    rg::timing::beforeFlip(rdram, ctx, runtime);
    // The copy it sends is drawn as a native effect (src/native_effects.h).
    rg::nativefx::beginFlip();
    // Its vsync wait blocks on a fiber and keeps this native frame, but a
    // safe point inside the flip unwinds it: the frame is presented when the
    // flip has really returned (return_hook.h).
    rg::hooks::callThen(g_originalFlip, rdram, ctx, runtime, &afterFlip,
                        static_cast<uint32_t>(runtime->eeScheduler().currentThreadId()));
}

} // namespace

std::unique_ptr<GSRasterBackend> paceOnFlips(std::unique_ptr<GSRasterBackend> backend)
{
    const char *mode = std::getenv("RG_PRESENT");
    if ((mode && std::strcmp(mode, "vblank") == 0) || !backend->QueuesPreparedPresentation())
    {
        return backend;
    }
    auto paced = std::make_unique<FlipPacedBackend>(std::move(backend));
    g_paced = paced.get();
    return paced;
}

void installFlipHook(PS2Runtime &runtime)
{
    g_runtime = &runtime;
    // Also without pacing: the hook counts the flips for the menu's frame
    // rate.
    g_originalFlip = runtime.lookupFunction(kGfxFlipBuffers);
    if (!g_originalFlip || !runtime.replaceFunction(kGfxFlipBuffers, &flipHook))
    {
        std::fprintf(stderr, "[rg] flip hook: 0x%08X is not in the function table; presenting at vblanks\n",
                     kGfxFlipBuffers);
        g_paced = nullptr;
        return;
    }
    if (g_paced)
    {
        std::printf("[rg] presenting on the game's flips\n");
    }
}

uint64_t guestFlips()
{
    // Acquire: a caller that sees a flip's count then sees its time in
    // lastFlipTime() (or a later flip's), on any CPU.
    return g_flips.load(std::memory_order_acquire);
}

int flipShape(uint64_t flip)
{
    const uint64_t number = flip ? flip : guestFlips();
    return number ? g_flipShape[number % kFlipShapes].load(std::memory_order_acquire) : -1;
}

uint64_t mainThreadFlips()
{
    return g_mainThreadFlips.load(std::memory_order_relaxed);
}

std::chrono::steady_clock::time_point lastFlipTime()
{
    return Clock::time_point(Clock::duration(g_lastFlipAt.load(std::memory_order_relaxed)));
}

bool showLateFlip(bool newTick)
{
    static const bool onlyAtTick = [] {
        const char *value = std::getenv("RG_PRESENT_TICK");
        return value && *value && *value != '0';
    }();
    // At a tick the runtime's own latch takes the flip waiting, if any.
    if (onlyAtTick || newTick || !g_paced || !g_runtime || !g_paced->hasPending())
    {
        return false;
    }
    g_runtime->gs().latchHostPresentationFrame();
    return true;
}

} // namespace rg::graphics
