#pragma once

#include <JuceHeader.h>

class PhysicalPianoAudioProcessor;

class PhysicalPianoAudioProcessorEditor final
    : public juce::AudioProcessorEditor,
      private juce::MidiKeyboardState::Listener,
      private juce::Timer {
public:
    explicit PhysicalPianoAudioProcessorEditor(PhysicalPianoAudioProcessor& processor);
    ~PhysicalPianoAudioProcessorEditor() override;

    void paint(juce::Graphics& graphics) override;
    void resized() override;

private:
    void handleNoteOn(
        juce::MidiKeyboardState* source,
        int midiChannel,
        int midiNoteNumber,
        float velocity) override;
    void handleNoteOff(
        juce::MidiKeyboardState* source,
        int midiChannel,
        int midiNoteNumber,
        float velocity) override;
    void timerCallback() override;

    PhysicalPianoAudioProcessor& processor_;
    juce::MidiKeyboardState keyboardState_;
    juce::MidiKeyboardComponent keyboardComponent_;

    juce::Label statusLabel_;
    juce::Label sampleRateLabel_;
    juce::Label polyphonyLabel_;
    juce::Label outputBitsLabel_;
    juce::Label midiStatusLabel_;
    juce::ComboBox outputBitsSelector_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>
        outputBitsAttachment_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PhysicalPianoAudioProcessorEditor)
};
