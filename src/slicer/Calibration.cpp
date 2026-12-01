#include "slicer/Calibration.h"

#include "core/SketchGeometry.h"
#include "core/SketchText.h"

#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCone.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <gp.hxx>
#include <gp_Ax3.hxx>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace fw {

namespace {

TopoDS_Shape fuse(const TopoDS_Shape& a, const TopoDS_Shape& b)
{
    if (a.IsNull()) return b;
    BRepAlgoAPI_Fuse f(a, b);
    f.SimplifyResult();
    return f.Shape();
}

TopoDS_Shape box(double x0, double y0, double z0, double x1, double y1, double z1)
{
    return BRepPrimAPI_MakeBox(gp_Pnt(x0, y0, z0), gp_Pnt(x1, y1, z1)).Shape();
}

// Text in die Vorderseite (y = 0) einpraegen; ohne Schrift bleibt der Block glatt
TopoDS_Shape engraveFront(const TopoDS_Shape& body, const std::string& text, double cx, double cz, double height, double depth)
{
    try {
        SketchGeometry g;
        const int p = g.addPoint(0, -height / 2);
        const int t = g.addText(p, text, height);
        g.entities[static_cast<size_t>(t)].align = 1;
        g.entities[static_cast<size_t>(t)].style = SkBold;
        // Skizzenebene auf der Vorderseite: x nach rechts, Skizzen-y nach oben, Normale nach vorne (-y)
        const gp_Ax3 plane(gp_Pnt(cx, 0, cz), gp_Dir(0, -1, 0), gp_Dir(1, 0, 0));
        const TopoDS_Shape faces = textFaces(g, g.entities[static_cast<size_t>(t)], plane);
        const TopoDS_Shape tool = BRepPrimAPI_MakePrism(faces, gp_Vec(0, depth + 0.5, 0)).Shape();
        // Werkzeug etwas vor die Flaeche ziehen, damit der Schnitt sauber ist
        gp_Trsf tr;
        tr.SetTranslation(gp_Vec(0, -0.5, 0));
        BRepAlgoAPI_Cut cut(body, tool.Moved(TopLoc_Location(tr)));
        if (!cut.IsDone()) return body;
        return cut.Shape();
    } catch (...) {
        return body;
    }
}

std::string fmt(double v, int dec)
{
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.*f", dec, v);
    std::string s = buf;
    for (char& c : s)
        if (c == '.') c = ',';
    return s;
}

} // namespace

CalibrationPrint temperatureTower(const PrinterProfile& base, int hottest, int coldest, int step)
{
    CalibrationPrint cp;
    cp.name = "Temperaturturm";
    cp.profile = base;
    step = std::max(1, std::abs(step));
    if (coldest > hottest) std::swap(coldest, hottest);
    const int count = std::clamp((hottest - coldest) / step + 1, 1, 12);
    const double blockH = 10.0, plate = 1.0;
    const double w = 32, d = 10;


    TopoDS_Shape shape = box(-8, -2, 0, w, d + 2, plate); // Fuss fuer gute Haftung
    for (int i = 0; i < count; ++i) {
        const int temp = hottest - i * step;
        const double z0 = plate + i * blockH, z1 = z0 + blockH;
        // Block mit Bruecke (16 mm) und 45°-Ueberhang rechts
        TopoDS_Shape b = box(0, 0, z0, 14, d, z1);                    // linke Saeule mit Beschriftung
        b = fuse(b, box(14, 0, z0 + 6, 30, d, z1));                   // Bruecke
        b = fuse(b, box(28, 0, z0, 30, d, z0 + 6));                   // rechte Stuetze der Bruecke
        // 45°-Ueberhang links: waechst ueber 6 mm Hoehe 6 mm nach aussen
        {
            BRepBuilderAPI_MakePolygon poly(gp_Pnt(0, 0, z0), gp_Pnt(-6, 0, z0 + 6), gp_Pnt(-6, 0, z1), gp_Pnt(0, 0, z1), Standard_True);
            const TopoDS_Face f = BRepBuilderAPI_MakeFace(poly.Wire()).Face();
            b = fuse(b, BRepPrimAPI_MakePrism(f, gp_Vec(0, d, 0)).Shape());
        }
        b = engraveFront(b, std::to_string(temp), 7, z0 + blockH / 2, 4.0, 0.6);
        shape = fuse(shape, b);
        CalibrationSection s;
        s.z0 = z0;
        s.z1 = z1;
        s.value = temp;
        s.label = std::to_string(temp) + " °C";
        cp.sections.push_back(s);
        if (i == 0) {
            cp.profile.nozzleTemp = temp;
            cp.profile.nozzleTempFirstLayer = temp;
        } else {
            HeightEvent e;
            e.z = z0;
            e.type = HeightEventType::NozzleTemp;
            e.value = temp;
            cp.profile.events.push_back(e);
        }
    }
    cp.shape = shape;
    cp.profile.supportMode = static_cast<int>(SupportMode::None);
    cp.profile.minLayerTime = std::max(cp.profile.minLayerTime, 5.0);
    return cp;
}

