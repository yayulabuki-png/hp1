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


bool cpuSupportsAvx2Fma() noexcept {
    static const bool supported = []() noexcept {
        if (!cpuSupportsAvx2()) {
            return false;
        }
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
        int registers[4]{};
        __cpuid(registers, 1);
        constexpr int fmaBit = 1 << 12;
        return (registers[2] & fmaBit) != 0;
#elif (defined(__GNUC__) || defined(__clang__)) && \
      (defined(__x86_64__) || defined(__i386__))
        __builtin_cpu_init();
        return __builtin_cpu_supports("fma");
#else
        return false;
#endif
    }();
    return supported;
}

} // namespace detail

namespace {

constexpr float pi = 3.14159265358979323846F;
constexpr float twoPi = 2.0F * pi;
constexpr float maximumNormalizedFrequency = 0.45F;
constexpr float criticalDampingRelativeTolerance = 1.0e-6F;
constexpr std::size_t spatialLookupIntervals = 65536U;
constexpr float spatialLookupMaximumPhase = 64.0F * pi;

[[nodiscard]] bool positiveFinite(float value) noexcept {
    return std::isfinite(value) && value > 0.0F;
}

[[nodiscard]] bool positiveFinite(double value) noexcept {
    return std::isfinite(value) && value > 0.0;
}

[[nodiscard]] bool nonNegativeFinite(float value) noexcept {
    return std::isfinite(value) && value >= 0.0F;
}

[[nodiscard]] bool nonNegativeFinite(double value) noexcept {
    return std::isfinite(value) && value >= 0.0;
}

[[nodiscard]] bool interiorPosition(float value) noexcept {
    return std::isfinite(value) && value > 0.0F && value < 1.0F;
}

[[nodiscard]] bool interiorPosition(double value) noexcept {
    return std::isfinite(value) && value > 0.0 && value < 1.0;
}

struct SpatialLookupTable final {
    std::array<float, spatialLookupIntervals + 1U> sine{};
    std::array<float, spatialLookupIntervals + 1U> cosine{};
    std::array<float, spatialLookupIntervals + 1U> sinc{};

    SpatialLookupTable() noexcept {
        for (std::size_t index = 0U;
             index <= spatialLookupIntervals;
             ++index) {
            const float phase =
                spatialLookupMaximumPhase *
                static_cast<float>(index) /
                static_cast<float>(spatialLookupIntervals);
            sine[index] = std::sin(phase);
            cosine[index] = std::cos(phase);
            sinc[index] = index == 0U ? 1.0F : sine[index] / phase;
        }
    }

    [[nodiscard]] bool lookupSinc(
        float phase,
        float& sincValue) const noexcept {
        sincValue = 0.0F;
        if (!nonNegativeFinite(phase) ||
            phase > spatialLookupMaximumPhase + 1.0e-6F) {
            return false;
        }

        const float boundedPhase =
            std::min(phase, spatialLookupMaximumPhase);
        const float tablePosition =
            boundedPhase *
            static_cast<float>(spatialLookupIntervals) /
            spatialLookupMaximumPhase;
        const auto lowerIndex = static_cast<std::size_t>(tablePosition);

        if (lowerIndex >= spatialLookupIntervals) {
            sincValue = sinc.back();
            return std::isfinite(sincValue);
        }

        const float fraction =
            tablePosition - static_cast<float>(lowerIndex);
        const float inverseFraction = 1.0F - fraction;
        sincValue =
            inverseFraction * sinc[lowerIndex] +
            fraction * sinc[lowerIndex + 1U];
        return std::isfinite(sincValue);
    }

