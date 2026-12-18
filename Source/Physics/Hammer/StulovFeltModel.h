#pragma once

#include <array>
#include <cstddef>

namespace physical_piano::physics::hammer {

class StulovFeltPowerTable final {
public:
    static constexpr std::size_t entryCount = 2049U;
    static constexpr float minimumCompression = 0.05F;
    static constexpr float maximumCompression = 8.0F;

    [[nodiscard]] bool prepare(float compressionExponent) noexcept;
    [[nodiscard]] bool evaluate(
        float normalizedCompression,
        float& compressionPower) const noexcept;
    [[nodiscard]] bool isPreparedFor(float compressionExponent) const noexcept;

private:
    std::array<float, entryCount> values_{};
    std::array<float, entryCount> derivatives_{};
    float compressionExponent_{};
    float step_{};
    float inverseStep_{};
    bool prepared_{};
};

enum class StulovFeltError {
    None = 0,
    InvalidForceScale,
    InvalidExponent,
    InvalidRelaxationTime,
    InvalidHysteresisRatio,
    InvalidCompression,
    InvalidTimeStep,
    InvalidState,
    NumericalFailure
};

struct StulovFeltConfiguration final {
    double forceScaleN{};
    double compressionExponent{};
    double relaxationTimeSeconds{};
    double hysteresisRatio{};
    // Optional immutable table owned by the note template. It must outlive
    // every voice using this configuration. Null retains the exact pow fallback.
    const StulovFeltPowerTable* compressionPowerTable{};
};

struct StulovFeltEvaluation final {
    StulovFeltError error{StulovFeltError::None};
    float elasticForceN{};
    float contactForceN{};
    float storedFreeEnergyPerNormalizedUnit{};
    float dissipationRatePerNormalizedUnitW{};

    [[nodiscard]] explicit operator bool() const noexcept {
        return error == StulovFeltError::None;
    }
};

class StulovFeltModel final {
public:
    StulovFeltModel() = default;

    // Parameters are sourced from a string/hammer-specific calibration.
    [[nodiscard]] StulovFeltError prepare(
        const StulovFeltConfiguration& configuration) noexcept;

    void reset() noexcept;
    void resetState() noexcept;

    // Evaluates F0 * max(0, u^p - epsilon*z) without changing memory state.
    [[nodiscard]] StulovFeltEvaluation evaluate(
        float normalizedCompression,
        bool includeEnergyDiagnostics = true) const noexcept;

    // Exact first-order-hold update for linearly varying g(u)=u^p.
    [[nodiscard]] StulovFeltError advance(
        float normalizedCompressionStart,
        float normalizedCompressionEnd,
        float timeStepSeconds) noexcept;

    [[nodiscard]] float getMemoryState() const noexcept;
    [[nodiscard]] bool isPrepared() const noexcept;
    [[nodiscard]] bool isFinite() const noexcept;

private:
    [[nodiscard]] float compressionPower(float normalizedCompression) const noexcept;
    [[nodiscard]] float calculateFreeEnergyPerNormalizedUnit(
        float normalizedCompression) const noexcept;
    [[nodiscard]] float calculateDissipationRatePerNormalizedUnit(
        float normalizedCompression) const noexcept;

    struct RuntimeConfiguration final {
        float forceScaleN{};
        float compressionExponent{};
        float relaxationTimeSeconds{};
        float hysteresisRatio{};
    };
    RuntimeConfiguration configuration_{};
    const StulovFeltPowerTable* compressionPowerTable_{};
    float memoryState_{};
    mutable float cachedCompression_{};
    mutable float cachedCompressionPower_{};
    mutable bool compressionPowerCacheValid_{};
    float cachedTimeStepSeconds_{};
    float cachedDecay_{};
    float cachedOneMinusDecay_{};
    float cachedRampWeight_{};
    bool timeStepCacheValid_{};
    bool prepared_{};
};

} // namespace physical_piano::physics::hammer
