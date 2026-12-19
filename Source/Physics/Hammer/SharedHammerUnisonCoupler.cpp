#include "SharedHammerUnisonCoupler.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace physical_piano::physics::hammer {
namespace {

[[nodiscard]] bool positiveFinite(float value) noexcept {
    return std::isfinite(value) && value > 0.0F;
}

[[nodiscard]] bool nonNegativeFinite(float value) noexcept {
    return std::isfinite(value) && value >= 0.0F;
}

} // namespace

SharedHammerError SharedHammerUnisonCoupler::prepare(
    float hammerMassKg,
    float normalizedCompressionScaleM,
    std::span<physical_piano::physics::string::StringModalModel* const> strings,
    std::span<const StulovFeltConfiguration> feltConfigurations) noexcept {
    if (!positiveFinite(hammerMassKg)) {
        reset();
        return SharedHammerError::InvalidHammerMass;
    }
    if (!positiveFinite(normalizedCompressionScaleM)) {
        reset();
        return SharedHammerError::InvalidCompressionScale;
    }
    if (strings.empty() || strings.size() > maximumStringsPerCourse ||
        strings.size() != feltConfigurations.size()) {
        reset();
        return SharedHammerError::InvalidStringCount;
    }

    std::array<float, maximumStringsPerCourse> scales{};
    for (std::size_t index = 0U; index < strings.size(); ++index) {
        scales[index] = normalizedCompressionScaleM;
    }
    return prepare(
        hammerMassKg,
        0.0F,
        std::span<const float>(scales.data(), strings.size()),
        strings,
        feltConfigurations);
}

SharedHammerError SharedHammerUnisonCoupler::prepare(
    float hammerMassKg,
    float hammerCrownRadiusM,
    std::span<const float> compressionScalesM,
    std::span<physical_piano::physics::string::StringModalModel* const> strings,
    std::span<const StulovFeltConfiguration> feltConfigurations,
    bool enableEnergyDiagnostics,
    bool mirrorEquivalentStringStates) noexcept {
    reset();

    if (!positiveFinite(hammerMassKg)) {
        return SharedHammerError::InvalidHammerMass;
    }
    if (!nonNegativeFinite(hammerCrownRadiusM)) {
        return SharedHammerError::InvalidCrownRadius;
    }
    if (strings.empty() || strings.size() > maximumStringsPerCourse ||
        strings.size() != feltConfigurations.size() ||
        strings.size() != compressionScalesM.size()) {
        return SharedHammerError::InvalidStringCount;
    }

    const float sampleRate = strings.front() == nullptr
        ? 0.0F : strings.front()->getSampleRateHz();
    if (!positiveFinite(sampleRate)) {
        return SharedHammerError::StringNotPrepared;
    }

    for (std::size_t index = 0U; index < strings.size(); ++index) {
        if (!positiveFinite(compressionScalesM[index])) {
            reset();
            return SharedHammerError::InvalidCompressionScale;
        }
        if (strings[index] == nullptr) {
            reset();
            return SharedHammerError::InvalidStringPointer;
        }
        for (std::size_t previous = 0U; previous < index; ++previous) {
            if (strings[previous] == strings[index]) {
                reset();
                return SharedHammerError::InvalidStringPointer;
            }
        }
        if (!strings[index]->isPrepared() || !strings[index]->isFinite()) {
            reset();
            return SharedHammerError::StringNotPrepared;
        }

        const float candidateRate = strings[index]->getSampleRateHz();
        if (std::abs(candidateRate - sampleRate) >
            std::max(1.0e-6F, sampleRate * 1.0e-6F)) {
            reset();
            return SharedHammerError::SampleRateMismatch;
        }
        const auto feltError =
            feltModels_[index].prepare(feltConfigurations[index]);
        if (feltError != StulovFeltError::None) {
            reset();
            return SharedHammerError::FeltModelFailure;
        }

        strings_[index] = strings[index];
        compressionScalesM_[index] = compressionScalesM[index];
    }

    stringCount_ = strings.size();
    hammerMassKg_ = hammerMassKg;
    hammerCrownRadiusM_ = hammerCrownRadiusM;
    sampleRateHz_ = sampleRate;
    timeStepSeconds_ = 1.0F / sampleRate;
    if (!positiveFinite(timeStepSeconds_)) {
        reset();
        return SharedHammerError::NumericalFailure;
    }
    for (std::size_t index = 0U; index < stringCount_; ++index) {
        inverseCompressionScalesM_[index] =
            1.0F / compressionScalesM_[index];
        if (!positiveFinite(inverseCompressionScalesM_[index])) {
            reset();
            return SharedHammerError::InvalidCompressionScale;
        }
    }

    // The shortcut is deliberately conservative: only exact, zero-state
    // duplicates with identical felt/contact parameters may share one
    // modal transition. Any measured detuning or differing setup falls
    // back to the independent-string implementation.
    equivalentStringFastPath_ = !enableEnergyDiagnostics && stringCount_ > 1U;
    const auto sameFeltConfiguration = [](
        const StulovFeltConfiguration& left,
        const StulovFeltConfiguration& right) noexcept {
        return left.forceScaleN == right.forceScaleN &&
            left.compressionExponent == right.compressionExponent &&
            left.relaxationTimeSeconds == right.relaxationTimeSeconds &&
            left.hysteresisRatio == right.hysteresisRatio &&
            left.compressionPowerTable == right.compressionPowerTable;
    };
    if (equivalentStringFastPath_) {
        for (std::size_t index = 1U; index < stringCount_; ++index) {
            if (compressionScalesM_[index] != compressionScalesM_[0] ||
                !strings_[index]->hasSamePreparedConfigurationAndState(*strings_[0]) ||
                !sameFeltConfiguration(feltConfigurations[index], feltConfigurations[0])) {
                equivalentStringFastPath_ = false;
                break;
            }
        }
    }

    prepared_ = true;
    active_ = false;
    energyDiagnosticsEnabled_ = enableEnergyDiagnostics;
    mirrorEquivalentStringStates_ = mirrorEquivalentStringStates;
    return SharedHammerError::None;
}

