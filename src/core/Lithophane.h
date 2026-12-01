#pragma once

#include <TopoDS_Shape.hxx>

#include <vector>

namespace fw {

// Lithophane bzw. Bild-Relief aus einem Graustufenbild.
struct LithophaneOptions {
    enum class Mode { Lithophane, Relief };
    Mode mode = Mode::Lithophane;  // Lithophane: dunkel = dick (im Gegenlicht dunkel); Relief: hell = hoch
    bool invert = false;
    double width = 100;            // Bildbreite in mm (Hoehe folgt dem Seitenverhaeltnis)
    double minThickness = 0.8;     // duennste Stelle
    double maxThickness = 3.0;     // dickste Stelle
    double frame = 3.0;            // Rahmenbreite in mm (0 = kein Rahmen), Rahmen in voller Dicke
    double resolution = 0.4;       // Rasterabstand in mm
    double curveAngle = 0;         // 0 = flach, sonst um diesen Winkel (Grad) gebogen, z. B. 120 fuer einen Lampenschirm
};

// gray: Zeilen von oben nach unten, Werte 0 (schwarz) .. 1 (weiss), cols x rows.
// Ergebnis: Platte in der XY-Ebene, Bild-Oberseite nach +Z, linke untere Ecke im Ursprung
// (gebogen: Bogen um die Z-Achse... siehe Implementierung). Wirft bei leerem Bild.
TopoDS_Shape makeLithophane(const std::vector<double>& gray, int cols, int rows, const LithophaneOptions& opt,
                            int* triangles = nullptr);

} // namespace fw
