#pragma once

#include "core/PrintModifier.h"

#include <TopoDS_Shape.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>

#include <string>
#include <vector>

namespace fw {

// Lage eines Druckteils auf dem Bett: Drehung um die festen Achsen X, dann Y, dann Z
// (Grad, um die Teilmitte) und Verschiebung der Teilmitte gegenueber der Bettmitte.
struct PrintPlacement {
    double rx = 0, ry = 0, rz = 0;
    double x = 0, y = 0;
    bool isDefault() const;
};

// Drehung um den Mittelpunkt des Begrenzungsquaders von shape
gp_Trsf placementRotation(const PrintPlacement& p, const TopoDS_Shape& shape);
TopoDS_Shape placeForPrint(const TopoDS_Shape& shape, const PrintPlacement& p);
// Modifikatoren mitdrehen (gedrehte Quader werden durch ihren Begrenzungsquader ersetzt)
std::vector<PrintModifier> placeModifiers(const std::vector<PrintModifier>& mods, const PrintPlacement& p,
                                          const TopoDS_Shape& shape);
// Neue Lage, in der eine Flaeche mit der (bereits gedrehten) Normalen n nach unten zeigt
PrintPlacement layFlat(const PrintPlacement& p, const gp_Dir& n);
// Druckgerechte Lage automatisch: auf die groesste ebene Auflage (Flaechen gleicher Normale
// in derselben Ebene zusammengezaehlt), bei Gleichstand die niedrigere Lage
PrintPlacement autoOrient(const TopoDS_Shape& shape);
// Zusaetzliche Drehung um eine feste Achse (0 = X, 1 = Y, 2 = Z)
PrintPlacement rotateBy(const PrintPlacement& p, int axis, double degrees);

std::string placementToText(int key, const PrintPlacement& p);
bool placementFromText(const std::string& text, int& key, PrintPlacement& p);

} // namespace fw