    [[nodiscard]] bool lookup(
        float phase,
        float& sineValue,
        float& cosineValue) const noexcept {
        if (!nonNegativeFinite(phase) ||
            phase > spatialLookupMaximumPhase + 1.0e-6F) {
            return false;
        }

        const float boundedPhase =
            std::min(phase, spatialLookupMaximumPhase);
        const float tablePosition =
            boundedPhase *
            static_cast<float>(spatialLookupIntervals) /
            spatialLookupMaximumPhase;
        const auto lowerIndex = static_cast<std::size_t>(tablePosition);

        if (lowerIndex >= spatialLookupIntervals) {
            sineValue = sine.back();
            cosineValue = cosine.back();
            return std::isfinite(sineValue) && std::isfinite(cosineValue);
        }

        const float fraction =
            tablePosition - static_cast<float>(lowerIndex);
        const float inverseFraction = 1.0F - fraction;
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
    displacementM_.fill(0.0F);
    velocityMPerSecond_.fill(0.0F);
    angularFrequencySquared_.fill(0.0F);
    inverseModalMassOmegaSquared_.fill(0.0F);
    dampingPerSecond_.fill(0.0F);
    transitionCosine_.fill(0.0F);
    transitionSineOverFrequency_.fill(0.0F);
    forceShape_.fill(0.0F);
    observationShape_.fill(0.0F);
    frequencyHz_.fill(0.0F);
    waveNumberRadPerM_.fill(0.0F);
    forceProjection_.fill(0.0F);
    activeModeCount_ = 0U;
    sampleRateHz_ = 0.0F;
    observationDisplacementM_ = 0.0F;
    observationVelocityMPerSecond_ = 0.0F;
    modalMassKg_ = 0.0F;
    speakingLengthM_ = 0.0F;
    forcePositionM_ = 0.0F;
    avx2Enabled_ = false;
    fmaEnabled_ = false;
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

    const float modalMass =
        0.5F * static_cast<float>(physicalParameters.linearDensityKgPerM) *
        static_cast<float>(physicalParameters.speakingLengthM);

    if (!positiveFinite(modalMass)) {
        return StringModalError::NumericalFailure;
    }

    const float sampleRate = static_cast<float>(configuration.sampleRateHz);
    const float timeStep = 1.0F / sampleRate;
    const float nyquistGuardHz = maximumNormalizedFrequency * sampleRate;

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

        const float partialHz = static_cast<float>(partialFrequency.value);
        if (partialHz >= nyquistGuardHz) {
            break;
        }

        const float modeNumber = static_cast<float>(partialNumber);
        const float waveNumber =
            modeNumber * pi / static_cast<float>(physicalParameters.speakingLengthM);
        const float waveNumberSquared = waveNumber * waveNumber;
        const float damping =
            static_cast<float>(configuration.sigma0PerSecond) +
            static_cast<float>(configuration.sigma1M2PerSecond) * waveNumberSquared;
        const float angularFrequency = twoPi * partialHz;
        const float angularFrequencySquared =
            angularFrequency * angularFrequency;
        const float inverseModalMassOmegaSquared =
            1.0F / (modalMass * angularFrequencySquared);
        const float dampingSquared = damping * damping;
        const float dampingDifference =
            angularFrequencySquared - dampingSquared;
        const float dampingScale =
            angularFrequencySquared + dampingSquared;

        float transitionCosine{};
        float transitionSineOverFrequency{};

        if (std::abs(dampingDifference) <=
            criticalDampingRelativeTolerance * dampingScale) {
            transitionCosine = std::exp(-damping * timeStep);
            transitionSineOverFrequency =
                timeStep * transitionCosine;
        } else if (dampingDifference > 0.0F) {
            const float dampedFrequency = std::sqrt(dampingDifference);
            const float phase = dampedFrequency * timeStep;
            const float decay = std::exp(-damping * timeStep);
            transitionCosine = decay * std::cos(phase);
            transitionSineOverFrequency =
                decay * std::sin(phase) / dampedFrequency;
        } else {
            const float overdampedFrequency = std::sqrt(-dampingDifference);
            const float positiveExponent =
                std::exp((-damping + overdampedFrequency) * timeStep);
            const float negativeExponent =
                std::exp((-damping - overdampedFrequency) * timeStep);
            transitionCosine =
                0.5F * (positiveExponent + negativeExponent);
            transitionSineOverFrequency =
                0.5F * (positiveExponent - negativeExponent) /
                overdampedFrequency;
        }

        const float forceShape =
            std::sin(modeNumber * pi * static_cast<float>(configuration.forcePositionRatio));
        const float observationShape =
            std::sin(modeNumber * pi * static_cast<float>(configuration.observationPositionRatio));

        if (!positiveFinite(partialHz) ||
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

        displacementM_[modeIndex] = 0.0F;
        velocityMPerSecond_[modeIndex] = 0.0F;
        angularFrequencySquared_[modeIndex] = angularFrequencySquared;
        inverseModalMassOmegaSquared_[modeIndex] =
            inverseModalMassOmegaSquared;
        dampingPerSecond_[modeIndex] = damping;
        transitionCosine_[modeIndex] = transitionCosine;
        transitionSineOverFrequency_[modeIndex] =
            transitionSineOverFrequency;
        forceShape_[modeIndex] = forceShape;
        observationShape_[modeIndex] = observationShape;
        frequencyHz_[modeIndex] = partialHz;
        waveNumberRadPerM_[modeIndex] = waveNumber;
        ++activeModeCount_;
    }

    if (activeModeCount_ == 0U) {
        return StringModalError::NoModesBelowNyquist;
    }

    sampleRateHz_ = sampleRate;
    modalMassKg_ = modalMass;
    speakingLengthM_ = static_cast<float>(physicalParameters.speakingLengthM);
    forcePositionM_ =
        static_cast<float>(configuration.forcePositionRatio) * speakingLengthM_;
    avx2Enabled_ = detail::cpuSupportsAvx2();
    fmaEnabled_ = avx2Enabled_ && detail::cpuSupportsAvx2Fma();
    prepared_ = true;
    return StringModalError::None;
}

StringModalError StringModalModel::scaleState(float amplitudeScale) noexcept {
    if (!prepared_) {
        return StringModalError::InvalidPhysicalParameters;
    }
    if (!nonNegativeFinite(amplitudeScale) || amplitudeScale > 1.0F) {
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
    observationDisplacementM_ *= amplitudeScale;
    observationVelocityMPerSecond_ *= amplitudeScale;
    if (!std::isfinite(observationDisplacementM_) ||
        !std::isfinite(observationVelocityMPerSecond_)) {
        return StringModalError::NumericalFailure;
    }
    return StringModalError::None;
}

void StringModalModel::reset() noexcept {
    for (std::size_t index = 0U; index < activeModeCount_; ++index) {
        displacementM_[index] = 0.0F;
        velocityMPerSecond_[index] = 0.0F;
    }
    observationDisplacementM_ = 0.0F;
    observationVelocityMPerSecond_ = 0.0F;
}

StringModalSample StringModalModel::processSample(
    float appliedForceN) noexcept {
    return processSample(appliedForceN, 0.0F);
}

StringModalSample StringModalModel::processSample(
    float appliedForceN,
    float contactHalfWidthM,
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

    const bool needsForceProjection =
        appliedForceN != 0.0F || includeForcePointVelocity;
    if (needsForceProjection) {
        ContactGeometry contactGeometry{};
        if (!calculateContactGeometry(contactHalfWidthM, contactGeometry)) {
            reset();
            return {StringModalError::NumericalFailure};
        }

        std::size_t firstScalarProjectionMode = 0U;
        const std::size_t vectorProjectionModeCount =
            activeModeCount_ & ~std::size_t{7U};
        if (avx2Enabled_ && !contactGeometry.pointForce &&
            contactGeometry.interior && vectorProjectionModeCount >= 8U) {
            const bool projected = fmaEnabled_
                ? detail::calculateInteriorForceProjectionsAVX2FMA(
                      vectorProjectionModeCount,
                      waveNumberRadPerM_.data(), forceShape_.data(),
                      contactGeometry.halfWidthM,
                      spatialLookup.sinc.data(), spatialLookupIntervals,
                      spatialLookupMaximumPhase, forceProjection_.data())
                : detail::calculateInteriorForceProjectionsAVX2(
                      vectorProjectionModeCount,
                      waveNumberRadPerM_.data(), forceShape_.data(),
                      contactGeometry.halfWidthM,
                      spatialLookup.sinc.data(), spatialLookupIntervals,
                      spatialLookupMaximumPhase, forceProjection_.data());
            if (projected) {
                firstScalarProjectionMode = vectorProjectionModeCount;
            }
        }

        // AVX2 handles aligned groups for an interior contact window. The
        // scalar implementation remains the correctness fallback for tails,
        // clipped geometry, point forces, and unsupported CPUs.
        for (std::size_t index = firstScalarProjectionMode;
             index < activeModeCount_; ++index) {
            if (!calculateModalForceProjection(
                    index, contactGeometry, forceProjection_[index])) {
                reset();
                return {StringModalError::NumericalFailure};
            }
        }
    }

    std::size_t firstScalarMode = 0U;
    const std::size_t vectorModeCount = activeModeCount_ & ~std::size_t{7U};
    if (avx2Enabled_ && vectorModeCount >= 8U) {
        const bool advanced = fmaEnabled_
            ? detail::advanceModesAVX2FMA(
                  vectorModeCount, appliedForceN,
                  displacementM_.data(), velocityMPerSecond_.data(),
                  angularFrequencySquared_.data(),
                  inverseModalMassOmegaSquared_.data(),
                  dampingPerSecond_.data(), transitionCosine_.data(),
                  transitionSineOverFrequency_.data(), forceProjection_.data())
            : detail::advanceModesAVX2(
                  vectorModeCount, appliedForceN,
                  displacementM_.data(), velocityMPerSecond_.data(),
                  angularFrequencySquared_.data(),
                  inverseModalMassOmegaSquared_.data(),
                  dampingPerSecond_.data(), transitionCosine_.data(),
                  transitionSineOverFrequency_.data(), forceProjection_.data());
        if (!advanced) {
            reset();
            return {StringModalError::NumericalFailure};
        }
        firstScalarMode = vectorModeCount;
    }

    for (std::size_t index = firstScalarMode;
         index < activeModeCount_;
         ++index) {
        const float modalForce = appliedForceN == 0.0F
            ? 0.0F
            : appliedForceN * forceProjection_[index];
        if (!std::isfinite(modalForce) ||
            !advanceModeExactly(index, modalForce)) {
            reset();
            return {StringModalError::NumericalFailure};
        }
    }

    StringModalSample result;
    result.activeModeCount = activeModeCount_;

    std::size_t firstScalarObservationMode = 0U;
    if (avx2Enabled_ && vectorModeCount >= 8U) {
        const bool reduced = fmaEnabled_
            ? detail::reduceModalObservationsAVX2FMA(
                  vectorModeCount, observationShape_.data(),
                  displacementM_.data(), velocityMPerSecond_.data(),
                  result.displacementM, result.velocityMPerSecond)
            : detail::reduceModalObservationsAVX2(
                  vectorModeCount, observationShape_.data(),
                  displacementM_.data(), velocityMPerSecond_.data(),
                  result.displacementM, result.velocityMPerSecond);
        if (!reduced) {
            reset();
            return {StringModalError::NumericalFailure};
        }
        firstScalarObservationMode = vectorModeCount;
    }

    // Only the non-vector tail contributes to the observation sums on an
    // AVX2 path. The full diagnostic/force-point pass is cold in the runtime
    // voice path and remains scalar to keep the vector kernel narrowly scoped.
    for (std::size_t index = firstScalarObservationMode;
         index < activeModeCount_;
         ++index) {
        const float displacement = displacementM_[index];
        const float velocity = velocityMPerSecond_[index];
        result.displacementM += observationShape_[index] * displacement;
        result.velocityMPerSecond += observationShape_[index] * velocity;
    }

    if (includeForcePointVelocity || includeEnergyDiagnostics) {
        for (std::size_t index = 0U; index < activeModeCount_; ++index) {
            const float displacement = displacementM_[index];
            const float velocity = velocityMPerSecond_[index];
            if (includeForcePointVelocity) {
                result.forcePointVelocityMPerSecond +=
                    forceProjection_[index] * velocity;
            }
            if (includeEnergyDiagnostics) {
                result.storedEnergyJ +=
                    0.5F * modalMassKg_ *
                    (velocity * velocity +
                     angularFrequencySquared_[index] * displacement * displacement);
            }
        }
    }

    if (!std::isfinite(result.displacementM) ||
        !std::isfinite(result.velocityMPerSecond) ||
        (includeForcePointVelocity &&
         !std::isfinite(result.forcePointVelocityMPerSecond)) ||
        (includeEnergyDiagnostics &&
         (!std::isfinite(result.storedEnergyJ) || result.storedEnergyJ < 0.0F))) {
        reset();
        return {StringModalError::NumericalFailure};
    }

    observationDisplacementM_ = result.displacementM;
    observationVelocityMPerSecond_ = result.velocityMPerSecond;
    return result;
}

std::size_t StringModalModel::getActiveModeCount() const noexcept {
    return activeModeCount_;
}

float StringModalModel::getSampleRateHz() const noexcept {
    return sampleRateHz_;
}

float StringModalModel::getModeFrequencyHz(
    std::size_t zeroBasedMode) const noexcept {
    return zeroBasedMode < activeModeCount_
        ? frequencyHz_[zeroBasedMode]
        : 0.0F;
}

float StringModalModel::getModeDampingPerSecond(
    std::size_t zeroBasedMode) const noexcept {
    return zeroBasedMode < activeModeCount_
        ? dampingPerSecond_[zeroBasedMode]
        : 0.0F;
}

float StringModalModel::getModeForceProjection(
    std::size_t zeroBasedMode,
    float contactHalfWidthM) const noexcept {
    if (zeroBasedMode >= activeModeCount_) {
        return 0.0F;
    }

    ContactGeometry geometry{};
    float projection{};
    return calculateContactGeometry(contactHalfWidthM, geometry) &&
           calculateModalForceProjection(zeroBasedMode, geometry, projection)
        ? projection
        : 0.0F;
}

float StringModalModel::getStoredEnergyJ() const noexcept {
    return calculateStoredEnergyJ();
}

float StringModalModel::getObservationDisplacementM() const noexcept {
    return observationDisplacementM_;
}

float StringModalModel::getObservationVelocityMPerSecond() const noexcept {
    return observationVelocityMPerSecond_;
}

bool StringModalModel::hasSamePreparedConfiguration(
    const StringModalModel& other) const noexcept {
    return prepared_ && other.prepared_ &&
        activeModeCount_ == other.activeModeCount_ &&
        sampleRateHz_ == other.sampleRateHz_ &&
        modalMassKg_ == other.modalMassKg_ &&
        speakingLengthM_ == other.speakingLengthM_ &&
        forcePositionM_ == other.forcePositionM_ &&
        avx2Enabled_ == other.avx2Enabled_ &&
        fmaEnabled_ == other.fmaEnabled_ &&
        angularFrequencySquared_ == other.angularFrequencySquared_ &&
        inverseModalMassOmegaSquared_ == other.inverseModalMassOmegaSquared_ &&
        dampingPerSecond_ == other.dampingPerSecond_ &&
        transitionCosine_ == other.transitionCosine_ &&
        transitionSineOverFrequency_ == other.transitionSineOverFrequency_ &&
        forceShape_ == other.forceShape_ &&
        observationShape_ == other.observationShape_ &&
        frequencyHz_ == other.frequencyHz_ &&
        waveNumberRadPerM_ == other.waveNumberRadPerM_;
}

bool StringModalModel::hasSamePreparedConfigurationAndState(
    const StringModalModel& other) const noexcept {
    return hasSamePreparedConfiguration(other) &&
        displacementM_ == other.displacementM_ &&
        velocityMPerSecond_ == other.velocityMPerSecond_ &&
        observationDisplacementM_ == other.observationDisplacementM_ &&
        observationVelocityMPerSecond_ == other.observationVelocityMPerSecond_;
}

bool StringModalModel::copyStateFrom(
    const StringModalModel& source) noexcept {
    if (this == &source) {
        return prepared_;
    }
    if (!hasSamePreparedConfiguration(source)) {
        return false;
    }
    displacementM_ = source.displacementM_;
    velocityMPerSecond_ = source.velocityMPerSecond_;
    observationDisplacementM_ = source.observationDisplacementM_;
    observationVelocityMPerSecond_ = source.observationVelocityMPerSecond_;
    return true;
}

bool StringModalModel::copyStateFromKnownEquivalent(
    const StringModalModel& source) noexcept {
    if (this == &source) {
        return prepared_;
    }
    // The expensive coefficient-array identity check is performed once
    // when the shared hammer enables the equivalent-course fast path.
    // Prepared coefficients are immutable for the lifetime of that path.
    if (!prepared_ || !source.prepared_ ||
        activeModeCount_ != source.activeModeCount_ ||
        sampleRateHz_ != source.sampleRateHz_ ||
        modalMassKg_ != source.modalMassKg_ ||
        speakingLengthM_ != source.speakingLengthM_ ||
        forcePositionM_ != source.forcePositionM_ ||
        avx2Enabled_ != source.avx2Enabled_ ||
        fmaEnabled_ != source.fmaEnabled_) {
        return false;
    }
    std::copy_n(source.displacementM_.begin(), activeModeCount_, displacementM_.begin());
    std::copy_n(source.velocityMPerSecond_.begin(), activeModeCount_, velocityMPerSecond_.begin());
    observationDisplacementM_ = source.observationDisplacementM_;
    observationVelocityMPerSecond_ = source.observationVelocityMPerSecond_;
    return true;
}

bool StringModalModel::isPrepared() const noexcept {
    return prepared_;
}

bool StringModalModel::isFinite() const noexcept {
    if (!prepared_ || !positiveFinite(sampleRateHz_) ||
        !positiveFinite(modalMassKg_) ||
        !positiveFinite(speakingLengthM_) ||
        !positiveFinite(forcePositionM_) ||
        !std::isfinite(observationDisplacementM_) ||
        !std::isfinite(observationVelocityMPerSecond_) ||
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

bool StringModalModel::usesFmaKernel() const noexcept {
    return fmaEnabled_;
}

bool StringModalModel::calculateContactGeometry(
    float contactHalfWidthM,
    ContactGeometry& geometry) const noexcept {
    geometry = {};
    if (!prepared_ || !nonNegativeFinite(contactHalfWidthM) ||
        !positiveFinite(speakingLengthM_) ||
        !positiveFinite(forcePositionM_)) {
        return false;
    }

    if (contactHalfWidthM == 0.0F) {
        geometry.pointForce = true;
        geometry.interior = true;
        return true;
    }

    const float leftUnclipped = forcePositionM_ - contactHalfWidthM;
    const float rightUnclipped = forcePositionM_ + contactHalfWidthM;
    geometry.leftM = std::max(0.0F, leftUnclipped);
    geometry.rightM = std::min(speakingLengthM_, rightUnclipped);
    geometry.spanM = geometry.rightM - geometry.leftM;
    geometry.halfWidthM = contactHalfWidthM;
    geometry.interior =
        leftUnclipped >= 0.0F && rightUnclipped <= speakingLengthM_;
    return positiveFinite(geometry.spanM);
}

bool StringModalModel::calculateModalForceProjection(
    std::size_t modeIndex,
    const ContactGeometry& geometry,
    float& projection) const noexcept {
    projection = 0.0F;
    if (modeIndex >= activeModeCount_) {
        return false;
    }

    if (geometry.pointForce) {
        projection = forceShape_[modeIndex];
        return true;
    }

    const float waveNumber = waveNumberRadPerM_[modeIndex];
    if (geometry.interior) {
        const float phase = waveNumber * geometry.halfWidthM;
        float sinc{};
        if (phase <= 1.0F) {
            const float phaseSquared = phase * phase;
            const float phaseFourth = phaseSquared * phaseSquared;
            const float phaseSixth = phaseFourth * phaseSquared;
            const float phaseEighth = phaseFourth * phaseFourth;
            const float phaseTenth = phaseEighth * phaseSquared;
            sinc =
                1.0F - phaseSquared / 6.0F +
                phaseFourth / 120.0F -
                phaseSixth / 5040.0F +
                phaseEighth / 362880.0F -
                phaseTenth / 39916800.0F;
        } else if (!spatialLookup.lookupSinc(phase, sinc)) {
            return false;
        }
        projection = forceShape_[modeIndex] * sinc;
        return std::isfinite(projection);
    }

    const float leftPhase = waveNumber * geometry.leftM;
    const float rightPhase = waveNumber * geometry.rightM;
    float leftSine{};
    float leftCosine{};
    float rightSine{};
    float rightCosine{};
    if (!spatialLookup.lookup(leftPhase, leftSine, leftCosine) ||
        !spatialLookup.lookup(rightPhase, rightSine, rightCosine)) {
        return false;
    }

    projection =
        (leftCosine - rightCosine) /
        (waveNumber * geometry.spanM);
    return std::isfinite(projection);
}

bool StringModalModel::advanceModeExactly(
    std::size_t modeIndex,
    float appliedModalForceN) noexcept {
    const float omegaSquared = angularFrequencySquared_[modeIndex];
    const float damping = dampingPerSecond_[modeIndex];
    const float equilibriumDisplacement =
        appliedModalForceN * inverseModalMassOmegaSquared_[modeIndex];

    if (!std::isfinite(equilibriumDisplacement)) {
        return false;
    }

    const float initialDisplacement =
        displacementM_[modeIndex] - equilibriumDisplacement;
    const float initialVelocity = velocityMPerSecond_[modeIndex];
    const float slope = initialVelocity + damping * initialDisplacement;

    const float newDisplacement = equilibriumDisplacement +
        transitionCosine_[modeIndex] * initialDisplacement +
        transitionSineOverFrequency_[modeIndex] * slope;
    const float newVelocity =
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

float StringModalModel::calculateStoredEnergyJ() const noexcept {
    if (!positiveFinite(modalMassKg_)) {
        return 0.0F;
    }

    float energy = 0.0F;
    for (std::size_t index = 0U; index < activeModeCount_; ++index) {
        const float velocity = velocityMPerSecond_[index];
        const float displacement = displacementM_[index];
        energy += 0.5F * modalMassKg_ *
            (velocity * velocity +
             angularFrequencySquared_[index] * displacement * displacement);
    }
    return energy;
}

} // namespace physical_piano::physics::string
