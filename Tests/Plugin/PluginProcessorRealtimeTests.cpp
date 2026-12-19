#include "../../Source/Plugin/PluginProcessor.h"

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
    if (void* pointer = std::malloc(size == 0U ? 1U : size)) return pointer;
    throw std::bad_alloc{};
}
void* operator new[](std::size_t size) {
    recordAllocation();
    if (void* pointer = std::malloc(size == 0U ? 1U : size)) return pointer;
    throw std::bad_alloc{};
}
void operator delete(void* pointer) noexcept { std::free(pointer); }
void operator delete[](void* pointer) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { std::free(pointer); }

void* operator new(std::size_t size, std::align_val_t alignment) {
    recordAllocation();
    if (void* pointer = allocateAligned(size, static_cast<std::size_t>(alignment))) return pointer;
    throw std::bad_alloc{};
}
void* operator new[](std::size_t size, std::align_val_t alignment) {
    recordAllocation();
    if (void* pointer = allocateAligned(size, static_cast<std::size_t>(alignment))) return pointer;
    throw std::bad_alloc{};
}
void operator delete(void* pointer, std::align_val_t) noexcept { freeAligned(pointer); }
void operator delete[](void* pointer, std::align_val_t) noexcept { freeAligned(pointer); }
void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept { freeAligned(pointer); }
void operator delete[](void* pointer, std::size_t, std::align_val_t) noexcept { freeAligned(pointer); }

