#include "HammerCrownModel.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace physical_piano::physics::hammer {
namespace {

struct CrownAnchor final {
    int midiNote;
    float radiusM;
};

constexpr std::array<CrownAnchor, 3U> anchors{{
    {21, 0.017F},
    {57, 0.011F},
    {93, 0.005F}
}};

[[nodiscard]] bool positiveFinite(float value) noexcept {
    return std::isfinite(value) && value > 0.0F;
}

[[nodiscard]] bool nonNegativeFinite(float value) noexcept {
    return std::isfinite(value) && value >= 0.0F;
}

[[nodiscard]] float interpolateLog(
    float first,
    float second,
    float proportion) noexcept {
    return std::exp(std::log(first) +
                    proportion * (std::log(second) - std::log(first)));
}

} // namespace

HammerCrownError HammerCrownModel::radiusForMidiNote(
    int midiNote,
    float& radiusM) noexcept {
    radiusM = 0.0F;
    if (midiNote < 0 || midiNote > 127) {
        return HammerCrownError::InvalidMidiNote;
    }

    for (const auto& anchor : anchors) {
        if (midiNote == anchor.midiNote) {
            radiusM = anchor.radiusM;
            return HammerCrownError::None;
        }
    }

    if (midiNote <= anchors.front().midiNote) {
        radiusM = anchors.front().radiusM;
        return HammerCrownError::None;
    }
    if (midiNote >= anchors.back().midiNote) {
        radiusM = anchors.back().radiusM;
        return HammerCrownError::None;
    }

    for (std::size_t index = 0U; index + 1U < anchors.size(); ++index) {
        const auto& first = anchors[index];
        const auto& second = anchors[index + 1U];
        if (midiNote >= first.midiNote && midiNote <= second.midiNote) {
            const float proportion =
                static_cast<float>(midiNote - first.midiNote) /
                static_cast<float>(second.midiNote - first.midiNote);
            radiusM = interpolateLog(
                first.radiusM, second.radiusM, proportion);
            return positiveFinite(radiusM)
                ? HammerCrownError::None
                : HammerCrownError::NumericalFailure;
        }
    }

    return HammerCrownError::NumericalFailure;
}

HammerCrownError HammerCrownModel::contactHalfWidth(
    float crownRadiusM,
    float indentationM,
    float& halfWidthM) noexcept {
    halfWidthM = 0.0F;
    if (!positiveFinite(crownRadiusM)) {
        return HammerCrownError::InvalidCrownRadius;
    }
    if (!nonNegativeFinite(indentationM)) {
        return HammerCrownError::InvalidIndentation;
    }

    const float indentation = std::min(indentationM, crownRadiusM);
    const float radicand = indentation *
        (2.0F * crownRadiusM - indentation);
    if (!nonNegativeFinite(radicand)) {
        return HammerCrownError::NumericalFailure;
    }

    halfWidthM = std::sqrt(radicand);
    return nonNegativeFinite(halfWidthM)
        ? HammerCrownError::None
        : HammerCrownError::NumericalFailure;
}

HammerCrownContactGeometry HammerCrownModel::evaluate(
    int midiNote,
    float indentationM) noexcept {
    HammerCrownContactGeometry result;
    result.indentationM = indentationM;
    result.error = radiusForMidiNote(midiNote, result.crownRadiusM);
    if (result.error != HammerCrownError::None) {
        return result;
    }

    result.error = contactHalfWidth(
        result.crownRadiusM, indentationM, result.contactHalfWidthM);
    return result;
}

} // namespace physical_piano::physics::hammer