bool SharedHammerUnisonCoupler::rebindEquivalentStrings(
    std::span<physical_piano::physics::string::StringModalModel* const> strings) noexcept {
    if (!prepared_ || strings.empty() || strings.size() != stringCount_) {
        return false;
    }

    for (std::size_t index = 0U; index < strings.size(); ++index) {
        const auto* candidate = strings[index];
        const auto* templateModel = strings_[index];
        if (candidate == nullptr || templateModel == nullptr ||
            candidate == templateModel || !candidate->isPrepared() ||
            candidate->getActiveModeCount() != templateModel->getActiveModeCount() ||
            std::abs(candidate->getSampleRateHz() - sampleRateHz_) >
                std::max(1.0e-6F, sampleRateHz_ * 1.0e-6F)) {
            return false;
        }
        for (std::size_t previous = 0U; previous < index; ++previous) {
            if (strings[previous] == candidate) {
                return false;
            }
        }
    }

    // Coefficients and zero-state initialization are copied from the exact
    // immutable NoteTemplate. Only pointer ownership changes for this voice.
    for (std::size_t index = 0U; index < strings.size(); ++index) {
        strings_[index] = strings[index];
    }
    active_ = false;
    return true;
}

SharedHammerError SharedHammerUnisonCoupler::trigger(
    float initialHammerVelocityMPerSecond) noexcept {
    if (!prepared_) {
        return SharedHammerError::StringNotPrepared;
    }
    if (!positiveFinite(initialHammerVelocityMPerSecond)) {
        return SharedHammerError::InvalidInitialVelocity;
    }

    for (std::size_t index = 0U; index < stringCount_; ++index) {
        feltModels_[index].resetState();
    }

    hammerPositionM_ = 0.0F;
    hammerVelocityMPerSecond_ = initialHammerVelocityMPerSecond;
    initialHammerKineticEnergyJ_ = energyDiagnosticsEnabled_
        ? 0.5F * hammerMassKg_ *
            initialHammerVelocityMPerSecond * initialHammerVelocityMPerSecond
        : 0.0F;
    initialStringEnergyJ_ = 0.0F;
    initialFeltEnergyJ_ = 0.0F;

    for (std::size_t index = 0U; index < stringCount_; ++index) {
        if (!energyDiagnosticsEnabled_) {
            continue;
        }
        initialStringEnergyJ_ += strings_[index]->getStoredEnergyJ();
        const float initialCompression = normalizedCompression(
            index, hammerPositionM_,
            strings_[index]->getObservationDisplacementM());
        const auto initialFelt = feltModels_[index].evaluate(
            initialCompression, true);
        if (!initialFelt) {
            hammerPositionM_ = 0.0F;
            hammerVelocityMPerSecond_ = 0.0F;
            initialHammerKineticEnergyJ_ = 0.0F;
            initialStringEnergyJ_ = 0.0F;
            initialFeltEnergyJ_ = 0.0F;
            return SharedHammerError::FeltModelFailure;
        }
        initialFeltEnergyJ_ +=
            initialFelt.storedFreeEnergyPerNormalizedUnit *
            compressionScalesM_[index];
    }

    if (energyDiagnosticsEnabled_ &&
        (!std::isfinite(initialHammerKineticEnergyJ_) ||
         !nonNegativeFinite(initialStringEnergyJ_) ||
         !nonNegativeFinite(initialFeltEnergyJ_))) {
        hammerPositionM_ = 0.0F;
        hammerVelocityMPerSecond_ = 0.0F;
        initialHammerKineticEnergyJ_ = 0.0F;
        initialStringEnergyJ_ = 0.0F;
        initialFeltEnergyJ_ = 0.0F;
        return SharedHammerError::NumericalFailure;
    }

    dissipatedEnergyJ_ = 0.0F;
    active_ = true;
    return SharedHammerError::None;
}

