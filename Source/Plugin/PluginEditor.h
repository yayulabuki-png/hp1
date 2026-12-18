#pragma once

#include <JuceHeader.h>

class PhysicalPianoAudioProcessor;

class PhysicalPianoAudioProcessorEditor final : public juce::AudioProcessorEditor {
public:
    explicit PhysicalPianoAudioProcessorEditor(PhysicalPianoAudioProcessor& processor);
    ~PhysicalPianoAudioProcessorEditor() override = default;

    void paint(juce::Graphics& graphics) override;
    void resized() override;

private:
    juce::Label statusLabel_;
    juce::Label sampleRateLabel_;
    juce::Label polyphonyLabel_;
    juce::ComboBox polyphonySelector_;
    juce::Label outputBitsLabel_;
    juce::ComboBox outputBitsSelector_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>
        polyphonyAttachment_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>
        outputBitsAttachment_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PhysicalPianoAudioProcessorEditor)
};
