#include "../../Source/Audio/PianoVoiceEngine.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <new>

#if defined(_MSC_VER)
    #include <malloc.h>
#endif

namespace {

std::atomic<bool> trackAllocations{false};
std::atomic<std::size_t> allocationCount{0U};

void recordAllocation() noexcept {
    if (trackAllocations.load(std::memory_order_relaxed)) {
        allocationCount.fetch_add(1U, std::memory_order_relaxed);
    }
}

[[nodiscard]] void* allocateAligned(std::size_t size, std::size_t alignment) {
#if defined(_MSC_VER)
    return _aligned_malloc(size == 0U ? alignment : size, alignment);
#else
    const std::size_t actualSize = size == 0U ? alignment : size;
    const std::size_t paddedSize =
        ((actualSize + alignment - 1U) / alignment) * alignment;
    return std::aligned_alloc(alignment, paddedSize);
#endif
}

void freeAligned(void* pointer) noexcept {
#if defined(_MSC_VER)
    _aligned_free(pointer);
#else
    std::free(pointer);
#endif
}

} // namespace

void* operator new(std::size_t size) {
    recordAllocation();
    if (void* pointer = std::malloc(size == 0U ? 1U : size)) {
        return pointer;
    }
    throw std::bad_alloc{};
}

void* operator new[](std::size_t size) {
    recordAllocation();
    if (void* pointer = std::malloc(size == 0U ? 1U : size)) {
        return pointer;
    }
    throw std::bad_alloc{};
}

void operator delete(void* pointer) noexcept { std::free(pointer); }
void operator delete[](void* pointer) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { std::free(pointer); }

void* operator new(std::size_t size, std::align_val_t alignment) {
    recordAllocation();
    if (void* pointer = allocateAligned(size, static_cast<std::size_t>(alignment))) {
        return pointer;
    }
    throw std::bad_alloc{};
}

void* operator new[](std::size_t size, std::align_val_t alignment) {
    recordAllocation();
    if (void* pointer = allocateAligned(size, static_cast<std::size_t>(alignment))) {
        return pointer;
    }
    throw std::bad_alloc{};
}

void operator delete(void* pointer, std::align_val_t) noexcept {
    freeAligned(pointer);
}
void operator delete[](void* pointer, std::align_val_t) noexcept {
    freeAligned(pointer);
}
void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept {
    freeAligned(pointer);
}
void operator delete[](void* pointer, std::size_t, std::align_val_t) noexcept {
    freeAligned(pointer);
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    try { return ::operator new(size); } catch (...) { return nullptr; }
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    try { return ::operator new[](size); } catch (...) { return nullptr; }
}
void operator delete(void* pointer, const std::nothrow_t&) noexcept {
    ::operator delete(pointer);
}
void operator delete[](void* pointer, const std::nothrow_t&) noexcept {
    ::operator delete[](pointer);
}

void* operator new(
    std::size_t size,
    std::align_val_t alignment,
    const std::nothrow_t&) noexcept {
    try { return ::operator new(size, alignment); } catch (...) { return nullptr; }
}
void* operator new[](
    std::size_t size,
    std::align_val_t alignment,
    const std::nothrow_t&) noexcept {
    try { return ::operator new[](size, alignment); } catch (...) { return nullptr; }
}
void operator delete(
    void* pointer,
    std::align_val_t alignment,
    const std::nothrow_t&) noexcept {
    ::operator delete(pointer, alignment);
}
void operator delete[](
    void* pointer,
    std::align_val_t alignment,
    const std::nothrow_t&) noexcept {
    ::operator delete[](pointer, alignment);
}

