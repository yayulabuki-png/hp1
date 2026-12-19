#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <algorithm>
#include <array>
#include <cmath>

PhysicalPianoAudioProcessor::PhysicalPianoAudioProcessor()
    : juce::AudioProcessor(BusesProperties()
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters_(*this, nullptr, "PARAMETERS", createParameterLayout()) {
    outputBitDepthValue_ = parameters_.getRawParameterValue("outputBits");
}

juce::AudioProcessorValueTreeState::ParameterLayout
PhysicalPianoAudioProcessor::createParameterLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{"outputBits", 1},
        "Output Resolution",
        juce::StringArray{"16-bit", "24-bit"},
        1));
    return layout;
}

juce::AudioProcessorValueTreeState& PhysicalPianoAudioProcessor::getParameters() noexcept {
    return parameters_;
}

double PhysicalPianoAudioProcessor::getPreparedSampleRateHz() const noexcept {
    return preparedSampleRateHz_;
}

bool PhysicalPianoAudioProcessor::enqueueVirtualMidiEvent(VirtualMidiEvent event) noexcept {
    const auto writeIndex = virtualMidiWriteIndex_.load(std::memory_order_relaxed);
    const auto readIndex = virtualMidiReadIndex_.load(std::memory_order_acquire);

    if (writeIndex - readIndex >= virtualMidiQueueCapacity) {
        virtualMidiQueueOverflowCount_.fetch_add(1U, std::memory_order_relaxed);
        return false;
    }

    virtualMidiQueue_[writeIndex % virtualMidiQueueCapacity] = event;
    virtualMidiEventsEnqueued_.fetch_add(1U, std::memory_order_relaxed);
    virtualMidiWriteIndex_.store(writeIndex + 1U, std::memory_order_release);
    return true;
}

bool PhysicalPianoAudioProcessor::dequeueVirtualMidiEvent(VirtualMidiEvent& event) noexcept {
    const auto readIndex = virtualMidiReadIndex_.load(std::memory_order_relaxed);
    const auto writeIndex = virtualMidiWriteIndex_.load(std::memory_order_acquire);

    if (readIndex == writeIndex)
        return false;

    event = virtualMidiQueue_[readIndex % virtualMidiQueueCapacity];
    virtualMidiReadIndex_.store(readIndex + 1U, std::memory_order_release);
    return true;
}

bool PhysicalPianoAudioProcessor::enqueueVirtualMidiNoteOn(
    int midiNote, float velocity) noexcept {
    if (midiNote < 21 || midiNote > 108 || !std::isfinite(velocity))
        return false;

    const int midiVelocity = std::clamp(
        static_cast<int>(std::lround(velocity * 127.0F)), 1, 127);
    return enqueueVirtualMidiEvent({
        static_cast<std::uint8_t>(midiNote),
        static_cast<std::uint8_t>(midiVelocity),
        true
    });
}

bool PhysicalPianoAudioProcessor::enqueueVirtualMidiNoteOff(int midiNote) noexcept {
    if (midiNote < 21 || midiNote > 108)
        return false;

    return enqueueVirtualMidiEvent({
        static_cast<std::uint8_t>(midiNote),
        0U,
        false
    });
}

std::uint64_t PhysicalPianoAudioProcessor::getVirtualMidiEventsEnqueued() const noexcept {
    return virtualMidiEventsEnqueued_.load(std::memory_order_relaxed);
}

std::uint64_t PhysicalPianoAudioProcessor::getVirtualMidiEventsProcessed() const noexcept {
    return virtualMidiEventsProcessed_.load(std::memory_order_relaxed);
}

std::uint64_t PhysicalPianoAudioProcessor::getVirtualMidiNoteOnCount() const noexcept {
    return virtualMidiNoteOnCount_.load(std::memory_order_relaxed);
}

std::uint64_t PhysicalPianoAudioProcessor::getVirtualMidiNoteOffCount() const noexcept {
    return virtualMidiNoteOffCount_.load(std::memory_order_relaxed);
}

std::uint64_t PhysicalPianoAudioProcessor::getVirtualMidiRejectedCount() const noexcept {
    return virtualMidiRejectedCount_.load(std::memory_order_relaxed);
}

std::uint32_t PhysicalPianoAudioProcessor::getVirtualMidiQueueOverflowCount() const noexcept {
    return virtualMidiQueueOverflowCount_.load(std::memory_order_relaxed);
}

int PhysicalPianoAudioProcessor::getLastVirtualMidiNote() const noexcept {
    return lastVirtualMidiNote_.load(std::memory_order_relaxed);
}

int PhysicalPianoAudioProcessor::getLastVirtualMidiVelocity() const noexcept {
    return lastVirtualMidiVelocity_.load(std::memory_order_relaxed);
}

