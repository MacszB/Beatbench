#include "engine/SongRender.h"
#include "model/JsValue.h"
#include "model/Project.h"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <cstdlib>
#include <new>

// The Phase 1 gate: no allocation while audio is processed. The test binary replaces the
// global allocator with one that counts while `counting` is set.
namespace
{
std::atomic<bool> counting { false };
std::atomic<long> allocations { 0 };

void* allocate (std::size_t size)
{
    if (counting.load (std::memory_order_relaxed))
        allocations.fetch_add (1, std::memory_order_relaxed);
    if (void* p = std::malloc (size == 0 ? 1 : size))
        return p;
    throw std::bad_alloc();
}
} // namespace

void* operator new (std::size_t size) { return allocate (size); }
void* operator new[] (std::size_t size) { return allocate (size); }
void* operator new (std::size_t size, const std::nothrow_t&) noexcept
{
    try { return allocate (size); } catch (...) { return nullptr; }
}
void* operator new[] (std::size_t size, const std::nothrow_t&) noexcept
{
    try { return allocate (size); } catch (...) { return nullptr; }
}
void operator delete (void* p) noexcept { std::free (p); }
void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }

TEST_CASE ("Phase 1 gate: playing the demo song allocates nothing", "[engine][alloc]")
{
    // The counter works:
    counting = true;
    auto* probe = new int (1);
    counting = false;
    delete probe;
    REQUIRE (allocations.load() == 1);
    allocations = 0;

    // The whole demo song through the scheduler, voices, strips, sends and master. Building
    // voices may allocate (in the app it happens off the audio thread); playing must not.
    const auto S = bb::model::demo();
    const double sr = 48000;
    bb::engine::VoiceContext cx;
    cx.sampleRate = sr;
    bb::engine::Mixer mixer;
    mixer.prepare (sr, 0.0, cx.random);
    cx.noise = bb::engine::VoiceContext::makeNoise (sr, cx.random);
    bb::engine::Scheduler scheduler;
    scheduler.setProject (S);
    mixer.sync (S, 0, true);
    bb::engine::VoiceMixer voices (mixer, cx, bb::model::SoundCatalog::builtIn());
    voices.setProject (S);
    scheduler.scheduleRender ("song", 1, voices);

    const int length = static_cast<int> (sr * (bb::model::songLen (S) * bb::model::stepSec (S) + 3));
    std::vector<float> l (static_cast<size_t> (length)), r (static_cast<size_t> (length));
    float* out[] = { l.data(), r.data() };
    for (int offset = 0; offset < length; offset += bb::dsp::quantum)
    {
        const int n = std::min (bb::dsp::quantum, length - offset);
        voices.buildVoices (n);
        counting = true;
        voices.playQuantum (out, offset, n);
        counting = false;
    }
    CHECK (voices.voicesPlayed() == 168);
    CHECK (allocations.load() == 0);
}
