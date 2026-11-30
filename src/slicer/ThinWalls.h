#pragma once

#include "slicer/MeshSlicer.h"

#include <vector>

namespace fw {

// Duenne Bereiche (schmaler als zwei Linienbreiten) als Mittellinie mit
// wechselnder Linienbreite drucken statt sie wegzulassen.
struct ThinLine {
    Polygon2 points;
    std::vector<float> width; // je Punkt, mm
};

// areas: geschlossene Flaechen in mm (beliebige Orientierung, Loecher erlaubt).
// Ergebnis: Mittellinien mit der lokalen Breite (zwischen minWidth und maxWidth).
std::vector<ThinLine> medialLines(const std::vector<Polygon2>& areas, double minWidth, double maxWidth, double minLength);

} // namespace fw
