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
    float displacementM{};
    float velocityMPerSecond{};
    float forcePointVelocityMPerSecond{};
    float storedEnergyJ{};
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
    [[nodiscard]] StringModalError scaleState(float amplitudeScale) noexcept;

    // Point-force compatibility path.
    [[nodiscard]] StringModalSample processSample(float appliedForceN) noexcept;

    // Applies the total hammer force over a normalized uniform spatial window
    // centred at the configured strike point. The window is clipped to the
    // speaking string and renormalized when it reaches either termination.
    // No allocation or locks occur here. Spatial projection remains scalar;
    // the state transition uses an aligned AVX2 kernel when supported.
    [[nodiscard]] StringModalSample processSample(
        float appliedForceN,
        float contactHalfWidthM,
        bool includeEnergyDiagnostics = true,
        bool includeForcePointVelocity = true) noexcept;

    [[nodiscard]] std::size_t getActiveModeCount() const noexcept;
    [[nodiscard]] float getSampleRateHz() const noexcept;
    [[nodiscard]] float getModeFrequencyHz(std::size_t zeroBasedMode) const noexcept;
    [[nodiscard]] float getModeDampingPerSecond(std::size_t zeroBasedMode) const noexcept;
    [[nodiscard]] float getModeForceProjection(
        std::size_t zeroBasedMode,
        float contactHalfWidthM) const noexcept;
    [[nodiscard]] float getStoredEnergyJ() const noexcept;
    [[nodiscard]] float getObservationDisplacementM() const noexcept;
    [[nodiscard]] float getObservationVelocityMPerSecond() const noexcept;
    // Exact equivalence gate for collapsing a nominally identical unison course.
    [[nodiscard]] bool hasSamePreparedConfigurationAndState(
        const StringModalModel& other) const noexcept;
    // Copies dynamic modal state only; prepared coefficients must match exactly.
    [[nodiscard]] bool copyStateFrom(const StringModalModel& source) noexcept;
    // Hot-path copy for a pair whose full coefficients were already
    // compared by hasSamePreparedConfigurationAndState() at prepare time.
    [[nodiscard]] bool copyStateFromKnownEquivalent(
        const StringModalModel& source) noexcept;
    [[nodiscard]] bool isPrepared() const noexcept;
    [[nodiscard]] bool isFinite() const noexcept;
    [[nodiscard]] bool usesAvx2Kernel() const noexcept;
    [[nodiscard]] bool usesFmaKernel() const noexcept;

private:
    struct ContactGeometry final {
        float halfWidthM{};
        float leftM{};
        float rightM{};
        float spanM{};
        bool pointForce{};
        bool interior{};
    };

    [[nodiscard]] bool calculateContactGeometry(
        float contactHalfWidthM,
        ContactGeometry& geometry) const noexcept;

    [[nodiscard]] bool advanceModeExactly(
        std::size_t modeIndex,
        float appliedModalForceN) noexcept;

    [[nodiscard]] bool calculateModalForceProjection(
        std::size_t modeIndex,
        const ContactGeometry& geometry,
        float& projection) const noexcept;

    [[nodiscard]] float calculateStoredEnergyJ() const noexcept;
    [[nodiscard]] bool hasSamePreparedConfiguration(
        const StringModalModel& other) const noexcept;
    void clearPreparedState() noexcept;

    // Structure-of-arrays: each hot field is contiguous and independently
    // 32-byte aligned. The projection buffer is reused within each sample.
    alignas(32) std::array<float, maximumModeCount> displacementM_{};
    alignas(32) std::array<float, maximumModeCount> velocityMPerSecond_{};
    alignas(32) std::array<float, maximumModeCount> angularFrequencySquared_{};
    alignas(32) std::array<float, maximumModeCount> inverseModalMassOmegaSquared_{};
    alignas(32) std::array<float, maximumModeCount> dampingPerSecond_{};
    alignas(32) std::array<float, maximumModeCount> transitionCosine_{};
    alignas(32) std::array<float, maximumModeCount> transitionSineOverFrequency_{};
    alignas(32) std::array<float, maximumModeCount> forceShape_{};
    alignas(32) std::array<float, maximumModeCount> observationShape_{};
    alignas(32) std::array<float, maximumModeCount> frequencyHz_{};
    alignas(32) std::array<float, maximumModeCount> waveNumberRadPerM_{};
    alignas(32) std::array<float, maximumModeCount> forceProjection_{};

    std::size_t activeModeCount_{};
    float sampleRateHz_{};
    float observationDisplacementM_{};
    float observationVelocityMPerSecond_{};
    float modalMassKg_{};
    float speakingLengthM_{};
    float forcePositionM_{};
    bool avx2Enabled_{};
    bool fmaEnabled_{};
    bool prepared_{};
};

static_assert(alignof(StringModalModel) >= 32U);
// FMA runtime dispatch is stored per prepared modal model.

} // namespace physical_piano::physics::string
