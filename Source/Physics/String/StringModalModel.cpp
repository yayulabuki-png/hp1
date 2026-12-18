#include "StringModalModel.h"

#include "InharmonicityModel.h"
#include "PianoStringLoss.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace physical_piano::physics::string {
namespace {

constexpr double pi = 3.141592653589793238462643383279502884;
constexpr double twoPi = 2.0 * pi;
constexpr double maximumNormalizedFrequency = 0.45;
constexpr double criticalDampingRelativeTolerance = 1.0e-12;
constexpr std::size_t spatialLookupIntervals = 65536U;
constexpr double spatialLookupMaximumPhase = 64.0 * pi;

[[nodiscard]] bool positiveFinite(double value) noexcept {
    return std::isfinite(value) && value > 0.0;
}

[[nodiscard]] bool nonNegativeFinite(double value) noexcept {
    return std::isfinite(value) && value >= 0.0;
}

[[nodiscard]] bool interiorPosition(double value) noexcept {
    return std::isfinite(value) && value > 0.0 && value < 1.0;
}

struct SpatialLookupTable final {
    std::array<double, spatialLookupIntervals + 1U> sine{};
    std::array<double, spatialLookupIntervals + 1U> cosine{};

    SpatialLookupTable() noexcept {
        for (std::size_t index = 0U;
             index <= spatialLookupIntervals;
             ++index) {
            const double phase =
                spatialLookupMaximumPhase *
                static_cast<double>(index) /
                static_cast<double>(spatialLookupIntervals);
            sine[index] = std::sin(phase);
            cosine[index] = std::cos(phase);
        }
    }

    [[nodiscard]] bool lookup(
        double phase,
        double& sineValue,
        double& cosineValue) const noexcept {
        if (!nonNegativeFinite(phase) ||
            phase > spatialLookupMaximumPhase + 1.0e-10) {
            return false;
        }

        const double boundedPhase =
            std::min(phase, spatialLookupMaximumPhase);
        const double tablePosition =
            boundedPhase *
            static_cast<double>(spatialLookupIntervals) /
            spatialLookupMaximumPhase;
        const auto lowerIndex = static_cast<std::size_t>(tablePosition);

        if (lowerIndex >= spatialLookupIntervals) {
            sineValue = sine.back();
            cosineValue = cosine.back();
            return std::isfinite(sineValue) && std::isfinite(cosineValue);
        }

        const double fraction =
            tablePosition - static_cast<double>(lowerIndex);
        const double inverseFraction = 1.0 - fraction;
        sineValue =
            inverseFraction * sine[lowerIndex] +
            fraction * sine[lowerIndex + 1U];
        cosineValue =
            inverseFraction * cosine[lowerIndex] +
            fraction * cosine[lowerIndex + 1U];
        return std::isfinite(sineValue) && std::isfinite(cosineValue);
    }
};

// Constructed before main; the audio callback only performs table reads.
const SpatialLookupTable spatialLookup{};

} // namespace

void StringModalModel::clearPreparedState() noexcept {
    modes_ = {};
    activeModeCount_ = 0U;
    sampleRateHz_ = 0.0;
    modalMassKg_ = 0.0;
    speakingLengthM_ = 0.0;
    forcePositionM_ = 0.0;
    prepared_ = false;
}

StringModalError StringModalModel::prepareWithBensaLossPrior(
    const StringPhysicalParameters& physicalParameters,
    const StringModalConfiguration& configuration) noexcept {
    clearPreparedState();

    if (!physicalParameters.isValid()) {
        return StringModalError::InvalidPhysicalParameters;
    }

    if (physicalParameters.construction != StringConstruction::PlainSteel) {
        return StringModalError::UnsupportedLossProfileForConstruction;
    }

    if (!nonNegativeFinite(configuration.inharmonicityB)) {
        return StringModalError::InvalidInharmonicity;
    }

    const auto flexuralFundamental =
        InharmonicityModel::calculateFlexuralFundamentalHz(
            physicalParameters.speakingLengthM,
            physicalParameters.tensionN,
            physicalParameters.linearDensityKgPerM);
    if (!flexuralFundamental) {
        return StringModalError::InvalidPhysicalParameters;
    }

    const auto measuredFundamental =
        InharmonicityModel::calculatePartialFrequencyFromFlexuralFundamentalHz(
            flexuralFundamental.value,
            configuration.inharmonicityB,
            1U);
    if (!measuredFundamental) {
        return StringModalError::NumericalFailure;
    }

    const auto loss =
        PianoStringLoss::fromFundamentalHz(measuredFundamental.value);
    if (!loss) {
        return StringModalError::InvalidDamping;
    }

    auto configured = configuration;
    configured.sigma0PerSecond = loss.coefficients.sigma0PerSecond;
    configured.sigma1M2PerSecond = loss.coefficients.sigma1M2PerSecond;
    return prepare(physicalParameters, configured);
}

StringModalError StringModalModel::prepare(
    const StringPhysicalParameters& physicalParameters,
    const StringModalConfiguration& configuration) noexcept {
    clearPreparedState();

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
            !positiveFinite(waveNumber) ||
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
            partialFrequency.value,
            waveNumber
        };

        ++activeModeCount_;
    }

    if (activeModeCount_ == 0U) {
        return StringModalError::NoModesBelowNyquist;
    }

    sampleRateHz_ = configuration.sampleRateHz;
    modalMassKg_ = modalMass;
    speakingLengthM_ = physicalParameters.speakingLengthM;
    forcePositionM_ =
        configuration.forcePositionRatio * physicalParameters.speakingLengthM;
    prepared_ = true;
    return StringModalError::None;
}