void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    try { return ::operator new(size); } catch (...) { return nullptr; }
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    try { return ::operator new[](size); } catch (...) { return nullptr; }
}
void operator delete(void* pointer, const std::nothrow_t&) noexcept { ::operator delete(pointer); }
void operator delete[](void* pointer, const std::nothrow_t&) noexcept { ::operator delete[](pointer); }
void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    try { return ::operator new(size, alignment); } catch (...) { return nullptr; }
}
void* operator new[](std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    try { return ::operator new[](size, alignment); } catch (...) { return nullptr; }
}
void operator delete(void* pointer, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    ::operator delete(pointer, alignment);
}
void operator delete[](void* pointer, std::align_val_t alignment, const std::nothrow_t&) noexcept {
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

void testFullProcessorCallback() {
    constexpr double sampleRateHz = 48000.0;
    constexpr std::size_t repetitions = 9U;
    constexpr std::array<int, 6U> blockSizes{32, 64, 128, 256, 512, 1024};
    constexpr std::array<std::size_t, 1U> polyphonies{64U};

    for (const auto polyphony : polyphonies) {
        for (const int blockSize : blockSizes) {
            // Use a fresh processor for each block size so the note-on timing
            // measures filling 64 preallocated free slots, not an accidental
            // 64-voice steal/retrigger sequence left by the preceding case.
            PhysicalPianoAudioProcessor processor;
            auto* polyphonyParameter = processor.getParameters().getParameter("polyphony");
            auto* outputBitsParameter = processor.getParameters().getParameter("outputBits");
            expect(polyphonyParameter == nullptr,
                   "polyphony is fixed and not exposed as an automatable host parameter");
            expect(outputBitsParameter != nullptr,
                   "plugin retains the output-resolution parameter");
            if (outputBitsParameter == nullptr) continue;

            outputBitsParameter->setValueNotifyingHost(1.0F);
            processor.prepareToPlay(sampleRateHz, 1024);
            expect(std::abs(processor.getPreparedSampleRateHz() - sampleRateHz) < 0.5,
                   "plugin prepares the requested host sample rate");

            juce::AudioBuffer<float> buffer(2, blockSize);
            juce::MidiBuffer midi;
            for (std::size_t voice = 0U; voice < polyphony; ++voice) {
                const int midiNote = 21 + static_cast<int>(voice);
                const auto noteOn = juce::MidiMessage::noteOn(
                    1, midiNote, static_cast<juce::uint8>(96));
                expect(midi.addEvent(noteOn, 0),
                       "MIDI note-on event is stored before entering the callback");
            }

            const double budgetUs =
                static_cast<double>(blockSize) * 1.0e6 / sampleRateHz;
            // Include the complete first callback, including MIDI parsing and
            // 64 distinct-key note starts, in the allocation and deadline check.
            allocationCount.store(0U, std::memory_order_relaxed);
            trackAllocations.store(true, std::memory_order_release);
            const auto noteStart = std::chrono::steady_clock::now();
            processor.processBlock(buffer, midi);
            const auto noteFinish = std::chrono::steady_clock::now();
            trackAllocations.store(false, std::memory_order_release);
            const auto noteAllocations = allocationCount.load(std::memory_order_relaxed);
            const double noteBlockUs =
                std::chrono::duration<double, std::micro>(noteFinish - noteStart).count();
            const double noteBudgetPct = 100.0 * noteBlockUs / budgetUs;
            expect(noteAllocations == 0U,
                   "full processBlock callback performs zero allocations with MIDI note-ons");
            expect(noteBudgetPct <= 100.0,
                   "full processBlock callback with 64 note-ons stays within the audio deadline");

            midi.clear();
            processor.processBlock(buffer, midi); // warm-up, outside measurement
            std::array<double, repetitions> blockTimesUs{};
            std::size_t callbackAllocations = 0U;
            bool finiteOutput = true;

            for (std::size_t repetition = 0U; repetition < repetitions; ++repetition) {
                allocationCount.store(0U, std::memory_order_relaxed);
                trackAllocations.store(true, std::memory_order_release);
                const auto start = std::chrono::steady_clock::now();
                processor.processBlock(buffer, midi);
                const auto finish = std::chrono::steady_clock::now();
                trackAllocations.store(false, std::memory_order_release);

                blockTimesUs[repetition] =
                    std::chrono::duration<double, std::micro>(finish - start).count();
                callbackAllocations += allocationCount.load(std::memory_order_relaxed);
                for (int channel = 0; channel < buffer.getNumChannels(); ++channel) {
                    const auto* samples = buffer.getReadPointer(channel);
                    for (int sample = 0; sample < blockSize; ++sample) {
                        finiteOutput = finiteOutput && std::isfinite(samples[sample]);
                    }
                }
            }

            auto sortedTimesUs = blockTimesUs;
            std::sort(sortedTimesUs.begin(), sortedTimesUs.end());
            const double medianUs = sortedTimesUs[repetitions / 2U];
            const double maximumUs = sortedTimesUs.back();
            const double medianBudgetPct = 100.0 * medianUs / budgetUs;
            const double maximumBudgetPct = 100.0 * maximumUs / budgetUs;
            const bool allocationsFree = callbackAllocations == 0U;

            expect(allocationsFree,
                   "full processBlock callback performs zero allocations during sustained rendering");
            expect(finiteOutput,
                   "full processBlock output remains finite");
            expect(maximumBudgetPct <= 100.0,
                   "full processBlock maximum measured time stays within the audio deadline");

            std::cout << "PLUGIN_RT_LOAD polyphony=" << polyphony
                      << " block=" << blockSize
                      << " note_on_block_us=" << noteBlockUs
                      << " note_on_budget_pct=" << noteBudgetPct
                      << " median_block_us=" << medianUs
                      << " median_budget_pct=" << medianBudgetPct
                      << " max_block_us=" << maximumUs
                      << " max_budget_pct=" << maximumBudgetPct
                      << " note_on_allocations=" << noteAllocations
                      << " callback_allocations=" << callbackAllocations
                      << '\n';
            processor.releaseResources();
        }
    }
}
} // namespace

int main() {
    testFullProcessorCallback();
    if (failures != 0) {
        std::cerr << failures << " plugin real-time test(s) failed.\n";
        return 1;
    }
    std::cout << "Full JUCE processBlock allocation and timing checks passed.\n";
    return 0;
}
