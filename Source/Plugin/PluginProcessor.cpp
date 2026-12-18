#include "PluginProcessor.h"
#include "PluginEditor.h"

PhysicalPianoAudioProcessor::PhysicalPianoAudioProcessor()
    : juce::AudioProcessor(BusesProperties()
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)) {
}

const juce::String PhysicalPianoAudioProcessor::getName() const {
    return JucePlugin_Name;
}

bool PhysicalPianoAudioProcessor::acceptsMidi() const {
    return true;
}

bool PhysicalPianoAudioProcessor::producesMidi() const {
    return false;
}

bool PhysicalPianoAudioProcessor::isMidiEffect() const {
    return false;
}

double PhysicalPianoAudioProcessor::getTailLengthSeconds() const {
    return 0.0;
}

int PhysicalPianoAudioProcessor::getNumPrograms() {
    return 1;
}

int PhysicalPianoAudioProcessor::getCurrentProgram() {
    return 0;
}

void PhysicalPianoAudioProcessor::setCurrentProgram(int index) {
    juce::ignoreUnused(index);
}

const juce::String PhysicalPianoAudioProcessor::getProgramName(int index) {
    juce::ignoreUnused(index);
    return "Default";
}

void PhysicalPianoAudioProcessor::changeProgramName(int index,
                                                      const juce::String& newName) {
    juce::ignoreUnused(index, newName);
}

void PhysicalPianoAudioProcessor::prepareToPlay(double sampleRate,
                                                 int maximumExpectedSamplesPerBlock) {
    preparedSampleRateHz_ = sampleRate;
    preparedMaximumBlockSize_ = maximumExpectedSamplesPerBlock;
}

void PhysicalPianoAudioProcessor::releaseResources() {
    preparedSampleRateHz_ = 0.0;
    preparedMaximumBlockSize_ = 0;
}

bool PhysicalPianoAudioProcessor::isBusesLayoutSupported(
    const BusesLayout& layouts) const {
    const auto outputChannels = layouts.getMainOutputChannelSet();
    return outputChannels == juce::AudioChannelSet::mono()
        || outputChannels == juce::AudioChannelSet::stereo();
}

void PhysicalPianoAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer,
                                                juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;
    juce::ignoreUnused(midiMessages, preparedSampleRateHz_, preparedMaximumBlockSize_);
    buffer.clear();
}

void PhysicalPianoAudioProcessor::processBlock(juce::AudioBuffer<double>& buffer,
                                                juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;
    juce::ignoreUnused(midiMessages, preparedSampleRateHz_, preparedMaximumBlockSize_);
    buffer.clear();
}

bool PhysicalPianoAudioProcessor::supportsDoublePrecisionProcessing() const {
    return true;
}

bool PhysicalPianoAudioProcessor::hasEditor() const {
    return true;
}

juce::AudioProcessorEditor* PhysicalPianoAudioProcessor::createEditor() {
    return new PhysicalPianoAudioProcessorEditor(*this);
}

void PhysicalPianoAudioProcessor::getStateInformation(
    juce::MemoryBlock& destinationData) {
    destinationData.reset();
}

void PhysicalPianoAudioProcessor::setStateInformation(const void* data,
                                                       int sizeInBytes) {
    juce::ignoreUnused(data, sizeInBytes);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new PhysicalPianoAudioProcessor();
}
