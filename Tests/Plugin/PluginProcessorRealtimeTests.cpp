#include "../../Source/Plugin/PluginProcessor.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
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

void testFullProcessorCallback(bool ciTimingTolerance) {
    constexpr double sampleRateHz = 48000.0;
    constexpr std::size_t repetitions = 9U;
    constexpr std::array<int, 6U> blockSizes{32, 64, 128, 256, 512, 1024};
    constexpr std::size_t polyphony = 64U;

    const auto fillNoteOnMessages = [polyphony](juce::MidiBuffer& midi) {
        for (std::size_t voice = 0U; voice < polyphony; ++voice) {
            const int midiNote = 21 + static_cast<int>(voice);
            const auto noteOn = juce::MidiMessage::noteOn(
                1, midiNote, static_cast<juce::uint8>(96));
            expect(midi.addEvent(noteOn, 0),
                   "MIDI note-on event is stored before entering the callback");
        }
    };

    for (const int blockSize : blockSizes) {
        const double budgetUs =
            static_cast<double>(blockSize) * 1.0e6 / sampleRateHz;

        // Warm the callback and 64-note start code paths on a disposable
        // processor. The measured repetitions below still start with 64
        // genuinely free slots on fresh processors.
        {
            PhysicalPianoAudioProcessor warmupProcessor;
            auto* outputBitsParameter =
                warmupProcessor.getParameters().getParameter("outputBits");
            expect(warmupProcessor.getParameters().getParameter("polyphony") == nullptr,
                   "polyphony is fixed and not exposed as an automatable host parameter");
            expect(outputBitsParameter != nullptr,
                   "plugin retains the output-resolution parameter");
            if (outputBitsParameter == nullptr) continue;
            outputBitsParameter->setValueNotifyingHost(1.0F);
            warmupProcessor.prepareToPlay(sampleRateHz, 1024);
            juce::AudioBuffer<float> warmupBuffer(2, blockSize);
            juce::MidiBuffer warmupMidi;
            fillNoteOnMessages(warmupMidi);
            warmupProcessor.processBlock(warmupBuffer, warmupMidi);
            warmupProcessor.releaseResources();
        }

        std::array<double, repetitions> noteOnTimesUs{};
        std::size_t noteOnAllocations = 0U;
        bool noteOnFiniteOutput = true;

        // Nine independent first-callback measurements avoid treating one
        // shared-runner scheduling interruption as the only observation.
        for (std::size_t repetition = 0U; repetition < repetitions; ++repetition) {
            PhysicalPianoAudioProcessor processor;
            auto* outputBitsParameter =
                processor.getParameters().getParameter("outputBits");
            expect(processor.getParameters().getParameter("polyphony") == nullptr,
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
            fillNoteOnMessages(midi);

            allocationCount.store(0U, std::memory_order_relaxed);
            trackAllocations.store(true, std::memory_order_release);
            const auto start = std::chrono::steady_clock::now();
            processor.processBlock(buffer, midi);
            const auto finish = std::chrono::steady_clock::now();
            trackAllocations.store(false, std::memory_order_release);

            noteOnTimesUs[repetition] =
                std::chrono::duration<double, std::micro>(finish - start).count();
            noteOnAllocations += allocationCount.load(std::memory_order_relaxed);
            for (int channel = 0; channel < buffer.getNumChannels(); ++channel) {
                const auto* samples = buffer.getReadPointer(channel);
                for (int sample = 0; sample < blockSize; ++sample) {
                    noteOnFiniteOutput =
                        noteOnFiniteOutput && std::isfinite(samples[sample]);
                }
            }
            processor.releaseResources();
        }

        auto sortedNoteOnTimesUs = noteOnTimesUs;
        std::sort(sortedNoteOnTimesUs.begin(), sortedNoteOnTimesUs.end());
        const double noteOnMedianUs = sortedNoteOnTimesUs[repetitions / 2U];
        const double noteOnMaximumUs = sortedNoteOnTimesUs.back();
        const double noteOnMedianBudgetPct = 100.0 * noteOnMedianUs / budgetUs;
        const double noteOnMaximumBudgetPct = 100.0 * noteOnMaximumUs / budgetUs;
        const double noteOnMaximumLimitPct = ciTimingTolerance ? 150.0 : 100.0;

        expect(noteOnAllocations == 0U,
               "64-note processBlock callbacks perform zero allocations");
        expect(noteOnFiniteOutput,
               "64-note processBlock callback output remains finite");
        expect(noteOnMedianBudgetPct <= 100.0,
               "median 64-note processBlock callback stays within the audio deadline");
        expect(noteOnMaximumBudgetPct <= noteOnMaximumLimitPct,
               ciTimingTolerance
                   ? "maximum 64-note callback stays within the CI scheduling tolerance"
                   : "maximum 64-note processBlock callback stays within the audio deadline");

        // Separately measure sustained full callbacks with all 64 voices active.
        PhysicalPianoAudioProcessor processor;
        auto* outputBitsParameter = processor.getParameters().getParameter("outputBits");
        if (outputBitsParameter == nullptr) continue;
        outputBitsParameter->setValueNotifyingHost(1.0F);
        processor.prepareToPlay(sampleRateHz, 1024);
        juce::AudioBuffer<float> buffer(2, blockSize);
        juce::MidiBuffer midi;
        fillNoteOnMessages(midi);
        processor.processBlock(buffer, midi); // activate all 64 voices, outside measurement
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

        expect(callbackAllocations == 0U,
               "full processBlock callback performs zero allocations during sustained rendering");
        expect(finiteOutput,
               "full processBlock output remains finite");
        expect(maximumBudgetPct <= 100.0,
               "full processBlock maximum measured time stays within the audio deadline");

        std::cout << "PLUGIN_RT_LOAD polyphony=" << polyphony
                  << " block=" << blockSize
                  << " note_on_median_us=" << noteOnMedianUs
                  << " note_on_median_budget_pct=" << noteOnMedianBudgetPct
                  << " note_on_max_us=" << noteOnMaximumUs
                  << " note_on_max_budget_pct=" << noteOnMaximumBudgetPct
                  << " median_block_us=" << medianUs
                  << " median_budget_pct=" << medianBudgetPct
                  << " max_block_us=" << maximumUs
                  << " max_budget_pct=" << maximumBudgetPct
                  << " note_on_allocations=" << noteOnAllocations
                  << " callback_allocations=" << callbackAllocations
                  << " timing_mode=" << (ciTimingTolerance ? "ci-tolerant" : "strict")
                  << '\n';
        processor.releaseResources();
    }
}
} // namespace

int main(int argc, char** argv) {
    const bool ciTimingTolerance =
        argc == 2 && std::strcmp(argv[1], "--ci-timing-tolerance") == 0;
    if (argc > 2 || (argc == 2 && !ciTimingTolerance)) {
        std::cerr << "Usage: PhysicalPianoPluginRealtimeTests [--ci-timing-tolerance]\n";
        return 2;
    }
    testFullProcessorCallback(ciTimingTolerance);
    testVirtualKeyboardMidiQueue();
    if (failures != 0) {
        std::cerr << failures << " plugin real-time test(s) failed.\n";
        return 1;
    }
    std::cout << "Full JUCE processBlock allocation and timing checks passed.\n";
    return 0;
}
