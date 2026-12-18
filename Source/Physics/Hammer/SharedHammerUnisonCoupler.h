#pragma once

#include "../String/StringModalModel.h"
#include "HammerCrownModel.h"
#include "StulovFeltModel.h"

#include <array>
#include <cstddef>
#include <span>

namespace physical_piano::physics::hammer {

enum class SharedHammerError {
    None = 0,
    InvalidHammerMass,
    InvalidCompressionScale,
    InvalidCrownRadius,
    InvalidStringCount,
    InvalidStringPointer,
    StringNotPrepared,
    SampleRateMismatch,
    InvalidInitialVelocity,
    Inactive,
    FeltModelFailure,
    StringModelFailure,
    NumericalFailure
};

struct SharedHammerSample final {
    SharedHammerError error{SharedHammerError::None};
    double hammerPositionM{};
    double hammerVelocityMPerSecond{};
    double hammerAccelerationMPerSecondSquared{};
    double totalContactForceN{};
    double storedMechanicalEnergyJ{};
    double dissipatedEnergyJ{};
    double energyBalanceResidualJ{};
    bool energyDiagnosticsAvailable{};
    std::array<double, 3U> stringObservationVelocitiesMPerSecond{};
    std::array<double, 3U> stringContactForcesN{};
    std::array<double, 3U> stringContactHalfWidthsM{};
    std::size_t stringCount{};
    std::size_t activeContactCount{};

    [[nodiscard]] explicit operator bool() const noexcept {
        return error == SharedHammerError::None;
    }
};

class SharedHammerUnisonCoupler final {
public:
    static constexpr std::size_t maximumStringsPerCourse = 3U;

    SharedHammerUnisonCoupler() = default;

    // Compatibility path: one compression scale for all strings and zero
    // crown radius, which explicitly selects point excitation.
    [[nodiscard]] SharedHammerError prepare(
        double hammerMassKg,
        double normalizedCompressionScaleM,
        std::span<physical_piano::physics::string::StringModalModel* const> strings,
        std::span<const StulovFeltConfiguration> feltConfigurations) noexcept;

    // Finite-width path: every string has its own physical compression scale,
    // while the shared hammer has one key-dependent crown radius.
    [[nodiscard]] SharedHammerError prepare(
        double hammerMassKg,
        double hammerCrownRadiusM,
        std::span<const double> compressionScalesM,
        std::span<physical_piano::physics::string::StringModalModel* const> strings,
        std::span<const StulovFeltConfiguration> feltConfigurations,
        bool enableEnergyDiagnostics = true) noexcept;

    [[nodiscard]] SharedHammerError trigger(
        double initialHammerVelocityMPerSecond) noexcept;
    void reset() noexcept;
    [[nodiscard]] SharedHammerSample processSample() noexcept;

    [[nodiscard]] bool isPrepared() const noexcept;
    [[nodiscard]] bool isActive() const noexcept;
    [[nodiscard]] std::size_t getStringCount() const noexcept;
    [[nodiscard]] double getHammerPositionM() const noexcept;
    [[nodiscard]] double getHammerVelocityMPerSecond() const noexcept;
    [[nodiscard]] double getHammerCrownRadiusM() const noexcept;
    [[nodiscard]] double getDissipatedEnergyJ() const noexcept;
    [[nodiscard]] bool isFinite() const noexcept;

private:
    [[nodiscard]] double normalizedCompression(
        std::size_t stringIndex,
        double hammerPositionM,
        double stringDisplacementM) const noexcept;
    [[nodiscard]] double calculateStoredMechanicalEnergyJ() const noexcept;

    std::array<physical_piano::physics::string::StringModalModel*,
               maximumStringsPerCourse> strings_{};
    std::array<StulovFeltModel, maximumStringsPerCourse> feltModels_{};
    std::array<double, maximumStringsPerCourse> compressionScalesM_{};
    std::size_t stringCount_{};
    double hammerMassKg_{};
    double hammerCrownRadiusM_{};
    double sampleRateHz_{};
    double hammerPositionM_{};
    double hammerVelocityMPerSecond_{};
    double initialHammerKineticEnergyJ_{};
    double initialStringEnergyJ_{};
    double initialFeltEnergyJ_{};
    double dissipatedEnergyJ_{};
    bool prepared_{};
    bool active_{};
    bool energyDiagnosticsEnabled_{true};
};

} // namespace physical_piano::physics::hammer
