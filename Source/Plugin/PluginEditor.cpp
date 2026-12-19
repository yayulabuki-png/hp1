#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <algorithm>
#include <cmath>

PhysicalPianoAudioProcessorEditor::PhysicalPianoAudioProcessorEditor(
    PhysicalPianoAudioProcessor& processor)
    : juce::AudioProcessorEditor(&processor),
      processor_(processor),
      keyboardComponent_(keyboardState_, juce::MidiKeyboardComponent::horizontalKeyboard) {
    statusLabel_.setText(
        "PHYSICAL PIANO  |  88-KEY VIRTUAL MIDI TEST\n"
        "Click or drag across the keys, or use the computer keyboard, to send notes to the engine.",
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

    polyphonyLabel_.setText("POLYPHONY: 64 VOICES (FIXED)", juce::dontSendNotification);
    polyphonyLabel_.setColour(juce::Label::textColourId, juce::Colour(0xffffc080));
    polyphonyLabel_.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(polyphonyLabel_);

    outputBitsLabel_.setText("OUTPUT RESOLUTION", juce::dontSendNotification);
    outputBitsLabel_.setColour(juce::Label::textColourId, juce::Colour(0xffffc080));
    outputBitsLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(outputBitsLabel_);

    outputBitsSelector_.addItem("16-bit PCM", 1);
    outputBitsSelector_.addItem("24-bit PCM", 2);
    outputBitsSelector_.setColour(
        juce::ComboBox::backgroundColourId, juce::Colour(0xff29211a));
    outputBitsSelector_.setColour(
        juce::ComboBox::textColourId, juce::Colour(0xffffc080));
    outputBitsSelector_.setColour(
        juce::ComboBox::outlineColourId, juce::Colour(0xff9b5a22));
    addAndMakeVisible(outputBitsSelector_);

    outputBitsAttachment_ =
        std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
            processor.getParameters(), "outputBits", outputBitsSelector_);

    midiStatusLabel_.setText(
        "MIDI: READY — click/drag the keys or use QWERTY (A W S E D F T G Y H U J K O L P ;).",
        juce::dontSendNotification);
    midiStatusLabel_.setColour(juce::Label::textColourId, juce::Colour(0xfff2d6b3));
    midiStatusLabel_.setFont(juce::Font(juce::FontOptions(12.0f)));
    midiStatusLabel_.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(midiStatusLabel_);

    keyboardComponent_.setAvailableRange(21, 108);
    keyboardComponent_.setLowestVisibleKey(21);
    keyboardComponent_.setKeyPressBaseOctave(3);
    keyboardComponent_.setScrollButtonsVisible(false);
    keyboardComponent_.setVelocity(0.82F, false);
    keyboardComponent_.setColour(
        juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour(0xffffe7c3));
    keyboardComponent_.setColour(
        juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour(0xff29211a));
    keyboardComponent_.setColour(
        juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colour(0xff9b5a22));
    keyboardComponent_.setColour(
        juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId,
        juce::Colour(0x55ffb45f));
    keyboardComponent_.setColour(
        juce::MidiKeyboardComponent::keyDownOverlayColourId,
        juce::Colour(0xffff9b37));
    keyboardComponent_.setColour(
        juce::MidiKeyboardComponent::textLabelColourId, juce::Colour(0xff4e321f));
    keyboardComponent_.setWantsKeyboardFocus(true);
    addAndMakeVisible(keyboardComponent_);

    keyboardState_.addListener(this);

    setResizable(true, true);
    setResizeLimits(740, 360, 1440, 820);
    setSize(1024, 440);
    startTimerHz(10);
}

PhysicalPianoAudioProcessorEditor::~PhysicalPianoAudioProcessorEditor() {
    stopTimer();
    keyboardState_.allNotesOff(0);
    keyboardState_.removeListener(this);
}

void PhysicalPianoAudioProcessorEditor::handleNoteOn(
    juce::MidiKeyboardState* source,
    int midiChannel,
    int midiNoteNumber,
    float velocity) {
    juce::ignoreUnused(source, midiChannel);
    static_cast<void>(processor_.enqueueVirtualMidiNoteOn(midiNoteNumber, velocity));
}

