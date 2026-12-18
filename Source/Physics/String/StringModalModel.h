#pragma once

#include "StringPhysicalParameters.h"

#include <array>
#include <cstddef>

namespace physical_piano::physics::string {

enum class StringModalError {
    None = 0,
    InvalidPhysicalParameters,
    InvalidSampleRate,
    InvalidModeCount,
    InvalidInharmonicity,
    InvalidDamping,
    UnsupportedLossProfileForConstruction,
    InvalidPosition,
    InvalidContactWidth,
    InvalidStateScale,
    NoModesBelowNyquist,
    NonFiniteForce,
    NumericalFailure
};

struct StringModalConfiguration final {
    double sampleRateHz{};
    std::size_t requestedModeCount{};
    double inharmonicityB{};
    double sigma0PerSecond{};
    double sigma1M2PerSecond{};
    double forcePositionRatio{};
    double observationPositionRatio{};
};

struct StringModalSample final {
    StringModalError error{StringModalError::None};
    double displacementM{};
    double velocityMPerSecond{};
    double forcePointVelocityMPerSecond{};
    double storedEnergyJ{};
    std::size_t activeModeCount{};

    [[nodiscard]] explicit operator bool() const noexcept {
        return error == StringModalError::None;
    }
};

class alignas(32) StringModalModel final {
public:
    static constexpr std::size_t maximumModeCount = 64U;

    StringModalModel() = default;

    // Call outside the audio callback. Frequencies, shapes, damping, exact
    // one-sample transitions, and spatial-lookup tables are prepared here.
    [[nodiscard]] StringModalError prepare(
        const StringPhysicalParameters& physicalParameters,
        const StringModalConfiguration& configuration) noexcept;

    // Explicitly applies Bensa et al.'s empirical loss fit to plain steel
    // strings. Wound strings are rejected because the source paper reports a
    // different loss trend for wrapped bass strings. Inharmonicity B must be
    // supplied independently (for this reference package, Willey-average B).
    [[nodiscard]] StringModalError prepareWithBensaLossPrior(
        const StringPhysicalParameters& physicalParameters,
        const StringModalConfiguration& configuration) noexcept;

    void reset() noexcept;

    // Bounded modal-state scaling used by the provisional damper surrogate.
    [[nodiscard]] StringModalError scaleState(double amplitudeScale) noexcept;

    // Point-force compatibility path.
    [[nodiscard]] StringModalSample processSample(double appliedForceN) noexcept;

    // Applies the total hammer force over a normalized uniform spatial window
    // centred at the configured strike point. The window is clipped to the
    // speaking string and renormalized when it reaches either termination.
    // No allocation or locks occur here. Spatial projection remains scalar;
    // the state transition uses an aligned AVX2 kernel when supported.
    [[nodiscard]] StringModalSample processSample(
        double appliedForceN,
        double contactHalfWidthM,
        bool includeEnergyDiagnostics = true,
        bool includeForcePointVelocity = true) noexcept;

    [[nodiscard]] std::size_t getActiveModeCount() const noexcept;
    [[nodiscard]] double getSampleRateHz() const noexcept;
    [[nodiscard]] double getModeFrequencyHz(std::size_t zeroBasedMode) const noexcept;
    [[nodiscard]] double getModeDampingPerSecond(std::size_t zeroBasedMode) const noexcept;
    [[nodiscard]] double getModeForceProjection(
        std::size_t zeroBasedMode,
        double contactHalfWidthM) const noexcept;
    [[nodiscard]] double getStoredEnergyJ() const noexcept;
    [[nodiscard]] double getObservationDisplacementM() const noexcept;
    [[nodiscard]] double getObservationVelocityMPerSecond() const noexcept;
    [[nodiscard]] bool isPrepared() const noexcept;
    [[nodiscard]] bool isFinite() const noexcept;
    [[nodiscard]] bool usesAvx2Kernel() const noexcept;

private:
    [[nodiscard]] bool advanceModeExactly(
        std::size_t modeIndex,
        double appliedModalForceN) noexcept;

    [[nodiscard]] bool calculateModalForceProjection(
        std::size_t modeIndex,
        double contactHalfWidthM,
        double& projection) const noexcept;

    [[nodiscard]] double calculateStoredEnergyJ() const noexcept;
    void clearPreparedState() noexcept;

    // Structure-of-arrays: each hot field is contiguous and independently
    // 32-byte aligned. The projection buffer is reused within each sample.
    alignas(32) std::array<double, maximumModeCount> displacementM_{};
    alignas(32) std::array<double, maximumModeCount> velocityMPerSecond_{};
    alignas(32) std::array<double, maximumModeCount> angularFrequencySquared_{};
    alignas(32) std::array<double, maximumModeCount> inverseModalMassOmegaSquared_{};
    alignas(32) std::array<double, maximumModeCount> dampingPerSecond_{};
    alignas(32) std::array<double, maximumModeCount> transitionCosine_{};
    alignas(32) std::array<double, maximumModeCount> transitionSineOverFrequency_{};
    alignas(32) std::array<double, maximumModeCount> forceShape_{};
    alignas(32) std::array<double, maximumModeCount> observationShape_{};
    alignas(32) std::array<double, maximumModeCount> frequencyHz_{};
    alignas(32) std::array<double, maximumModeCount> waveNumberRadPerM_{};
    alignas(32) std::array<double, maximumModeCount> forceProjection_{};

    std::size_t activeModeCount_{};
    double sampleRateHz_{};
    double modalMassKg_{};
    double speakingLengthM_{};
    double forcePositionM_{};
    bool avx2Enabled_{};
    bool prepared_{};
};

static_assert(alignof(StringModalModel) >= 32U);

} // namespace physical_piano::physics::string
