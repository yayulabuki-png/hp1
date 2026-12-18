#pragma once
#include <JuceHeader.h>
#include "../Audio/PianoVoiceEngine.h"
#include <atomic>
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
    void getStateInformation(juce::MemoryBlock& destinationData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;
private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    template <typename SampleType>
    void processBlockImpl(juce::AudioBuffer<SampleType>& buffer, juce::MidiBuffer& midiMessages);
    juce::AudioProcessorValueTreeState parameters_;
    std::atomic<float>* polyphonyChoiceValue_{};
    std::atomic<float>* outputBitDepthValue_{};
    physical_piano::audio::PianoVoiceEngine voiceEngine_{};
    double preparedSampleRateHz_{};
    int preparedMaximumBlockSize_{};
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PhysicalPianoAudioProcessor)
};
