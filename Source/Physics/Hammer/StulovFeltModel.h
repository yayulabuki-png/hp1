#pragma once

namespace physical_piano::physics::hammer {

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
};

struct StulovFeltEvaluation final {
    StulovFeltError error{StulovFeltError::None};
    double elasticForceN{};
    double contactForceN{};
    double storedFreeEnergyPerNormalizedUnit{};
    double dissipationRatePerNormalizedUnitW{};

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
        double normalizedCompression,
        bool includeEnergyDiagnostics = true) const noexcept;

    // Exact first-order-hold update for linearly varying g(u)=u^p.
    [[nodiscard]] StulovFeltError advance(
        double normalizedCompressionStart,
        double normalizedCompressionEnd,
        double timeStepSeconds) noexcept;

    [[nodiscard]] double getMemoryState() const noexcept;
    [[nodiscard]] bool isPrepared() const noexcept;
    [[nodiscard]] bool isFinite() const noexcept;

private:
    [[nodiscard]] double compressionPower(double normalizedCompression) const noexcept;
    [[nodiscard]] double calculateFreeEnergyPerNormalizedUnit(
        double normalizedCompression) const noexcept;
    [[nodiscard]] double calculateDissipationRatePerNormalizedUnit(
        double normalizedCompression) const noexcept;

    StulovFeltConfiguration configuration_{};
    double memoryState_{};
    mutable double cachedCompression_{};
    mutable double cachedCompressionPower_{};
    mutable bool compressionPowerCacheValid_{};
    double cachedTimeStepSeconds_{};
    double cachedDecay_{};
    double cachedOneMinusDecay_{};
    double cachedRampWeight_{};
    bool timeStepCacheValid_{};
    bool prepared_{};
};

} // namespace physical_piano::physics::hammer
