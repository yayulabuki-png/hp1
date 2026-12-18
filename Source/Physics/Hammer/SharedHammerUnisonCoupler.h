#pragma once

#include "../String/StringModalModel.h"
#include "StulovFeltModel.h"

#include <array>
#include <cstddef>
#include <span>

namespace physical_piano::physics::hammer {

enum class SharedHammerError {
    None = 0,
    InvalidHammerMass,
    InvalidCompressionScale,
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
    std::array<double, 3U> stringContactForcesN{};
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

    // Strings must be prepared with their observation point at the hammer strike
    // coordinate. Each string gets its own felt memory state, but all contact
    // forces act on one shared hammer mass.
    [[nodiscard]] SharedHammerError prepare(
        double hammerMassKg,
        double normalizedCompressionScaleM,
        std::span<physical_piano::physics::string::StringModalModel* const> strings,
        std::span<const StulovFeltConfiguration> feltConfigurations) noexcept;

    // Starts a new strike without clearing resonating string states.
    [[nodiscard]] SharedHammerError trigger(
        double initialHammerVelocityMPerSecond) noexcept;

    void reset() noexcept;

    // One sample of staggered explicit contact coupling. Forces are evaluated
    // from the beginning-of-step compression and held constant over this sample.
    // The returned energy ledger exposes the discrete coupling balance for audit.
    [[nodiscard]] SharedHammerSample processSample() noexcept;

    [[nodiscard]] bool isPrepared() const noexcept;
    [[nodiscard]] bool isActive() const noexcept;
    [[nodiscard]] std::size_t getStringCount() const noexcept;
    [[nodiscard]] double getHammerPositionM() const noexcept;
    [[nodiscard]] double getHammerVelocityMPerSecond() const noexcept;
    [[nodiscard]] double getDissipatedEnergyJ() const noexcept;
    [[nodiscard]] bool isFinite() const noexcept;

private:
    [[nodiscard]] double normalizedCompression(
        double hammerPositionM,
        double stringDisplacementM) const noexcept;

    [[nodiscard]] double calculateStoredMechanicalEnergyJ() const noexcept;

    std::array<physical_piano::physics::string::StringModalModel*,
               maximumStringsPerCourse> strings_{};
    std::array<StulovFeltModel, maximumStringsPerCourse> feltModels_{};
    std::size_t stringCount_{};
    double hammerMassKg_{};
    double compressionScaleM_{};
    double sampleRateHz_{};
    double hammerPositionM_{};
    double hammerVelocityMPerSecond_{};
    double initialHammerKineticEnergyJ_{};
    double initialStringEnergyJ_{};
    double initialFeltEnergyJ_{};
    double dissipatedEnergyJ_{};
    bool prepared_{};
    bool active_{};
};

} // namespace physical_piano::physics::hammer
