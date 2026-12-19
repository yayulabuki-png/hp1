#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace {
constexpr float defaultMasterGain = 1.5F;
constexpr double masterGainRampSeconds = 0.025;
}

PhysicalPianoAudioProcessor::PhysicalPianoAudioProcessor()
    : juce::AudioProcessor(BusesProperties()
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters_(*this, nullptr, "PARAMETERS", createParameterLayout()) {
    outputBitDepthValue_ = parameters_.getRawParameterValue("outputBits");
    masterGainValue_ = parameters_.getRawParameterValue("masterGain");
    masterGainSmoother_.setCurrentAndTargetValue(defaultMasterGain);
}

juce::AudioProcessorValueTreeState::ParameterLayout
PhysicalPianoAudioProcessor::createParameterLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{"outputBits", 1},
        "Output Resolution",
        juce::StringArray{"16-bit", "24-bit"},
        1));
    layout.add(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"masterGain", 1},
        "Master Volume",
        juce::NormalisableRange<float>{0.0F, 4.0F, 0.01F},
        defaultMasterGain));
    return layout;
}

juce::AudioProcessorValueTreeState& PhysicalPianoAudioProcessor::getParameters() noexcept {
    return parameters_;
}

double PhysicalPianoAudioProcessor::getPreparedSampleRateHz() const noexcept {
    return preparedSampleRateHz_.load(std::memory_order_relaxed);
}

int PhysicalPianoAudioProcessor::getPreparedMaximumBlockSize() const noexcept {
    return preparedMaximumBlockSize_.load(std::memory_order_relaxed);
}

int PhysicalPianoAudioProcessor::getCurrentCallbackBlockSize() const noexcept {
    return currentCallbackBlockSize_.load(std::memory_order_relaxed);
}

bool PhysicalPianoAudioProcessor::isEngineReady() const noexcept {
    return engineReady_.load(std::memory_order_relaxed);
}

int PhysicalPianoAudioProcessor::getActiveVoiceCount() const noexcept {
    return activeVoiceCount_.load(std::memory_order_relaxed);
}

int PhysicalPianoAudioProcessor::getEnginePrepareErrorCode() const noexcept {
    return enginePrepareErrorCode_.load(std::memory_order_relaxed);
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
        VirtualMidiEventKind::noteOn
    });
}

bool PhysicalPianoAudioProcessor::enqueueVirtualMidiNoteOff(int midiNote) noexcept {
    if (midiNote < 21 || midiNote > 108)
        return false;

    return enqueueVirtualMidiEvent({
        static_cast<std::uint8_t>(midiNote),
        0U,
        VirtualMidiEventKind::noteOff
    });
}