bool PhysicalPianoAudioProcessor::wasLastVirtualMidiNoteOn() const noexcept {
    return lastVirtualMidiWasNoteOn_.load(std::memory_order_relaxed);
}

float PhysicalPianoAudioProcessor::getLastOutputPeak() const noexcept {
    return lastOutputPeak_.load(std::memory_order_relaxed);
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
    juce::ignoreUnused(index);
    return "Default";
}
void PhysicalPianoAudioProcessor::changeProgramName(int index, const juce::String& newName) {
    juce::ignoreUnused(index, newName);
}

void PhysicalPianoAudioProcessor::prepareToPlay(
    double sampleRate, int maximumExpectedSamplesPerBlock) {
    preparedSampleRateHz_ = 0.0;
    preparedMaximumBlockSize_ = 0;
    voiceEngine_.reset();
    const auto error = voiceEngine_.prepare(
        sampleRate,
        physical_piano::audio::PianoVoiceEngine::defaultModeCount,
        physical_piano::audio::PianoVoiceEngine::defaultPolyphony);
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
    lastOutputPeak_.store(0.0F, std::memory_order_relaxed);

    if (!voiceEngine_.isPrepared())
        return;

    // Virtual keyboard events are applied at the start of this audio block.
    // This path is bounded, lock-free, and allocation-free.
    VirtualMidiEvent virtualEvent{};
    while (dequeueVirtualMidiEvent(virtualEvent)) {
        lastVirtualMidiNote_.store(
            static_cast<int>(virtualEvent.noteNumber), std::memory_order_relaxed);
        lastVirtualMidiVelocity_.store(
            static_cast<int>(virtualEvent.velocity), std::memory_order_relaxed);
        lastVirtualMidiWasNoteOn_.store(virtualEvent.noteOn, std::memory_order_relaxed);
        virtualMidiEventsProcessed_.fetch_add(1U, std::memory_order_relaxed);

        if (virtualEvent.noteOn) {
            const auto error = voiceEngine_.noteOn(
                static_cast<int>(virtualEvent.noteNumber),
                static_cast<int>(virtualEvent.velocity));
            if (error == physical_piano::audio::PianoVoiceEngineError::None)
                virtualMidiNoteOnCount_.fetch_add(1U, std::memory_order_relaxed);
            else
                virtualMidiRejectedCount_.fetch_add(1U, std::memory_order_relaxed);
        } else {
            voiceEngine_.noteOff(static_cast<int>(virtualEvent.noteNumber));
            virtualMidiNoteOffCount_.fetch_add(1U, std::memory_order_relaxed);
        }
    }

    const int outputBitsIndex = std::clamp(
        static_cast<int>(std::lround(outputBitDepthValue_->load(std::memory_order_relaxed))),
        0, 1);
    const float quantizationScale = outputBitsIndex == 0
        ? 32767.0F : 8388607.0F;
    const int sampleCount = buffer.getNumSamples();
    const int channelCount = std::min(buffer.getNumChannels(), 2);
    std::array<SampleType*, 2U> channels{};
    for (int ch = 0; ch < channelCount; ++ch)
        channels[static_cast<std::size_t>(ch)] = buffer.getWritePointer(ch);

    float blockPeak = 0.0F;
    const auto renderRange = [&](int first, int last) noexcept {
        for (int i = first; i < last; ++i) {
            const float rendered = voiceEngine_.processSample();
            // The host/device bus remains float32 (or double if a host sends
            // a double callback); this applies the selected PCM output
            // resolution to the signal before it reaches that bus.
            const float quantized =
                std::nearbyint(rendered * quantizationScale) / quantizationScale;
            blockPeak = std::max(blockPeak, std::abs(quantized));
            const auto value = static_cast<SampleType>(quantized);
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
            static_cast<void>(
                voiceEngine_.noteOn(message.getNoteNumber(), message.getVelocity()));
        } else if (message.isNoteOff()) {
            voiceEngine_.noteOff(message.getNoteNumber());
        } else if (message.isController() && message.getControllerNumber() == 64) {
            voiceEngine_.setSustainPedal(message.getControllerValue() >= 64);
        }
    }

    renderRange(renderedUntil, sampleCount);
    lastOutputPeak_.store(blockPeak, std::memory_order_relaxed);
}

void PhysicalPianoAudioProcessor::processBlock(
    juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    processBlockImpl(buffer, midiMessages);
}

void PhysicalPianoAudioProcessor::processBlock(
    juce::AudioBuffer<double>& buffer, juce::MidiBuffer& midiMessages) {
    processBlockImpl(buffer, midiMessages);
}

bool PhysicalPianoAudioProcessor::supportsDoublePrecisionProcessing() const { return false; }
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
