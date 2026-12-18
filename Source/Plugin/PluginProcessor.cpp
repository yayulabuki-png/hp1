#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>
#include <array>
PhysicalPianoAudioProcessor::PhysicalPianoAudioProcessor()
    : juce::AudioProcessor(BusesProperties()
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters_(*this, nullptr, "PARAMETERS", createParameterLayout()) {
    polyphonyChoiceValue_ = parameters_.getRawParameterValue("polyphony");
}
juce::AudioProcessorValueTreeState::ParameterLayout
PhysicalPianoAudioProcessor::createParameterLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{"polyphony", 1},
        "Polyphony",
        juce::StringArray{"64", "128", "256", "384"},
        0));
    return layout;
}
juce::AudioProcessorValueTreeState& PhysicalPianoAudioProcessor::getParameters() noexcept {
    return parameters_;
}
const juce::String PhysicalPianoAudioProcessor::getName() const { return JucePlugin_Name; }
bool PhysicalPianoAudioProcessor::acceptsMidi() const { return true; }
bool PhysicalPianoAudioProcessor::producesMidi() const { return false; }
bool PhysicalPianoAudioProcessor::isMidiEffect() const { return false; }
double PhysicalPianoAudioProcessor::getTailLengthSeconds() const { return 0.75; }
int PhysicalPianoAudioProcessor::getNumPrograms() { return 1; }
int PhysicalPianoAudioProcessor::getCurrentProgram() { return 0; }
void PhysicalPianoAudioProcessor::setCurrentProgram(int index) { juce::ignoreUnused(index); }
const juce::String PhysicalPianoAudioProcessor::getProgramName(int index) {
    juce::ignoreUnused(index); return "Default";
}
void PhysicalPianoAudioProcessor::changeProgramName(int index, const juce::String& newName) {
    juce::ignoreUnused(index, newName);
}
void PhysicalPianoAudioProcessor::prepareToPlay(double sampleRate, int maximumExpectedSamplesPerBlock) {
    preparedSampleRateHz_ = 0.0;
    preparedMaximumBlockSize_ = 0;
    voiceEngine_.reset();
    const auto optionIndex = std::clamp(
        static_cast<int>(std::lround(polyphonyChoiceValue_->load(std::memory_order_relaxed))),
        0, 3);
    const auto selectedPolyphony =
        physical_piano::audio::PianoVoiceEngine::polyphonyOptions[
            static_cast<std::size_t>(optionIndex)];
    const auto error = voiceEngine_.prepare(
        sampleRate,
        physical_piano::audio::PianoVoiceEngine::defaultModeCount,
        selectedPolyphony);
    if (error == physical_piano::audio::PianoVoiceEngineError::None) {
        preparedSampleRateHz_ = sampleRate;
        preparedMaximumBlockSize_ = maximumExpectedSamplesPerBlock;
    }
}
void PhysicalPianoAudioProcessor::releaseResources() {
    voiceEngine_.reset();
    preparedSampleRateHz_ = 0.0;
    preparedMaximumBlockSize_ = 0;
}
bool PhysicalPianoAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto channels = layouts.getMainOutputChannelSet();
    return channels == juce::AudioChannelSet::mono() || channels == juce::AudioChannelSet::stereo();
}
template <typename SampleType>
void PhysicalPianoAudioProcessor::processBlockImpl(
    juce::AudioBuffer<SampleType>& buffer, juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    if (!voiceEngine_.isPrepared()) return;
    // One atomic parameter read per callback; changing capacity never reallocates.
    const auto optionIndex = std::clamp(
        static_cast<int>(std::lround(polyphonyChoiceValue_->load(std::memory_order_relaxed))),
        0, 3);
    static_cast<void>(voiceEngine_.setPolyphony(
        physical_piano::audio::PianoVoiceEngine::polyphonyOptions[
            static_cast<std::size_t>(optionIndex)]));
    const int sampleCount = buffer.getNumSamples();
    const int channelCount = std::min(buffer.getNumChannels(), 2);
    std::array<SampleType*, 2U> channels{};
    for (int ch = 0; ch < channelCount; ++ch)
        channels[static_cast<std::size_t>(ch)] = buffer.getWritePointer(ch);
    const auto renderRange = [&](int first, int last) noexcept {
        for (int i = first; i < last; ++i) {
            const auto value = static_cast<SampleType>(voiceEngine_.processSample());
            for (int ch = 0; ch < channelCount; ++ch)
                channels[static_cast<std::size_t>(ch)][i] = value;
        }
    };
    int renderedUntil = 0;
    for (const auto metadata : midiMessages) {
        const int eventSample = std::clamp(
            static_cast<int>(metadata.samplePosition), renderedUntil, sampleCount);
        renderRange(renderedUntil, eventSample);
        renderedUntil = eventSample;
        const auto& message = metadata.getMessage();
        if (message.isNoteOn()) {
            static_cast<void>(voiceEngine_.noteOn(message.getNoteNumber(), message.getVelocity()));
        } else if (message.isNoteOff()) {
            voiceEngine_.noteOff(message.getNoteNumber());
        } else if (message.isController() && message.getControllerNumber() == 64) {
            voiceEngine_.setSustainPedal(message.getControllerValue() >= 64);
        }
    }
    renderRange(renderedUntil, sampleCount);
}
void PhysicalPianoAudioProcessor::processBlock(
    juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    processBlockImpl(buffer, midiMessages);
}
void PhysicalPianoAudioProcessor::processBlock(
    juce::AudioBuffer<double>& buffer, juce::MidiBuffer& midiMessages) {
    processBlockImpl(buffer, midiMessages);
}
bool PhysicalPianoAudioProcessor::supportsDoublePrecisionProcessing() const { return true; }
bool PhysicalPianoAudioProcessor::hasEditor() const { return true; }
juce::AudioProcessorEditor* PhysicalPianoAudioProcessor::createEditor() {
    return new PhysicalPianoAudioProcessorEditor(*this);
}
void PhysicalPianoAudioProcessor::getStateInformation(juce::MemoryBlock& destinationData) {
    const auto state = parameters_.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destinationData);
}
void PhysicalPianoAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml && xml->hasTagName(parameters_.state.getType()))
        parameters_.replaceState(juce::ValueTree::fromXml(*xml));
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new PhysicalPianoAudioProcessor();
}
