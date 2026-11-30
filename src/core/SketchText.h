#pragma once

#include "core/SketchGeometry.h"

#include <TopoDS_Shape.hxx>
#include <gp_Ax3.hxx>

#include <string>
#include <utility>
#include <vector>

namespace fw {

// Glyphenflaechen eines Skizzentextes (Entitaet vom Typ Text) in der Ebene 'plane'
// (Skizzenkoordinaten -> Raum). Wirft, wenn keine Schrift gefunden wird oder der Text leer ist.
TopoDS_Shape textFaces(const SketchGeometry& g, const SkEntity& e, const gp_Ax3& plane = gp_Ax3());

// Umrisslinien des Textes in Skizzenkoordinaten (fuer die Anzeige im Skizzenfenster)
using Polyline2d = std::vector<std::pair<double, double>>;
std::vector<Polyline2d> textOutlines(const SketchGeometry& g, const SkEntity& e);

// Achsparalleles Rechteck um den Text in Skizzenkoordinaten (x0, y0, x1, y1); false bei leerem Text
bool textBounds(const SketchGeometry& g, const SkEntity& e, double box[4]);

} // namespace fw
