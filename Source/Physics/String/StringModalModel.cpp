#include "StringModalModel.h"

#include "InharmonicityModel.h"
#include "PianoStringLoss.h"
#include "StringModalKernels.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
    #include <intrin.h>
#endif

namespace physical_piano::physics::string {

namespace detail {

bool cpuSupportsAvx2() noexcept {
    // Cached feature probe is first executed from prepare(), never from the
    // sample loop or the JUCE audio callback.
    static const bool supported = []() noexcept {
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
        int registers[4]{};
        __cpuid(registers, 1);
        constexpr int osxsaveBit = 1 << 27;
        constexpr int avxBit = 1 << 28;
        if ((registers[2] & (osxsaveBit | avxBit)) !=
            (osxsaveBit | avxBit)) {
            return false;
        }

        const unsigned __int64 xcr0 = _xgetbv(0);
        if ((xcr0 & 0x6U) != 0x6U) {
            return false;
        }

        __cpuidex(registers, 7, 0);
        constexpr int avx2Bit = 1 << 5;
        return (registers[1] & avx2Bit) != 0;
#elif (defined(__GNUC__) || defined(__clang__)) && \
      (defined(__x86_64__) || defined(__i386__))
        __builtin_cpu_init();
        return __builtin_cpu_supports("avx2");
#else
        return false;
#endif
    }();
    return supported;
}

} // namespace detail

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
    displacementM_.fill(0.0);
    velocityMPerSecond_.fill(0.0);
    angularFrequencySquared_.fill(0.0);
    inverseModalMassOmegaSquared_.fill(0.0);
    dampingPerSecond_.fill(0.0);
    transitionCosine_.fill(0.0);
    transitionSineOverFrequency_.fill(0.0);
    forceShape_.fill(0.0);
    observationShape_.fill(0.0);
    frequencyHz_.fill(0.0);
    waveNumberRadPerM_.fill(0.0);
    forceProjection_.fill(0.0);
    activeModeCount_ = 0U;
    sampleRateHz_ = 0.0;
    modalMassKg_ = 0.0;
    speakingLengthM_ = 0.0;
    forcePositionM_ = 0.0;
    avx2Enabled_ = false;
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
        const double inverseModalMassOmegaSquared =
            1.0 / (modalMass * angularFrequencySquared);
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
            !positiveFinite(inverseModalMassOmegaSquared) ||
            !positiveFinite(waveNumber) ||
            !std::isfinite(transitionCosine) ||
            !std::isfinite(transitionSineOverFrequency) ||
            !std::isfinite(forceShape) ||
            !std::isfinite(observationShape)) {
            return StringModalError::NumericalFailure;
        }

        displacementM_[modeIndex] = 0.0;
        velocityMPerSecond_[modeIndex] = 0.0;
        angularFrequencySquared_[modeIndex] = angularFrequencySquared;
        inverseModalMassOmegaSquared_[modeIndex] =
            inverseModalMassOmegaSquared;
        dampingPerSecond_[modeIndex] = damping;
        transitionCosine_[modeIndex] = transitionCosine;
        transitionSineOverFrequency_[modeIndex] =
            transitionSineOverFrequency;
        forceShape_[modeIndex] = forceShape;
        observationShape_[modeIndex] = observationShape;
        frequencyHz_[modeIndex] = partialFrequency.value;
        waveNumberRadPerM_[modeIndex] = waveNumber;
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
    avx2Enabled_ = detail::cpuSupportsAvx2();
    prepared_ = true;
    return StringModalError::None;
}

StringModalError StringModalModel::scaleState(double amplitudeScale) noexcept {
    if (!prepared_) {
        return StringModalError::InvalidPhysicalParameters;
    }
    if (!nonNegativeFinite(amplitudeScale) || amplitudeScale > 1.0) {
        return StringModalError::InvalidStateScale;
    }
    for (std::size_t index = 0U; index < activeModeCount_; ++index) {
        displacementM_[index] *= amplitudeScale;
        velocityMPerSecond_[index] *= amplitudeScale;
        if (!std::isfinite(displacementM_[index]) ||
            !std::isfinite(velocityMPerSecond_[index])) {
            return StringModalError::NumericalFailure;
        }
    }
    return StringModalError::None;
}

