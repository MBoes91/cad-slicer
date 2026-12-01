#pragma once

#include <TopoDS_Shape.hxx>
#include <gp_Pnt.hxx>
#include <gp_Pnt2d.hxx>

#include <string>
#include <vector>

namespace fw {

// Technische Zeichnung: Ansichten des Koerpers mit verdeckten Kanten (HLR),
// Mittelpunkte von Kreisen fuer Durchmesser-Bemassung. Alle Masse in mm (Modell).
enum class DrawingDir { Front, Top, Left, Right, Bottom, Back, Iso };

const char* drawingDirName(DrawingDir d);

struct DrawingCircle {
    double cx = 0, cy = 0, r = 0;
};

struct ProjectedView {
    DrawingDir dir = DrawingDir::Front;
    std::vector<std::vector<gp_Pnt2d>> visible; // sichtbare Kanten (Polylinien)
    std::vector<std::vector<gp_Pnt2d>> hidden;  // verdeckte Kanten
    std::vector<DrawingCircle> circles;          // als Kreis sichtbare Bohrungen/Bolzen
    std::vector<std::vector<gp_Pnt2d>> section;  // Schnittflaechen (geschlossene Umrisse, zu schraffieren)
    double xmin = 0, ymin = 0, xmax = 0, ymax = 0;
    bool empty() const { return visible.empty(); }
    double width() const { return xmax - xmin; }
    double height() const { return ymax - ymin; }
};

// Ansicht berechnen; x nach rechts, y nach oben (Blattkoordinaten, Massstab 1:1)
ProjectedView projectView(const TopoDS_Shape& body, DrawingDir dir, bool withHidden = true);

// Schnittansicht: Koerper an der Ebene durch 'cut' (Normale = Blickrichtung) schneiden, den Teil
// zum Betrachter hin entfernen und den Rest in Blickrichtung dir zeigen (ohne verdeckte Kanten).
// Die Schnittflaechen stehen in 'section'.
ProjectedView projectSection(const TopoDS_Shape& body, DrawingDir dir, const gp_Pnt& cut);

// Modellpunkt in die Blattkoordinaten einer Ansicht projizieren (wie projectView)
gp_Pnt2d projectPoint(DrawingDir dir, const gp_Pnt& p);

// Verschiedene Lagen (aufsteigend, ab xmin bzw. ymin) der sichtbaren Kanten parallel zur
// anderen Achse: Grundlage fuer Kettenmasse. Nur Kanten ab minLen werden beruecksichtigt.
std::vector<double> edgePositions(const ProjectedView& v, bool xAxis, double minLen = 0.5);

// Groesster Normmassstab (10:1 … 1:50), bei dem 'need' mm Modell in 'avail' mm Blatt passen
double standardScale(double need, double avail);
// "1:2", "2:1", "1:1"
std::string scaleText(double scale);

} // namespace fw
