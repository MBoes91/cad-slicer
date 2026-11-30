#pragma once

#include <TopoDS_Shape.hxx>
#include <gp_Pnt.hxx>

#include <string>
#include <utility>
#include <vector>

namespace fw {

// Ergebniszeilen "Bezeichnung" -> "Wert mit Einheit" (deutsches Zahlenformat)
using MeasureLines = std::vector<std::pair<std::string, std::string>>;

// Kurzname der Auswahl, z. B. "Fläche (eben)", "Kante (Kreis)", "Punkt"
std::string shapeLabel(const TopoDS_Shape& s);
// Eine Auswahl: Flaeche -> Inhalt, Durchmesser; Kante -> Laenge, Radius; Punkt -> Lage
MeasureLines measureOne(const TopoDS_Shape& s);
// Zwei Auswahlen: kuerzester Abstand (mit dX/dY/dZ), Winkel bei Ebenen/Geraden, Mittenabstand bei Kreisen.
// p1/p2: naechstgelegene Punkte (fuer die Masslinie)
MeasureLines measureTwo(const TopoDS_Shape& a, const TopoDS_Shape& b, gp_Pnt* p1 = nullptr, gp_Pnt* p2 = nullptr);

// Werkstoffe fuer die Masse (Dichte in g/cm³)
struct Material {
    std::string name;
    double density;
};
const std::vector<Material>& materials();
double materialDensity(const std::string& name, double fallback = 1.24);

struct MassProperties {
    double volume = 0, area = 0;     // mm³, mm²
    double mass = 0;                 // g (massiv)
    gp_Pnt center;                   // Schwerpunkt
    double size[3] = {0, 0, 0};      // Abmessungen X, Y, Z
    double filamentLength = 0;       // m Filament 1,75 mm fuer den massiven Koerper
};
MassProperties massProperties(const TopoDS_Shape& body, double density);

std::string formatNumber(double v, int decimals);

} // namespace fw
