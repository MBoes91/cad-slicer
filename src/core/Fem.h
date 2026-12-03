#pragma once

#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <functional>
#include <string>
#include <vector>

namespace fw {

// Festigkeitsanalyse (lineare Statik) auf einem Voxelgitter:
// der Koerper wird in gleich grosse Wuerfel zerlegt (8-Knoten-Hexaeder), Flaechen werden
// festgehalten oder belastet, das Gleichungssystem loest ein vorkonditioniertes CG-Verfahren.

struct FemMaterial {
    std::string name;
    double E = 3500;       // Elastizitaetsmodul in MPa
    double nu = 0.36;      // Querkontraktionszahl
    double strength = 50;  // Streckgrenze/Zugfestigkeit in MPa (fuer den Sicherheitsfaktor)
    double density = 1.24; // g/cm3
};
// Typische Werte; gedruckte Teile sind quer zu den Schichten deutlich schwaecher
const std::vector<FemMaterial>& femMaterials();

struct FemLoad {
    std::vector<TopoDS_Face> faces;
    gp_Vec force;           // Gesamtkraft in N, gleichmaessig auf die Flaechen verteilt
    bool normal = false;    // true: |force| als Druck senkrecht auf die Flaechen
};

struct FemSetup {
    TopoDS_Shape body;
    std::vector<TopoDS_Face> fixed;
    std::vector<FemLoad> loads;
    FemMaterial material;
    int resolution = 45;    // Voxel entlang der laengsten Kante
    int maxIterations = 6000;
    double tolerance = 1e-6;
};

struct FemResult {
    bool ok = false;
    std::string error;
    // Gitter
    gp_Pnt origin;
    double h = 0;
    int nx = 0, ny = 0, nz = 0;              // Anzahl Voxel je Richtung
    std::vector<int> elementOf;              // Voxel -> Element (-1 = leer), Index i + nx*(j + ny*k)
    std::vector<int> nodeOf;                 // Gitterknoten -> Knoten (-1 = unbenutzt), (nx+1)(ny+1)(nz+1)
    int elements = 0, nodes = 0;
    std::vector<double> displacement;        // 3 je Knoten, mm
    std::vector<double> nodeStress;          // von Mises je Knoten (gemittelt), MPa
    std::vector<double> elementStress;       // von Mises je Element, MPa
    std::vector<char> constrained;           // je Knoten: 1 fest, 2 belastet
    double maxStress = 0;                    // ohne Spitzen direkt an Einspannung/Lastangriff
    double peakStress = 0;                   // echtes Maximum (inkl. Spitzen)
    double maxDisplacement = 0;
    gp_Pnt maxStressAt, maxDisplacementAt;
    double safety = 0;                       // Festigkeit / maxStress
    double volume = 0;                       // mm3 (Voxel)
    double mass = 0;                         // g
    int iterations = 0;
    double residual = 0;

    // Werte an einem beliebigen Punkt im/auf dem Koerper (trilinear aus den Knoten)
    gp_Vec displacementAt(const gp_Pnt& p) const;
    double stressAt(const gp_Pnt& p) const;
};

// progress(Anteil 0..1, Text) == false bricht ab
FemResult solveFem(const FemSetup& setup, const std::function<bool(double, const std::string&)>& progress = {});

// Element-Steifigkeitsmatrix des Einheitswuerfels (24x24, E = 1), fuer Tests
std::vector<double> femUnitStiffness(double nu);

} // namespace fw