StringModalError StringModalModel::scaleState(double amplitudeScale) noexcept {
    if (!prepared_) return StringModalError::InvalidPhysicalParameters;
    if (!nonNegativeFinite(amplitudeScale) || amplitudeScale > 1.0)
        return StringModalError::InvalidStateScale;
    for (std::size_t index = 0U; index < activeModeCount_; ++index) {
        modes_[index].displacementM *= amplitudeScale;
        modes_[index].velocityMPerSecond *= amplitudeScale;
    }
    return isFinite() ? StringModalError::None : StringModalError::NumericalFailure;
}

void StringModalModel::reset() noexcept {
    for (std::size_t index = 0U; index < activeModeCount_; ++index) {
        modes_[index].displacementM = 0.0;
        modes_[index].velocityMPerSecond = 0.0;
    }
}

StringModalSample StringModalModel::processSample(
    double appliedForceN) noexcept {
    return processSample(appliedForceN, 0.0);
}

StringModalSample StringModalModel::processSample(
    double appliedForceN,
    double contactHalfWidthM) noexcept {
    if (!prepared_) {
        return {StringModalError::InvalidPhysicalParameters};
    }

    if (!std::isfinite(appliedForceN)) {
        return {StringModalError::NonFiniteForce};
    }

    if (!nonNegativeFinite(contactHalfWidthM)) {
        return {StringModalError::InvalidContactWidth};
    }

    for (std::size_t index = 0U; index < activeModeCount_; ++index) {
        auto& mode = modes_[index];
        double forceProjection{};
        if (!calculateModalForceProjection(
                mode, contactHalfWidthM, forceProjection)) {
            reset();
            return {StringModalError::NumericalFailure};
        }

        const double modalForce = appliedForceN * forceProjection;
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
        double forceProjection{};
        if (!calculateModalForceProjection(
                mode, contactHalfWidthM, forceProjection)) {
            reset();
            return {StringModalError::NumericalFailure};
        }

        result.displacementM +=
            mode.observationShape * mode.displacementM;
        result.velocityMPerSecond +=
            mode.observationShape * mode.velocityMPerSecond;
        result.forcePointVelocityMPerSecond +=
            forceProjection * mode.velocityMPerSecond;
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

double StringModalModel::getModeForceProjection(
    std::size_t zeroBasedMode,
    double contactHalfWidthM) const noexcept {
    if (zeroBasedMode >= activeModeCount_ ||
        !nonNegativeFinite(contactHalfWidthM)) {
        return 0.0;
    }

    double projection{};
    return calculateModalForceProjection(
        modes_[zeroBasedMode], contactHalfWidthM, projection)
        ? projection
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
        !positiveFinite(modalMassKg_) ||
        !positiveFinite(speakingLengthM_) ||
        !positiveFinite(forcePositionM_) ||
        activeModeCount_ == 0U ||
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
            !positiveFinite(mode.frequencyHz) ||
            !positiveFinite(mode.waveNumberRadPerM)) {
            return false;
        }
    }

    return std::isfinite(calculateStoredEnergyJ());
}

bool StringModalModel::calculateModalForceProjection(
    const ModeState& mode,
    double contactHalfWidthM,
    double& projection) const noexcept {
    projection = 0.0;
    if (!nonNegativeFinite(contactHalfWidthM) ||
        !positiveFinite(speakingLengthM_) ||
        !positiveFinite(forcePositionM_)) {
        return false;
    }

    if (contactHalfWidthM == 0.0) {
        projection = mode.forceShape;
        return true;
    }

    const double leftUnclipped = forcePositionM_ - contactHalfWidthM;
    const double rightUnclipped = forcePositionM_ + contactHalfWidthM;
    const double left = std::max(0.0, leftUnclipped);
    const double right = std::min(speakingLengthM_, rightUnclipped);
    const double span = right - left;

    if (!positiveFinite(span)) {
        return false;
    }

    if (leftUnclipped >= 0.0 && rightUnclipped <= speakingLengthM_) {
        const double phase = mode.waveNumberRadPerM * contactHalfWidthM;
        double sineValue{};
        double cosineUnused{};
        if (!spatialLookup.lookup(phase, sineValue, cosineUnused)) {
            return false;
        }

        double sinc{};
        if (std::abs(phase) < 1.0e-6) {
            const double phaseSquared = phase * phase;
            sinc = 1.0 - phaseSquared / 6.0 +
                   phaseSquared * phaseSquared / 120.0;
        } else {
            sinc = sineValue / phase;
        }
        projection = mode.forceShape * sinc;
        return std::isfinite(projection);
    }

    const double leftPhase = mode.waveNumberRadPerM * left;
    const double rightPhase = mode.waveNumberRadPerM * right;
    double leftSine{};
    double leftCosine{};
    double rightSine{};
    double rightCosine{};
    if (!spatialLookup.lookup(leftPhase, leftSine, leftCosine) ||
        !spatialLookup.lookup(rightPhase, rightSine, rightCosine)) {
        return false;
    }

    projection =
        (leftCosine - rightCosine) /
        (mode.waveNumberRadPerM * span);
    return std::isfinite(projection);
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
