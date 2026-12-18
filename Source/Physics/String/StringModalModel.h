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
    InvalidPosition,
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

class StringModalModel final {
public:
    static constexpr std::size_t maximumModeCount = 64U;

    StringModalModel() = default;

    // Call outside the audio callback. Frequencies, shapes, damping, and
    // exact one-sample transition coefficients are precomputed here.
    [[nodiscard]] StringModalError prepare(
        const StringPhysicalParameters& physicalParameters,
        const StringModalConfiguration& configuration) noexcept;

    // Clears modal displacement and velocity without changing the prepared model.
    void reset() noexcept;

    // Advances one sample with a point force held constant over this sample.
    // The observation point is interior to the ideal simply-supported string;
    // this is not yet a moving-bridge or soundboard coupling solution.
    // No allocation, locking, trigonometric functions, or exponentials occur here.
    [[nodiscard]] StringModalSample processSample(double appliedForceN) noexcept;

    [[nodiscard]] std::size_t getActiveModeCount() const noexcept;
    [[nodiscard]] double getSampleRateHz() const noexcept;
    [[nodiscard]] double getModeFrequencyHz(std::size_t zeroBasedMode) const noexcept;
    [[nodiscard]] double getModeDampingPerSecond(std::size_t zeroBasedMode) const noexcept;
    [[nodiscard]] double getStoredEnergyJ() const noexcept;
    [[nodiscard]] double getObservationDisplacementM() const noexcept;
    [[nodiscard]] double getObservationVelocityMPerSecond() const noexcept;
    [[nodiscard]] bool isPrepared() const noexcept;
    [[nodiscard]] bool isFinite() const noexcept;

private:
    struct ModeState final {
        double displacementM{};
        double velocityMPerSecond{};
        double angularFrequencySquared{};
        double dampingPerSecond{};
        double transitionCosine{};
        double transitionSineOverFrequency{};
        double forceShape{};
        double observationShape{};
        double frequencyHz{};
    };

    [[nodiscard]] static bool advanceModeExactly(
        ModeState& mode,
        double modalMassKg,
        double appliedModalForceN) noexcept;

    [[nodiscard]] double calculateStoredEnergyJ() const noexcept;

    std::array<ModeState, maximumModeCount> modes_{};
    std::size_t activeModeCount_{};
    double sampleRateHz_{};
    double modalMassKg_{};
    bool prepared_{};
};

} // namespace physical_piano::physics::string
