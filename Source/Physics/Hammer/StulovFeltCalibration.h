#pragma once

#include <optional>

namespace physical_piano::physics::hammer {

// Literature-derived medium-hammer prior from Stulov (1995), JASA 97(4),
// Table I and Table II. It is not a calibration of the separate Estonia
// Parlour scale profile bundled with this project.
struct StulovFeltProfile final {
    int midiNote{};
    double forceScaleN{};
    double compressionExponent{};
    double relaxationTimeSeconds{};
    double hysteresisRatio{};
    double stringDiameterM{};
    double hammerCrownRadiusM{};
};

class StulovFeltCalibration final {
public:
    StulovFeltCalibration() = delete;

    // Uses MIDI A0/A3/A6 anchors (21/57/93). F0, tau0 and string diameter
    // are log-interpolated; p and epsilon are linearly interpolated.
    // Notes outside the anchor range are clamped to the nearest anchor.
    [[nodiscard]] static std::optional<StulovFeltProfile> forMidiNote(
        int midiNote) noexcept;
};

} // namespace physical_piano::physics::hammer
