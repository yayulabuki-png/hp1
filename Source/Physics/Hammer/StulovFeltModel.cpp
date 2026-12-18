#include "StulovFeltModel.h"

#include <algorithm>
#include <cmath>

namespace physical_piano::physics::hammer {
namespace {

[[nodiscard]] bool positiveFinite(double value) noexcept {
    return std::isfinite(value) && value > 0.0;
}

[[nodiscard]] bool nonNegativeFinite(double value) noexcept {
    return std::isfinite(value) && value >= 0.0;
}

} // namespace

StulovFeltError StulovFeltModel::prepare(
    const StulovFeltConfiguration& configuration) noexcept {
    reset();

    if (!positiveFinite(configuration.forceScaleN)) {
        return StulovFeltError::InvalidForceScale;
    }
    if (!std::isfinite(configuration.compressionExponent) ||
        configuration.compressionExponent <= 1.0) {
        return StulovFeltError::InvalidExponent;
    }
    if (!positiveFinite(configuration.relaxationTimeSeconds)) {
        return StulovFeltError::InvalidRelaxationTime;
    }
    if (!nonNegativeFinite(configuration.hysteresisRatio) ||
        configuration.hysteresisRatio >= 1.0) {
        return StulovFeltError::InvalidHysteresisRatio;
    }

    configuration_ = configuration;
    prepared_ = true;
    return StulovFeltError::None;
}

void StulovFeltModel::reset() noexcept {
    configuration_ = {};
    memoryState_ = 0.0;
    prepared_ = false;
}

void StulovFeltModel::resetState() noexcept {
    memoryState_ = 0.0;
}

StulovFeltEvaluation StulovFeltModel::evaluate(
    double normalizedCompression) const noexcept {
    if (!prepared_) {
        return {StulovFeltError::InvalidState};
    }
    if (!nonNegativeFinite(normalizedCompression)) {
        return {StulovFeltError::InvalidCompression};
    }

    const double elastic = compressionPower(normalizedCompression);
    const double rawForce = configuration_.forceScaleN *
        (elastic - configuration_.hysteresisRatio * memoryState_);
    const double freeEnergy =
        calculateFreeEnergyPerNormalizedUnit(normalizedCompression);
    const double dissipation =
        calculateDissipationRatePerNormalizedUnit(normalizedCompression);

    if (!std::isfinite(elastic) || !std::isfinite(rawForce) ||
        !std::isfinite(freeEnergy) || !std::isfinite(dissipation) ||
        freeEnergy < 0.0 || dissipation < 0.0) {
        return {StulovFeltError::NumericalFailure};
    }

    return {
        StulovFeltError::None,
        configuration_.forceScaleN * elastic,
        std::max(0.0, rawForce),
        freeEnergy,
        dissipation
    };
}

StulovFeltError StulovFeltModel::advance(
    double normalizedCompressionStart,
    double normalizedCompressionEnd,
    double timeStepSeconds) noexcept {
    if (!prepared_) {
        return StulovFeltError::InvalidState;
    }
    if (!nonNegativeFinite(normalizedCompressionStart) ||
        !nonNegativeFinite(normalizedCompressionEnd)) {
        return StulovFeltError::InvalidCompression;
    }
    if (!positiveFinite(timeStepSeconds)) {
        return StulovFeltError::InvalidTimeStep;
    }

    const double tau = configuration_.relaxationTimeSeconds;
    const double ratio = timeStepSeconds / tau;
    const double decay = std::exp(-ratio);
    const double oneMinusDecay = -std::expm1(-ratio);
    const double g0 = compressionPower(normalizedCompressionStart);
    const double g1 = compressionPower(normalizedCompressionEnd);
    const double rampWeight = ratio < 1.0e-4
        ? ratio * (0.5 + ratio * (-1.0 / 6.0 +
            ratio * (1.0 / 24.0 - ratio / 120.0)))
        : 1.0 - oneMinusDecay / ratio;
    const double newState =
        decay * memoryState_ +
        oneMinusDecay * g0 +
        rampWeight * (g1 - g0);

    if (!std::isfinite(decay) || !std::isfinite(oneMinusDecay) ||
        !std::isfinite(g0) || !std::isfinite(g1) ||
        !std::isfinite(rampWeight) || !nonNegativeFinite(newState)) {
        return StulovFeltError::NumericalFailure;
    }

    memoryState_ = newState;
    return StulovFeltError::None;
}

double StulovFeltModel::getMemoryState() const noexcept {
    return memoryState_;
}

bool StulovFeltModel::isPrepared() const noexcept {
    return prepared_;
}

bool StulovFeltModel::isFinite() const noexcept {
    return prepared_ &&
        positiveFinite(configuration_.forceScaleN) &&
        std::isfinite(configuration_.compressionExponent) &&
        configuration_.compressionExponent > 1.0 &&
        positiveFinite(configuration_.relaxationTimeSeconds) &&
        nonNegativeFinite(configuration_.hysteresisRatio) &&
        configuration_.hysteresisRatio < 1.0 &&
        nonNegativeFinite(memoryState_);
}

double StulovFeltModel::compressionPower(
    double normalizedCompression) const noexcept {
    if (normalizedCompression == 0.0) {
        return 0.0;
    }
    return std::pow(normalizedCompression, configuration_.compressionExponent);
}

double StulovFeltModel::calculateFreeEnergyPerNormalizedUnit(
    double normalizedCompression) const noexcept {
    const double p = configuration_.compressionExponent;
    const double epsilon = configuration_.hysteresisRatio;
    const double z = memoryState_;
    const double zPower = z == 0.0 ? 0.0 : std::pow(z, (p + 1.0) / p);
    return configuration_.forceScaleN *
        (std::pow(normalizedCompression, p + 1.0) / (p + 1.0) -
         epsilon * normalizedCompression * z +
         epsilon * p * zPower / (p + 1.0));
}

double StulovFeltModel::calculateDissipationRatePerNormalizedUnit(
    double normalizedCompression) const noexcept {
    const double p = configuration_.compressionExponent;
    const double z = memoryState_;
    const double rootState = z == 0.0 ? 0.0 : std::pow(z, 1.0 / p);
    const double compressionPowerValue = compressionPower(normalizedCompression);
    const double product =
        (normalizedCompression - rootState) *
        (compressionPowerValue - z);
    const double scale =
        configuration_.forceScaleN *
        configuration_.hysteresisRatio /
        configuration_.relaxationTimeSeconds;

    return std::max(0.0, scale * product);
}

} // namespace physical_piano::physics::hammer
