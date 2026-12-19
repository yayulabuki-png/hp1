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
    float hammerPositionM{};
    float hammerVelocityMPerSecond{};
    float hammerAccelerationMPerSecondSquared{};
    float totalContactForceN{};
    float storedMechanicalEnergyJ{};
    float dissipatedEnergyJ{};
    float energyBalanceResidualJ{};
    bool energyDiagnosticsAvailable{};
    std::array<float, 3U> stringObservationVelocitiesMPerSecond{};
    std::array<float, 3U> stringContactForcesN{};
    std::array<float, 3U> stringContactHalfWidthsM{};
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
        float hammerMassKg,
        float normalizedCompressionScaleM,
        std::span<physical_piano::physics::string::StringModalModel* const> strings,
        std::span<const StulovFeltConfiguration> feltConfigurations) noexcept;

    // Finite-width path: every string has its own physical compression scale,
    // while the shared hammer has one key-dependent crown radius.
    // mirrorEquivalentStringStates defaults to true for the public/general
    // coupling contract. Set false only when the caller owns the models and
    // treats string zero as authoritative after exact-equivalence is proven.
    [[nodiscard]] SharedHammerError prepare(
        float hammerMassKg,
        float hammerCrownRadiusM,
        std::span<const float> compressionScalesM,
        std::span<physical_piano::physics::string::StringModalModel* const> strings,
        std::span<const StulovFeltConfiguration> feltConfigurations,
        bool enableEnergyDiagnostics = true,
        bool mirrorEquivalentStringStates = true) noexcept;

    // Rebind a pre-prepared note-template coupler to exact prepared copies of
    // its template strings. The caller owns the clone relationship; this path
    // validates count/rate/mode layout but deliberately skips the cold full
    // coefficient-equivalence scan already performed during prepare().
    [[nodiscard]] bool rebindEquivalentStrings(
        std::span<physical_piano::physics::string::StringModalModel* const> strings) noexcept;

    [[nodiscard]] SharedHammerError trigger(
        float initialHammerVelocityMPerSecond) noexcept;
    void reset() noexcept;
    [[nodiscard]] SharedHammerSample processSample() noexcept;

    [[nodiscard]] bool isPrepared() const noexcept;
    [[nodiscard]] bool isActive() const noexcept;
    // True only when all unison strings are exactly equivalent and the
    // runtime (diagnostic-free) path can advance one representative.
    [[nodiscard]] bool usesEquivalentStringFastPath() const noexcept;
    [[nodiscard]] std::size_t getStringCount() const noexcept;
    [[nodiscard]] float getHammerPositionM() const noexcept;
    [[nodiscard]] float getHammerVelocityMPerSecond() const noexcept;
    [[nodiscard]] float getHammerCrownRadiusM() const noexcept;
    [[nodiscard]] float getDissipatedEnergyJ() const noexcept;
    [[nodiscard]] bool isFinite() const noexcept;

private:
    [[nodiscard]] float normalizedCompression(
        std::size_t stringIndex,
        float hammerPositionM,
        float stringDisplacementM) const noexcept;
    [[nodiscard]] float calculateStoredMechanicalEnergyJ() const noexcept;

    std::array<physical_piano::physics::string::StringModalModel*,
               maximumStringsPerCourse> strings_{};
    std::array<StulovFeltModel, maximumStringsPerCourse> feltModels_{};
    std::array<float, maximumStringsPerCourse> compressionScalesM_{};
    std::array<float, maximumStringsPerCourse> inverseCompressionScalesM_{};
    std::size_t stringCount_{};
    float hammerMassKg_{};
    float hammerCrownRadiusM_{};
    float sampleRateHz_{};
    float timeStepSeconds_{};
    float hammerPositionM_{};
    float hammerVelocityMPerSecond_{};
    float initialHammerKineticEnergyJ_{};
    float initialStringEnergyJ_{};
    float initialFeltEnergyJ_{};
    float dissipatedEnergyJ_{};
    bool prepared_{};
    bool active_{};
    bool energyDiagnosticsEnabled_{true};
    bool equivalentStringFastPath_{};
    bool mirrorEquivalentStringStates_{true};
};

} // namespace physical_piano::physics::hammer