void StringModalModel::reset() noexcept {
    for (std::size_t index = 0U; index < activeModeCount_; ++index) {
        displacementM_[index] = 0.0;
        velocityMPerSecond_[index] = 0.0;
    }
}

StringModalSample StringModalModel::processSample(
    double appliedForceN) noexcept {
    return processSample(appliedForceN, 0.0);
}

StringModalSample StringModalModel::processSample(
    double appliedForceN,
    double contactHalfWidthM,
    bool includeEnergyDiagnostics,
    bool includeForcePointVelocity) noexcept {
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
        if (!calculateModalForceProjection(
                index, contactHalfWidthM, forceProjection_[index])) {
            reset();
            return {StringModalError::NumericalFailure};
        }
    }

    std::size_t firstScalarMode = 0U;
    const std::size_t vectorModeCount = activeModeCount_ & ~std::size_t{3U};
    if (avx2Enabled_ && vectorModeCount >= 4U) {
        if (!detail::advanceModesAVX2(
                vectorModeCount,
                appliedForceN,
                displacementM_.data(),
                velocityMPerSecond_.data(),
                angularFrequencySquared_.data(),
                inverseModalMassOmegaSquared_.data(),
                dampingPerSecond_.data(),
                transitionCosine_.data(),
                transitionSineOverFrequency_.data(),
                forceProjection_.data())) {
            reset();
            return {StringModalError::NumericalFailure};
        }
        firstScalarMode = vectorModeCount;
    }

    for (std::size_t index = firstScalarMode;
         index < activeModeCount_;
         ++index) {
        const double modalForce = appliedForceN * forceProjection_[index];
        if (!std::isfinite(modalForce) ||
            !advanceModeExactly(index, modalForce)) {
            reset();
            return {StringModalError::NumericalFailure};
        }
    }

    StringModalSample result;
    result.activeModeCount = activeModeCount_;

    for (std::size_t index = 0U; index < activeModeCount_; ++index) {
        const double displacement = displacementM_[index];
        const double velocity = velocityMPerSecond_[index];
        result.displacementM += observationShape_[index] * displacement;
        result.velocityMPerSecond += observationShape_[index] * velocity;
        if (includeForcePointVelocity) {
            result.forcePointVelocityMPerSecond +=
                forceProjection_[index] * velocity;
        }
        if (includeEnergyDiagnostics) {
            result.storedEnergyJ +=
                0.5 * modalMassKg_ *
                (velocity * velocity +
                 angularFrequencySquared_[index] * displacement * displacement);
        }
    }

    if (!std::isfinite(result.displacementM) ||
        !std::isfinite(result.velocityMPerSecond) ||
        (includeForcePointVelocity &&
         !std::isfinite(result.forcePointVelocityMPerSecond)) ||
        (includeEnergyDiagnostics &&
         (!std::isfinite(result.storedEnergyJ) || result.storedEnergyJ < 0.0))) {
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
        ? frequencyHz_[zeroBasedMode]
        : 0.0;
}

double StringModalModel::getModeDampingPerSecond(
    std::size_t zeroBasedMode) const noexcept {
    return zeroBasedMode < activeModeCount_
        ? dampingPerSecond_[zeroBasedMode]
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
        zeroBasedMode, contactHalfWidthM, projection)
        ? projection
        : 0.0;
}

double StringModalModel::getStoredEnergyJ() const noexcept {
    return calculateStoredEnergyJ();
}

double StringModalModel::getObservationDisplacementM() const noexcept {
    double displacement = 0.0;
    for (std::size_t index = 0U; index < activeModeCount_; ++index) {
        displacement +=
            observationShape_[index] * displacementM_[index];
    }
    return displacement;
}