void SharedHammerUnisonCoupler::reset() noexcept {
    strings_.fill(nullptr);
    for (auto& felt : feltModels_) {
        felt.reset();
    }
    compressionScalesM_.fill(0.0F);
    inverseCompressionScalesM_.fill(0.0F);
    stringCount_ = 0U;
    hammerMassKg_ = 0.0F;
    hammerCrownRadiusM_ = 0.0F;
    sampleRateHz_ = 0.0F;
    timeStepSeconds_ = 0.0F;
    hammerPositionM_ = 0.0F;
    hammerVelocityMPerSecond_ = 0.0F;
    initialHammerKineticEnergyJ_ = 0.0F;
    initialStringEnergyJ_ = 0.0F;
    initialFeltEnergyJ_ = 0.0F;
    dissipatedEnergyJ_ = 0.0F;
    prepared_ = false;
    active_ = false;
    energyDiagnosticsEnabled_ = true;
    equivalentStringFastPath_ = false;
    mirrorEquivalentStringStates_ = true;
}

SharedHammerSample SharedHammerUnisonCoupler::processSample() noexcept {
    if (!prepared_) {
        return {SharedHammerError::StringNotPrepared};
    }
    if (!active_) {
        return {SharedHammerError::Inactive};
    }

    const float timeStep = timeStepSeconds_;
    std::array<float, maximumStringsPerCourse> compressionStart{};
    std::array<float, maximumStringsPerCourse> forceN{};
    std::array<float, maximumStringsPerCourse> contactHalfWidthsM{};
    std::array<float, maximumStringsPerCourse> initialDissipationRate{};
    std::array<physical_piano::physics::string::StringModalSample,
               maximumStringsPerCourse> stringSamples{};

    float totalForce = 0.0F;
    std::size_t activeContacts = 0U;
    const bool collapsedEquivalentCourse =
        equivalentStringFastPath_ && !mirrorEquivalentStringStates_;

    for (std::size_t index = 0U; index < stringCount_; ++index) {
        if (collapsedEquivalentCourse && index > 0U) {
            compressionStart[index] = compressionStart[0];
            forceN[index] = forceN[0];
            contactHalfWidthsM[index] = contactHalfWidthsM[0];
            initialDissipationRate[index] = initialDissipationRate[0];
            totalForce += forceN[0];
            if (forceN[0] > 0.0F) {
                ++activeContacts;
            }
            continue;
        }

        const float stringDisplacement =
            strings_[index]->getObservationDisplacementM();
        if (!std::isfinite(stringDisplacement)) {
            active_ = false;
            return {SharedHammerError::NumericalFailure};
        }

        const float indentation =
            std::max(0.0F, hammerPositionM_ - stringDisplacement);
        if (!nonNegativeFinite(indentation)) {
            active_ = false;
            return {SharedHammerError::NumericalFailure};
        }

        compressionStart[index] =
            indentation * inverseCompressionScalesM_[index];
        if (!nonNegativeFinite(compressionStart[index])) {
            active_ = false;
            return {SharedHammerError::NumericalFailure};
        }

        if (hammerCrownRadiusM_ > 0.0F) {
            const auto crownError = HammerCrownModel::contactHalfWidth(
                hammerCrownRadiusM_, indentation, contactHalfWidthsM[index]);
            if (crownError != HammerCrownError::None) {
                active_ = false;
                return {SharedHammerError::NumericalFailure};
            }
        }

        const auto evaluation = feltModels_[index].evaluate(
            compressionStart[index], energyDiagnosticsEnabled_);
        if (!evaluation) {
            active_ = false;
            return {SharedHammerError::FeltModelFailure};
        }

        forceN[index] = evaluation.contactForceN;
        initialDissipationRate[index] =
            evaluation.dissipationRatePerNormalizedUnitW;
        totalForce += forceN[index];
        if (forceN[index] > 0.0F) {
            ++activeContacts;
        }
    }

    if (!nonNegativeFinite(totalForce)) {
        active_ = false;
        return {SharedHammerError::NumericalFailure};
    }

    if (equivalentStringFastPath_) {
        stringSamples[0] = strings_[0]->processSample(
            forceN[0], contactHalfWidthsM[0], false, false);
        if (!stringSamples[0]) {
            active_ = false;
            return {SharedHammerError::StringModelFailure};
        }
        for (std::size_t index = 1U; index < stringCount_; ++index) {
            if (mirrorEquivalentStringStates_ &&
                !strings_[index]->copyStateFromKnownEquivalent(*strings_[0])) {
                active_ = false;
                return {SharedHammerError::StringModelFailure};
            }
            stringSamples[index] = stringSamples[0];
        }
    } else {
        for (std::size_t index = 0U; index < stringCount_; ++index) {
            stringSamples[index] = strings_[index]->processSample(
                forceN[index],
                contactHalfWidthsM[index],
                energyDiagnosticsEnabled_,
                energyDiagnosticsEnabled_);
            if (!stringSamples[index]) {
                active_ = false;
                return {SharedHammerError::StringModelFailure};
            }
        }
    }

    const float acceleration = -totalForce / hammerMassKg_;
    const float newHammerPosition =
        hammerPositionM_ +
        hammerVelocityMPerSecond_ * timeStep +
        0.5F * acceleration * timeStep * timeStep;
    const float newHammerVelocity =
        hammerVelocityMPerSecond_ + acceleration * timeStep;

    if (!std::isfinite(acceleration) ||
        !std::isfinite(newHammerPosition) ||
        !std::isfinite(newHammerVelocity)) {
        active_ = false;
        return {SharedHammerError::NumericalFailure};
    }

    float incrementalDissipation = 0.0F;
    float endFeltFreeEnergy = 0.0F;
    for (std::size_t index = 0U; index < stringCount_; ++index) {
        if (collapsedEquivalentCourse && index > 0U) {
            continue;
        }
        const float compressionEnd = normalizedCompression(
            index, newHammerPosition, stringSamples[index].displacementM);
        if (!nonNegativeFinite(compressionEnd)) {
            active_ = false;
            return {SharedHammerError::NumericalFailure};
        }

        const auto advanceError = feltModels_[index].advance(
            compressionStart[index], compressionEnd, timeStep);
        if (advanceError != StulovFeltError::None) {
            active_ = false;
            return {SharedHammerError::FeltModelFailure};
        }

        if (energyDiagnosticsEnabled_) {
            const auto endEvaluation = feltModels_[index].evaluate(
                compressionEnd, true);
            if (!endEvaluation) {
                active_ = false;
                return {SharedHammerError::FeltModelFailure};
            }

            incrementalDissipation += 0.5F *
                (initialDissipationRate[index] +
                 endEvaluation.dissipationRatePerNormalizedUnitW) *
                compressionScalesM_[index] * timeStep;
            endFeltFreeEnergy +=
                endEvaluation.storedFreeEnergyPerNormalizedUnit *
                compressionScalesM_[index];
        }
    }

    if (energyDiagnosticsEnabled_ &&
        !nonNegativeFinite(incrementalDissipation)) {
        active_ = false;
        return {SharedHammerError::NumericalFailure};
    }

    hammerPositionM_ = newHammerPosition;
    hammerVelocityMPerSecond_ = newHammerVelocity;
    if (energyDiagnosticsEnabled_) {
        dissipatedEnergyJ_ += incrementalDissipation;
        if (!std::isfinite(dissipatedEnergyJ_)) {
            active_ = false;
            return {SharedHammerError::NumericalFailure};
        }
    }

    if (hammerPositionM_ <= 0.0F && hammerVelocityMPerSecond_ <= 0.0F &&
        totalForce == 0.0F) {
        active_ = false;
    }

    SharedHammerSample result;
    result.hammerPositionM = hammerPositionM_;
    result.hammerVelocityMPerSecond = hammerVelocityMPerSecond_;
    result.hammerAccelerationMPerSecondSquared = acceleration;
    result.totalContactForceN = totalForce;
    result.dissipatedEnergyJ = dissipatedEnergyJ_;
    result.stringCount = stringCount_;
    result.activeContactCount = activeContacts;
    result.stringContactForcesN = forceN;
    result.stringContactHalfWidthsM = contactHalfWidthsM;
    for (std::size_t index = 0U; index < stringCount_; ++index) {
        result.stringObservationVelocitiesMPerSecond[index] =
            stringSamples[index].velocityMPerSecond;
    }

    result.energyDiagnosticsAvailable = energyDiagnosticsEnabled_;
    if (energyDiagnosticsEnabled_) {
        result.storedMechanicalEnergyJ =
            0.5F * hammerMassKg_ * hammerVelocityMPerSecond_ *
            hammerVelocityMPerSecond_ + endFeltFreeEnergy;
        for (std::size_t index = 0U; index < stringCount_; ++index) {
            result.storedMechanicalEnergyJ += stringSamples[index].storedEnergyJ;
        }
        result.energyBalanceResidualJ =
            initialHammerKineticEnergyJ_ + initialStringEnergyJ_ +
            initialFeltEnergyJ_ -
            (result.storedMechanicalEnergyJ + dissipatedEnergyJ_);
    }

    if (energyDiagnosticsEnabled_ &&
        (!std::isfinite(result.storedMechanicalEnergyJ) ||
         !nonNegativeFinite(result.dissipatedEnergyJ) ||
         !std::isfinite(result.energyBalanceResidualJ))) {
        active_ = false;
        return {SharedHammerError::NumericalFailure};
    }

    return result;
}