bool PhysicalPianoAudioProcessor::enqueueVirtualMidiAllNotesOff() noexcept {
    return enqueueVirtualMidiEvent({0U, 0U, VirtualMidiEventKind::allNotesOff});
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

std::uint64_t PhysicalPianoAudioProcessor::getMidiNoteOnCount() const noexcept {
    return midiNoteOnCount_.load(std::memory_order_relaxed);
}

std::uint64_t PhysicalPianoAudioProcessor::getMidiNoteOffCount() const noexcept {
    return midiNoteOffCount_.load(std::memory_order_relaxed);
}

std::uint64_t PhysicalPianoAudioProcessor::getMidiResetCount() const noexcept {
    return midiResetCount_.load(std::memory_order_relaxed);
}

int PhysicalPianoAudioProcessor::getLastMidiNote() const noexcept {
    return lastMidiNote_.load(std::memory_order_relaxed);
}

int PhysicalPianoAudioProcessor::getLastMidiVelocity() const noexcept {
    return lastMidiVelocity_.load(std::memory_order_relaxed);
}

bool PhysicalPianoAudioProcessor::wasLastMidiNoteOn() const noexcept {
    return lastMidiWasNoteOn_.load(std::memory_order_relaxed);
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
    voiceEngine_.reset();
    const auto error = voiceEngine_.prepare(
        sampleRate,
        physical_piano::audio::PianoVoiceEngine::defaultModeCount,
        physical_piano::audio::PianoVoiceEngine::defaultPolyphony);

    preparedSampleRateHz_.store(sampleRate, std::memory_order_relaxed);
    preparedMaximumBlockSize_.store(
        maximumExpectedSamplesPerBlock, std::memory_order_relaxed);
    currentCallbackBlockSize_.store(0, std::memory_order_relaxed);
    enginePrepareErrorCode_.store(static_cast<int>(error), std::memory_order_relaxed);
    activeVoiceCount_.store(0, std::memory_order_relaxed);
    engineReady_.store(error == physical_piano::audio::PianoVoiceEngineError::None,
                       std::memory_order_release);

    masterGainSmoother_.reset(sampleRate, masterGainRampSeconds);
    masterGainSmoother_.setCurrentAndTargetValue(
        masterGainValue_->load(std::memory_order_relaxed));
}

void PhysicalPianoAudioProcessor::releaseResources() {
    voiceEngine_.reset();
    preparedSampleRateHz_.store(0.0, std::memory_order_relaxed);
    preparedMaximumBlockSize_.store(0, std::memory_order_relaxed);
    currentCallbackBlockSize_.store(0, std::memory_order_relaxed);
    engineReady_.store(false, std::memory_order_release);
    activeVoiceCount_.store(0, std::memory_order_relaxed);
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
    currentCallbackBlockSize_.store(buffer.getNumSamples(), std::memory_order_relaxed);

    if (!voiceEngine_.isPrepared()) {
        activeVoiceCount_.store(0, std::memory_order_relaxed);
        return;
    }

    masterGainSmoother_.setTargetValue(
        masterGainValue_->load(std::memory_order_relaxed));

    // Virtual keyboard events are drained from a fixed-size SPSC queue. This
    // stays lock-free and allocation-free in the audio callback.
    VirtualMidiEvent virtualEvent{};
    while (dequeueVirtualMidiEvent(virtualEvent)) {
        virtualMidiEventsProcessed_.fetch_add(1U, std::memory_order_relaxed);

        switch (virtualEvent.kind) {
            case VirtualMidiEventKind::noteOn: {
                const int note = static_cast<int>(virtualEvent.noteNumber);
                const int velocity = static_cast<int>(virtualEvent.velocity);
                lastMidiNote_.store(note, std::memory_order_relaxed);
                lastMidiVelocity_.store(velocity, std::memory_order_relaxed);
                lastMidiWasNoteOn_.store(true, std::memory_order_relaxed);
                const auto error = voiceEngine_.noteOn(note, velocity);
                if (error == physical_piano::audio::PianoVoiceEngineError::None) {
                    virtualMidiNoteOnCount_.fetch_add(1U, std::memory_order_relaxed);
                    midiNoteOnCount_.fetch_add(1U, std::memory_order_relaxed);
                } else {
                    virtualMidiRejectedCount_.fetch_add(1U, std::memory_order_relaxed);
                }
                break;
            }
            case VirtualMidiEventKind::noteOff: {
                const int note = static_cast<int>(virtualEvent.noteNumber);
                lastMidiNote_.store(note, std::memory_order_relaxed);
                lastMidiVelocity_.store(0, std::memory_order_relaxed);
                lastMidiWasNoteOn_.store(false, std::memory_order_relaxed);
                voiceEngine_.noteOff(note);
                virtualMidiNoteOffCount_.fetch_add(1U, std::memory_order_relaxed);
                midiNoteOffCount_.fetch_add(1U, std::memory_order_relaxed);
                break;
            }
            case VirtualMidiEventKind::allNotesOff:
                voiceEngine_.reset();
                lastMidiNote_.store(-1, std::memory_order_relaxed);
                lastMidiVelocity_.store(0, std::memory_order_relaxed);
                lastMidiWasNoteOn_.store(false, std::memory_order_relaxed);
                midiResetCount_.fetch_add(1U, std::memory_order_relaxed);
                break;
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
            const float amplified = rendered * masterGainSmoother_.getNextValue();
            // Smooth saturation preserves low-level detail while preventing
            // hard clipping when a dense chord reaches the master stage.
            const float limited = std::tanh(amplified);
            const float quantized =
                std::nearbyint(limited * quantizationScale) / quantizationScale;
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
            const int note = message.getNoteNumber();
            midiNoteOnCount_.fetch_add(1U, std::memory_order_relaxed);
            lastMidiNote_.store(note, std::memory_order_relaxed);
            lastMidiVelocity_.store(message.getVelocity(), std::memory_order_relaxed);
            lastMidiWasNoteOn_.store(true, std::memory_order_relaxed);
            static_cast<void>(voiceEngine_.noteOn(note, message.getVelocity()));
        } else if (message.isNoteOff()) {
            const int note = message.getNoteNumber();
            midiNoteOffCount_.fetch_add(1U, std::memory_order_relaxed);
            lastMidiNote_.store(note, std::memory_order_relaxed);
            lastMidiVelocity_.store(0, std::memory_order_relaxed);
            lastMidiWasNoteOn_.store(false, std::memory_order_relaxed);
            voiceEngine_.noteOff(note);
        } else if (message.isController() && message.getControllerNumber() == 64) {
            voiceEngine_.setSustainPedal(message.getControllerValue() >= 64);
        } else if (message.isController() &&
                   (message.getControllerNumber() == 120 ||
                    message.getControllerNumber() == 123)) {
            voiceEngine_.reset();
            midiResetCount_.fetch_add(1U, std::memory_order_relaxed);
            lastMidiNote_.store(-1, std::memory_order_relaxed);
            lastMidiVelocity_.store(0, std::memory_order_relaxed);
            lastMidiWasNoteOn_.store(false, std::memory_order_relaxed);
        }
    }

    renderRange(renderedUntil, sampleCount);
    activeVoiceCount_.store(
        static_cast<int>(voiceEngine_.getActiveVoiceCount()), std::memory_order_relaxed);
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
