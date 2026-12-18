#include "PluginEditor.h"
#include "PluginProcessor.h"
PhysicalPianoAudioProcessorEditor::PhysicalPianoAudioProcessorEditor(
    PhysicalPianoAudioProcessor& processor)
    : juce::AudioProcessorEditor(&processor) {
    statusLabel_.setText(
        "PHYSICAL PIANO\nFP32 string and felt-hammer models now respond to MIDI.\n"
        "Bridge, soundboard, and target-piano calibration are still pending.",
        juce::dontSendNotification);
    statusLabel_.setJustificationType(juce::Justification::centred);
    statusLabel_.setColour(juce::Label::textColourId, juce::Colour(0xffffa64d));
    statusLabel_.setFont(juce::Font(juce::FontOptions(18.0f, juce::Font::bold)));
    addAndMakeVisible(statusLabel_);

    sampleRateLabel_.setText(
        "SAMPLE RATE: " +
            (processor.getPreparedSampleRateHz() > 0.0
                ? juce::String(processor.getPreparedSampleRateHz() / 1000.0, 1) + " kHz"
                : juce::String("HOST / DEVICE SELECTS 44.1, 48 OR 96 kHz")),
        juce::dontSendNotification);
    sampleRateLabel_.setColour(juce::Label::textColourId, juce::Colour(0xffffc080));
    sampleRateLabel_.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(sampleRateLabel_);

    polyphonyLabel_.setText("POLYPHONY", juce::dontSendNotification);
    polyphonyLabel_.setColour(juce::Label::textColourId, juce::Colour(0xffffc080));
    polyphonyLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(polyphonyLabel_);

    polyphonySelector_.addItem("64 voices", 1);
    polyphonySelector_.addItem("128 voices", 2);
    polyphonySelector_.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff29211a));
    polyphonySelector_.setColour(juce::ComboBox::textColourId, juce::Colour(0xffffc080));
    polyphonySelector_.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff9b5a22));
    addAndMakeVisible(polyphonySelector_);
    polyphonyAttachment_ =
        std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
            processor.getParameters(), "polyphony", polyphonySelector_);

    outputBitsLabel_.setText("OUTPUT RESOLUTION", juce::dontSendNotification);
    outputBitsLabel_.setColour(juce::Label::textColourId, juce::Colour(0xffffc080));
    outputBitsLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(outputBitsLabel_);
    outputBitsSelector_.addItem("16-bit PCM", 1);
    outputBitsSelector_.addItem("24-bit PCM", 2);
    outputBitsSelector_.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff29211a));
    outputBitsSelector_.setColour(juce::ComboBox::textColourId, juce::Colour(0xffffc080));
    outputBitsSelector_.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff9b5a22));
    addAndMakeVisible(outputBitsSelector_);
    outputBitsAttachment_ =
        std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
            processor.getParameters(), "outputBits", outputBitsSelector_);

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
    auto area = getLocalBounds().reduced(28);
    statusLabel_.setBounds(area.removeFromTop(138));
    sampleRateLabel_.setBounds(area.removeFromTop(34));
    auto controls = area.removeFromTop(44);
    controls.reduce(16, 0);
    polyphonyLabel_.setBounds(controls.removeFromLeft(150));
    controls.removeFromLeft(8);
    polyphonySelector_.setBounds(controls.removeFromLeft(150).reduced(0, 5));
    controls.removeFromLeft(16);
    outputBitsLabel_.setBounds(controls.removeFromLeft(170));
    controls.removeFromLeft(8);
    outputBitsSelector_.setBounds(controls.removeFromLeft(150).reduced(0, 5));
}
