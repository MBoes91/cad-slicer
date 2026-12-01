#pragma once

#include <TopoDS_Shape.hxx>

#include <map>
#include <string>
#include <vector>

namespace fw {

// 3MF (3D Manufacturing Format): Netze mit Farben und Druckeinstellungen.
struct ThreeMFObject {
    std::string name;
    TopoDS_Shape shape;    // Volumenkoerper aus dem Dreiecksnetz (bzw. Verbund mehrerer Netze)
    std::string color;     // "#rrggbb" oder leer
    int triangles = 0;
};

struct ThreeMFFile {
    std::vector<ThreeMFObject> objects;         // je Bauteil auf der Druckplatte ein Objekt
    std::map<std::string, std::string> files;   // zusaetzliche Dateien (z. B. Metadata/*.config), Name -> Inhalt
    std::string title;
    std::string application;                    // Programm, das die Datei geschrieben hat
};

// Liest eine 3MF-Datei. Wirft std::runtime_error mit verstaendlicher Meldung.
ThreeMFFile read3mf(const std::string& path);
ThreeMFFile read3mfMemory(const std::string& bytes);

// Schreibt die Objekte (Koordinaten wie gegeben, Millimeter) samt Farben und Zusatzdateien.
// deflection: Sehnenfehler der Vernetzung in mm.
bool write3mf(const std::string& path, const ThreeMFFile& file, double deflection = 0.01);
std::string write3mfMemory(const ThreeMFFile& file, double deflection = 0.01);

// Dreiecksnetz -> Volumenkoerper (Knoten 0-basiert). Wirft bei leerem Netz.
TopoDS_Shape meshToSolid(const std::vector<double>& xyz, const std::vector<int>& tri);

} // namespace fw
