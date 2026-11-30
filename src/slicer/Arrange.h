#pragma once

#include <TopoDS_Shape.hxx>
#include <gp_Trsf.hxx>

#include <vector>

namespace fw {

// Ein Druckbett mit mehreren angeordneten Teilen.
struct BedPlate {
    std::vector<int> parts;        // Indizes in die uebergebene Teileliste
    std::vector<gp_Trsf> moves;    // je Teil: Lage auf dem Bett (Unterseite auf Z=0, Gruppe um den Ursprung)
    std::vector<bool> turned;      // je Teil: um 90 Grad um Z gedreht, damit es passt
    TopoDS_Shape shape;            // alle Teile als Verbund
    double sizeX = 0, sizeY = 0;   // belegte Flaeche
};

struct ArrangeResult {
    std::vector<BedPlate> plates;
    std::vector<int> tooBig;       // Teile, die auch allein nicht auf das Bett passen
};

// Ordnet die (bereits gedrehten) Teile zeilenweise auf moeglichst wenigen Betten an.
// usableX/usableY: nutzbare Bettflaeche (ohne Rand fuer Skirt/Brim), spacing: Abstand zwischen Teilen.
ArrangeResult arrangeOnBed(const std::vector<TopoDS_Shape>& parts, double usableX, double usableY, double maxZ,
                           double spacing);

} // namespace fw
