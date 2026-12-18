#include "StringModalModel.h"

#include "InharmonicityModel.h"

#include <cmath>

namespace physical_piano::physics::string {
namespace {

constexpr double pi = 3.141592653589793238462643383279502884;
constexpr double twoPi = 2.0 * pi;
constexpr double maximumNormalizedFrequency = 0.45;
constexpr double criticalDampingRelativeTolerance = 1.0e-12;

[[nodiscard]] bool positiveFinite(double value) noexcept {
    return std::isfinite(value) && value > 0.0;
}

[[nodiscard]] bool nonNegativeFinite(double value) noexcept {
    return std::isfinite(value) && value >= 0.0;
}

[[nodiscard]] bool interiorPosition(double value) noexcept {
    return std::isfinite(value) && value > 0.0 && value < 1.0;
}

} // namespace

StringModalError StringModalModel::prepare(
    const StringPhysicalParameters& physicalParameters,
    const StringModalConfiguration& configuration) noexcept {
    modes_ = {};
    activeModeCount_ = 0U;
    sampleRateHz_ = 0.0;
    modalMassKg_ = 0.0;
    prepared_ = false;

    if (!physicalParameters.isValid()) {
        return StringModalError::InvalidPhysicalParameters;
    }

    if (!positiveFinite(configuration.sampleRateHz) ||
        configuration.sampleRateHz < 8000.0 ||
        configuration.sampleRateHz > 384000.0) {
        return StringModalError::InvalidSampleRate;
    }

    if (configuration.requestedModeCount == 0U ||
        configuration.requestedModeCount > maximumModeCount) {
        return StringModalError::InvalidModeCount;
    }

    if (!nonNegativeFinite(configuration.inharmonicityB)) {
        return StringModalError::InvalidInharmonicity;
    }

    if (!nonNegativeFinite(configuration.sigma0PerSecond) ||
        !nonNegativeFinite(configuration.sigma1M2PerSecond)) {
        return StringModalError::InvalidDamping;
    }

    if (!interiorPosition(configuration.forcePositionRatio) ||
        !interiorPosition(configuration.observationPositionRatio)) {
        return StringModalError::InvalidPosition;
    }

    const auto flexuralFundamental =
        InharmonicityModel::calculateFlexuralFundamentalHz(
            physicalParameters.speakingLengthM,
            physicalParameters.tensionN,
            physicalParameters.linearDensityKgPerM);

    if (!flexuralFundamental) {
        return StringModalError::InvalidPhysicalParameters;
    }

    const double modalMass =
        0.5 * physicalParameters.linearDensityKgPerM *
        physicalParameters.speakingLengthM;

    if (!positiveFinite(modalMass)) {
        return StringModalError::NumericalFailure;
    }

    const double timeStep = 1.0 / configuration.sampleRateHz;
    const double nyquistGuardHz =
        maximumNormalizedFrequency * configuration.sampleRateHz;

    for (std::size_t modeIndex = 0U;
         modeIndex < configuration.requestedModeCount;
         ++modeIndex) {
        const auto partialNumber = static_cast<unsigned int>(modeIndex + 1U);
        const auto partialFrequency =
            InharmonicityModel::calculatePartialFrequencyFromFlexuralFundamentalHz(
                flexuralFundamental.value,
                configuration.inharmonicityB,
                partialNumber);

        if (!partialFrequency) {
            return StringModalError::NumericalFailure;
        }

        if (partialFrequency.value >= nyquistGuardHz) {
            break;
        }

        const double modeNumber = static_cast<double>(partialNumber);
        const double waveNumber =
            modeNumber * pi / physicalParameters.speakingLengthM;
        const double waveNumberSquared = waveNumber * waveNumber;
        const double damping =
            configuration.sigma0PerSecond +
            configuration.sigma1M2PerSecond * waveNumberSquared;
        const double angularFrequency = twoPi * partialFrequency.value;
        const double angularFrequencySquared =
            angularFrequency * angularFrequency;
        const double dampingSquared = damping * damping;
        const double dampingDifference =
            angularFrequencySquared - dampingSquared;
        const double dampingScale =
            angularFrequencySquared + dampingSquared;

        double transitionCosine{};
        double transitionSineOverFrequency{};

        if (std::abs(dampingDifference) <=
            criticalDampingRelativeTolerance * dampingScale) {
            transitionCosine = std::exp(-damping * timeStep);
            transitionSineOverFrequency =
                timeStep * transitionCosine;
        } else if (dampingDifference > 0.0) {
            const double dampedFrequency = std::sqrt(dampingDifference);
            const double phase = dampedFrequency * timeStep;
            const double decay = std::exp(-damping * timeStep);
            transitionCosine = decay * std::cos(phase);
            transitionSineOverFrequency =
                decay * std::sin(phase) / dampedFrequency;
        } else {
            const double overdampedFrequency = std::sqrt(-dampingDifference);
            const double positiveExponent =
                std::exp((-damping + overdampedFrequency) * timeStep);
            const double negativeExponent =
                std::exp((-damping - overdampedFrequency) * timeStep);
            transitionCosine =
                0.5 * (positiveExponent + negativeExponent);
            transitionSineOverFrequency =
                0.5 * (positiveExponent - negativeExponent) /
                overdampedFrequency;
        }

        const double forceShape =
            std::sin(modeNumber * pi * configuration.forcePositionRatio);
        const double observationShape =
            std::sin(modeNumber * pi * configuration.observationPositionRatio);

        if (!positiveFinite(partialFrequency.value) ||
            !nonNegativeFinite(damping) ||
            !positiveFinite(angularFrequencySquared) ||
            !std::isfinite(transitionCosine) ||
            !std::isfinite(transitionSineOverFrequency) ||
            !std::isfinite(forceShape) ||
            !std::isfinite(observationShape)) {
            return StringModalError::NumericalFailure;
        }

        modes_[modeIndex] = {
            0.0,
            0.0,
            angularFrequencySquared,
            damping,
            transitionCosine,
            transitionSineOverFrequency,
            forceShape,
            observationShape,
            partialFrequency.value
        };

        ++activeModeCount_;
    }

    if (activeModeCount_ == 0U) {
        return StringModalError::NoModesBelowNyquist;
    }

    sampleRateHz_ = configuration.sampleRateHz;
    modalMassKg_ = modalMass;
    prepared_ = true;
    return StringModalError::None;
}

void StringModalModel::reset() noexcept {
    for (std::size_t index = 0U; index < activeModeCount_; ++index) {
        modes_[index].displacementM = 0.0;
        modes_[index].velocityMPerSecond = 0.0;
    }
}

StringModalSample StringModalModel::processSample(double appliedForceN) noexcept {
    if (!prepared_) {
        return {StringModalError::InvalidPhysicalParameters};
    }

    if (!std::isfinite(appliedForceN)) {
        return {StringModalError::NonFiniteForce};
    }

    for (std::size_t index = 0U; index < activeModeCount_; ++index) {
        auto& mode = modes_[index];
        const double modalForce = appliedForceN * mode.forceShape;

        if (!std::isfinite(modalForce) ||
            !advanceModeExactly(mode, modalMassKg_, modalForce)) {
            reset();
            return {StringModalError::NumericalFailure};
        }
    }

    StringModalSample result;
    result.activeModeCount = activeModeCount_;

    for (std::size_t index = 0U; index < activeModeCount_; ++index) {
        const auto& mode = modes_[index];
        result.displacementM +=
            mode.observationShape * mode.displacementM;
        result.velocityMPerSecond +=
            mode.observationShape * mode.velocityMPerSecond;
        result.forcePointVelocityMPerSecond +=
            mode.forceShape * mode.velocityMPerSecond;
        result.storedEnergyJ +=
            0.5 * modalMassKg_ *
            (mode.velocityMPerSecond * mode.velocityMPerSecond +
             mode.angularFrequencySquared * mode.displacementM * mode.displacementM);
    }

    if (!std::isfinite(result.displacementM) ||
        !std::isfinite(result.velocityMPerSecond) ||
        !std::isfinite(result.forcePointVelocityMPerSecond) ||
        !std::isfinite(result.storedEnergyJ) ||
        result.storedEnergyJ < 0.0) {
        reset();
        return {StringModalError::NumericalFailure};
    }

    return result;
}

std::size_t StringModalModel::getActiveModeCount() const noexcept {
    return activeModeCount_;
}

double StringModalModel::getSampleRateHz() const noexcept {
    return sampleRateHz_;
}

double StringModalModel::getModeFrequencyHz(
    std::size_t zeroBasedMode) const noexcept {
    return zeroBasedMode < activeModeCount_
        ? modes_[zeroBasedMode].frequencyHz
        : 0.0;
}

double StringModalModel::getModeDampingPerSecond(
    std::size_t zeroBasedMode) const noexcept {
    return zeroBasedMode < activeModeCount_
        ? modes_[zeroBasedMode].dampingPerSecond
        : 0.0;
}

double StringModalModel::getStoredEnergyJ() const noexcept {
    return calculateStoredEnergyJ();
}

double StringModalModel::getObservationDisplacementM() const noexcept {
    double displacement = 0.0;
    for (std::size_t index = 0U; index < activeModeCount_; ++index) {
        displacement += modes_[index].observationShape *
                        modes_[index].displacementM;
    }
    return displacement;
}

double StringModalModel::getObservationVelocityMPerSecond() const noexcept {
    double velocity = 0.0;
    for (std::size_t index = 0U; index < activeModeCount_; ++index) {
        velocity += modes_[index].observationShape *
                    modes_[index].velocityMPerSecond;
    }
    return velocity;
}

bool StringModalModel::isPrepared() const noexcept {
    return prepared_;
}

bool StringModalModel::isFinite() const noexcept {
    if (!prepared_ || !positiveFinite(sampleRateHz_) ||
        !positiveFinite(modalMassKg_) || activeModeCount_ == 0U ||
        activeModeCount_ > maximumModeCount) {
        return false;
    }

    for (std::size_t index = 0U; index < activeModeCount_; ++index) {
        const auto& mode = modes_[index];
        if (!std::isfinite(mode.displacementM) ||
            !std::isfinite(mode.velocityMPerSecond) ||
            !positiveFinite(mode.angularFrequencySquared) ||
            !nonNegativeFinite(mode.dampingPerSecond) ||
            !std::isfinite(mode.transitionCosine) ||
            !std::isfinite(mode.transitionSineOverFrequency) ||
            !std::isfinite(mode.forceShape) ||
            !std::isfinite(mode.observationShape) ||
            !positiveFinite(mode.frequencyHz)) {
            return false;
        }
    }

    return std::isfinite(calculateStoredEnergyJ());
}

bool StringModalModel::advanceModeExactly(
    ModeState& mode,
    double modalMassKg,
    double appliedModalForceN) noexcept {
    const double omegaSquared = mode.angularFrequencySquared;
    const double damping = mode.dampingPerSecond;
    const double equilibriumDisplacement =
        appliedModalForceN / (modalMassKg * omegaSquared);

    if (!std::isfinite(equilibriumDisplacement)) {
        return false;
    }

    const double initialDisplacement =
        mode.displacementM - equilibriumDisplacement;
    const double initialVelocity = mode.velocityMPerSecond;
    const double slope = initialVelocity + damping * initialDisplacement;

    const double newDisplacement = equilibriumDisplacement +
        mode.transitionCosine * initialDisplacement +
        mode.transitionSineOverFrequency * slope;
    const double newVelocity =
        mode.transitionCosine * initialVelocity -
        mode.transitionSineOverFrequency *
            (damping * initialVelocity +
             omegaSquared * initialDisplacement);

    if (!std::isfinite(newDisplacement) || !std::isfinite(newVelocity)) {
        return false;
    }

    mode.displacementM = newDisplacement;
    mode.velocityMPerSecond = newVelocity;
    return true;
}

double StringModalModel::calculateStoredEnergyJ() const noexcept {
    if (!positiveFinite(modalMassKg_)) {
        return 0.0;
    }

    double energy = 0.0;
    for (std::size_t index = 0U; index < activeModeCount_; ++index) {
        const auto& mode = modes_[index];
        energy += 0.5 * modalMassKg_ *
            (mode.velocityMPerSecond * mode.velocityMPerSecond +
             mode.angularFrequencySquared * mode.displacementM * mode.displacementM);
    }
    return energy;
}

} // namespace physical_piano::physics::string