bool SharedHammerUnisonCoupler::isPrepared() const noexcept {
    return prepared_;
}

bool SharedHammerUnisonCoupler::isActive() const noexcept {
    return active_;
}

bool SharedHammerUnisonCoupler::usesEquivalentStringFastPath() const noexcept {
    return prepared_ && equivalentStringFastPath_;
}

std::size_t SharedHammerUnisonCoupler::getStringCount() const noexcept {
    return stringCount_;
}

float SharedHammerUnisonCoupler::getHammerPositionM() const noexcept {
    return hammerPositionM_;
}

float SharedHammerUnisonCoupler::getHammerVelocityMPerSecond() const noexcept {
    return hammerVelocityMPerSecond_;
}

float SharedHammerUnisonCoupler::getHammerCrownRadiusM() const noexcept {
    return hammerCrownRadiusM_;
}

float SharedHammerUnisonCoupler::getDissipatedEnergyJ() const noexcept {
    return dissipatedEnergyJ_;
}

bool SharedHammerUnisonCoupler::isFinite() const noexcept {
    if (!prepared_ || !positiveFinite(hammerMassKg_) ||
        !nonNegativeFinite(hammerCrownRadiusM_) ||
        !positiveFinite(sampleRateHz_) ||
        !positiveFinite(timeStepSeconds_) ||
        !std::isfinite(hammerPositionM_) ||
        !std::isfinite(hammerVelocityMPerSecond_) ||
        !nonNegativeFinite(dissipatedEnergyJ_) ||
        stringCount_ == 0U || stringCount_ > maximumStringsPerCourse) {
        return false;
    }

    for (std::size_t index = 0U; index < stringCount_; ++index) {
        if (strings_[index] == nullptr ||
            !positiveFinite(compressionScalesM_[index]) ||
            !positiveFinite(inverseCompressionScalesM_[index]) ||
            !strings_[index]->isFinite() ||
            !feltModels_[index].isFinite()) {
            return false;
        }
    }
    return std::isfinite(calculateStoredMechanicalEnergyJ());
}

