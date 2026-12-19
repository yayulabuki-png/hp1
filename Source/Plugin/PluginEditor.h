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

    void requestMidiReset();

    PhysicalPianoAudioProcessor& processor_;
    juce::MidiKeyboardState keyboardState_;
    juce::MidiKeyboardComponent keyboardComponent_;

    juce::Label titleLabel_;
    juce::Label polyphonyLabel_;
    juce::Label lcdLabel_;
    juce::Label masterVolumeLabel_;
    juce::Slider masterVolumeSlider_;
    juce::Label outputBitsLabel_;
    juce::ComboBox outputBitsSelector_;
    juce::TextButton midiResetButton_{"MIDI RESET"};
    juce::TextButton audioSettingsButton_{"AUDIO SETUP"};
    float peakHold_{};

    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>
        outputBitsAttachment_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
        masterVolumeAttachment_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PhysicalPianoAudioProcessorEditor)
};