void PhysicalPianoAudioProcessorEditor::handleNoteOff(
    juce::MidiKeyboardState* source,
    int midiChannel,
    int midiNoteNumber,
    float velocity) {
    juce::ignoreUnused(source, midiChannel, velocity);
    static_cast<void>(processor_.enqueueVirtualMidiNoteOff(midiNoteNumber));
}

void PhysicalPianoAudioProcessorEditor::timerCallback() {
    const auto sent = processor_.getVirtualMidiEventsEnqueued();
    const auto processed = processor_.getVirtualMidiEventsProcessed();
    const auto noteOns = processor_.getVirtualMidiNoteOnCount();
    const auto noteOffs = processor_.getVirtualMidiNoteOffCount();
    const auto rejected = processor_.getVirtualMidiRejectedCount();
    const auto dropped = processor_.getVirtualMidiQueueOverflowCount();

    const float peak = processor_.getLastOutputPeak();
    const juce::String peakText =
        peak > 0.0F && std::isfinite(peak)
            ? juce::String(20.0 * std::log10(static_cast<double>(peak)), 1) + " dBFS"
            : juce::String("-INF dBFS");

    juce::String status = "MIDI: SENT " + juce::String(static_cast<juce::int64>(sent))
        + " | AUDIO " + juce::String(static_cast<juce::int64>(processed))
        + " | ON " + juce::String(static_cast<juce::int64>(noteOns))
        + " / OFF " + juce::String(static_cast<juce::int64>(noteOffs))
        + " | REJECT " + juce::String(static_cast<juce::int64>(rejected))
        + " | DROP " + juce::String(static_cast<int>(dropped))
        + " | PEAK " + peakText;

    const int lastNote = processor_.getLastVirtualMidiNote();
    if (lastNote >= 0) {
        status += " | LAST ";
        status += juce::MidiMessage::getMidiNoteName(lastNote, true, false, 3);
        status += processor_.wasLastVirtualMidiNoteOn() ? " ON" : " OFF";
        if (processor_.wasLastVirtualMidiNoteOn()) {
            status += " VEL ";
            status += juce::String(processor_.getLastVirtualMidiVelocity());
        }
    } else if (sent == 0U) {
        status += " | CLICK/DRAG A KEY";
    }

    midiStatusLabel_.setText(status, juce::dontSendNotification);
}

void PhysicalPianoAudioProcessorEditor::paint(juce::Graphics& graphics) {
    graphics.fillAll(juce::Colour(0xff17130f));
    graphics.setColour(juce::Colour(0xff9b5a22));
    graphics.drawRoundedRectangle(getLocalBounds().toFloat().reduced(8.0f), 8.0f, 1.5f);
    graphics.setColour(juce::Colour(0xffffa64d).withAlpha(0.16f));
    graphics.fillRoundedRectangle(getLocalBounds().toFloat().reduced(16.0f), 5.0f);
}

void PhysicalPianoAudioProcessorEditor::resized() {
    auto area = getLocalBounds().reduced(22);

    statusLabel_.setBounds(area.removeFromTop(76));
    sampleRateLabel_.setBounds(area.removeFromTop(28));

    auto controls = area.removeFromTop(40);
    controls.reduce(12, 0);
    polyphonyLabel_.setBounds(controls.removeFromLeft(260));
    controls.removeFromLeft(16);
    outputBitsLabel_.setBounds(controls.removeFromLeft(170));
    controls.removeFromLeft(8);
    outputBitsSelector_.setBounds(controls.removeFromLeft(150).reduced(0, 5));

    midiStatusLabel_.setBounds(area.removeFromTop(34));
    auto keyboardArea = area.reduced(2, 4);
    keyboardComponent_.setKeyWidth(
        std::max(8.0F, static_cast<float>(keyboardArea.getWidth()) / 52.0F));
    keyboardComponent_.setBounds(keyboardArea);
}
