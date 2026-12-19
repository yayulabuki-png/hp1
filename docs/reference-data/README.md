# 88-Key Reference Data

This directory preserves the two independent reference profiles used by the string-parameter layer.

## Estonia Parlour scale

- Source: J. Engelbrecht, A. Mägi and A. Stulov, "Grand Piano Manufacturing in Estonia: The Problem of Piano Scaling", Proceedings of the Estonian Academy of Sciences, Engineering 5(2), 1999, Table 1, printed pages 12-13.
- DOI: https://doi.org/10.3176/eng.1999.2.06
- Source PDF: https://homes.ioc.ee/stulov/Engart.pdf
- Scope: the 88-note string scale for the medium-sized Estonia Parlour piano.
- Fields include speaking length, hammer strike location, strings per note, per-string tension, linear density, steel-core diameter and winding-wire diameters.

## Willey average inharmonicity

- Attribution: Anthony Willey's "88 Average Inharmonicity Constants from A0 to C8", posted on the Piano Technicians Guild Pianotech forum on 2020-07-12.
- Source: https://my.ptg.org/communities/community-home/digestviewer/viewthread?CommunityKey=6265a40b-9fd2-4152-a628-bd7c7d770cbf&GroupId=43&MessageKey=6de86f98-a71b-437d-90f9-9f5c99bcb9a4&tab=digestviewer
- Scope: average/idealized B values from A0 through C8, derived from multiple pianos according to the post.

## Critical interpretation rules

1. These are different source profiles. Willey's average B values are not measured B values for the Estonia Parlour instrument.
2. Do not combine them into a single measured-instrument calibration. They are exposed through separate API functions and separate data structures.
3. The Estonia table contains blanks for winding-wire fields. Those blanks are retained as absent optional values; they are not zero and are not estimated.
4. The Estonia table does not provide a complete per-string Young's modulus or effective bending-rigidity table.
5. Do not calculate a wound string's bending rigidity by treating its total outside diameter as a homogeneous solid rod. A composite wound-string model or a string-specific measured B value is required.
6. The plain circular-wire formula in `InharmonicityModel` is only valid for a homogeneous solid circular wire and is explicitly named accordingly.
7. The embedded C++ records in `Source/Calibration/PianoScale.cpp` are compiled into the application so the instrument does not depend on a working-directory-relative CSV file at runtime.

## Unit convention

The Estonia SI CSV uses metres, kilograms per metre and newtons. All DSP parameters are stored as `double`. The Willey B coefficient is dimensionless.

## Redistribution note

The Estonia paper is identified as CC BY 4.0 by the ResearchGate record accompanying the source package. The Willey forum post did not identify an explicit redistribution license in the source review. Attribution and the original URL are retained; do not claim a license that the source did not state.
