#include "PluginEditor.h"
#include "PluginProcessor.h"
PhysicalPianoAudioProcessorEditor::PhysicalPianoAudioProcessorEditor(
    PhysicalPianoAudioProcessor& processor)
    : juce::AudioProcessorEditor(&processor) {
    statusLabel_.setText(
        "PHYSICAL PIANO\nFP64 string and felt-hammer models now respond to MIDI.\n"
        "Bridge, soundboard, and target-piano calibration are still pending.",
        juce::dontSendNotification);
    statusLabel_.setJustificationType(juce::Justification::centred);
    statusLabel_.setColour(juce::Label::textColourId, juce::Colour(0xffffa64d));
    statusLabel_.setFont(juce::Font(juce::FontOptions(18.0f, juce::Font::bold)));
    addAndMakeVisible(statusLabel_);

    polyphonyLabel_.setText("POLYPHONY", juce::dontSendNotification);
    polyphonyLabel_.setColour(juce::Label::textColourId, juce::Colour(0xffffc080));
    polyphonyLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(polyphonyLabel_);

    polyphonySelector_.addItem("64 voices", 1);
    polyphonySelector_.addItem("128 voices", 2);
    polyphonySelector_.addItem("256 voices", 3);
    polyphonySelector_.addItem("384 voices", 4);
    polyphonySelector_.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff29211a));
    polyphonySelector_.setColour(juce::ComboBox::textColourId, juce::Colour(0xffffc080));
    polyphonySelector_.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff9b5a22));
    addAndMakeVisible(polyphonySelector_);
    polyphonyAttachment_ =
        std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
            processor.getParameters(), "polyphony", polyphonySelector_);
    setResizable(true, true);
    setResizeLimits(520, 260, 1200, 800);
    setSize(720, 360);
}
void PhysicalPianoAudioProcessorEditor::paint(juce::Graphics& graphics) {
    graphics.fillAll(juce::Colour(0xff17130f));
    graphics.setColour(juce::Colour(0xff9b5a22));
    graphics.drawRoundedRectangle(getLocalBounds().toFloat().reduced(8.0f), 8.0f, 1.5f);
    graphics.setColour(juce::Colour(0xffffa64d).withAlpha(0.16f));
    graphics.fillRoundedRectangle(getLocalBounds().toFloat().reduced(16.0f), 5.0f);
}
void PhysicalPianoAudioProcessorEditor::resized() {
    const auto area = getLocalBounds().reduced(28);
    statusLabel_.setBounds(area.removeFromTop(170));
    auto controls = area.removeFromTop(44);
    controls.reduce(16, 0);
    polyphonyLabel_.setBounds(controls.removeFromLeft(170));
    controls.removeFromLeft(12);
    polyphonySelector_.setBounds(controls.removeFromLeft(190).reduced(0, 5));
}
