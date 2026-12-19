#include "PluginEditor.h"
#include "PluginProcessor.h"

    if (processor_.wrapperType == juce::AudioProcessor::wrapperType_Standalone) {
        audioSettingsButton_.setButtonText("AUDIO SETUP");
        audioSettingsButton_.setColour(
            juce::TextButton::buttonColourId, juce::Colour(0xff3d513d));
        audioSettingsButton_.setColour(
            juce::TextButton::textColourOffId, juce::Colour(0xffefffe6));
        audioSettingsButton_.onClick = [] {
            if (auto* holder = juce::StandalonePluginHolder::getInstance())
                holder->showAudioSettingsDialog();
        };
        audioSettingsButton_.setEnabled(
            juce::StandalonePluginHolder::getInstance() != nullptr);
        audioSettingsButton_.setTooltip(
            "Select the audio device, sample rate, and hardware buffer size.");
    } else {
        audioSettingsButton_.setButtonText("HOST SETUP");
        audioSettingsButton_.setEnabled(false);
        audioSettingsButton_.setTooltip(
            "VST3 sample rate and buffer size are controlled by the DAW host.");
    }
    addAndMakeVisible(audioSettingsButton_);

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
    setResizeLimits(840, 260, 1440, 420);
    setSize(1120, 270);
    startTimerHz(10);
}

PhysicalPianoAudioProcessorEditor::~PhysicalPianoAudioProcessorEditor() {
    stopTimer();
    keyboardState_.allNotesOff(0);
    static_cast<void>(processor_.enqueueVirtualMidiAllNotesOff());
    keyboardState_.removeListener(this);
}

void PhysicalPianoAudioProcessorEditor::requestMidiReset() {
    // Release the keyboard's visual key state first; the final reset event then
    // clears every voice, including notes arriving from an external MIDI input.
    keyboardState_.allNotesOff(0);
    static_cast<void>(processor_.enqueueVirtualMidiAllNotesOff());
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
    const double sampleRate = processor_.getPreparedSampleRateHz();
    const int currentBlock = processor_.getCurrentCallbackBlockSize();
    const int maximumBlock = processor_.getPreparedMaximumBlockSize();
    const int displayBlock = currentBlock > 0 ? currentBlock : maximumBlock;

    juce::String engineText = processor_.isEngineReady() ? "ENGINE READY" : "ENGINE NOT READY";
    if (!processor_.isEngineReady()) {
        const int errorCode = processor_.getEnginePrepareErrorCode();
        if (errorCode == static_cast<int>(
                physical_piano::audio::PianoVoiceEngineError::InvalidSampleRate)) {
            engineText += " - SELECT 44.1 / 48 / 96 kHz";
        } else if (sampleRate <= 0.0) {
            engineText += " - AUDIO DEVICE STOPPED";
        } else {
            engineText += " - PREPARE ERROR " + juce::String(errorCode);
        }
    }

    const juce::String rateText = sampleRate > 0.0
        ? juce::String(sampleRate / 1000.0, 1) + " kHz"
        : juce::String("--");
    const juce::String blockText = displayBlock > 0
        ? juce::String(displayBlock) + " samples"
        : juce::String("--");

    const int lastNote = processor_.getLastMidiNote();
    juce::String lastNoteText = "--";
    if (lastNote >= 0) {
        lastNoteText = juce::MidiMessage::getMidiNoteName(lastNote, true, false, 3);
        lastNoteText += processor_.wasLastMidiNoteOn() ? " ON" : " OFF";
        if (processor_.wasLastMidiNoteOn())
            lastNoteText += " V" + juce::String(processor_.getLastMidiVelocity());
    }

    const float currentPeak = processor_.getLastOutputPeak();
    peakHold_ = std::max(currentPeak, peakHold_ * 0.90F);
    const float masterGain = masterVolumeSlider_.getValue();
    const juce::String line1 =
        engineText + " | SR " + rateText + " | BLOCK " + blockText + " | 64 VOICES";
    const juce::String line2 =
        "MIDI ON/OFF " +
        juce::String(static_cast<juce::int64>(processor_.getMidiNoteOnCount())) + "/" +
        juce::String(static_cast<juce::int64>(processor_.getMidiNoteOffCount())) +
        " | VK " +
        juce::String(static_cast<juce::int64>(processor_.getVirtualMidiEventsProcessed())) +
        "/" +
        juce::String(static_cast<juce::int64>(processor_.getVirtualMidiEventsEnqueued())) +
        " | LAST " + lastNoteText +
        " | RESET " +
        juce::String(static_cast<juce::int64>(processor_.getMidiResetCount()));
    const juce::String line3 =
        "OUTPUT " + formatPeakDb(peakHold_) +
        " | MASTER " + formatMasterGain(masterGain) +
        " | REJECT " +
        juce::String(static_cast<juce::int64>(processor_.getVirtualMidiRejectedCount())) +
        " | DROP " +
        juce::String(static_cast<int>(processor_.getVirtualMidiQueueOverflowCount()));

    lcdLabel_.setText(line1 + "\n" + line2 + "\n" + line3,
                      juce::dontSendNotification);
}

void PhysicalPianoAudioProcessorEditor::paint(juce::Graphics& graphics) {
    graphics.fillAll(juce::Colour(0xff17130f));
    graphics.setColour(juce::Colour(0xff9b5a22));
    graphics.drawRoundedRectangle(getLocalBounds().toFloat().reduced(7.0f), 8.0f, 1.5f);
    graphics.setColour(juce::Colour(0xffffa64d).withAlpha(0.10f));
    graphics.fillRoundedRectangle(getLocalBounds().toFloat().reduced(13.0f), 5.0f);
}

void PhysicalPianoAudioProcessorEditor::resized() {
    auto area = getLocalBounds().reduced(14);

    auto header = area.removeFromTop(26);
    titleLabel_.setBounds(header.removeFromLeft(300));
    polyphonyLabel_.setBounds(header);

    area.removeFromTop(5);
    auto controls = area.removeFromTop(38);
    masterVolumeLabel_.setBounds(controls.removeFromLeft(64));
    controls.removeFromLeft(5);
    masterVolumeSlider_.setBounds(controls.removeFromLeft(190).reduced(0, 2));
    controls.removeFromLeft(12);
    outputBitsLabel_.setBounds(controls.removeFromLeft(62));
    controls.removeFromLeft(5);
    outputBitsSelector_.setBounds(controls.removeFromLeft(112).reduced(0, 5));
    controls.removeFromLeft(10);
    midiResetButton_.setBounds(controls.removeFromLeft(108).reduced(0, 3));
    controls.removeFromLeft(8);
    audioSettingsButton_.setBounds(controls.removeFromLeft(122).reduced(0, 3));

    area.removeFromTop(5);
    lcdLabel_.setBounds(area.removeFromTop(57));

    area.removeFromTop(6);
    auto keyboardArea = area.reduced(2, 1);
    const int keyboardHeight = std::min(84, keyboardArea.getHeight());
    keyboardArea = keyboardArea.removeFromTop(keyboardHeight);
    keyboardComponent_.setKeyWidth(
        std::max(8.0F, static_cast<float>(keyboardArea.getWidth()) / 52.0F));
    keyboardComponent_.setBounds(keyboardArea);
}