CalibrationPrint retractionTest(const PrinterProfile& base, double from, double to, double step)
{
    CalibrationPrint cp;
    cp.name = "Rückzugstest";
    cp.profile = base;
    step = std::max(0.1, std::abs(step));
    if (to < from) std::swap(from, to);
    const int count = std::clamp(static_cast<int>(std::floor((to - from) / step + 1e-6)) + 1, 1, 15);
    const double sectionH = 5.0, plate = 0.6;
    const double h = plate + count * sectionH;
    TopoDS_Shape shape = box(-4, -4, 0, 44, 4, plate);
    shape = fuse(shape, BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), 4, h).Shape());
    shape = fuse(shape, BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(40, 0, 0), gp_Dir(0, 0, 1)), 4, h).Shape());
    // Kleine Kerbe alle 5 mm an der Aussenseite der linken Saeule, damit man die Abschnitte zaehlen kann
    for (int i = 1; i < count; ++i) {
        const double z = plate + i * sectionH;
        shape = BRepAlgoAPI_Cut(shape, box(-4.5, -1, z - 0.3, -3.4, 1, z + 0.3)).Shape();
    }
    cp.shape = shape;
    for (int i = 0; i < count; ++i) {
        const double len = from + i * step;
        CalibrationSection s;
        s.z0 = plate + i * sectionH;
        s.z1 = s.z0 + sectionH;
        s.value = len;
        s.label = fmt(len, 1) + " mm";
        cp.sections.push_back(s);
        if (i == 0) {
            cp.profile.retractLength = len;
        } else {
            HeightEvent e;
            e.z = s.z0;
            e.type = HeightEventType::RetractLength;
            e.value = len;
            cp.profile.events.push_back(e);
        }
    }
    // Faeden sollen sichtbar werden: immer zurueckziehen, nicht im Teil ausweichen
    cp.profile.combing = false;
    cp.profile.retractMinTravel = 1.0;
    cp.profile.infillDensity = 0.15;
    cp.profile.minLayerTime = 0;
    cp.profile.supportMode = static_cast<int>(SupportMode::None);
    return cp;
}

CalibrationPrint pressureAdvanceTower(const PrinterProfile& base, int mode, double from, double to, double step)
{
    CalibrationPrint cp;
    cp.name = "Linear-Advance-Turm";
    cp.profile = base;
    cp.profile.pressureAdvanceMode = std::clamp(mode, 1, 2);
    step = std::max(0.001, std::abs(step));
    if (to < from) std::swap(from, to);
    const int count = std::clamp(static_cast<int>(std::floor((to - from) / step + 1e-6)) + 1, 1, 20);
    const double sectionH = 5.0, floor = 1.0, side = 40.0, wall = 2 * base.lineWidth;
    const double h = floor + count * sectionH;
    // Hohles Viereck: Ecken zeigen Ausbeulen (zu wenig) bzw. Luecken (zu viel)
    TopoDS_Shape shape = box(0, 0, 0, side, side, h);
    shape = BRepAlgoAPI_Cut(shape, box(wall, wall, floor, side - wall, side - wall, h + 1)).Shape();
    for (int i = 1; i < count; ++i) {
        const double z = floor + i * sectionH;
        shape = BRepAlgoAPI_Cut(shape, box(-0.5, side / 2 - 1, z - 0.3, 0.4, side / 2 + 1, z + 0.3)).Shape();
    }
    cp.shape = shape;
    for (int i = 0; i < count; ++i) {
        const double k = from + i * step;
        CalibrationSection s;
        s.z0 = floor + i * sectionH;
        s.z1 = s.z0 + sectionH;
        s.value = k;
        s.label = (cp.profile.pressureAdvanceMode == 2 ? "Advance " : "K ") + fmt(k, 3);
        cp.sections.push_back(s);
        if (i == 0) {
            cp.profile.pressureAdvance = k;
        } else {
            HeightEvent e;
            e.z = s.z0;
            e.type = HeightEventType::PressureAdvance;
            e.value = k;
            cp.profile.events.push_back(e);
        }
    }
    // Schnell und mit wechselnder Geschwindigkeit, damit der Effekt sichtbar wird
    cp.profile.perimeters = 2;
    cp.profile.outerWallSpeed = std::max(base.outerWallSpeed, 80.0);
    cp.profile.innerWallSpeed = std::max(base.innerWallSpeed, 80.0);
    cp.profile.topLayers = 0;
    cp.profile.infillDensity = 0;
    cp.profile.minLayerTime = 0;
    cp.profile.supportMode = static_cast<int>(SupportMode::None);
    return cp;
}

double flowCubeWall(const PrinterProfile& p)
{
    return 2 * p.lineWidth;
}

