#pragma once

#include <TopoDS_Shape.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>

#include <cstdint>
#include <string>
#include <vector>

namespace fw {

// Druckgerecht pruefen: Ueberhaenge, zu duenne Wände, zu kleine Loecher und die
// Auflageflaeche auf dem Bett – direkt am Modell, noch vor dem Slicen.
struct PrintCheckOptions {
    double overhangAngle = 45;  // Grad gegen die Senkrechte, ab dem ein Ueberhang Stuetzen braucht
    double minWall = 0.8;       // darunter wird die Wand nicht sauber gedruckt (2 Linien à 0,4 mm)
    double warnWall = 1.2;      // darunter: knapp (nur 2–3 Linien)
    double minHole = 2.0;       // kleinere Loecher werden meist zu eng oder wachsen zu
    double bedTolerance = 0.05; // so nah am Boden zaehlt eine Flaeche als Auflage
};

enum class CheckClass : std::uint8_t { Ok, Bed, Overhang, Warn, Thin, SmallHole };

struct CheckHole {
    double diameter = 0;
    gp_Pnt center;    // Modellkoordinaten
    bool horizontal = false;
};

struct PrintCheckResult {
    // Dreiecke in Modellkoordinaten (je 3 Punkte) mit Klasse
    std::vector<gp_Pnt> points;
    std::vector<CheckClass> cls;
    std::vector<float> thickness; // je Dreieck, < 0 = nicht gemessen bzw. dicker als warnWall

    double totalArea = 0;
    double overhangArea = 0;
    double thinArea = 0;
    double warnArea = 0;
    double bedArea = 0;
    double minThickness = -1; // kleinste gemessene Wandstaerke (< warnWall), sonst -1
    std::vector<CheckHole> smallHoles;
    double height = 0;

    bool ok() const { return overhangArea < 1 && thinArea < 0.5 && smallHoles.empty() && bedArea > 1; }
};

// lage: Drehung in die Drucklage (Ergebnis bleibt in Modellkoordinaten)
PrintCheckResult checkPrintability(const TopoDS_Shape& shape, const PrintCheckOptions& opt,
                                   const gp_Trsf& lage = gp_Trsf());

} // namespace fw
