#pragma once

namespace physical_piano::physics::hammer {

enum class HammerCrownError {
    None = 0,
    InvalidMidiNote,
    InvalidCrownRadius,
    InvalidIndentation,
    NumericalFailure
};

struct HammerCrownContactGeometry final {
    HammerCrownError error{HammerCrownError::None};
    double crownRadiusM{};
    double indentationM{};
    double contactHalfWidthM{};

    [[nodiscard]] explicit operator bool() const noexcept {
        return error == HammerCrownError::None;
    }
};

class HammerCrownModel final {
public:
    HammerCrownModel() = delete;

    // Stulov (1995), A Simple Grand Piano Hammer Felt Model, Table 1:
    // A0/A3/A6 crown radii are 17/11/5 mm. Values between anchors are
    // logarithmically interpolated and values outside are clamped.
    [[nodiscard]] static HammerCrownError radiusForMidiNote(
        int midiNote,
        double& radiusM) noexcept;

    // Circular-arc crown approximation. Indentation is a physical length,
    // not the dimensionless Stulov compression variable.
    [[nodiscard]] static HammerCrownError contactHalfWidth(
        double crownRadiusM,
        double indentationM,
        double& halfWidthM) noexcept;

    [[nodiscard]] static HammerCrownContactGeometry evaluate(
        int midiNote,
        double indentationM) noexcept;
};

} // namespace physical_piano::physics::hammer
