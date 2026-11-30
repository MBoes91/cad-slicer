#pragma once

#include "slicer/MeshSlicer.h"
#include "slicer/PrinterProfile.h"
#include "core/PrintModifier.h"

#include <TopoDS_Shape.hxx>
#include <gp_Vec.hxx>

#include <functional>
#include <string>
#include <vector>

namespace fw {

enum class PathType { Skirt, OuterWall, InnerWall, Solid, Infill, Brim, Support, Bridge, Ironing, ThinWall };

struct ToolPath {
    PathType type;
    Polygon2 points;
    bool closed;
    std::vector<unsigned char> overhang = {}; // je Abschnitt: 1 = liegt ueber Luft (nur Waende)
    std::vector<float> width = {};            // je Punkt: Linienbreite in mm (duenne Waende; leer = Standard)
};

struct SlicedLayer {
    double z;
    double height;
    std::vector<ToolPath> paths;
    std::vector<HeightEvent> events; // vor dieser Schicht ausgefuehrt
    std::vector<Polygon2> travels;   // Leerfahrten (fuer die Vorschau)
    double slowdown = 1.0;           // < 1: wegen Mindestschichtzeit verlangsamt
    std::vector<unsigned char> travelRetract; // je Leerfahrt: 1 = mit Rueckzug
};

struct SliceResult {
    bool ok = false;
    bool cancelled = false;
    std::string error;
    std::string gcode;
    std::vector<SlicedLayer> layers;   // fuer die Schichtvorschau
    std::vector<std::string> warnings;
    // Filamentverbrauch je Farbe (bei Filamentwechseln), in Druckreihenfolge
    struct ColorUse { std::string color; int fromLayer; double grams; };
    std::vector<ColorUse> colors;
    double filamentMm = 0;
    double filamentGrams = 0;
    double filamentCost = 0;
    double estimatedSeconds = 0;
    double sizeX = 0, sizeY = 0, sizeZ = 0;
};

// Slicer: Koerper -> Schichten -> Wand/Fuellung -> Marlin-G-Code.
// Das Teil wird mittig auf das Druckbett gestellt (tiefster Punkt auf Z=0).
// progress(0..1) wird regelmaessig aufgerufen; gibt sie false zurueck, wird abgebrochen.
using ProgressFn = std::function<bool(double)>;
// offsetX/offsetY: Verschiebung der Teilmitte gegenueber der Bettmitte (mm).
SliceResult slice(const TopoDS_Shape& body, const PrinterProfile& profile, const ProgressFn& progress = {},
                  const std::vector<PrintModifier>& modifiers = {}, double offsetX = 0, double offsetY = 0);

// Verschiebung, mit der der Slicer das Teil auf das Bett stellt (mittig, Unterseite auf Z=0).
// Um den Ursprung skalieren (je Achse; gleich = exakt, sonst als Freiform)
TopoDS_Shape scaleShape(const TopoDS_Shape& shape, double fx, double fy, double fz);
gp_Vec bedPlacement(const TopoDS_Shape& body, const PrinterProfile& profile, double offsetX = 0, double offsetY = 0);

} // namespace fw