CalibrationPrint flowCube(const PrinterProfile& base)
{
    CalibrationPrint cp;
    cp.name = "Flusstest";
    cp.profile = base;
    cp.shape = box(0, 0, 0, 20, 20, 10);
    cp.profile.perimeters = 2;
    cp.profile.topLayers = 0;
    cp.profile.bottomLayers = 3;
    cp.profile.infillDensity = 0;
    cp.profile.ironingMode = static_cast<int>(IroningMode::Off);
    cp.profile.adaptiveLayers = false;
    CalibrationSection s;
    s.z0 = 0;
    s.z1 = 10;
    s.value = flowCubeWall(base);
    s.label = "Wand " + fmt(s.value, 2) + " mm";
    cp.sections.push_back(s);
    return cp;
}

double fitTestClearance(int i)
{
    return 0.1 * std::clamp(i, 0, 5);
}

CalibrationPrint fitTest(const PrinterProfile& base)
{
    CalibrationPrint cp;
    cp.name = "Passungstest";
    cp.profile = base;
    const double pitch = 14, t = 5, depth = 18;
    TopoDS_Shape plate = box(0, 0, 0, 6 * pitch + 2, depth, t);
    for (int i = 0; i < 6; ++i) {
        const double cx = 8 + i * pitch;
        const double r = (10 + fitTestClearance(i)) / 2;
        BRepAlgoAPI_Cut cut(plate, BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(cx, depth / 2 + 1, -1), gp::DZ()), r, t + 2).Shape());
        if (cut.IsDone()) plate = cut.Shape();
        plate = engraveFront(plate, std::to_string(i), cx, t / 2, 3.2, 0.6);
    }
    // Bolzen Ø10 mit kleiner Fase oben, daneben
    const gp_Pnt pc(6 * pitch + 12, depth / 2 + 1, 0);
    TopoDS_Shape pin = BRepPrimAPI_MakeCylinder(gp_Ax2(pc, gp::DZ()), 5, 11.5).Shape();
    pin = fuse(pin, BRepPrimAPI_MakeCone(gp_Ax2(pc.Translated(gp_Vec(0, 0, 11.5)), gp::DZ()), 5, 4.5, 0.5).Shape());
    cp.shape = fuse(plate, pin);
    CalibrationSection s;
    s.z0 = 0;
    s.z1 = 12;
    s.label = "Bohrungen 0-5 (+0,0 … +0,5 mm)";
    cp.sections.push_back(s);
    return cp;
}

double flowFromMeasurement(double currentFlowPercent, double expectedWall, double measuredWall)
{
    if (measuredWall <= 1e-6) return currentFlowPercent;
    return currentFlowPercent * expectedWall / measuredWall;
}

CalibrationPrint scaleCross(const PrinterProfile& base, double size, double height)
{
    CalibrationPrint cp;
    cp.name = "Maßstab-Kreuz";
    cp.profile = base;
    const double arm = 10, armH = 4;
    TopoDS_Shape s = box(0, size / 2 - arm / 2, 0, size, size / 2 + arm / 2, armH);
    s = fuse(s, box(size / 2 - arm / 2, 0, 0, size / 2 + arm / 2, size, armH));
    s = fuse(s, box(size / 2 - arm / 2, size / 2 - arm / 2, 0, size / 2 + arm / 2, size / 2 + arm / 2, height));
    cp.shape = s;
    cp.profile.infillDensity = std::min(base.infillDensity, 0.15);
    CalibrationSection sec;
    sec.z0 = 0;
    sec.z1 = height;
    sec.value = size;
    sec.label = "X/Y " + fmt(size, 0) + " mm, Z " + fmt(height, 0) + " mm";
    cp.sections.push_back(sec);
    return cp;
}

double scaleFromMeasurement(double currentPercent, double nominal, double measured)
{
    if (measured <= 1e-6 || nominal <= 1e-6) return currentPercent;
    return currentPercent * nominal / measured;
}

double eStepsFromMeasurement(double currentSteps, double requested, double measured)
{
    if (measured <= 1e-6) return currentSteps;
    return currentSteps * requested / measured;
}

std::string eStepsTestGcode(int nozzleTemp, double length)
{
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << "; FormWerk E-Schritte-Test: " << length << " mm Filament foerdern\n"
      << "; Vorher 120 mm ueber dem Extrudereingang am Filament markieren.\n"
      << "M117 Heize auf " << nozzleTemp << " C\n"
      << "M109 S" << nozzleTemp << "\n"
      << "M83 ; Extruder relativ\n"
      << "M117 Foerdere " << length << " mm\n"
      << "G1 E" << length << " F100\n"
      << "M400\n"
      << "M82\n"
      << "M104 S0\n"
      << "M117 Abstand zur Markierung messen\n";
    return o.str();
}

std::string eStepsSaveGcode(double steps)
{
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o.setf(std::ios::fixed);
    o.precision(2);
    o << "; FormWerk: neue E-Schritte setzen und speichern\n"
      << "M92 E" << steps << "\n"
      << "M500 ; im EEPROM speichern\n"
      << "M117 E-Schritte " << steps << "\n";
    return o.str();
}

} // namespace fw
