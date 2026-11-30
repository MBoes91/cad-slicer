#pragma once

#include "core/SketchGeometry.h"

#include <Geom2d_Curve.hxx>

#include <string>
#include <utility>
#include <vector>

namespace fw {

// 2D-Kurve einer Skizzenentitaet (Skizzenkoordinaten); wirft bei entarteter Geometrie
Handle(Geom2d_Curve) entityCurve2d(const SketchGeometry& g, const SkEntity& e);
// Punktfolge entlang der Entitaet (fuer Anzeige und Trefferpruefung)
std::vector<std::pair<double, double>> entityPolyline(const SketchGeometry& g, int entity, int samples = 64);

// Stutzen: das Stueck der Entitaet zwischen den naechsten Schnittpunkten um (x, y) entfernen
bool trimEntity(SketchGeometry& g, int entity, double x, double y, std::string* error = nullptr);
// Dehnen: freies Ende (das naeher an (x, y)) bis zur naechsten Kurve verlaengern
bool extendEntity(SketchGeometry& g, int entity, double x, double y, std::string* error = nullptr);

// Zusammenhaengende Kette (gemeinsame oder koinzidente Punkte) ab einer Entitaet
std::vector<int> connectedChain(const SketchGeometry& g, int entity);
// Versatz der Kette um 'distance' zu der Seite, auf der (x, y) liegt; distance < 0: Abstand = Lage von (x, y).
// Liefert die neuen Entitaeten (leer bei Fehler). usedDistance: tatsaechlicher Abstand.
std::vector<int> offsetChain(SketchGeometry& g, int entity, double x, double y, double distance,
                             double* usedDistance = nullptr, std::string* error = nullptr);

// Kopien: an einer Linie spiegeln, rechteckig oder rund anordnen. Liefert die neuen Entitaeten.
std::vector<int> mirrorEntities(SketchGeometry& g, const std::vector<int>& entities, int mirrorLine);
std::vector<int> rectPatternEntities(SketchGeometry& g, const std::vector<int>& entities, int count1, double dx1, double dy1,
                                     int count2, double dx2, double dy2);
std::vector<int> circPatternEntities(SketchGeometry& g, const std::vector<int>& entities, double cx, double cy, int count,
                                     double angleDeg);

} // namespace fw