float SharedHammerUnisonCoupler::normalizedCompression(
    std::size_t stringIndex,
    float hammerPositionM,
    float stringDisplacementM) const noexcept {
    if (stringIndex >= stringCount_ ||
        !std::isfinite(hammerPositionM) ||
        !std::isfinite(stringDisplacementM) ||
        !positiveFinite(compressionScalesM_[stringIndex])) {
        return std::numeric_limits<float>::quiet_NaN();
    }

    const float indentation =
        std::max(0.0F, hammerPositionM - stringDisplacementM);
    return indentation * inverseCompressionScalesM_[stringIndex];
}

float SharedHammerUnisonCoupler::calculateStoredMechanicalEnergyJ() const noexcept {
    float energy = 0.5F * hammerMassKg_ *
        hammerVelocityMPerSecond_ * hammerVelocityMPerSecond_;

    if (equivalentStringFastPath_) {
        const float compression = normalizedCompression(
            0U, hammerPositionM_,
            strings_[0]->getObservationDisplacementM());
        const auto feltEnergy = feltModels_[0].evaluate(compression);
        if (!feltEnergy) {
            return std::numeric_limits<float>::quiet_NaN();
        }
        const float representativeEnergy = strings_[0]->getStoredEnergyJ() +
            feltEnergy.storedFreeEnergyPerNormalizedUnit * compressionScalesM_[0];
        return energy + static_cast<float>(stringCount_) * representativeEnergy;
    }

    for (std::size_t index = 0U; index < stringCount_; ++index) {
        energy += strings_[index]->getStoredEnergyJ();
        const float compression = normalizedCompression(
            index, hammerPositionM_,
            strings_[index]->getObservationDisplacementM());
        const auto feltEnergy = feltModels_[index].evaluate(compression);
        if (!feltEnergy) {
            return std::numeric_limits<float>::quiet_NaN();
        }
        energy += feltEnergy.storedFreeEnergyPerNormalizedUnit *
                  compressionScalesM_[index];
    }
    return energy;
}

} // namespace physical_piano::physics::hammer