double StringModalModel::getObservationVelocityMPerSecond() const noexcept {
    double velocity = 0.0;
    for (std::size_t index = 0U; index < activeModeCount_; ++index) {
        velocity +=
            observationShape_[index] * velocityMPerSecond_[index];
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
        if (!std::isfinite(displacementM_[index]) ||
            !std::isfinite(velocityMPerSecond_[index]) ||
            !positiveFinite(angularFrequencySquared_[index]) ||
            !positiveFinite(inverseModalMassOmegaSquared_[index]) ||
            !nonNegativeFinite(dampingPerSecond_[index]) ||
            !std::isfinite(transitionCosine_[index]) ||
            !std::isfinite(transitionSineOverFrequency_[index]) ||
            !std::isfinite(forceShape_[index]) ||
            !std::isfinite(observationShape_[index]) ||
            !positiveFinite(frequencyHz_[index]) ||
            !positiveFinite(waveNumberRadPerM_[index])) {
            return false;
        }
    }

    return std::isfinite(calculateStoredEnergyJ());
}

bool StringModalModel::usesAvx2Kernel() const noexcept {
    return avx2Enabled_;
}

bool StringModalModel::calculateModalForceProjection(
    std::size_t modeIndex,
    double contactHalfWidthM,
    double& projection) const noexcept {
    projection = 0.0;
    if (modeIndex >= activeModeCount_ ||
        !nonNegativeFinite(contactHalfWidthM) ||
        !positiveFinite(speakingLengthM_) ||
        !positiveFinite(forcePositionM_)) {
        return false;
    }

    if (contactHalfWidthM == 0.0) {
        projection = forceShape_[modeIndex];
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

    const double waveNumber = waveNumberRadPerM_[modeIndex];
    if (leftUnclipped >= 0.0 && rightUnclipped <= speakingLengthM_) {
        const double phase = waveNumber * contactHalfWidthM;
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
        projection = forceShape_[modeIndex] * sinc;
        return std::isfinite(projection);
    }

    const double leftPhase = waveNumber * left;
    const double rightPhase = waveNumber * right;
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
        (waveNumber * span);
    return std::isfinite(projection);
}

bool StringModalModel::advanceModeExactly(
    std::size_t modeIndex,
    double appliedModalForceN) noexcept {
    const double omegaSquared = angularFrequencySquared_[modeIndex];
    const double damping = dampingPerSecond_[modeIndex];
    const double equilibriumDisplacement =
        appliedModalForceN * inverseModalMassOmegaSquared_[modeIndex];

    if (!std::isfinite(equilibriumDisplacement)) {
        return false;
    }

    const double initialDisplacement =
        displacementM_[modeIndex] - equilibriumDisplacement;
    const double initialVelocity = velocityMPerSecond_[modeIndex];
    const double slope = initialVelocity + damping * initialDisplacement;

    const double newDisplacement = equilibriumDisplacement +
        transitionCosine_[modeIndex] * initialDisplacement +
        transitionSineOverFrequency_[modeIndex] * slope;
    const double newVelocity =
        transitionCosine_[modeIndex] * initialVelocity -
        transitionSineOverFrequency_[modeIndex] *
            (damping * initialVelocity +
             omegaSquared * initialDisplacement);

    if (!std::isfinite(newDisplacement) || !std::isfinite(newVelocity)) {
        return false;
    }

    displacementM_[modeIndex] = newDisplacement;
    velocityMPerSecond_[modeIndex] = newVelocity;
    return true;
}

double StringModalModel::calculateStoredEnergyJ() const noexcept {
    if (!positiveFinite(modalMassKg_)) {
        return 0.0;
    }

    double energy = 0.0;
    for (std::size_t index = 0U; index < activeModeCount_; ++index) {
        const double velocity = velocityMPerSecond_[index];
        const double displacement = displacementM_[index];
        energy += 0.5 * modalMassKg_ *
            (velocity * velocity +
             angularFrequencySquared_[index] * displacement * displacement);
    }
    return energy;
}

} // namespace physical_piano::physics::string
