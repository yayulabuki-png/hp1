#include "PianoVoiceEngine.h"
#include "../Physics/Hammer/StulovFeltCalibration.h"
#include "../Physics/String/StringPhysicalParameters.h"
#include <algorithm>
#include <cmath>
#include <new>
#include <span>
namespace physical_piano::audio {
namespace {
[[nodiscard]] bool positiveFinite(double value) noexcept {
    return std::isfinite(value) && value > 0.0;
}
}

bool PianoVoiceEngine::isSupportedSampleRate(double sampleRateHz) noexcept {
    return std::any_of(
        supportedSampleRatesHz.begin(), supportedSampleRatesHz.end(),
        [sampleRateHz](double candidate) {
            return std::abs(sampleRateHz - candidate) < 0.5;
        });
}
PianoVoiceEngineError PianoVoiceEngine::prepare(double sampleRateHz,
    std::size_t requestedModeCount,
    std::size_t requestedPolyphony) noexcept {
    reset();
    prepared_ = false;
    preparedNoteCount_ = 0U;
    sampleRateHz_ = 0.0F;
    damperAmplitudePerSample_ = 0.0F;
    requestedModeCount_ = 0U;
    maximumReleaseSamples_ = 0U;
    if (!positiveFinite(sampleRateHz) || !isSupportedSampleRate(sampleRateHz))
        return PianoVoiceEngineError::InvalidSampleRate;
    if (requestedModeCount == 0U ||
        requestedModeCount > physics::string::StringModalModel::maximumModeCount)
        return PianoVoiceEngineError::InvalidModeCount;
    bool validPolyphony = false;
    for (const auto option : polyphonyOptions)
        validPolyphony = validPolyphony || requestedPolyphony == option;
    if (!validPolyphony) return PianoVoiceEngineError::InvalidPolyphony;

    // [RT-SAFETY] This is the sole allocation for the note templates and voice
    // pool. prepare() runs outside processBlock(); no allocation is performed
    // by noteOn(), noteOff(), processSample(), or any callback path.
    storage_.reset(new (std::nothrow) Storage{});
    if (!storage_) return PianoVoiceEngineError::StorageAllocationFailed;
    const auto clearTemplates = [this]() noexcept {
        for (auto& noteTemplate : storage_->noteTemplates)
            noteTemplate = NoteTemplate{};
    };

    const auto scale = calibration::PianoScale::estoniaParlour();
    for (const auto& key : scale) {
        const auto* inharmonicity =
            calibration::PianoScale::findWilleyByMidiNote(key.midiNote);
        const auto feltProfile =
            physics::hammer::StulovFeltCalibration::forMidiNote(key.midiNote);
        if (inharmonicity == nullptr || !feltProfile || key.stringsPerNote == 0U) {
            clearTemplates();
            return PianoVoiceEngineError::ReferenceDataUnavailable;
        }
        if (key.stringsPerNote > maximumStringsPerCourse) {
            clearTemplates();
            return PianoVoiceEngineError::UnsupportedStringCount;
        }
        auto& noteTemplate = storage_->noteTemplates[static_cast<std::size_t>(
            key.midiNote - calibration::PianoScale::firstMidiNote)];
        noteTemplate.crownRadiusM = static_cast<float>(feltProfile->hammerCrownRadiusM);
        noteTemplate.stringCount = key.stringsPerNote;
        if (!noteTemplate.feltPowerTable.prepare(
                static_cast<float>(feltProfile->compressionExponent))) {
            clearTemplates();
            return PianoVoiceEngineError::ReferenceDataUnavailable;
        }
        const float strikeRatio = static_cast<float>(
            key.hammerStrikeDistanceFromNearEndM / key.speakingLengthM);
        const physics::string::StringModalConfiguration configuration{
            sampleRateHz, requestedModeCount, inharmonicity->averageB,
            0.0, 0.0, static_cast<double>(strikeRatio), 0.5
        };
        for (std::size_t i = 0U; i < noteTemplate.stringCount; ++i) {
            const auto parameters =
                physics::string::StringPhysicalParameters::fromNominalCourseRecord(
                    key, static_cast<std::uint8_t>(i));
            if (!parameters) {
                clearTemplates();
                return PianoVoiceEngineError::ReferenceDataUnavailable;
            }
            auto& model = noteTemplate.strings[i];
            physics::string::StringModalError modelError{};
            if (parameters->construction ==
                physics::string::StringConstruction::PlainSteel) {
                // Bensa's empirical loss prior is only used for plain strings.
                modelError = model.prepareWithBensaLossPrior(*parameters, configuration);
            } else {
                // Wound-string loss is unknown: zero modal loss is a neutral
                // prototype placeholder, not a claim of lossless wire.
                modelError = model.prepare(*parameters, configuration);
            }
            if (modelError != physics::string::StringModalError::None) {
                clearTemplates();
                return PianoVoiceEngineError::StringModelPreparationFailed;
            }
            noteTemplate.feltConfigurations[i] = {
                feltProfile->forceScaleN, feltProfile->compressionExponent,
                feltProfile->relaxationTimeSeconds, feltProfile->hysteresisRatio,
                &noteTemplate.feltPowerTable
            };
            noteTemplate.compressionScalesM[i] = static_cast<float>(feltProfile->stringDiameterM);
        }

        std::array<physics::string::StringModalModel*, maximumStringsPerCourse>
            templateStringPointers{};
        for (std::size_t i = 0U; i < noteTemplate.stringCount; ++i) {
            templateStringPointers[i] = &noteTemplate.strings[i];
        }
        const auto hammerError = noteTemplate.hammerPrototype.prepare(
            prototypeHammerMassKg, noteTemplate.crownRadiusM,
            std::span<const float>(noteTemplate.compressionScalesM.data(), noteTemplate.stringCount),
            std::span<physics::string::StringModalModel* const>(
                templateStringPointers.data(), noteTemplate.stringCount),
            std::span<const physics::hammer::StulovFeltConfiguration>(
                noteTemplate.feltConfigurations.data(), noteTemplate.stringCount),
            false,
            false);
        if (hammerError != physics::hammer::SharedHammerError::None) {
            clearTemplates();
            return PianoVoiceEngineError::HammerPreparationFailed;
        }

        noteTemplate.prepared = true;
        ++preparedNoteCount_;
    }
    if (preparedNoteCount_ != calibration::PianoScale::keyCount) {
        clearTemplates();
        preparedNoteCount_ = 0U;
        return PianoVoiceEngineError::ReferenceDataUnavailable;
    }
    sampleRateHz_ = static_cast<float>(sampleRateHz);
    requestedModeCount_ = requestedModeCount;
    damperAmplitudePerSample_ =
        std::exp(-1.0F / (sampleRateHz_ * damperTimeConstantSeconds));
    maximumReleaseSamples_ = static_cast<std::size_t>(
        std::ceil(sampleRateHz_ * damperTimeConstantSeconds * 8.0F));
    if (!positiveFinite(damperAmplitudePerSample_) ||
        damperAmplitudePerSample_ >= 1.0F || maximumReleaseSamples_ == 0U) {
        clearTemplates();
        preparedNoteCount_ = 0U;
        sampleRateHz_ = 0.0F;
        return PianoVoiceEngineError::InvalidSampleRate;
    }
    activePolyphony_ = requestedPolyphony;
    prepared_ = true;
    return PianoVoiceEngineError::None;
}
void PianoVoiceEngine::reset() noexcept {
    if (storage_)
        for (auto& voice : storage_->voices) clearVoice(voice);
    sustainPedalDown_ = false;
    startOrderCounter_ = 0U;
}
bool PianoVoiceEngine::setPolyphony(std::size_t requestedPolyphony) noexcept {
    return prepared_ && requestedPolyphony == defaultPolyphony &&
        activePolyphony_ == defaultPolyphony;
}
std::size_t PianoVoiceEngine::getPolyphony() const noexcept {
    return activePolyphony_;
}
PianoVoiceEngineError PianoVoiceEngine::noteOn(int midiNote, int velocity) noexcept {
    if (!prepared_) return PianoVoiceEngineError::EngineNotPrepared;
    if (midiNote < calibration::PianoScale::firstMidiNote ||
        midiNote > calibration::PianoScale::lastMidiNote)
        return PianoVoiceEngineError::InvalidMidiNote;
    if (velocity < 1 || velocity > 127) return PianoVoiceEngineError::InvalidVelocity;
    const auto index = static_cast<std::size_t>(
        midiNote - calibration::PianoScale::firstMidiNote);
    const auto& noteTemplate = storage_->noteTemplates[index];
    if (!noteTemplate.prepared || noteTemplate.stringCount == 0U)
        return PianoVoiceEngineError::ReferenceDataUnavailable;
    auto* voice = acquireVoice();
    if (voice == nullptr) return PianoVoiceEngineError::HammerPreparationFailed;
    // The prepared note templates are immutable and retain zero modal state.
    // Copying a template therefore gives this voice a clean initial state.
    // The hammer's prepare() resets its previous contact/felt state itself, so
    // clearing the old voice and resetting every copied modal array here would
    // only repeat work on the real-time MIDI event path.
    voice->stringCount = noteTemplate.stringCount;
    voice->feltConfigurations = noteTemplate.feltConfigurations;
    voice->compressionScalesM = noteTemplate.compressionScalesM;
    for (std::size_t i = 0U; i < voice->stringCount; ++i) {
        voice->strings[i] = noteTemplate.strings[i];
        voice->stringPointers[i] = &voice->strings[i];
    }
    const auto hammerError = voice->hammer.prepare(
        prototypeHammerMassKg, noteTemplate.crownRadiusM,
        std::span<const float>(voice->compressionScalesM.data(), voice->stringCount),
        std::span<physics::string::StringModalModel* const>(
            voice->stringPointers.data(), voice->stringCount),
        std::span<const physics::hammer::StulovFeltConfiguration>(
            voice->feltConfigurations.data(), voice->stringCount),
        false,
        false);
    if (hammerError != physics::hammer::SharedHammerError::None) {
        clearVoice(*voice);
        return PianoVoiceEngineError::HammerPreparationFailed;
    }
    const float hammerVelocity =
        prototypeMaximumHammerVelocityMPerSecond *
        (static_cast<float>(velocity) / 127.0F);
    if (voice->hammer.trigger(hammerVelocity) !=
        physics::hammer::SharedHammerError::None) {
        clearVoice(*voice);
        return PianoVoiceEngineError::HammerPreparationFailed;
    }
    voice->midiNote = midiNote;
    voice->startOrder = ++startOrderCounter_;
    voice->active = true;
    voice->keyDown = true;
    voice->damperEngaged = false;
    voice->releaseSamples = 0U;
    return PianoVoiceEngineError::None;
}
void PianoVoiceEngine::noteOff(int midiNote) noexcept {
    if (!storage_) return;
    Voice* mostRecent = nullptr;
    for (std::size_t i = 0U; i < activePolyphony_; ++i) {
        auto& voice = storage_->voices[i];
        if (voice.active && voice.keyDown && voice.midiNote == midiNote &&
            (mostRecent == nullptr || voice.startOrder > mostRecent->startOrder))
            mostRecent = &voice;
    }
    if (mostRecent == nullptr) return;
    mostRecent->keyDown = false;
    if (!sustainPedalDown_) beginDamperRelease(*mostRecent);
}
void PianoVoiceEngine::setSustainPedal(bool down) noexcept {
    if (sustainPedalDown_ == down) return;
    sustainPedalDown_ = down;
    if (!sustainPedalDown_ && storage_) {
        for (std::size_t i = 0U; i < activePolyphony_; ++i) {
            auto& voice = storage_->voices[i];
            if (voice.active && !voice.keyDown) beginDamperRelease(voice);
        }
    }
}
float PianoVoiceEngine::processSample() noexcept {
    if (!prepared_ || !storage_) return 0.0F;
    float mixedVelocity = 0.0F;
    for (std::size_t voiceIndex = 0U; voiceIndex < activePolyphony_; ++voiceIndex) {
        auto& voice = storage_->voices[voiceIndex];
        if (!voice.active) continue;

        float courseVelocity = 0.0F;
        if (voice.hammer.isActive()) {
            const auto hammerSample = voice.hammer.processSample();
            if (!hammerSample) {
                clearVoice(voice);
                continue;
            }
            for (std::size_t i = 0U; i < voice.stringCount; ++i) {
                courseVelocity +=
                    hammerSample.stringObservationVelocitiesMPerSecond[i];
            }
        } else {
            bool failed = false;
            if (voice.hammer.usesEquivalentStringFastPath()) {
                const auto stringSample =
                    voice.strings[0].processSample(0.0F, 0.0F, false, false);
                if (!stringSample) {
                    failed = true;
                } else {
                    for (std::size_t i = 0U; i < voice.stringCount; ++i) {
                        courseVelocity += stringSample.velocityMPerSecond;
                    }
                }
            } else {
                for (std::size_t i = 0U; i < voice.stringCount; ++i) {
                    const auto stringSample =
                        voice.strings[i].processSample(0.0F, 0.0F, false, false);
                    if (!stringSample) {
                        failed = true;
                        break;
                    }
                    courseVelocity += stringSample.velocityMPerSecond;
                }
            }
            if (failed) {
                clearVoice(voice);
                continue;
            }
        }

        if (voice.damperEngaged) {
            bool failed = false;
            if (voice.hammer.usesEquivalentStringFastPath()) {
                failed = voice.strings[0].scaleState(damperAmplitudePerSample_) !=
                    physics::string::StringModalError::None;
            } else {
                for (std::size_t i = 0U; i < voice.stringCount; ++i) {
                    if (voice.strings[i].scaleState(damperAmplitudePerSample_) !=
                        physics::string::StringModalError::None) {
                        failed = true;
                        break;
                    }
                }
            }
            if (failed) {
                clearVoice(voice);
                continue;
            }
            courseVelocity *= damperAmplitudePerSample_;
            ++voice.releaseSamples;
            if (voice.releaseSamples >= maximumReleaseSamples_) {
                clearVoice(voice);
                continue;
            }
        }

        courseVelocity /= static_cast<float>(voice.stringCount);
        if (!std::isfinite(courseVelocity)) {
            clearVoice(voice);
            continue;
        }
        mixedVelocity += courseVelocity;
    }
    if (!std::isfinite(mixedVelocity)) {
        reset();
        return 0.0F;
    }
    return std::clamp(mixedVelocity * stringVelocityToAudioGain, -0.98F, 0.98F);
}
bool PianoVoiceEngine::isPrepared() const noexcept {
    return prepared_ && storage_ != nullptr &&
           preparedNoteCount_ == calibration::PianoScale::keyCount &&
           positiveFinite(sampleRateHz_);
}
bool PianoVoiceEngine::isFinite() const noexcept {
    if (!isPrepared() || !storage_ ||
        !positiveFinite(damperAmplitudePerSample_) ||
        damperAmplitudePerSample_ >= 1.0F) return false;
    for (std::size_t voiceIndex = 0U; voiceIndex < activePolyphony_; ++voiceIndex) {
        const auto& voice = storage_->voices[voiceIndex];
        if (!voice.active) continue;
        if (voice.stringCount == 0U || voice.stringCount > maximumStringsPerCourse ||
            !voice.hammer.isFinite()) return false;
        for (std::size_t i = 0U; i < voice.stringCount; ++i)
            if (!voice.strings[i].isFinite()) return false;
    }
    return true;
}
float PianoVoiceEngine::getSampleRateHz() const noexcept { return sampleRateHz_; }
std::size_t PianoVoiceEngine::getPreparedNoteCount() const noexcept { return preparedNoteCount_; }
std::size_t PianoVoiceEngine::getActiveVoiceCount() const noexcept {
    if (!storage_) return 0U;
    std::size_t count = 0U;
    for (std::size_t i = 0U; i < activePolyphony_; ++i)
        count += storage_->voices[i].active ? 1U : 0U;
    return count;
}
PianoVoiceEngine::Voice* PianoVoiceEngine::acquireVoice() noexcept {
    if (!storage_) return nullptr;
    for (std::size_t i = 0U; i < activePolyphony_; ++i)
        if (!storage_->voices[i].active) return &storage_->voices[i];
    Voice* candidate = nullptr;
    for (std::size_t i = 0U; i < activePolyphony_; ++i) {
        auto& voice = storage_->voices[i];
        if (voice.damperEngaged &&
            (candidate == nullptr || voice.startOrder < candidate->startOrder))
            candidate = &voice;
    }
    if (candidate != nullptr) return candidate;
    for (std::size_t i = 0U; i < activePolyphony_; ++i) {
        auto& voice = storage_->voices[i];
        if (!voice.keyDown &&
            (candidate == nullptr || voice.startOrder < candidate->startOrder))
            candidate = &voice;
    }
    if (candidate != nullptr) return candidate;
    for (std::size_t i = 0U; i < activePolyphony_; ++i) {
        auto& voice = storage_->voices[i];
        if (candidate == nullptr || voice.startOrder < candidate->startOrder)
            candidate = &voice;
    }
    return candidate;
}
void PianoVoiceEngine::clearVoice(Voice& voice) noexcept {
    voice.hammer.reset();
    for (auto& model : voice.strings) model.reset();
    voice.stringPointers.fill(nullptr);
    voice.feltConfigurations = {};
    voice.compressionScalesM.fill(0.0F);
    voice.startOrder = 0U;
    voice.stringCount = 0U;
    voice.releaseSamples = 0U;
    voice.midiNote = -1;
    voice.active = false;
    voice.keyDown = false;
    voice.damperEngaged = false;
}
void PianoVoiceEngine::beginDamperRelease(Voice& voice) noexcept {
    if (!voice.active || voice.damperEngaged) return;
    voice.damperEngaged = true;
    voice.releaseSamples = 0U;
}
} // namespace physical_piano::audio
