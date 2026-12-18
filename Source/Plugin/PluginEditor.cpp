#include "PluginEditor.h"
#include "PluginProcessor.h"

PhysicalPianoAudioProcessorEditor::PhysicalPianoAudioProcessorEditor(
    PhysicalPianoAudioProcessor& processor)
    : juce::AudioProcessorEditor(&processor) {
    statusLabel_.setText(
        "PHYSICAL PIANO\nJUCE build target is connected. The physical-model DSP engine "
        "is not yet connected to the audio callback.",
        juce::dontSendNotification);
    statusLabel_.setJustificationType(juce::Justification::centred);
    statusLabel_.setColour(juce::Label::textColourId,
                           juce::Colour(0xffffa64d));
    statusLabel_.setFont(juce::Font(18.0f, juce::Font::bold));
    addAndMakeVisible(statusLabel_);

    setResizable(true, true);
    setResizeLimits(520, 260, 1200, 800);
    setSize(720, 360);
}

void PhysicalPianoAudioProcessorEditor::paint(juce::Graphics& graphics) {
    graphics.fillAll(juce::Colour(0xff17130f));

    graphics.setColour(juce::Colour(0xff9b5a22));
    graphics.drawRoundedRectangle(getLocalBounds().toFloat().reduced(8.0f),
                                  8.0f, 1.5f);

    graphics.setColour(juce::Colour(0xffffa64d).withAlpha(0.16f));
    graphics.fillRoundedRectangle(
        getLocalBounds().toFloat().reduced(16.0f), 5.0f);
}

void PhysicalPianoAudioProcessorEditor::resized() {
    statusLabel_.setBounds(getLocalBounds().reduced(28));
}