namespace {

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

void testAllocationFreeRenderingAndBlockLoad() {
    using physical_piano::audio::PianoVoiceEngine;
    using physical_piano::audio::PianoVoiceEngineError;

    constexpr double sampleRateHz = 48000.0;
    constexpr int midiNote = 60;
    constexpr int velocity = 96;
    constexpr std::size_t repetitions = 9U;
    constexpr std::array<std::size_t, 6U> blockSizes{
        32U, 64U, 128U, 256U, 512U, 1024U
    };
    constexpr std::array<std::size_t, 4U> modeCounts{
        8U, 12U, 16U, 24U
    };
    constexpr std::array<std::size_t, 2U> polyphonies{
        64U, 128U
    };

    for (const std::size_t modeCount : modeCounts) {
        for (const std::size_t polyphony : polyphonies) {
            PianoVoiceEngine engine;
            const auto prepareError = engine.prepare(
                sampleRateHz, modeCount, polyphony);
            expect(prepareError == PianoVoiceEngineError::None,
                   "performance engine prepares at each mode count and polyphony");
            if (prepareError != PianoVoiceEngineError::None) {
                continue;
            }

            for (const std::size_t blockSize : blockSizes) {
                std::array<double, repetitions> blockTimesNs{};
                bool renderFinite = true;
                bool notesAccepted = true;

                // Warm the code/data path once outside allocation tracking;
                // then discard the result before collecting repeated samples.
                engine.reset();
                for (std::size_t voice = 0U; voice < polyphony; ++voice) {
                    (void)engine.noteOn(midiNote, velocity);
                }
                for (std::size_t sample = 0U; sample < blockSize; ++sample) {
                    (void)engine.processSample();
                }
                engine.reset();
                allocationCount.store(0U, std::memory_order_relaxed);
                trackAllocations.store(true, std::memory_order_release);

                for (std::size_t repetition = 0U;
                     repetition < repetitions;
                     ++repetition) {
                    engine.reset();
                    for (std::size_t voice = 0U; voice < polyphony; ++voice) {
                        if (engine.noteOn(midiNote, velocity) !=
                            PianoVoiceEngineError::None) {
                            notesAccepted = false;
                        }
                    }

                    const auto start = std::chrono::steady_clock::now();
                    for (std::size_t sample = 0U; sample < blockSize; ++sample) {
                        const float output = engine.processSample();
                        if (!std::isfinite(output)) {
                            renderFinite = false;
                        }
                    }
                    const auto finish = std::chrono::steady_clock::now();
                    blockTimesNs[repetition] =
                        std::chrono::duration<double, std::nano>(finish - start).count();
                }

                trackAllocations.store(false, std::memory_order_release);
                const std::size_t allocations =
                    allocationCount.load(std::memory_order_relaxed);
                double totalTimeNs = 0.0;
                for (const double blockTimeNs : blockTimesNs) {
                    totalTimeNs += blockTimeNs;
                }
                const double averageBlockNs =
                    totalTimeNs / static_cast<double>(repetitions);
                const double maximumBlockNs =
                    *std::max_element(blockTimesNs.begin(), blockTimesNs.end());
                auto sortedBlockTimesNs = blockTimesNs;
                std::sort(sortedBlockTimesNs.begin(), sortedBlockTimesNs.end());
                const double medianBlockNs =
                    sortedBlockTimesNs[repetitions / 2U];
                const double blockBudgetNs =
                    static_cast<double>(blockSize) / sampleRateHz * 1.0e9;
                const double maximumBudgetPercent =
                    100.0 * maximumBlockNs / blockBudgetNs;
                const double medianBudgetPercent =
                    100.0 * medianBlockNs / blockBudgetNs;

                expect(notesAccepted,
                       "all voices can be started without exhausting the selected pool");
                expect(engine.getActiveVoiceCount() == polyphony,
                       "active voice count reaches the selected polyphony");
                expect(renderFinite,
                       "all benchmark output samples remain finite");
                expect(allocations == 0U,
                       "noteOn and processSample perform zero dynamic allocations");
                expect(engine.isFinite(),
                       "engine state remains finite after high-polyphony rendering");

                std::cout
                    << "RT_LOAD modes=" << modeCount
                    << " polyphony=" << polyphony
                    << " block=" << blockSize
                    << " avg_block_us=" << (averageBlockNs / 1000.0)
                    << " median_block_us=" << (medianBlockNs / 1000.0)
                    << " median_budget_pct=" << medianBudgetPercent
                    << " max_block_us=" << (maximumBlockNs / 1000.0)
                    << " max_budget_pct=" << maximumBudgetPercent
                    << " allocations=" << allocations
                    << '\n';
            }
        }
    }
}

} // namespace

int main() {
    testAllocationFreeRenderingAndBlockLoad();
    if (failures != 0) {
        std::cerr << failures << " real-time performance test(s) failed.\n";
        return 1;
    }
    std::cout << "Real-time allocation and block-load checks passed.\n";
    return 0;
}
