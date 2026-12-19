#pragma once

#include <JuceHeader.h>
#include "../Audio/PianoVoiceEngine.h"

#include <array>
#include <atomic>
#include <cstdint>

class PhysicalPianoAudioProcessor final : public juce::AudioProcessor {
public:
    PhysicalPianoAudioProcessor();
    ~PhysicalPianoAudioProcessor() override = default;

    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;
    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;
    void prepareToPlay(double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    void processBlock(juce::AudioBuffer<double>& buffer, juce::MidiBuffer& midiMessages) override;
    bool supportsDoublePrecisionProcessing() const override;
    bool hasEditor() const override;
    juce::AudioProcessorEditor* createEditor() override;

    juce::AudioProcessorValueTreeState& getParameters() noexcept;
    [[nodiscard]] double getPreparedSampleRateHz() const noexcept;

    // Called only by the message-thread virtual keyboard. The audio callback
    // consumes these events from a bounded SPSC queue without locks/allocations.
    [[nodiscard]] bool enqueueVirtualMidiNoteOn(int midiNote, float velocity) noexcept;
    [[nodiscard]] bool enqueueVirtualMidiNoteOff(int midiNote) noexcept;

    [[nodiscard]] std::uint64_t getVirtualMidiEventsEnqueued() const noexcept;
    [[nodiscard]] std::uint64_t getVirtualMidiEventsProcessed() const noexcept;
    [[nodiscard]] std::uint64_t getVirtualMidiNoteOnCount() const noexcept;
    [[nodiscard]] std::uint64_t getVirtualMidiNoteOffCount() const noexcept;
    [[nodiscard]] std::uint64_t getVirtualMidiRejectedCount() const noexcept;
    [[nodiscard]] std::uint32_t getVirtualMidiQueueOverflowCount() const noexcept;
    [[nodiscard]] int getLastVirtualMidiNote() const noexcept;
    [[nodiscard]] int getLastVirtualMidiVelocity() const noexcept;
    [[nodiscard]] bool wasLastVirtualMidiNoteOn() const noexcept;
    [[nodiscard]] float getLastOutputPeak() const noexcept;

    void getStateInformation(juce::MemoryBlock& destinationData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    struct VirtualMidiEvent final {
        std::uint8_t noteNumber{};
        std::uint8_t velocity{};
        bool noteOn{};
    };

    static constexpr std::uint32_t virtualMidiQueueCapacity = 256U;

    [[nodiscard]] bool enqueueVirtualMidiEvent(VirtualMidiEvent event) noexcept;
    [[nodiscard]] bool dequeueVirtualMidiEvent(VirtualMidiEvent& event) noexcept;

    template <typename SampleType>
    void processBlockImpl(juce::AudioBuffer<SampleType>& buffer, juce::MidiBuffer& midiMessages);

    juce::AudioProcessorValueTreeState parameters_;
    std::atomic<float>* outputBitDepthValue_{};
    physical_piano::audio::PianoVoiceEngine voiceEngine_{};
    double preparedSampleRateHz_{};
    int preparedMaximumBlockSize_{};

    // Single producer: JUCE GUI/message thread. Single consumer: audio thread.
    // The power-of-two queue is fixed-size and never allocates in processBlock().
    std::array<VirtualMidiEvent, virtualMidiQueueCapacity> virtualMidiQueue_{};
    std::atomic<std::uint32_t> virtualMidiWriteIndex_{0U};
    std::atomic<std::uint32_t> virtualMidiReadIndex_{0U};
    std::atomic<std::uint64_t> virtualMidiEventsEnqueued_{0U};
    std::atomic<std::uint64_t> virtualMidiEventsProcessed_{0U};
    std::atomic<std::uint64_t> virtualMidiNoteOnCount_{0U};
    std::atomic<std::uint64_t> virtualMidiNoteOffCount_{0U};
    std::atomic<std::uint64_t> virtualMidiRejectedCount_{0U};
    std::atomic<std::uint32_t> virtualMidiQueueOverflowCount_{0U};
    std::atomic<int> lastVirtualMidiNote_{-1};
    std::atomic<int> lastVirtualMidiVelocity_{0};
    std::atomic<bool> lastVirtualMidiWasNoteOn_{false};
    std::atomic<float> lastOutputPeak_{0.0F};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PhysicalPianoAudioProcessor)
};
