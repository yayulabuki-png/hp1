#include "StulovFeltCalibration.h"

#include <array>
#include <cmath>

namespace physical_piano::physics::hammer {
namespace {

struct FeltAnchor final {
    int midiNote;
    double forceScaleN;
    double exponent;
    double relaxationTimeSeconds;
    double hysteresisRatio;
    double stringDiameterM;
};

constexpr std::array<FeltAnchor, 3U> anchors{{
    {21, 200600.0, 2.95, 11.5e-6, 0.947, 0.0049},
    {57, 9430.0,  3.40,  5.5e-6, 0.968, 0.001075},
    {93, 9310.0, 3.12,  2.1e-6, 0.985, 0.000875}
}};

constexpr std::array<double, 3U> crownRadiusM{{
    0.017, 0.011, 0.005
}};

[[nodiscard]] double linearInterpolate(
    double first,
    double second,
    double proportion) noexcept {
    return first + proportion * (second - first);
}

[[nodiscard]] double logInterpolate(
    double first,
    double second,
    double proportion) noexcept {
    return std::exp(std::log(first) +
                    proportion * (std::log(second) - std::log(first)));
}

[[nodiscard]] bool validProfile(const StulovFeltProfile& profile) noexcept {
    return std::isfinite(profile.forceScaleN) && profile.forceScaleN > 0.0 &&
           std::isfinite(profile.compressionExponent) &&
               profile.compressionExponent > 1.0 &&
           std::isfinite(profile.relaxationTimeSeconds) &&
               profile.relaxationTimeSeconds > 0.0 &&
           std::isfinite(profile.hysteresisRatio) &&
               profile.hysteresisRatio >= 0.0 &&
               profile.hysteresisRatio < 1.0 &&
           std::isfinite(profile.stringDiameterM) &&
               profile.stringDiameterM > 0.0 &&
           std::isfinite(profile.hammerCrownRadiusM) &&
               profile.hammerCrownRadiusM > 0.0;
}

} // namespace

std::optional<StulovFeltProfile> StulovFeltCalibration::forMidiNote(
    int midiNote) noexcept {
    if (midiNote < 0 || midiNote > 127) {
        return std::nullopt;
    }

    for (std::size_t index = 0U; index < anchors.size(); ++index) {
        if (midiNote == anchors[index].midiNote) {
            const auto& anchor = anchors[index];
            StulovFeltProfile result{
                midiNote,
                anchor.forceScaleN,
                anchor.exponent,
                anchor.relaxationTimeSeconds,
                anchor.hysteresisRatio,
                anchor.stringDiameterM,
                crownRadiusM[index]
            };
            return validProfile(result)
                ? std::optional<StulovFeltProfile>{result}
                : std::nullopt;
        }
    }

    if (midiNote <= anchors.front().midiNote) {
        const auto& anchor = anchors.front();
        StulovFeltProfile result{
            midiNote,
            anchor.forceScaleN,
            anchor.exponent,
            anchor.relaxationTimeSeconds,
            anchor.hysteresisRatio,
            anchor.stringDiameterM,
            crownRadiusM.front()
        };
        return validProfile(result) ? std::optional<StulovFeltProfile>{result}
                                    : std::nullopt;
    }

    if (midiNote >= anchors.back().midiNote) {
        const auto& anchor = anchors.back();
        StulovFeltProfile result{
            midiNote,
            anchor.forceScaleN,
            anchor.exponent,
            anchor.relaxationTimeSeconds,
            anchor.hysteresisRatio,
            anchor.stringDiameterM,
            crownRadiusM.back()
        };
        return validProfile(result) ? std::optional<StulovFeltProfile>{result}
                                    : std::nullopt;
    }

    for (std::size_t index = 0U; index + 1U < anchors.size(); ++index) {
        const auto& first = anchors[index];
        const auto& second = anchors[index + 1U];
        if (midiNote < first.midiNote || midiNote > second.midiNote) {
            continue;
        }

        const double proportion =
            static_cast<double>(midiNote - first.midiNote) /
            static_cast<double>(second.midiNote - first.midiNote);
        StulovFeltProfile result{
            midiNote,
            logInterpolate(first.forceScaleN, second.forceScaleN, proportion),
            linearInterpolate(first.exponent, second.exponent, proportion),
            logInterpolate(first.relaxationTimeSeconds,
                           second.relaxationTimeSeconds, proportion),
            linearInterpolate(first.hysteresisRatio,
                              second.hysteresisRatio, proportion),
            logInterpolate(first.stringDiameterM,
                           second.stringDiameterM, proportion),
            logInterpolate(crownRadiusM[index],
                           crownRadiusM[index + 1U], proportion)
        };

        return validProfile(result) ? std::optional<StulovFeltProfile>{result}
                                    : std::nullopt;
    }

    return std::nullopt;
}

} // namespace physical_piano::physics::hammer
