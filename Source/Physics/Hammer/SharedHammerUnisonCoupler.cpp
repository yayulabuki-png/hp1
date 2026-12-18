#include "SharedHammerUnisonCoupler.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace physical_piano::physics::hammer {
namespace {

[[nodiscard]] bool positiveFinite(double value) noexcept {
    return std::isfinite(value) && value > 0.0;
}

[[nodiscard]] bool nonNegativeFinite(double value) noexcept {
    return std::isfinite(value) && value >= 0.0;
}

} // namespace

SharedHammerError SharedHammerUnisonCoupler::prepare(
    double hammerMassKg,
    double normalizedCompressionScaleM,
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

    std::array<double, maximumStringsPerCourse> scales{};
    for (std::size_t index = 0U; index < strings.size(); ++index) {
        scales[index] = normalizedCompressionScaleM;
    }
    return prepare(
        hammerMassKg,
        0.0,
        std::span<const double>(scales.data(), strings.size()),
        strings,
        feltConfigurations);
}

SharedHammerError SharedHammerUnisonCoupler::prepare(
    double hammerMassKg,
    double hammerCrownRadiusM,
    std::span<const double> compressionScalesM,
    std::span<physical_piano::physics::string::StringModalModel* const> strings,
    std::span<const StulovFeltConfiguration> feltConfigurations,
    bool enableEnergyDiagnostics) noexcept {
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

    const double sampleRate = strings.front() == nullptr
        ? 0.0 : strings.front()->getSampleRateHz();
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

        const double candidateRate = strings[index]->getSampleRateHz();
        if (std::abs(candidateRate - sampleRate) >
            std::max(1.0e-9, sampleRate * 1.0e-12)) {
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
    prepared_ = true;
    active_ = false;
    energyDiagnosticsEnabled_ = enableEnergyDiagnostics;
    return SharedHammerError::None;
}

SharedHammerError SharedHammerUnisonCoupler::trigger(
    double initialHammerVelocityMPerSecond) noexcept {
    if (!prepared_) {
        return SharedHammerError::StringNotPrepared;
    }
    if (!positiveFinite(initialHammerVelocityMPerSecond)) {
        return SharedHammerError::InvalidInitialVelocity;
    }

    for (std::size_t index = 0U; index < stringCount_; ++index) {
        feltModels_[index].resetState();
    }

    hammerPositionM_ = 0.0;
    hammerVelocityMPerSecond_ = initialHammerVelocityMPerSecond;
    initialHammerKineticEnergyJ_ = energyDiagnosticsEnabled_
        ? 0.5 * hammerMassKg_ *
            initialHammerVelocityMPerSecond * initialHammerVelocityMPerSecond
        : 0.0;
    initialStringEnergyJ_ = 0.0;
    initialFeltEnergyJ_ = 0.0;

    for (std::size_t index = 0U; index < stringCount_; ++index) {
        if (!energyDiagnosticsEnabled_) {
            continue;
        }
        initialStringEnergyJ_ += strings_[index]->getStoredEnergyJ();
        const double initialCompression = normalizedCompression(
            index, hammerPositionM_,
            strings_[index]->getObservationDisplacementM());
        const auto initialFelt = feltModels_[index].evaluate(
            initialCompression, true);
        if (!initialFelt) {
            hammerPositionM_ = 0.0;
            hammerVelocityMPerSecond_ = 0.0;
            initialHammerKineticEnergyJ_ = 0.0;
            initialStringEnergyJ_ = 0.0;
            initialFeltEnergyJ_ = 0.0;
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
        hammerPositionM_ = 0.0;
        hammerVelocityMPerSecond_ = 0.0;
        initialHammerKineticEnergyJ_ = 0.0;
        initialStringEnergyJ_ = 0.0;
        initialFeltEnergyJ_ = 0.0;
        return SharedHammerError::NumericalFailure;
    }

    dissipatedEnergyJ_ = 0.0;
    active_ = true;
    return SharedHammerError::None;
}

void SharedHammerUnisonCoupler::reset() noexcept {
    strings_.fill(nullptr);
    for (auto& felt : feltModels_) {
        felt.reset();
    }
    compressionScalesM_.fill(0.0);
    stringCount_ = 0U;
    hammerMassKg_ = 0.0;
    hammerCrownRadiusM_ = 0.0;
    sampleRateHz_ = 0.0;
    hammerPositionM_ = 0.0;
    hammerVelocityMPerSecond_ = 0.0;
    initialHammerKineticEnergyJ_ = 0.0;
    initialStringEnergyJ_ = 0.0;
    initialFeltEnergyJ_ = 0.0;
    dissipatedEnergyJ_ = 0.0;
    prepared_ = false;
    active_ = false;
    energyDiagnosticsEnabled_ = true;
}

SharedHammerSample SharedHammerUnisonCoupler::processSample() noexcept {
    if (!prepared_) {
        return {SharedHammerError::StringNotPrepared};
    }
    if (!active_) {
        return {SharedHammerError::Inactive};
    }

    const double timeStep = 1.0 / sampleRateHz_;
    std::array<double, maximumStringsPerCourse> compressionStart{};
    std::array<double, maximumStringsPerCourse> forceN{};
    std::array<double, maximumStringsPerCourse> contactHalfWidthsM{};
    std::array<double, maximumStringsPerCourse> initialDissipationRate{};
    std::array<physical_piano::physics::string::StringModalSample,
               maximumStringsPerCourse> stringSamples{};

    double totalForce = 0.0;
    std::size_t activeContacts = 0U;

    for (std::size_t index = 0U; index < stringCount_; ++index) {
        const double stringDisplacement =
            strings_[index]->getObservationDisplacementM();
        if (!std::isfinite(stringDisplacement)) {
            active_ = false;
            return {SharedHammerError::NumericalFailure};
        }

        const double indentation =
            std::max(0.0, hammerPositionM_ - stringDisplacement);
        if (!nonNegativeFinite(indentation)) {
            active_ = false;
            return {SharedHammerError::NumericalFailure};
        }

        compressionStart[index] =
            indentation / compressionScalesM_[index];
        if (!nonNegativeFinite(compressionStart[index])) {
            active_ = false;
            return {SharedHammerError::NumericalFailure};
        }

        if (hammerCrownRadiusM_ > 0.0) {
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
        if (forceN[index] > 0.0) {
            ++activeContacts;
        }
    }

    if (!nonNegativeFinite(totalForce)) {
        active_ = false;
        return {SharedHammerError::NumericalFailure};
    }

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

    const double acceleration = -totalForce / hammerMassKg_;
    const double newHammerPosition =
        hammerPositionM_ +
        hammerVelocityMPerSecond_ * timeStep +
        0.5 * acceleration * timeStep * timeStep;
    const double newHammerVelocity =
        hammerVelocityMPerSecond_ + acceleration * timeStep;

    if (!std::isfinite(acceleration) ||
        !std::isfinite(newHammerPosition) ||
        !std::isfinite(newHammerVelocity)) {
        active_ = false;
        return {SharedHammerError::NumericalFailure};
    }

    double incrementalDissipation = 0.0;
    double endFeltFreeEnergy = 0.0;
    for (std::size_t index = 0U; index < stringCount_; ++index) {
        const double compressionEnd = normalizedCompression(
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

            incrementalDissipation += 0.5 *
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

    if (hammerPositionM_ <= 0.0 && hammerVelocityMPerSecond_ <= 0.0 &&
        totalForce == 0.0) {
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
            0.5 * hammerMassKg_ * hammerVelocityMPerSecond_ *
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

std::size_t SharedHammerUnisonCoupler::getStringCount() const noexcept {
    return stringCount_;
}

double SharedHammerUnisonCoupler::getHammerPositionM() const noexcept {
    return hammerPositionM_;
}

double SharedHammerUnisonCoupler::getHammerVelocityMPerSecond() const noexcept {
    return hammerVelocityMPerSecond_;
}

double SharedHammerUnisonCoupler::getHammerCrownRadiusM() const noexcept {
    return hammerCrownRadiusM_;
}

double SharedHammerUnisonCoupler::getDissipatedEnergyJ() const noexcept {
    return dissipatedEnergyJ_;
}

bool SharedHammerUnisonCoupler::isFinite() const noexcept {
    if (!prepared_ || !positiveFinite(hammerMassKg_) ||
        !nonNegativeFinite(hammerCrownRadiusM_) ||
        !positiveFinite(sampleRateHz_) ||
        !std::isfinite(hammerPositionM_) ||
        !std::isfinite(hammerVelocityMPerSecond_) ||
        !nonNegativeFinite(dissipatedEnergyJ_) ||
        stringCount_ == 0U || stringCount_ > maximumStringsPerCourse) {
        return false;
    }

    for (std::size_t index = 0U; index < stringCount_; ++index) {
        if (strings_[index] == nullptr ||
            !positiveFinite(compressionScalesM_[index]) ||
            !strings_[index]->isFinite() ||
            !feltModels_[index].isFinite()) {
            return false;
        }
    }
    return std::isfinite(calculateStoredMechanicalEnergyJ());
}

double SharedHammerUnisonCoupler::normalizedCompression(
    std::size_t stringIndex,
    double hammerPositionM,
    double stringDisplacementM) const noexcept {
    if (stringIndex >= stringCount_ ||
        !std::isfinite(hammerPositionM) ||
        !std::isfinite(stringDisplacementM) ||
        !positiveFinite(compressionScalesM_[stringIndex])) {
        return std::numeric_limits<double>::quiet_NaN();
    }

    const double indentation =
        std::max(0.0, hammerPositionM - stringDisplacementM);
    return indentation / compressionScalesM_[stringIndex];
}

double SharedHammerUnisonCoupler::calculateStoredMechanicalEnergyJ() const noexcept {
    double energy = 0.5 * hammerMassKg_ *
        hammerVelocityMPerSecond_ * hammerVelocityMPerSecond_;

    for (std::size_t index = 0U; index < stringCount_; ++index) {
        energy += strings_[index]->getStoredEnergyJ();
        const double compression = normalizedCompression(
            index, hammerPositionM_,
            strings_[index]->getObservationDisplacementM());
        const auto feltEnergy = feltModels_[index].evaluate(compression);
        if (!feltEnergy) {
            return std::numeric_limits<double>::quiet_NaN();
        }
        energy += feltEnergy.storedFreeEnergyPerNormalizedUnit *
                  compressionScalesM_[index];
    }
    return energy;
}

} // namespace physical_piano::physics::hammer
