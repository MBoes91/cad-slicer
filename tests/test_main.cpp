// Einfache Tests ohne Framework: Bauteil modellieren, slicen, G-Code pruefen.
#include <BRepPrimAPI_MakeBox.hxx>
#include "core/Expression.h"
#include "core/PartDocument.h"
#include "core/PrintPlacement.h"
#include "core/Thread.h"
#include "core/Fit.h"
#include "core/Drawing.h"
#include "core/Assembly.h"
#include "core/StandardParts.h"
#include "core/SheetMetal.h"
#include "core/WorkFeatures.h"
#include "core/SketchOps.h"
#include "core/SketchText.h"
#include "core/Emboss.h"
#include "core/SweepLoft.h"
#include "core/RibDraft.h"
#include "core/Measure.h"
#include "core/PrintCheck.h"
#include "core/ModifyFeatures.h"
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeCone.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <chrono>
#include <BRepBndLib.hxx>
#include <Bnd_Box.hxx>
#include "slicer/Settings.h"
#include "slicer/Slicer.h"
#include "slicer/Arrange.h"
#include "slicer/Calibration.h"
#include "slicer/Cost.h"
#include "core/Zip.h"
#include "core/ThreeMF.h"
#include "core/SpaceMouseHid.h"
#include "core/Lithophane.h"
#include "core/Recovery.h"
#include "core/Gears.h"
#include "core/BoltConnection.h"
#include "core/Thumbnail.h"
#include "core/Version.h"
#include "core/Fem.h"
#include <BRepPrimAPI_MakeBox.hxx>
#include "slicer/PrintJobs.h"
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <filesystem>
#include <BRepBuilderAPI_Transform.hxx>

#include <BRepGProp.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <GProp_GProps.hxx>

#include <gp_Lin.hxx>
#include <cmath>
#include <functional>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <sstream>
#include <string>

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FEHLER %s:%d: %s\n", __FILE__, __LINE__, #cond); ++g_failed; } } while (0)

static double volume(const TopoDS_Shape& s)
{
    GProp_GProps p;
    BRepGProp::VolumeProperties(s, p);
    return p.Mass();
}

static void testExtrudeWithHole()
{
    fw::PartDocument doc;
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    sk->addRectangle(0, 0, 40, 30);
    sk->addCircle(20, 15, 5);
    doc.addFeature(sk);
    auto ex = std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 10.0);
    doc.addFeature(ex);
    CHECK(doc.recompute());
    const double expected = 40 * 30 * 10 - M_PI * 25 * 10;
    CHECK(std::abs(volume(doc.body()) - expected) < 1.0);

    // parametrisch aendern
    ex->setDistance(20.0);
    CHECK(doc.recompute());
    CHECK(std::abs(volume(doc.body()) - 2 * expected) < 2.0);

    // Differenz-Extrusion von oben
    auto sk2 = std::make_shared<fw::Sketch>("Skizze2", fw::SketchPlane::XY, 20.0);
    sk2->addRectangle(0, 0, 10, 30);
    doc.addFeature(sk2);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion2", sk2, -5.0, fw::BooleanOp::Cut));
    CHECK(doc.recompute());
    CHECK(std::abs(volume(doc.body()) - (2 * expected - 10 * 30 * 5)) < 2.0);
    CHECK(!doc.removeFeature(sk));
}

static void testBranchedProfile()
{
    // Rechteck mit Linie quer durch (verzweigte Kontur) und offener Linie
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    sk->addRectangle(0, 0, 40, 30);
    auto& g = sk->geometry();
    auto line = [&](double x0, double y0, double x1, double y1) {
        fw::SkEntity e;
        e.type = fw::SkType::Line;
        e.p0 = g.addPoint(x0, y0);
        e.p1 = g.addPoint(x1, y1);
        g.entities.push_back(e);
    };
    line(15, 0, 15, 30);   // teilt das Rechteck
    line(30, 10, 35, 20);  // offene Linie, wird ignoriert
    const auto regions = sk->regions();
    CHECK(regions.size() == 2);
    fw::PartDocument doc;
    doc.addFeature(sk);
    auto ex = std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 10.0);
    doc.addFeature(ex);
    CHECK(doc.recompute());
    CHECK(std::abs(volume(doc.body()) - 40 * 30 * 10) < 1.0);
    // nur der linke Bereich
    ex->setProfilePicks({gp_Pnt(5, 5, 0)});
    CHECK(doc.recompute());
    CHECK(std::abs(volume(doc.body()) - 15 * 30 * 10) < 1.0);
    const std::string text = doc.toText();
    fw::PartDocument doc2;
    CHECK(doc2.fromText(text));
    CHECK(doc2.recompute());
    CHECK(std::abs(volume(doc2.body()) - 15 * 30 * 10) < 1.0);

    // Kreis im Rechteck mit Linie durch beide: Loch bleibt Loch
    auto sk3 = std::make_shared<fw::Sketch>("Skizze3", fw::SketchPlane::XY);
    sk3->addRectangle(0, 0, 40, 30);
    sk3->addCircle(20, 15, 5);
    auto& g3 = sk3->geometry();
    fw::SkEntity e;
    e.type = fw::SkType::Line;
    e.p0 = g3.addPoint(0, 15);
    e.p1 = g3.addPoint(40, 15);
    g3.entities.push_back(e);
    GProp_GProps gp;
    BRepGProp::SurfaceProperties(sk3->profile(), gp);
    CHECK(std::abs(gp.Mass() - (1200 - M_PI * 25)) < 0.5);
}

static void testTangentArc()
{
    // Bogen, der tangential an das Ende einer Linie anschliesst
    fw::SketchGeometry g;
    const int a = g.addPoint(0, 0), b = g.addPoint(10, 0);
    const int line = g.addLine(a, b);
    const int c = g.addPoint(10, 5), e = g.addPoint(15, 5);
    const int arc = g.addArc(c, b, e);
    CHECK(g.canAdd({fw::ConType::Tangent, line, arc}));
    g.addConstraint({fw::ConType::Tangent, line, arc});
    g.addConstraint({fw::ConType::Horizontal, line});
    // Mittelpunkt verschieben: Tangentialitaet bleibt (Radius senkrecht zur Linie)
    g.drag(c, 12, 6);
    const auto& P = g.points;
    CHECK(std::abs(P[c].x - P[b].x) < 1e-4);
}

static void testSplit()
{
    // 300 x 100 x 20 mm Platte: passt nicht auf 220 x 220
    const TopoDS_Shape plate = BRepPrimAPI_MakeBox(300, 100, 20).Shape();
    fw::SplitPlan plan;
    plan.cuts = fw::autoCuts(plate, 220, 220, 250, plan);
    CHECK(plan.cuts.size() == 1);
    CHECK(plan.cuts.size() == 1 && plan.cuts[0].axis == 0 && std::abs(plan.cuts[0].pos - 150) < 1e-6);

    // Passstifte: Loecher in beiden Haelften, Stifte als eigenes Teil
    auto r = fw::splitBody(plate, plan);
    CHECK(r.ok);
    CHECK(r.parts.size() == 3);
    CHECK(r.connectors >= 2);
    const double hole = M_PI * std::pow(2.5 + 0.2, 2) * (5.5 + 5.5);
    if (r.parts.size() == 3) {
        const double v = volume(r.parts[0].shape) + volume(r.parts[1].shape);
        CHECK(std::abs(v - (300.0 * 100 * 20 - r.connectors * hole)) < 5.0);
        CHECK(r.parts[2].pins);
        CHECK(r.parts[1].explode.X() > 0.5);
    }

    // Zapfen: Volumen bleibt bis auf das Spiel erhalten
    plan.setDefaults(fw::SplitConnector::Peg);
    r = fw::splitBody(plate, plan);
    CHECK(r.ok && r.parts.size() == 2);
    if (r.parts.size() == 2) {
        const double v = volume(r.parts[0].shape) + volume(r.parts[1].shape);
        const double gap = r.connectors * M_PI * (std::pow(3.2, 2) * 8.5 - std::pow(3.0, 2) * 8.0);
        CHECK(std::abs(v - (300.0 * 100 * 20 - gap)) < 5.0);
        CHECK(volume(r.parts[0].shape) > 150.0 * 100 * 20); // Zapfen haengt am ersten Teil
    }

    // Schwalbenschwanz und Schraube laufen durch
    plan.setDefaults(fw::SplitConnector::Dovetail);
    r = fw::splitBody(plate, plan);
    CHECK(r.ok && r.parts.size() == 2 && r.connectors == 1);
    plan.setDefaults(fw::SplitConnector::Screw);
    r = fw::splitBody(plate, plan);
    CHECK(r.ok && r.parts.size() == 2 && r.connectors >= 1);

    // Speichern und Laden
    fw::PartDocument doc;
    doc.splitPlan() = plan;
    fw::PartDocument doc2;
    CHECK(doc2.fromText(doc.toText()));
    CHECK(doc2.splitPlan().cuts.size() == 1 && doc2.splitPlan().connector == fw::SplitConnector::Screw);
}

static void bbox(const TopoDS_Shape& s, double& x0, double& y0, double& z0, double& x1, double& y1, double& z1)
{
    Bnd_Box b;
    BRepBndLib::Add(s, b, false);
    b.SetGap(0);
    b.Get(x0, y0, z0, x1, y1, z1);
}

static void testPlacement()
{
    // 10 x 20 x 40 Quader: hochkant
    const TopoDS_Shape box = BRepPrimAPI_MakeBox(10, 20, 40).Shape();
    fw::PrintPlacement p;
    CHECK(p.isDefault());
    // Flaeche mit Normale +X aufs Bett: X-Ausdehnung wird zur Hoehe
    p = fw::layFlat(p, gp_Dir(1, 0, 0));
    double x0, y0, z0, x1, y1, z1;
    bbox(fw::placeForPrint(box, p), x0, y0, z0, x1, y1, z1);
    CHECK(std::abs((z1 - z0) - 10) < 1e-3);
    CHECK(std::abs((x1 - x0) - 40) < 1e-3);
    // Normale +X zeigt danach nach unten
    gp_Vec n(1, 0, 0);
    n.Transform(fw::placementRotation(p, box));
    CHECK(n.Z() < -0.999);
    // 90 Grad um Z dazu: Y- und X-Ausdehnung tauschen
    p = fw::rotateBy(p, 2, 90);
    bbox(fw::placeForPrint(box, p), x0, y0, z0, x1, y1, z1);
    CHECK(std::abs((y1 - y0) - 40) < 1e-3 && std::abs((z1 - z0) - 10) < 1e-3);

    // Textform
    p.x = 12.5; p.y = -30;
    int key = 0;
    fw::PrintPlacement q;
    CHECK(fw::placementFromText(fw::placementToText(3, p), key, q));
    CHECK(key == 3 && std::abs(q.rx - p.rx) < 1e-9 && std::abs(q.rz - p.rz) < 1e-9 && q.x == 12.5 && q.y == -30);

    // Im Dokument gespeichert
    fw::PartDocument doc;
    doc.setPlacement(-1, p);
    doc.setPlacement(1, fw::PrintPlacement{});   // Standard wird nicht gespeichert
    fw::PartDocument doc2;
    CHECK(doc2.fromText(doc.toText()));
    CHECK(std::abs(doc2.placement(-1).y + 30) < 1e-9 && doc2.placement(1).isDefault());

    // Slicen mit Verschiebung: Druckbewegungen um +40 mm in X verschoben
    fw::PrinterProfile pp;
    const TopoDS_Shape small = BRepPrimAPI_MakeBox(20, 20, 2).Shape();
    auto minX = [](const std::string& g) {
        std::istringstream in(g);
        std::string line;
        double m = 1e9;
        bool layers = false;
        while (std::getline(in, line)) {
            if (line.rfind(";LAYER:", 0) == 0) layers = true;
            if (!layers || line.rfind("G1", 0) != 0 || line.find(" E") == std::string::npos) continue;
            const auto px = line.find(" X");
            if (px != std::string::npos) m = std::min(m, std::stod(line.substr(px + 2)));
        }
        return m;
    };
    auto a = fw::slice(small, pp);
    auto b = fw::slice(small, pp, {}, {}, 40, 0);
    CHECK(a.ok && b.ok);
    if (a.ok && b.ok) CHECK(std::abs(minX(b.gcode) - minX(a.gcode) - 40) < 0.5);
    // Ueber den Rand geschoben: Fehler
    auto c = fw::slice(small, pp, {}, {}, 105, 0);
    CHECK(!c.ok);
}

static void testThread()
{
    // Bolzen M8 x 20 auf einer Platte
    const TopoDS_Shape plate = BRepPrimAPI_MakeBox(gp_Pnt(-10, -10, -5), 20, 20, 5).Shape();
    const TopoDS_Shape bolt = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 0), gp::DZ()), 4, 20).Shape();
    const TopoDS_Shape body = BRepAlgoAPI_Fuse(plate, bolt).Shape();
    const double v0 = volume(body);
    for (auto mode : {fw::ThreadFeature::Mode::Standard, fw::ThreadFeature::Mode::Printable}) {
        fw::ThreadFeature t("Gewinde1");
        t.faces = {gp_Pnt(4, 0, 10)};
        t.mode = mode;
        const auto a = std::chrono::steady_clock::now();
        TopoDS_Shape r;
        try { r = t.apply(body); } catch (const std::exception& e) { std::printf("Gewinde: %s\n", e.what()); }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
        CHECK(!r.IsNull());
        if (r.IsNull()) continue;
        const double v = volume(r);
        std::printf("Bolzen M8: %.0f ms, Volumen %.1f (vorher %.1f), gueltig %d, %s\n", ms, v, v0, int(BRepCheck_Analyzer(r).IsValid()), t.info().size.name.c_str());
        CHECK(t.info().size.name == "M8" && !t.info().internal);
        // Gewinde nimmt Material weg, aber weniger als bis zum Kern
        const double core = 20.0 * M_PI * (std::pow(4, 2) - std::pow(t.info().minor / 2, 2));
        CHECK(v < v0 - 1 && v > v0 - core);
    }
    // Bohrung 8 mm in einem Block: Innengewinde
    const TopoDS_Shape block = BRepPrimAPI_MakeBox(gp_Pnt(-10, -10, 0), 20, 20, 15).Shape();
    const TopoDS_Shape holed = BRepAlgoAPI_Cut(block, BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -1), gp::DZ()), 4, 17).Shape()).Shape();
    fw::ThreadFeature t("Gewinde2");
    t.faces = {gp_Pnt(-4, 0, 7)};
    t.family = fw::ThreadFamily::Trapezoid;
    TopoDS_Shape r;
    try { r = t.apply(holed); } catch (const std::exception& e) { std::printf("Gewinde: %s\n", e.what()); }
    CHECK(!r.IsNull());
    if (!r.IsNull()) {
        std::printf("Mutter %s: Volumen %.1f (vorher %.1f), gueltig %d\n", t.info().size.name.c_str(), volume(r), volume(holed), int(BRepCheck_Analyzer(r).IsValid()));
        CHECK(t.info().internal && t.info().size.name == "Tr8x1.5");
        CHECK(volume(r) > volume(holed));
    }
    // Speichern
    fw::PartDocument doc;
    auto th = std::make_shared<fw::ThreadFeature>("Gewinde3");
    th->faces = {gp_Pnt(1, 2, 3)}; th->family = fw::ThreadFamily::Round; th->size = "Rd20x1/8\"";
    th->leftHand = true; th->mode = fw::ThreadFeature::Mode::Printable; th->clearance = 0.25;
    doc.addFeature(th);
    fw::PartDocument doc2;
    CHECK(doc2.fromText(doc.toText()));
    auto t2 = doc2.features().empty() ? nullptr : std::dynamic_pointer_cast<fw::ThreadFeature>(doc2.features().back());
    CHECK(t2 && t2->faces.size() == 1 && t2->size == "Rd20x1/8\"" && t2->leftHand && t2->family == fw::ThreadFamily::Round && std::abs(t2->clearance - 0.25) < 1e-9);
}

static void testFits()
{
    // Platte mit Bolzen Ø8 und Bohrung Ø8
    TopoDS_Shape body = BRepPrimAPI_MakeBox(gp_Pnt(-20, -10, -5), 40, 20, 5).Shape();
    body = BRepAlgoAPI_Fuse(body, BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(-10, 0, 0), gp::DZ()), 4, 10).Shape()).Shape();
    body = BRepAlgoAPI_Cut(body, BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(10, 0, -6), gp::DZ()), 4, 7).Shape()).Shape();
    const double v0 = volume(body);
    fw::FitFeature f("Passung1");
    f.faces = {gp_Pnt(-6, 0, 5), gp_Pnt(14, 0, -2)};
    f.kind = fw::FitKind::Slide;
    f.clearance = 0.4;
    TopoDS_Shape r;
    try { r = f.apply(body); } catch (const std::exception& e) { std::printf("Passung: %s\n", e.what()); }
    CHECK(!r.IsNull() && f.info().size() == 2);
    if (!r.IsNull() && f.info().size() == 2) {
        CHECK(!f.info()[0].hole && std::abs(f.info()[0].printed - 7.6) < 1e-6);
        CHECK(f.info()[1].hole && std::abs(f.info()[1].printed - 8.4) < 1e-6);
        // Bolzen: Ring 4..3,8 ueber 10 mm weg; Bohrung: Ring 4..4,2 ueber 5 mm weg
        const double expect = v0 - M_PI * (16 - 3.8 * 3.8) * 10 - M_PI * (4.2 * 4.2 - 16) * 5;
        std::printf("Passung: Volumen %.2f (erwartet %.2f), gueltig %d\n", volume(r), expect, int(BRepCheck_Analyzer(r).IsValid()));
        CHECK(std::abs(volume(r) - expect) < 0.5);
        CHECK(BRepCheck_Analyzer(r).IsValid());
        // Neue Flaechen sind wieder Zylinder mit dem neuen Durchmesser
        BRepAdaptor_Surface pin(TopoDS::Face(fw::faceAt(r, gp_Pnt(-6.2, 0, 5))));
        CHECK(pin.GetType() == GeomAbs_Cylinder && std::abs(pin.Cylinder().Radius() - 3.8) < 1e-6);
    }
    // Halbe Bohrung am Rand (Teilzylinder): nur der Bogen waechst
    TopoDS_Shape edge = BRepAlgoAPI_Cut(BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 20, 20, 5).Shape(),
                                        BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(10, 0, -1), gp::DZ()), 3, 7).Shape()).Shape();
    fw::FitFeature h("Passung2");
    h.faces = {gp_Pnt(10, 3, 2)};
    h.clearance = 0.2;
    TopoDS_Shape r2;
    try { r2 = h.apply(edge); } catch (const std::exception& e) { std::printf("Passung: %s\n", e.what()); }
    CHECK(!r2.IsNull() && std::abs(volume(edge) - volume(r2) - M_PI * (3.1 * 3.1 - 9) * 5 / 2) < 0.1);

    // Bohrung mit Passung: Durchmesser waechst um das Spiel
    fw::PartDocument doc;
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    sk->addRectangle(0, 0, 20, 20);
    doc.addFeature(sk);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 5.0));
    auto pt = std::make_shared<fw::Sketch>("Skizze2", fw::SketchPlane::XY, 5.0);
    pt->addCircle(10, 10, 2);
    doc.addFeature(pt);
    auto hole = std::make_shared<fw::HoleFeature>("Bohrung1", pt);
    hole->diameter = 8; hole->throughAll = true;
    hole->fit = fw::FitKind::Press; hole->fitClearance = 0.1;
    doc.addFeature(hole);
    CHECK(doc.recompute());
    CHECK(std::abs(volume(doc.body()) - (2000 - M_PI * 4.05 * 4.05 * 5)) < 0.2);
    doc.addFeature(std::make_shared<fw::FitFeature>(f));
    fw::PartDocument doc2;
    CHECK(doc2.fromText(doc.toText()));
    auto h2 = std::dynamic_pointer_cast<fw::HoleFeature>(doc2.features().at(3));
    auto f2 = std::dynamic_pointer_cast<fw::FitFeature>(doc2.features().back());
    CHECK(h2 && h2->fit == fw::FitKind::Press && std::abs(h2->fitClearance - 0.1) < 1e-9);
    CHECK(f2 && f2->faces.size() == 2 && f2->kind == fw::FitKind::Slide && std::abs(f2->clearance - 0.4) < 1e-9);
}

static void testVariants()
{
    fw::PartDocument doc;
    doc.userParameters().push_back({"breite", "20", "", 0});
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    sk->addRectangle(0, 0, 10, 10);
    doc.addFeature(sk);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 5.0));
    auto pin = std::make_shared<fw::Sketch>("Skizze2", fw::SketchPlane::XY, 5.0);
    pin->addCircle(5, 5, 2);
    doc.addFeature(pin);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion2", pin, 10.0));
    doc.assignParameterNames();
    std::string height;
    for (const auto& p : doc.parameters())
        if (p.owner.rfind("Extrusion1:", 0) == 0) height = p.name;
    CHECK(!height.empty());
    CHECK(doc.setModelExpression(height, "breite / 4"));
    CHECK(doc.recompute());
    CHECK(std::abs(volume(doc.body()) - (500 + M_PI * 4 * 10)) < 0.5);

    auto& t = doc.variants();
    t.columns = {{height, false}, {"Extrusion2", true}};
    CHECK(doc.variantValue(t.columns[0]) == "breite / 4" && doc.variantValue(t.columns[1]) == "1");
    t.rows.push_back({"S", {"2", "0"}});
    t.rows.push_back({"M", {"breite / 4", "1"}});
    t.rows.push_back({"L", {"8", ""}});
    CHECK(doc.applyVariant(0) && doc.recompute());
    CHECK(std::abs(volume(doc.body()) - 200) < 0.5);
    CHECK(doc.applyVariant(2) && doc.recompute());
    CHECK(std::abs(volume(doc.body()) - 800) < 0.5); // leere Zelle: Feature bleibt unterdrueckt
    CHECK(doc.applyVariant(1) && doc.recompute());
    CHECK(std::abs(volume(doc.body()) - (500 + M_PI * 4 * 10)) < 0.5);
    // Speichern und Laden
    fw::PartDocument d2;
    CHECK(d2.fromText(doc.toText()));
    CHECK(d2.variants().rows.size() == 3 && d2.variants().active == 1 && d2.variants().columns.size() == 2);
    CHECK(d2.variants().columns[1].feature && d2.variants().rows[0].values[1] == "0" && d2.variants().rows[1].values[0] == "breite / 4");
    CHECK(d2.applyVariant(0) && d2.recompute() && std::abs(volume(d2.body()) - 200) < 0.5);
    // Unbekannter Parameter
    d2.variants().columns.push_back({"gibtsnicht", false});
    for (auto& r : d2.variants().rows) r.values.push_back("3");
    std::string err;
    CHECK(!d2.applyVariant(0, &err) && err.find("gibtsnicht") != std::string::npos);
}

static void testDrawing()
{
    // Quader 40 x 20 x 10 mit Bohrung Ø8 bei (10, 5) und einem Zapfen Ø6 x 5 oben bei (30, 10)
    TopoDS_Shape b = BRepPrimAPI_MakeBox(40, 20, 10).Shape();
    b = BRepAlgoAPI_Cut(b, BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(10, 5, -1), gp::DZ()), 4, 12).Shape()).Shape();
    b = BRepAlgoAPI_Fuse(b, BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(30, 10, 10), gp::DZ()), 3, 5).Shape()).Shape();
    const auto a = std::chrono::steady_clock::now();
    const fw::ProjectedView front = fw::projectView(b, fw::DrawingDir::Front);
    const fw::ProjectedView top = fw::projectView(b, fw::DrawingDir::Top);
    const fw::ProjectedView left = fw::projectView(b, fw::DrawingDir::Left);
    const fw::ProjectedView iso = fw::projectView(b, fw::DrawingDir::Iso);
    std::printf("Zeichnung: 4 Ansichten in %.0f ms, vorne %zu/%zu Linien, oben %zu Kreise\n",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count(),
                front.visible.size(), front.hidden.size(), top.circles.size());
    // Vorderansicht: 40 breit, 15 hoch (mit Zapfen), Bohrung verdeckt
    CHECK(std::abs(front.width() - 40) < 1e-3 && std::abs(front.height() - 15) < 1e-3);
    CHECK(!front.hidden.empty());
    // Bohrung links: verdeckte Linien bei x = xmin + 6 und + 14
    bool hole6 = false;
    for (const auto& l : front.hidden)
        for (const auto& p : l) hole6 = hole6 || std::abs(p.X() - front.xmin - 6) < 1e-3;
    CHECK(hole6);
    // Draufsicht: 40 x 20, zwei Kreise (Bohrung r4, Zapfen r3), Bohrung vorne (kleines y)
    CHECK(std::abs(top.width() - 40) < 1e-3 && std::abs(top.height() - 20) < 1e-3);
    CHECK(top.circles.size() == 2);
    for (const auto& c : top.circles) {
        if (std::abs(c.r - 4) < 1e-3) CHECK(std::abs(c.cx - top.xmin - 10) < 1e-3 && std::abs(c.cy - top.ymin - 5) < 1e-3);
        else CHECK(std::abs(c.r - 3) < 1e-3 && std::abs(c.cx - top.xmin - 30) < 1e-3);
    }
    // Seitenansicht von links: 20 breit, Bohrung (y = 5) liegt rechts, weil man von links auf -Y nach rechts schaut
    CHECK(std::abs(left.width() - 20) < 1e-3 && std::abs(left.height() - 15) < 1e-3);
    bool holeRight = false;
    for (const auto& l : left.hidden)
        for (const auto& p : l) holeRight = holeRight || std::abs(left.xmax - p.X() - 1) < 1e-3; // y = 1 (5 - 4)
    CHECK(holeRight);
    CHECK(!iso.empty() && iso.circles.empty());
    CHECK(fw::scaleText(fw::standardScale(300, 120)) == "1:5" && fw::scaleText(fw::standardScale(20, 120)) == "5:1");

    // Schnitt A-A durch die Bohrungsmitte (x = 10), Blick von links: geschnitten wird 20 x 10 minus Bohrung 8 x 10
    const fw::ProjectedView sec = fw::projectSection(b, fw::DrawingDir::Left, gp_Pnt(10, 0, 0));
    double area = 0;
    for (const auto& loop : sec.section) {
        double a2 = 0;
        for (size_t i = 0; i < loop.size(); ++i) {
            const auto& p0 = loop[i];
            const auto& p1 = loop[(i + 1) % loop.size()];
            a2 += p0.X() * p1.Y() - p1.X() * p0.Y();
        }
        area += std::abs(a2) / 2;
    }
    std::printf("Schnitt A-A: %zu Flaechen, %.2f mm2 (erwartet 120)\n", sec.section.size(), area);
    CHECK(sec.section.size() == 2 && std::abs(area - 120) < 0.01);
    CHECK(std::abs(sec.width() - 20) < 1e-3 && std::abs(sec.height() - 15) < 1e-3 && sec.hidden.empty());
    // Projektion eines Punktes passt zu den Ansichtskoordinaten
    const gp_Pnt2d corner = fw::projectPoint(fw::DrawingDir::Front, gp_Pnt(40, 0, 10));
    CHECK(std::abs(corner.X() - front.xmax) < 1e-6);
    // Kanten-Lagen fuer Kettenmasse: in der Vorderansicht x = 0, 27, 33, 40 (Zapfen) sichtbar
    const auto xs = fw::edgePositions(front, true);
    CHECK(xs.size() == 4 && std::abs(xs[1] - 27) < 1e-3 && std::abs(xs[2] - 33) < 1e-3);
}

static void testAssembly()
{
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "fw_baugruppe_test";
    fs::create_directories(dir);
    // Platte 40 x 40 x 10 mit Bohrung Ø8 in der Mitte
    {
        fw::PartDocument d("Platte");
        auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
        sk->addRectangle(0, 0, 40, 40);
        sk->addCircle(20, 20, 4);
        d.addFeature(sk);
        d.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 10.0));
        std::ofstream(dir / "platte.fwpart") << d.toText();
    }
    // Stift: Bund Ø20 x 3, darauf Bolzen Ø8 x 15
    {
        fw::PartDocument d("Stift");
        auto a = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
        a->addCircle(0, 0, 10);
        d.addFeature(a);
        d.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", a, 3.0));
        auto b = std::make_shared<fw::Sketch>("Skizze2", fw::SketchPlane::XY, 3.0);
        b->addCircle(0, 0, 4);
        d.addFeature(b);
        d.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion2", b, 15.0));
        std::ofstream(dir / "stift.fwpart") << d.toText();
    }
    fw::Assembly asmb;
    fw::Component c1, c2;
    c1.name = "Platte:1"; c1.file = (dir / "platte.fwpart").u8string(); c1.grounded = true;
    c2.name = "Stift:1"; c2.file = "stift.fwpart";
    gp_Trsf away;
    away.SetTranslation(gp_Vec(80, 10, 5));
    c2.trsf = away;
    asmb.components = {c1, c2};
    asmb.loadAll(dir.u8string());
    CHECK(!asmb.components[0].shape.IsNull() && !asmb.components[1].shape.IsNull());
    // Einfuegen: Kreiskante am Bund des Bolzens (z = 3, r = 4) in die obere Bohrungskante (z = 10)
    fw::AssemblyConstraint ins;
    ins.name = "Einfügen:1";
    ins.type = fw::MateType::Insert;
    ins.a = 0; ins.pa = gp_Pnt(24, 20, 10); ins.edgeA = true;
    ins.b = 1; ins.pb = gp_Pnt(4, 0, 3); ins.edgeB = true;
    asmb.constraints.push_back(ins);
    std::string err;
    CHECK(asmb.solve(&err));
    if (!err.empty()) std::printf("Baugruppe: %s\n", err.c_str());
    {
        Bnd_Box bb;
        BRepBndLib::Add(asmb.components[1].placed(), bb);
        double x0, y0, z0, x1, y1, z1;
        bb.Get(x0, y0, z0, x1, y1, z1);
        std::printf("Stift eingefuegt: x %.2f..%.2f  y %.2f..%.2f  z %.2f..%.2f\n", x0, x1, y0, y1, z0, z1);
        // Bund liegt auf der Platte (z 10..13), Bolzen steckt nach unten in der Bohrung (bis z = -5)
        CHECK(std::abs(z0 + 5) < 0.05 && std::abs(z1 - 13) < 0.05);
        CHECK(std::abs((x0 + x1) / 2 - 20) < 0.05 && std::abs((y0 + y1) / 2 - 20) < 0.05);
    }
    // Abstand: Bund 2 mm ueber der Platte
    asmb.constraints[0].offset = 2;
    CHECK(asmb.solve());
    {
        Bnd_Box bb;
        BRepBndLib::Add(asmb.components[1].placed(), bb);
        double x0, y0, z0, x1, y1, z1;
        bb.Get(x0, y0, z0, x1, y1, z1);
        CHECK(std::abs(z1 - 15) < 0.05);
    }
    // Gelenk: Schieben auf 5 mm, Drehen um die Einfuegeachse, Kollision
    {
        std::vector<gp_Trsf> base;
        for (const auto& c : asmb.components) base.push_back(c.trsf);
        asmb.constraints[0].motion = fw::AssemblyConstraint::Motion::Slide;
        CHECK(asmb.driveTo(0, 5, base) == 1);
        Bnd_Box bb;
        BRepBndLib::Add(asmb.components[1].placed(), bb);
        double x0, y0, z0, x1, y1, z1;
        bb.Get(x0, y0, z0, x1, y1, z1);
        CHECK(std::abs(z1 - 18) < 0.05);
        CHECK(asmb.clashVolume(0, 1) < 0.05);
        CHECK(asmb.driveTo(0, -4, base) == 1);   // Bund 4 mm in der Platte
        std::printf("Gelenk-Kollision: %.1f mm3\n", asmb.clashVolume(0, 1));
        CHECK(asmb.clashVolume(0, 1) > 100);
        asmb.constraints[0].offset = 2;
        asmb.constraints[0].motion = fw::AssemblyConstraint::Motion::Rotate;
        CHECK(asmb.driveTo(0, 90, base) == 1);
        const gp_Pnt before = gp_Pnt(10, 0, 0).Transformed(base[1]);
        const gp_Pnt after = gp_Pnt(10, 0, 0).Transformed(asmb.components[1].trsf);
        std::printf("Gelenk gedreht: %.2f mm Weg, Achse bleibt bei %.2f/%.2f\n", before.Distance(after),
                    gp_Pnt(0, 0, 0).Transformed(asmb.components[1].trsf).X(), gp_Pnt(0, 0, 0).Transformed(asmb.components[1].trsf).Y());
        CHECK(std::abs(before.Distance(after) - 10 * std::sqrt(2.0)) < 0.05);
        CHECK(asmb.residual(asmb.constraints[0]) < 1e-4);
        asmb.constraints[0].offset = 2;
        for (size_t i = 0; i < base.size(); ++i) asmb.components[i].trsf = base[i];
        asmb.constraints[0].drive = true;
        asmb.constraints[0].lo = 0;
        asmb.constraints[0].hi = 270;
        // Explosion: von Hand 30 mm nach oben, halb ausgefahren = 15 mm
        asmb.components[1].explode = gp_Vec(0, 0, 30);
        asmb.explodeSpread = 1;
        asmb.explodeMode = 0;
        {
            // automatisch: Stift wandert entlang der Einfuegeachse nach oben (Hoehe 18 + 5 mm)
            const auto off = asmb.autoExplode();
            std::printf("Explosion automatisch: Stift %.2f/%.2f/%.2f\n", off[1].X(), off[1].Y(), off[1].Z());
            CHECK(off[0].Magnitude() < 1e-9 && std::abs(off[1].Z() - 23) < 0.05 && std::abs(off[1].X()) < 1e-6);
        }
        asmb.explodeMode = 2;
        asmb.explodeSpread = 0;
        const gp_Trsf ex = asmb.explodedTrsf(1, 0.5);
        CHECK(std::abs(ex.TranslationPart().Z() - base[1].TranslationPart().Z() - 15) < 1e-6);
        CHECK(!asmb.explodedCompound(1.0).IsNull());
        fw::Assembly r;
        CHECK(r.fromText(asmb.toText(dir.u8string())));
        CHECK(r.constraints[0].drive && r.constraints[0].motion == fw::AssemblyConstraint::Motion::Rotate && std::abs(r.constraints[0].hi - 270) < 1e-9);
        CHECK(std::abs(r.components[1].explode.Z() - 30) < 1e-9 && r.explodeMode == 2 && std::abs(r.explodeSpread) < 1e-9);
        asmb.explodeMode = 0;
        asmb.explodeSpread = 1;
        asmb.components[1].explode = gp_Vec();
        asmb.constraints[0].drive = false;
    }
    // Speichern mit relativen Pfaden und wieder laden
    const std::string text = asmb.toText(dir.u8string());
    CHECK(text.find("file=platte.fwpart") != std::string::npos);
    fw::Assembly b2;
    CHECK(b2.fromText(text));
    b2.loadAll(dir.u8string());
    CHECK(b2.components.size() == 2 && b2.constraints.size() == 1 && b2.components[0].grounded);
    CHECK(!b2.components[1].shape.IsNull() && b2.residual(b2.constraints[0]) < 1e-4);
    // Passend: Flaechen gegeneinander. Zweite Platte unter die erste (Oberseite an Unterseite)
    fw::Component c3 = asmb.components[0];
    c3.name = "Platte:2"; c3.grounded = false;
    gp_Trsf t3;
    t3.SetTranslation(gp_Vec(0, 70, 30));
    c3.trsf = t3;
    asmb.components.push_back(c3);
    fw::AssemblyConstraint mate;
    mate.name = "Passend:1";
    mate.a = 0; mate.pa = gp_Pnt(5, 5, 0);   // Unterseite Platte 1
    mate.b = 2; mate.pb = gp_Pnt(5, 5, 10);  // Oberseite Platte 2
    asmb.constraints.push_back(mate);
    fw::AssemblyConstraint flush;
    flush.name = "Fluchtend:1";
    flush.type = fw::MateType::Flush;
    flush.a = 0; flush.pa = gp_Pnt(0, 5, 5);  // linke Seite Platte 1
    flush.b = 2; flush.pb = gp_Pnt(0, 5, 5);  // linke Seite Platte 2
    asmb.constraints.push_back(flush);
    CHECK(asmb.solve(&err));
    {
        Bnd_Box bb;
        BRepBndLib::Add(asmb.components[2].placed(), bb);
        double x0, y0, z0, x1, y1, z1;
        bb.Get(x0, y0, z0, x1, y1, z1);
        std::printf("Platte 2: x %.2f..%.2f  y %.2f..%.2f  z %.2f..%.2f\n", x0, x1, y0, y1, z0, z1);
        CHECK(std::abs(z1 - 0) < 0.05 && std::abs(z0 + 10) < 0.05 && std::abs(x0) < 0.05);
    }
    // Flaeche zu Achse passt nicht
    fw::AssemblyConstraint bad = mate;
    bad.pb = gp_Pnt(24, 20, 5); // Bohrungswand der Platte 2
    asmb.constraints.push_back(bad);
    CHECK(!asmb.solve(&err) && !err.empty());
    // Zwei Bohrungen: Einfuegen + Achse fluchtend legt auch die Drehung fest
    {
        fw::PartDocument d("Lochplatte");
        auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
        sk->addRectangle(0, 0, 80, 40);
        sk->addCircle(20, 20, 4);
        sk->addCircle(60, 20, 4);
        d.addFeature(sk);
        d.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 10.0));
        std::ofstream(dir / "lochplatte.fwpart") << d.toText();
    }
    fw::Assembly two;
    fw::Component la, lb;
    la.name = "Lochplatte:1"; la.file = "lochplatte.fwpart"; la.grounded = true;
    lb.name = "Lochplatte:2"; lb.file = "lochplatte.fwpart";
    gp_Trsf rz, mv;
    rz.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), 0.5);
    mv.SetTranslation(gp_Vec(30, 90, 25));
    lb.trsf = mv.Multiplied(rz);
    two.components = {la, lb};
    two.loadAll(dir.u8string());
    fw::AssemblyConstraint i1;
    i1.name = "Einfügen:1"; i1.type = fw::MateType::Insert;
    i1.a = 0; i1.pa = gp_Pnt(24, 20, 10); i1.edgeA = true;   // obere Kante Bohrung 1
    i1.b = 1; i1.pb = gp_Pnt(24, 20, 0); i1.edgeB = true;    // untere Kante Bohrung 1
    fw::AssemblyConstraint ax;
    ax.name = "Passend:1";
    ax.a = 0; ax.pa = gp_Pnt(64, 20, 5);   // Wand Bohrung 2
    ax.b = 1; ax.pb = gp_Pnt(64, 20, 5);
    two.constraints = {i1, ax};
    CHECK(two.solve(&err));
    if (!err.empty()) std::printf("Zwei Bohrungen: %s\n", err.c_str());
    {
        Bnd_Box bb;
        BRepBndLib::Add(two.components[1].placed(), bb);
        double x0, y0, z0, x1, y1, z1;
        bb.Get(x0, y0, z0, x1, y1, z1);
        std::printf("Lochplatte 2: x %.2f..%.2f  y %.2f..%.2f  z %.2f..%.2f\n", x0, x1, y0, y1, z0, z1);
        CHECK(std::abs(x0) < 0.05 && std::abs(x1 - 80) < 0.05 && std::abs(y0) < 0.05 && std::abs(y1 - 40) < 0.05);
        CHECK(std::abs(z0 - 10) < 0.05 && std::abs(z1 - 20) < 0.05);
    }
    // Genau um 180 Grad verdreht (Sattelpunkt): muss trotzdem gefunden werden
    {
        fw::Assembly t180 = two;
        gp_Trsf r180;
        r180.SetRotation(gp_Ax1(gp_Pnt(20, 20, 0), gp_Dir(0, 0, 1)), M_PI);
        gp_Trsf up;
        up.SetTranslation(gp_Vec(0, 0, 10));
        t180.components[1].trsf = up.Multiplied(r180);
        CHECK(t180.solve(&err));
        Bnd_Box bb;
        BRepBndLib::Add(t180.components[1].placed(), bb);
        double x0, y0, z0, x1, y1, z1;
        bb.Get(x0, y0, z0, x1, y1, z1);
        std::printf("180 Grad: x %.2f..%.2f  y %.2f..%.2f  z %.2f..%.2f\n", x0, x1, y0, y1, z0, z1);
        CHECK(std::abs(x0) < 0.05 && std::abs(x1 - 80) < 0.05 && std::abs(z0 - 10) < 0.05);
    }
    // Kette: dritte Platte haengt an der zweiten; bewegt wird die dritte, nicht die zweite
    fw::Component lc = two.components[1];
    lc.name = "Lochplatte:3";
    lc.trsf = mv;
    two.components.push_back(lc);
    fw::AssemblyConstraint i2 = i1;
    i2.name = "Einfügen:2"; i2.a = 2; i2.pa = gp_Pnt(24, 20, 0); i2.b = 1; i2.pb = gp_Pnt(24, 20, 10);
    i2.edgeA = i2.edgeB = true;
    two.constraints.push_back(i2);
    std::swap(two.constraints[2].pa, two.constraints[2].pb);
    two.constraints[2].a = 1; two.constraints[2].b = 2;
    CHECK(two.solve(&err));
    {
        Bnd_Box bb;
        BRepBndLib::Add(two.components[1].placed(), bb);
        double x0, y0, z0, x1, y1, z1;
        bb.Get(x0, y0, z0, x1, y1, z1);
        CHECK(std::abs(z0 - 10) < 0.05 && std::abs(x0) < 0.05);
        Bnd_Box bc;
        BRepBndLib::Add(two.components[2].placed(), bc);
        bc.Get(x0, y0, z0, x1, y1, z1);
        CHECK(std::abs(z0 - 20) < 0.05 && std::abs(z1 - 30) < 0.05);
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
}

static void testStandardParts()
{
    using fw::StdKind;
    for (int k = 0; k <= static_cast<int>(StdKind::Bearing); ++k) {
        fw::StdPartSpec s;
        s.kind = static_cast<StdKind>(k);
        s.size = s.kind == StdKind::Bearing ? "608" : "M3";
        s.length = s.kind == StdKind::Magnet ? 8 : 12;
        s.height = 3;
        const TopoDS_Shape sh = fw::makeStdPart(s);
        const double v = volume(sh);
        std::printf("Normteil %s: %.1f mm3\n", s.displayName().c_str(), v);
        CHECK(!sh.IsNull() && v > 1.0);
        fw::StdPartSpec back;
        CHECK(fw::StdPartSpec::fromText(s.toText(), back) && back.kind == s.kind && back.size == s.size && back.length == s.length);
    }
    // Schraube M3x12: Schaft 12 lang unter z = 0, Kopf 3 hoch darueber
    {
        fw::StdPartSpec s;
        const TopoDS_Shape sh = fw::makeStdPart(s = fw::StdPartSpec{fw::StdKind::SocketScrew, "M3", 12, 0});
        Bnd_Box bb;
        BRepBndLib::Add(sh, bb);
        double x0, y0, z0, x1, y1, z1;
        bb.Get(x0, y0, z0, x1, y1, z1);
        CHECK(std::abs(z0 + 12) < 0.05 && std::abs(z1 - 3) < 0.05 && std::abs(x1 - x0 - 5.5) < 0.05);
    }
    // Sechskantmutter M3: Schluesselweite 5,5
    {
        const TopoDS_Shape sh = fw::makeStdPart(fw::StdPartSpec{fw::StdKind::HexNut, "M3", 0, 0});
        Bnd_Box bb;
        BRepBndLib::Add(sh, bb);
        double x0, y0, z0, x1, y1, z1;
        bb.Get(x0, y0, z0, x1, y1, z1);
        CHECK(std::abs((y1 - y0) - 5.5) < 0.05 && std::abs((z1 - z0) - 2.4) < 0.05);
    }
    // Normteil in der Baugruppe
    {
        fw::Assembly a;
        fw::Component c;
        c.name = "ISO 4762 M3x12:1";
        c.file = fw::StdPartSpec{fw::StdKind::SocketScrew, "M3", 12, 0}.toText();
        a.components.push_back(c);
        a.loadAll("");
        CHECK(!a.components[0].shape.IsNull() && a.components[0].error.empty());
        fw::Assembly b;
        CHECK(b.fromText(a.toText("/tmp")));
        CHECK(b.components.size() == 1 && b.components[0].file == c.file);
    }
    // Bohrung mit Muttertasche: Volumen = Sechskant + Bohrung (durch)
    {
        fw::PartDocument doc;
        auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
        sk->addRectangle(0, 0, 20, 20);
        doc.addFeature(sk);
        doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 10.0));
        CHECK(doc.recompute());
        const double v0 = volume(doc.body());
        auto hs = std::make_shared<fw::Sketch>("Skizze2", fw::SketchPlane::XY, 10.0);
        hs->geometry().points[static_cast<size_t>(hs->geometry().addPoint(10, 10))].center = true;
        doc.addFeature(hs);
        auto h = std::make_shared<fw::HoleFeature>("Bohrung1", hs);
        h->kind = fw::HoleFeature::Kind::HexPocket;
        h->diameter = 3.4;
        h->throughAll = true;
        h->cbDiameter = 5.8;
        h->cbDepth = 2.7;
        doc.addFeature(h);
        CHECK(doc.recompute());
        const double hexA = std::sqrt(3.0) / 2 * 5.8 * 5.8;
        const double expect = hexA * 2.7 + M_PI * 1.7 * 1.7 * (10 - 2.7);
        std::printf("Muttertasche: %.2f mm3 entfernt (erwartet %.2f)\n", v0 - volume(doc.body()), expect);
        CHECK(std::abs(v0 - volume(doc.body()) - expect) < 0.5);
    }
}

static void testRecovery()
{
    const std::string dir = (std::filesystem::temp_directory_path() / "fw_recovery_test").u8string();
    std::error_code ec;
    std::filesystem::remove_all(std::filesystem::u8path(dir), ec);
    CHECK(fw::listRecovery(dir).empty());
    fw::PartDocument doc;
    doc.clear("Halter");
    const std::string text = doc.toText(true);
    CHECK(fw::writeRecovery(dir, "a1", text, "C:\\Teile\\Halter \u00e4.fwpart", "Halter", 1000));
    CHECK(fw::writeRecovery(dir, "b2", "x", "", "Neu\nZeile", 2000));
    auto list = fw::listRecovery(dir);
    CHECK(list.size() == 2);
    if (list.size() == 2) {
        CHECK(list[0].id == "b2" && list[0].name == "Neu\nZeile" && list[0].originalPath.empty());
        CHECK(list[1].id == "a1" && list[1].time == 1000);
        CHECK(list[1].originalPath == "C:\\Teile\\Halter \u00e4.fwpart");
        CHECK(fw::readRecoveryText(list[1]) == text);
        fw::PartDocument back;
        CHECK(back.fromText(fw::readRecoveryText(list[1])));
    }
    // Ueberschreiben derselben Sitzung
    CHECK(fw::writeRecovery(dir, "a1", "neu", "", "Halter", 3000));
    list = fw::listRecovery(dir);
    CHECK(list.size() == 2 && list[0].id == "a1" && fw::readRecoveryText(list[0]) == "neu");
    fw::removeRecovery(dir, "a1");
    fw::removeRecovery(dir, "b2");
    CHECK(fw::listRecovery(dir).empty());
    std::filesystem::remove_all(std::filesystem::u8path(dir), ec);
    std::printf("Wiederherstellung: Sichern, Auflisten, Entfernen ok\n");
}

static void testGears()
{
    auto vol = [](const TopoDS_Shape& s) { GProp_GProps g; BRepGProp::VolumeProperties(s, g); return g.Mass(); };
    auto valid = [](const TopoDS_Shape& s) { return !s.IsNull() && BRepCheck_Analyzer(s).IsValid(); };
    fw::GearParams g;
    g.module = 1; g.teeth = 20; g.width = 8; g.bore = 5; g.boreFlat = 2;
    const fw::GearInfo gi = fw::gearInfo(g);
    CHECK(std::abs(gi.pitchDiameter - 20) < 1e-9 && std::abs(gi.tipDiameter - 22) < 1e-9);
    const TopoDS_Shape spur = fw::makeGear(g);
    const double vSpur = vol(spur);
    // Zwischen Fusskreisscheibe und Kopfkreisscheibe (minus Bohrung)
    const double lo = M_PI * 8.75 * 8.75 * 8 - M_PI * 2.5 * 2.5 * 8, hi = M_PI * 11 * 11 * 8;
    std::printf("Stirnrad m1 z20: %.1f mm3 (%.1f .. %.1f), gueltig %d\n", vSpur, lo, hi, valid(spur) ? 1 : 0);
    CHECK(valid(spur) && vSpur > lo && vSpur < hi);
    // Gegenrad: Achsabstand und Eingriff ohne Durchdringung
    CHECK(std::abs(fw::gearCenterDistance(g, 30) - 25) < 1e-9);
    fw::GearParams g2 = g;
    g2.teeth = 30; g2.bore = 0; g2.boreFlat = 0;
    gp_Trsf t2;
    t2.SetRotation(gp_Ax1(gp::Origin(), gp::DZ()), fw::matingGearRotation(30));
    gp_Trsf mv;
    mv.SetTranslation(gp_Vec(fw::gearCenterDistance(g, 30), 0, 0));
    const TopoDS_Shape mate = BRepBuilderAPI_Transform(fw::makeGear(g2), mv * t2, true).Shape();
    const double overlap = vol(BRepAlgoAPI_Common(spur, mate).Shape());
    std::printf("Zahnradpaar 20/30: Ueberschneidung %.4f mm3\n", overlap);
    CHECK(overlap < 0.05);
    // Gegenprobe: verdreht greifen die Zaehne ineinander (also wirklich im Eingriff)
    gp_Trsf t3;
    t3.SetRotation(gp_Ax1(gp::Origin(), gp::DZ()), fw::matingGearRotation(30) + 0.3 * 2 * M_PI / 30);
    const double clash = vol(BRepAlgoAPI_Common(spur, BRepBuilderAPI_Transform(fw::makeGear(g2), mv * t3, true).Shape()).Shape());
    CHECK(clash > 1.0);
    // Schraeg- und Pfeilverzahnung
    g.helixAngle = 20; g.boreFlat = 0;
    const TopoDS_Shape hel = fw::makeGear(g);
    CHECK(valid(hel) && std::abs(vol(hel) - vSpur) / vSpur < 0.15);
    g.herringbone = true; g.hubDiameter = 12; g.hubHeight = 4;
    const TopoDS_Shape hb = fw::makeGear(g);
    CHECK(valid(hb) && vol(hb) > vol(hel));
    // Zahnstange
    fw::RackParams r;
    r.teeth = 10;
    const TopoDS_Shape rack = fw::makeRack(r);
    Bnd_Box rb;
    BRepBndLib::Add(rack, rb);
    double x0, y0, z0, x1, y1, z1;
    rb.Get(x0, y0, z0, x1, y1, z1);
    CHECK(valid(rack) && std::abs((x1 - x0) - 10 * M_PI) < 0.01 && std::abs(y1 - 1.0) < 0.01);
    // Druckfeder rund: Volumen ~ Drahtquerschnitt * Drahtlaenge
    fw::SpringParams sp;
    sp.groundEnds = false;
    const TopoDS_Shape spring = fw::makeCompressionSpring(sp);
    const double pitch = (sp.length - sp.wire) / sp.coils, R = sp.outerDiameter / 2 - sp.wire / 2;
    const double wireLen = sp.coils * std::sqrt(std::pow(2 * M_PI * R, 2) + pitch * pitch);
    const double vExp = M_PI * sp.wire * sp.wire / 4 * wireLen;
    std::printf("Druckfeder: %.1f mm3 (erwartet %.1f), gueltig %d\n", vol(spring), vExp, valid(spring) ? 1 : 0);
    CHECK(valid(spring) && std::abs(vol(spring) - vExp) / vExp < 0.03);
    sp.groundEnds = true; sp.endRings = true; sp.rectangular = true; sp.wireHeight = 1.5;
    const TopoDS_Shape spring2 = fw::makeCompressionSpring(sp);
    BRepMesh_IncrementalMesh(spring2, 0.02);
    Bnd_Box sb;
    BRepBndLib::Add(spring2, sb, true);
    sb.Get(x0, y0, z0, x1, y1, z1);
    std::printf("Feder mit Ringen: z %.3f .. %.3f\n", z0, z1);
    CHECK(valid(spring2) && std::abs(z0) < 0.05 && std::abs(z1 - sp.length) < 0.05);
    // Spiralfeder
    fw::SpiralSpringParams ss;
    const TopoDS_Shape spiral = fw::makeSpiralSpring(ss);
    CHECK(valid(spiral) && vol(spiral) > 100);
    bool threw = false;
    try { g.teeth = 3; fw::makeGear(g); } catch (const std::exception&) { threw = true; }
    CHECK(threw);
}

static void testBoltConnection()
{
    // Platte 12 mm, M3 Zylinderschraube versenkt + Muttertasche
    fw::BoltJoint j;
    fw::BoltPlan p = fw::planBolt(j, 12, 4);
    std::printf("Schraubverbindung: %s\n", p.note.c_str());
    CHECK(p.ok && p.through && p.holeKind == 1 && p.exitPocket);
    CHECK(std::abs(p.diameter - 3.4) < 1e-9 && std::abs(p.cbDepth - 3.4) < 1e-9);
    CHECK(p.screwLength == 10 && p.bom.size() == 2 && p.bom[0] == "4 x ISO 4762 M3x10" && p.bom[1] == "4 x ISO 4032 M3");
    // Mutter aussen mit Scheibe
    j.mate = fw::BoltJoint::Mate::NutOutside;
    j.sinkHead = false;
    p = fw::planBolt(j, 10, 2);
    CHECK(p.ok && !p.exitPocket && p.screwLength == 16 && p.bom.size() == 3);
    // Senkschraube
    j.head = fw::BoltJoint::Head::Countersunk;
    j.mate = fw::BoltJoint::Mate::NutPocket;
    p = fw::planBolt(j, 15, 1);
    CHECK(p.ok && p.holeKind == 2 && p.csDiameter > 6.7 && p.screwLength == 16);
    // zu duenn
    j.head = fw::BoltJoint::Head::Socket;
    j.sinkHead = true;
    CHECK(!fw::planBolt(j, 5, 1).ok);
    // Einschmelzmutter und Kunststoff
    j.mate = fw::BoltJoint::Mate::HeatInsert;
    p = fw::planBolt(j, 20, 3);
    CHECK(p.ok && !p.through && std::abs(p.diameter - 4.0) < 1e-9 && p.bom.size() == 1 && p.bom[0] == "3 x Einschmelzmutter M3");
    j.mate = fw::BoltJoint::Mate::Plastic;
    p = fw::planBolt(j, 20, 1);
    CHECK(p.ok && std::abs(p.diameter - 2.6) < 1e-9 && p.bom.empty());

    // Bohrung mit Muttertasche an der Austrittsseite im echten Koerper
    fw::PartDocument doc;
    doc.clear("Platte");
    auto base = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    base->addRectangle(0, 0, 30, 20);
    doc.addFeature(base);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", base, 12.0));
    CHECK(doc.recompute());
    const double v0 = volume(doc.body());
    CHECK(std::abs(fw::materialThickness(doc.body(), gp_Pnt(15, 10, 12), gp::DZ().Reversed()) - 12) < 1e-6);
    auto pts = std::make_shared<fw::Sketch>("Skizze2", fw::SketchPlane::XY, 12.0);
    pts->geometry().points[static_cast<size_t>(pts->geometry().addPoint(15, 10))].center = true;
    doc.addFeature(pts);
    auto h = std::make_shared<fw::HoleFeature>("Bohrung1", pts);
    j = fw::BoltJoint{};
    p = fw::planBolt(j, 12, 1);
    h->kind = static_cast<fw::HoleFeature::Kind>(p.holeKind);
    h->diameter = p.diameter;
    h->throughAll = true;
    h->cbDiameter = p.cbDiameter;
    h->cbDepth = p.cbDepth;
    h->exitPocket = true;
    h->exitWidth = p.exitWidth;
    h->exitDepth = p.exitDepth;
    doc.addFeature(h);
    CHECK(doc.recompute());
    const double removed = v0 - volume(doc.body());
    const double hexA = 3 * std::sqrt(3.0) / 2 * std::pow(p.exitWidth / std::sqrt(3.0), 2);
    const double expect = M_PI * 1.7 * 1.7 * (12 - p.cbDepth - p.exitDepth) + M_PI * 3.25 * 3.25 * p.cbDepth + hexA * p.exitDepth;
    std::printf("Schraubverbindung im Teil: %.2f mm3 entfernt (erwartet %.2f)\n", removed, expect);
    CHECK(std::abs(removed - expect) < 0.5);
    // Speichern und Laden behaelt die Muttertasche
    fw::PartDocument back;
    CHECK(back.fromText(doc.toText()));
    CHECK(back.recompute());
    CHECK(std::abs(volume(back.body()) - volume(doc.body())) < 1e-3);
}

static void testPrintJobs()
{
    // Warteschlange: Werte mit Sonderzeichen ueberstehen Speichern und Laden
    std::vector<fw::QueueJob> q(2);
    q[0].id = "a1"; q[0].name = "Halter; links=2 %"; q[0].gcodeFile = "C:\\Druck\\a1.gcode"; q[0].seconds = 3600.5; q[0].grams = 12.25; q[0].cost = 0.87; q[0].added = 1700000000;
    q[1].id = "b2"; q[1].name = "Deckel"; q[1].seconds = 600;
    const auto q2 = fw::queueFromText(fw::queueToText(q));
    CHECK(q2.size() == 2 && q2[0].name == q[0].name && q2[0].gcodeFile == q[0].gcodeFile && q2[0].seconds == 3600.5
          && q2[0].grams == 12.25 && q2[0].added == 1700000000 && q2[1].id == "b2");
    // Protokoll und Statistik
    const std::int64_t now = 1764590400; // 01.12.2025 12:00 UTC
    std::vector<fw::PrintRecord> log;
    auto add = [&](const char* n, std::int64_t start, double sec, double g, double eur) {
        fw::PrintRecord r; r.name = n; r.start = start; r.seconds = sec; r.grams = g; r.cost = eur; log.push_back(r);
    };
    add("A", now - 40 * 86400, 7200, 30, 1.0);
    CHECK(fw::finishRunning(log, fw::PrintRecord::Result::Done, now - 40 * 86400 + 7000));
    add("B", now - 3600 * 5, 3600, 20, 0.8);
    CHECK(fw::finishRunning(log, fw::PrintRecord::Result::Cancelled, now - 3600 * 5 + 1800)); // nach der Haelfte abgebrochen
    add("C", now - 600, 3600, 10, 0.5); // laeuft noch
    const auto back = fw::printLogFromText(fw::printLogToText(log));
    CHECK(back.size() == 3 && back[1].result == fw::PrintRecord::Result::Cancelled && back[2].result == fw::PrintRecord::Result::Running);
    const fw::PrintStats st = fw::printStats(back, now, 12);
    std::printf("Druckstatistik: %d Drucke, %.2f h, %.1f g, Erfolg %.0f %%\n", st.prints, st.hours, st.grams, st.successRate() * 100);
    CHECK(st.prints == 2 && st.done == 1 && st.cancelled == 1);
    CHECK(std::abs(st.hours - (7000 + 1800) / 3600.0) < 1e-9 && std::abs(st.grams - 40) < 1e-9 && std::abs(st.successRate() - 0.5) < 1e-9);
    CHECK(st.months.size() == 12 && st.months.back().prints == 1 && st.months[9].prints == 1);
    const std::string csv = fw::printLogCsv(back);
    CHECK(csv.find("abgebrochen") != std::string::npos && csv.find("0,50") != std::string::npos);
}

static void testLithophane()
{
    // 4 x 2 Pixel: links schwarz, rechts weiss
    const std::vector<double> img = {0, 0, 1, 1, 0, 0, 1, 1};
    fw::LithophaneOptions o;
    o.width = 40;
    o.frame = 0;
    o.resolution = 1.0;
    int tris = 0;
    const TopoDS_Shape s = fw::makeLithophane(img, 4, 2, o, &tris);
    BRepCheck_Analyzer ana(s);
    const double vol = volume(s);
    // Breite 40, Hoehe 40/3, Dicke zwischen 0,8 und 3: links dick, rechts duenn
    std::printf("Lithophane: %d Dreiecke, Volumen %.1f mm³, gueltig %d\n", tris, vol, ana.IsValid() ? 1 : 0);
    CHECK(vol > 40 * 13.33 * 0.8 && vol < 40 * 13.33 * 3.0);
    Bnd_Box bb;
    BRepBndLib::Add(s, bb);
    double x0, y0, z0, x1, y1, z1;
    bb.Get(x0, y0, z0, x1, y1, z1);
    CHECK(std::abs(x1 - x0 - 40) < 0.01 && std::abs(z0) < 0.01 && std::abs(z1 - 3.0) < 0.01);
    // Mit Rahmen und gebogen: weiterhin geschlossen (positives Volumen) und slicebar
    o.frame = 3;
    o.curveAngle = 90;
    const TopoDS_Shape c = fw::makeLithophane(img, 4, 2, o);
    CHECK(volume(c) > 0);
    CHECK(fw::slice(c, fw::PrinterProfile{}).ok);
    // Relief: hell = hoch
    o.mode = fw::LithophaneOptions::Mode::Relief;
    o.curveAngle = 0;
    o.frame = 0;
    const TopoDS_Shape r = fw::makeLithophane(img, 4, 2, o);
    CHECK(std::abs(volume(r) - vol) < 1.0); // symmetrisches Bild: gleiches Volumen
}

static void testVaseMode()
{
    // Zylinder 30 mm Durchmesser, 20 mm hoch: 4 Bodenschichten, danach eine stetig steigende Spirale
    const TopoDS_Shape cup = BRepPrimAPI_MakeCylinder(15, 20).Shape();
    fw::PrinterProfile pp;
    pp.vaseMode = true;
    pp.bottomLayers = 4;
    const auto r = fw::slice(cup, pp);
    CHECK(r.ok);
    // Ab Schicht 4 nur noch ein Weg je Schicht
    bool single = true;
    for (size_t i = 4; i < r.layers.size(); ++i) single = single && r.layers[i].paths.size() == 1;
    CHECK(single);
    // Im Spiralteil: Z nie fallend, viele kleine Schritte, keine Rueckzuege
    const size_t at = r.gcode.find(";LAYER:5\n");
    CHECK(at != std::string::npos);
    std::istringstream in(r.gcode.substr(at, r.gcode.find(";LAYER:90") - at));
    std::string line;
    double lastZ = -1, lastE = -1;
    int zMoves = 0;
    bool monotonic = true, noRetract = true;
    while (std::getline(in, line)) {
        if (line.rfind("G1", 0) != 0) continue;
        const size_t zp = line.find(" Z"), ep = line.find(" E");
        if (zp != std::string::npos && line.find(" X") != std::string::npos) {
            const double z = std::stod(line.substr(zp + 2));
            if (lastZ >= 0 && z < lastZ - 1e-6) monotonic = false;
            lastZ = z;
            ++zMoves;
        }
        if (ep != std::string::npos) {
            const double e = std::stod(line.substr(ep + 2));
            if (lastE >= 0 && e < lastE - 1e-9) noRetract = false;
            lastE = e;
        }
    }
    std::printf("Vasenmodus: %d Spiralschritte, Z bis %.2f\n", zMoves, lastZ);
    CHECK(monotonic && noRetract && zMoves > 500);
}

static void testSpaceMouse()
{
    fw::SpaceMouseState st;
    // Bericht 1 alt (7 Bytes): x = +175 (halb rechts), y = -350 (ganz nach vorne), z = 0
    const unsigned char t1[] = {1, 175, 0, 0xA2, 0xFE, 0, 0};
    CHECK(fw::parseSpaceMouseReport(t1, sizeof(t1), st));
    CHECK(std::abs(st.t[0] - 0.5) < 1e-9 && std::abs(st.t[1] + 1.0) < 1e-9 && st.t[2] == 0);
    // Bericht 2: Drehung rz = +350
    const unsigned char r2[] = {2, 0, 0, 0, 0, 0x5E, 0x01};
    CHECK(fw::parseSpaceMouseReport(r2, sizeof(r2), st) && std::abs(st.r[2] - 1.0) < 1e-9);
    // Bericht 1 neu (13 Bytes) mit Verschiebung und Drehung, Wert ueber 350 erweitert den Bereich
    const unsigned char t13[] = {1, 0, 0, 0, 0, 0xF4, 0x01, 0, 0, 0, 0, 0, 0};
    CHECK(fw::parseSpaceMouseReport(t13, sizeof(t13), st) && st.range == 500 && std::abs(st.t[2] - 1.0) < 1e-9 && st.r[2] == 0);
    // Tasten
    uint32_t changed = 0;
    const unsigned char k3[] = {3, 2, 0, 0, 0};
    CHECK(fw::parseSpaceMouseReport(k3, sizeof(k3), st, &changed) && st.buttons == 2 && changed == 2);
    CHECK(!fw::parseSpaceMouseReport(k3, 1, st));
    CHECK(fw::spaceMouseName(0x256f, 0xc635) == "SpaceMouse Compact" && fw::spaceMouseName(0x1234, 0xc635).empty());
    // Abbildung: Kappe nach rechts = rechts, nach vorne = heranzoomen, Totzone, nur staerkste Achse, Umkehren
    fw::SpaceMouseState s;
    s.t = {1.0, -1.0, 0.02};
    fw::SpaceMouseOptions o;
    fw::SpaceMouseMotion m = fw::spaceMouseMotion(s, o);
    CHECK(std::abs(m.tx - 1.0) < 1e-9 && std::abs(m.tz - 1.0) < 1e-9 && m.ty == 0);
    s.t = {0.3, -0.9, 0};
    o.dominant = true;
    m = fw::spaceMouseMotion(s, o);
    CHECK(m.tx == 0 && m.tz > 0.8);
    o.dominant = false;
    o.invert[0] = true;
    o.zoom = false;
    o.speed = 2;
    m = fw::spaceMouseMotion(s, o);
    CHECK(m.tx < 0 && m.tz == 0);
}

static void testThreeMF()
{
    // ZIP: Deflate hin und zurueck, auch mit langen Wiederholungen und Zufallsdaten
    {
        std::string data;
        unsigned seed = 7;
        for (int i = 0; i < 200000; ++i) {
            seed = seed * 1103515245u + 12345u;
            data += (i % 5000 < 2500) ? static_cast<char>('a' + (i % 7)) : static_cast<char>((seed >> 16) & 0xFF);
        }
        data += std::string(1000, 'x');
        const std::string packed = fw::deflateRaw(data);
        CHECK(packed.size() < data.size());
        CHECK(fw::inflateRaw(packed) == data);
        CHECK(fw::inflateRaw(fw::deflateRaw("")).empty());
        CHECK(fw::crc32("123456789") == 0xCBF43926ul);
        const auto z = fw::zipReadMemory(fw::zipWriteMemory({{"a.txt", "Hallo"}, {"b/c.bin", data}}));
        CHECK(z.size() == 2 && z[0].name == "a.txt" && z[0].data == "Hallo" && z[1].data == data);
        std::printf("Deflate: %zu -> %zu Bytes\n", data.size(), packed.size());
    }
    // 3MF: zwei Teile mit Farben und Profil hin und zurueck
    {
        fw::ThreeMFFile f;
        f.title = "Test";
        f.objects.push_back({"Quader", BRepPrimAPI_MakeBox(gp_Pnt(10, 10, 0), 20, 30, 10).Shape(), "#ff8800", 0});
        f.objects.push_back({"Zylinder", BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(60, 20, 0), gp_Dir(0, 0, 1)), 8, 15).Shape(), "#2060c0", 0});
        fw::PrinterProfile pp;
        pp.layerHeight = 0.12;
        pp.name = "Fein";
        f.files[fw::projectSettingsFile()] = fw::serializeProfile(pp);
        const auto path = (std::filesystem::temp_directory_path() / "fw_test.3mf").string();
        CHECK(fw::write3mf(path, f));
        const fw::ThreeMFFile r = fw::read3mf(path);
        CHECK(r.objects.size() == 2);
        if (r.objects.size() == 2) {
            CHECK(r.objects[0].name == "Quader" && r.objects[0].color == "#ff8800" && r.objects[1].color == "#2060c0");
            CHECK(std::abs(volume(r.objects[0].shape) - 6000) < 1);
            const double cyl = M_PI * 64 * 15;
            std::printf("3MF: Zylinder %.1f mm³ (exakt %.1f), %d Dreiecke\n", volume(r.objects[1].shape), cyl, r.objects[1].triangles);
            CHECK(std::abs(volume(r.objects[1].shape) - cyl) < cyl * 0.01);
            Bnd_Box bb;
            BRepBndLib::Add(r.objects[0].shape, bb);
            double x0, y0, z0, x1, y1, z1;
            bb.Get(x0, y0, z0, x1, y1, z1);
            CHECK(std::abs(x0 - 10) < 0.01 && std::abs(y1 - 40) < 0.01);
            CHECK(fw::slice(r.objects[1].shape, pp).ok);
        }
        fw::PrinterProfile back;
        const auto applied = fw::applyProjectSettings(r.files, back);
        CHECK(applied.size() == 1 && std::abs(back.layerHeight - 0.12) < 1e-9 && back.name == "Fein");
        std::filesystem::remove(path);
    }
    // Fremde 3MF: Einheit Zentimeter, Bauteil aus Komponente mit Verschiebung, Basismaterial
    {
        const std::string model =
            "<?xml version=\"1.0\"?><model unit=\"centimeter\" xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\">"
            "<metadata name=\"Application\">PrusaSlicer-2.8</metadata><resources>"
            "<basematerials id=\"9\"><base name=\"rot\" displaycolor=\"#C00000FF\"/></basematerials>"
            "<object id=\"1\" type=\"model\" pid=\"9\" pindex=\"0\"><mesh><vertices>"
            "<vertex x=\"0\" y=\"0\" z=\"0\"/><vertex x=\"1\" y=\"0\" z=\"0\"/><vertex x=\"0\" y=\"1\" z=\"0\"/><vertex x=\"0\" y=\"0\" z=\"1\"/>"
            "</vertices><triangles><triangle v1=\"0\" v2=\"2\" v3=\"1\"/><triangle v1=\"0\" v2=\"1\" v3=\"3\"/>"
            "<triangle v1=\"0\" v2=\"3\" v3=\"2\"/><triangle v1=\"1\" v2=\"2\" v3=\"3\"/></triangles></mesh></object>"
            "<object id=\"2\" name=\"Ecke\" type=\"model\"><components><component objectid=\"1\" transform=\"1 0 0 0 1 0 0 0 1 5 0 0\"/></components></object>"
            "</resources><build><item objectid=\"2\" transform=\"1 0 0 0 1 0 0 0 1 0 2 0\"/></build></model>";
        const std::string cfg = "; generated by PrusaSlicer\n; layer_height = 0.16\n; first_layer_height = 0.2\n; fill_density = 15%\n"
                                "; temperature = 215,215\n; support_material = 1\n; support_material_buildplate_only = 1\n; fill_pattern = gyroid\n";
        const std::string bytes = fw::zipWriteMemory({{"_rels/.rels", "<Relationships><Relationship Target=\"/3D/3dmodel.model\" Id=\"r\" "
                                                                      "Type=\"http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel\"/></Relationships>"},
                                                      {"3D/3dmodel.model", model},
                                                      {"Metadata/Slic3r_PE.config", cfg}});
        const fw::ThreeMFFile r = fw::read3mfMemory(bytes);
        CHECK(r.objects.size() == 1 && r.application == "PrusaSlicer-2.8");
        if (!r.objects.empty()) {
            CHECK(r.objects[0].name == "Ecke" && r.objects[0].color == "#c00000");
            CHECK(std::abs(volume(r.objects[0].shape) - 1000.0 / 6) < 0.01);
            Bnd_Box bb;
            BRepBndLib::Add(r.objects[0].shape, bb);
            double x0, y0, z0, x1, y1, z1;
            bb.Get(x0, y0, z0, x1, y1, z1);
            CHECK(std::abs(x0 - 50) < 0.01 && std::abs(y0 - 20) < 0.01);
        }
        fw::PrinterProfile p;
        const auto applied = fw::applyProjectSettings(r.files, p);
        CHECK(std::abs(p.layerHeight - 0.16) < 1e-9 && std::abs(p.infillDensity - 0.15) < 1e-9 && p.nozzleTemp == 215);
        CHECK(p.supportMode == static_cast<int>(fw::SupportMode::BuildPlateOnly) && p.infillPattern == static_cast<int>(fw::InfillPattern::Gyroid));
        CHECK(applied.size() >= 6 && applied[0] == "Aus PrusaSlicer:");
        // Orca/Bambu-JSON
        fw::PrinterProfile o;
        std::map<std::string, std::string> files = {{"Metadata/project_settings.config",
            "{\n \"layer_height\": \"0.28\",\n \"sparse_infill_density\": \"25%\",\n \"nozzle_temperature\": [\n  \"230\"\n ],\n \"wall_loops\": \"3\"\n}"}};
        fw::applyProjectSettings(files, o);
        CHECK(std::abs(o.layerHeight - 0.28) < 1e-9 && std::abs(o.infillDensity - 0.25) < 1e-9 && o.nozzleTemp == 230 && o.perimeters == 3);
    }
}

static void testSheetMetal()
{
    fw::PartDocument doc;
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    sk->addRectangle(0, 0, 50, 30);
    doc.addFeature(sk);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Blech", sk, 2.0));
    auto fl = std::make_shared<fw::FlangeFeature>("Lasche1", 10.0);
    fl->edges.push_back(gp_Pnt(50, 15, 2));
    fl->radius = 2;
    fl->kFactor = 0.44;
    doc.addFeature(fl);
    CHECK(doc.recompute());
    const double folded = 3000 + M_PI / 4 * (16 - 4) * 30 + 600;
    std::printf("Lasche: Volumen %.2f (erwartet %.2f)\n", volume(doc.body()), folded);
    CHECK(std::abs(volume(doc.body()) - folded) < 1.0);
    Bnd_Box b;
    BRepBndLib::Add(doc.body(), b);
    double x0, y0, z0, x1, y1, z1;
    b.Get(x0, y0, z0, x1, y1, z1);
    CHECK(std::abs(x1 - 54) < 0.1 && std::abs(z1 - 14) < 0.1);
    // Abwicklung: Biegezugabe + Laschenlaenge in X
    const TopoDS_Shape flat = fw::flatPattern(doc);
    CHECK(!flat.IsNull());
    const double ba = fw::bendAllowance(90, 2, 2, 0.44);
    Bnd_Box fb;
    BRepBndLib::Add(flat, fb);
    fb.Get(x0, y0, z0, x1, y1, z1);
    std::printf("Abwicklung: Laenge %.3f (erwartet %.3f)\n", x1 - x0, 50 + ba + 10);
    CHECK(std::abs((x1 - x0) - (50 + ba + 10)) < 0.05 && std::abs(z1 - z0 - 2) < 0.05);
    CHECK(fw::writeFlatDxf(flat, (std::filesystem::temp_directory_path() / "fw_flat.dxf").string()));
    // Gespeichert und geladen
    fw::PartDocument d2;
    CHECK(d2.fromText(doc.toText()) && d2.recompute());
    CHECK(std::abs(volume(d2.body()) - folded) < 1.0);
    // Lasche an der Unterkante biegt nach unten, zweite Lasche gegenueber
    fl->edges = {gp_Pnt(50, 15, 0), gp_Pnt(0, 15, 2)};
    fl->angle = 45;
    CHECK(doc.recompute());
    b = Bnd_Box();
    BRepBndLib::Add(doc.body(), b);
    b.Get(x0, y0, z0, x1, y1, z1);
    CHECK(z0 < -5 && z1 > 7);
    // U-Profil mit Lasche an der Laengsseite: Abwicklung darf die dritte Lasche nicht verlaengern
    fl->edges = {gp_Pnt(50, 15, 2), gp_Pnt(0, 15, 2)};
    fl->angle = 90;
    auto fl2 = std::make_shared<fw::FlangeFeature>("Lasche2", 8.0);
    fl2->edges.push_back(gp_Pnt(25, 30, 2));
    doc.addFeature(fl2);
    CHECK(doc.recompute());
    std::vector<fw::BendLine> bl;
    const TopoDS_Shape flat2 = fw::flatPattern(doc, nullptr, &bl);
    CHECK(bl.size() == 6);
    const double strip = 2 * 30 * (ba + 10);
    std::printf("Abwicklung U: %.2f (erwartet %.2f)\n", volume(flat2), 3000 + 2 * strip + 2 * 50 * (ba + 8));
    CHECK(std::abs(volume(flat2) - (3000 + 2 * strip + 2 * 50 * (ba + 8))) < 1.0);
}

static void testAutoOrient()
{
    // Stehender Quader 10 x 20 x 40: liegt danach auf der 20 x 40-Flaeche (Hoehe 10)
    const TopoDS_Shape box = BRepPrimAPI_MakeBox(10, 20, 40).Shape();
    const fw::PrintPlacement p = fw::autoOrient(box);
    Bnd_Box b;
    BRepBndLib::Add(fw::placeForPrint(box, p), b);
    double x0, y0, z0, x1, y1, z1;
    b.Get(x0, y0, z0, x1, y1, z1);
    std::printf("Automatisch gelegt: Hoehe %.2f\n", z1 - z0);
    CHECK(std::abs(z1 - z0 - 10) < 0.05);
}

static void testRevolve()
{
    fw::PartDocument doc;
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XZ);
    sk->addRectangle(0, 0, 10, 20); // Zylinder r=10, h=20 um Skizzen-Y (Welt-Z)
    doc.addFeature(sk);
    doc.addFeature(std::make_shared<fw::RevolveFeature>("Drehung1", sk, fw::RevolveAxis::SketchY));
    CHECK(doc.recompute());
    CHECK(std::abs(volume(doc.body()) - M_PI * 100 * 20) < 5.0);
}

// Viele kleine Drehungen (Profil an, auf und ueber der Achse, Kreis, Halbkreis, Kegel,
// Spritztuelle mit 1,5 mm Wand) durch die ganze Kette: Neuberechnung, Pruefung, Netz,
// Slicer, Druckpruefung, Speichern/Laden. Fehler duerfen kommen, Abstuerze nicht.
static void testRevolveCases()
{
    using Build = std::function<void(fw::SketchGeometry&)>;
    auto poly = [](std::vector<std::pair<double, double>> pts) {
        return [pts](fw::SketchGeometry& g) {
            std::vector<int> ids;
            for (auto& p : pts) ids.push_back(g.addPoint(p.first, p.second));
            for (size_t i = 0; i < ids.size(); ++i) g.addLine(ids[i], ids[(i + 1) % ids.size()]);
        };
    };
    auto circle = [](double cx, double cy, double r) {
        return [=](fw::SketchGeometry& g) { g.addCircle(g.addPoint(cx, cy), r); };
    };
    auto halfCircle = [](fw::SketchGeometry& g) {
        const int c = g.addPoint(0, 0), a = g.addPoint(0, 5), e = g.addPoint(0, -5);
        g.addArc(c, e, a);
        g.addLine(a, e);
    };
    const double w = 1.5 / std::cos(std::atan(4.5 / 20)); // waagrechte Breite einer 1,5-mm-Wand
    const std::vector<std::pair<const char*, Build>> cases = {
        {"Rechteck an Achse", poly({{0, 0}, {5, 0}, {5, 10}, {0, 10}})},
        {"Rechteck abseits", poly({{2, 0}, {5, 0}, {5, 5}, {2, 5}})},
        {"Rechteck ueber Achse", poly({{-2, 0}, {3, 0}, {3, 5}, {-2, 5}})},
        {"Kreis auf Achse", circle(0, 5, 3)},
        {"Kreis abseits", circle(5, 5, 2)},
        {"Kreis beruehrt Achse", circle(2, 5, 2)},
        {"Halbkreis an Achse", halfCircle},
        {"Kegel", poly({{0, 0}, {3, 0}, {0, 5}})},
        {"Kegel Spitze unten", poly({{0, 0}, {3, 5}, {0, 5}})},
        {"Winzig", poly({{0, 0}, {0.2, 0}, {0.2, 0.2}, {0, 0.2}})},
        {"Tuelle", poly({{8, 0}, {9.5, 0}, {14, 20}, {12.5, 20}})},
        {"Tuelle Wand senkrecht", poly({{8, 0}, {8 + w, 0}, {12.5 + w, 20}, {12.5, 20}})},
        {"Tuelle umgekehrt", poly({{12.5, 0}, {14, 0}, {9.5, 20}, {8, 20}})},
        {"Kegelstumpf voll", poly({{0, 0}, {12.5, 0}, {8, 20}, {0, 20}})},
    };
    fw::PrinterProfile pp;
    for (const auto& c : cases)
        for (auto axis : {fw::RevolveAxis::SketchY, fw::RevolveAxis::SketchX})
            for (double angle : {360.0, 180.0, 90.0}) {
                std::printf("Drehung: %s, %s-Achse, %g Grad\n", c.first, axis == fw::RevolveAxis::SketchY ? "Y" : "X", angle);
                std::fflush(stdout);
                fw::PartDocument doc;
                auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
                c.second(sk->geometry());
                doc.addFeature(sk);
                doc.addFeature(std::make_shared<fw::RevolveFeature>("Drehung1", sk, axis, angle));
                if (!doc.recompute() || doc.body().IsNull()) continue; // Fehlermeldung ist in Ordnung
                const TopoDS_Shape b = doc.body();
                CHECK(BRepCheck_Analyzer(b).IsValid());
                CHECK(volume(b) > 0);
                BRepMesh_IncrementalMesh(b, 0.001, true, 0.5, true); // wie die Anzeige (relativ)
                fw::measureOne(b);
                fw::checkPrintability(b, fw::PrintCheckOptions());
                fw::slice(b, pp);
                fw::PartDocument copy;
                CHECK(copy.fromText(doc.toText()));
                CHECK(copy.recompute());
            }

    // Kegelstumpf mit Wandung 1,5 mm, Boden und/oder Deckel offen
    for (int open = 0; open < 4; ++open) {
        std::printf("Drehung + Wandung, offen %d\n", open);
        std::fflush(stdout);
        fw::PartDocument doc;
        auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
        poly({{0, 0}, {12.5, 0}, {8, 20}, {0, 20}})(sk->geometry());
        doc.addFeature(sk);
        doc.addFeature(std::make_shared<fw::RevolveFeature>("Drehung1", sk, fw::RevolveAxis::SketchY, 360.0));
        auto sh = std::make_shared<fw::ShellFeature>("Wandung1", 1.5);
        if (open & 1) sh->faces.push_back(gp_Pnt(1, 0, 1));
        if (open & 2) sh->faces.push_back(gp_Pnt(1, 20, 1));
        doc.addFeature(sh);
        CHECK(doc.recompute());
        if (!doc.body().IsNull()) {
            BRepMesh_IncrementalMesh(doc.body(), 0.001, true, 0.5, true);
            fw::slice(doc.body(), pp);
        }
    }
}

static void testSlice()
{
    fw::PartDocument doc;
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    sk->addRectangle(0, 0, 20, 20);
    sk->addCircle(10, 10, 4);
    doc.addFeature(sk);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 5.0));
    CHECK(doc.recompute());

    fw::PrinterProfile pp;
    fw::SliceResult r = fw::slice(doc.body(), pp);
    if (!r.ok) std::printf("Slicer-Fehler: %s\n", r.error.c_str());
    CHECK(r.ok);
    CHECK(r.layers.size() == 25);
    CHECK(r.gcode.find("M109 S205") != std::string::npos);
    CHECK(r.gcode.find("G28") != std::string::npos);
    CHECK(r.gcode.find(";LAYER:24") != std::string::npos);
    CHECK(r.filamentMm > 100 && r.filamentMm < 2000);

    // Alle Druckbewegungen innerhalb des Teils (mittig bei 110/110, +/-10 mm + Skirt)
    std::istringstream in(r.gcode);
    std::string line;
    bool inLayers = false;
    double minX = 1e9, maxX = -1e9;
    while (std::getline(in, line)) {
        if (line.rfind(";LAYER:", 0) == 0) inLayers = true;
        if (line.rfind(";Ende", 0) == 0) inLayers = false;
        if (!inLayers || line.rfind("G1 ", 0) != 0) continue;
        auto px = line.find(" X");
        if (px == std::string::npos) continue;
        double x = std::stod(line.substr(px + 2));
        minX = std::min(minX, x); maxX = std::max(maxX, x);
    }
    CHECK(minX > 110 - 10 - 7 && maxX < 110 + 10 + 7);

    // Zu grosses Teil wird abgelehnt
    {
        auto& g = sk->geometry();
        for (auto& c : g.constraints) if (c.type == fw::ConType::DistanceX) c.value = 300;
        CHECK(g.solve().status == fw::SolveStatus::Ok);
    }
    CHECK(doc.recompute());
    CHECK(!fw::slice(doc.body(), pp).ok);
}

static void testProfilesAndEvents()
{
    // Profil-Datei: Hin- und Rueckweg
    fw::PrinterProfile p = fw::builtinProfiles().at(3);
    p.infillDensity = 0.35;
    p.startGcode = "G28\nM117 Hallo ; Kommentar";
    p.events.push_back({2.0, fw::HeightEventType::FilamentChange, 0, ""});
    p.events.push_back({3.0, fw::HeightEventType::FanPercent, 50, ""});
    p.events.push_back({4.0, fw::HeightEventType::CustomGcode, 0, "M117 Test;x\nG4 S1"});
    p.events.push_back({99.0, fw::HeightEventType::Pause, 0, ""});
    fw::PrinterProfile q;
    CHECK(fw::deserializeProfile(fw::serializeProfile(p), q));
    CHECK(q.name == p.name && q.nozzleTemp == 235 && std::abs(q.infillDensity - 0.35) < 1e-9);
    CHECK(q.startGcode == p.startGcode);
    CHECK(q.events.size() == 4 && q.events[2].gcode == "M117 Test;x\nG4 S1");

    // Slicen mit Ereignissen, Brim und Gitter-Fuellung
    fw::PartDocument doc;
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    sk->addRectangle(0, 0, 20, 20);
    doc.addFeature(sk);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 5.0));
    CHECK(doc.recompute());
    q.brimWidth = 4.0;
    q.infillPattern = static_cast<int>(fw::InfillPattern::Grid);
    fw::SliceResult r = fw::slice(doc.body(), q);
    CHECK(r.ok);
    CHECK(r.warnings.size() == 1); // Pause bei 99 mm liegt ueber dem Teil
    // M600 vor der Schicht, die bei Z=2,0 beginnt (Schicht 10, Oberkante 2,2)
    const auto m600 = r.gcode.find("M600");
    CHECK(m600 != std::string::npos);
    CHECK(m600 > r.gcode.find(";LAYER:10\n") && m600 < r.gcode.find(";LAYER:11\n"));
    CHECK(r.gcode.find("M106 S128") != std::string::npos);
    CHECK(r.gcode.find("G4 S1") != std::string::npos);
    CHECK(r.gcode.find("M109 S240") != std::string::npos);  // erste Schicht PETG
    CHECK(r.gcode.find("M104 S235") != std::string::npos);  // danach Normaltemperatur
    CHECK(r.gcode.find("M117 Hallo") != std::string::npos);
    int brim = 0;
    for (const auto& tp : r.layers[0].paths) brim += tp.type == fw::PathType::Brim;
    CHECK(brim == 10);
    CHECK(r.filamentGrams > 0.5 && r.filamentCost > 0);
}

static void testSupports()
{
    // Saeule 10x10x20 mit auskragender Platte 40x10x2 oben
    fw::PartDocument doc;
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    sk->addRectangle(15, 0, 10, 10);
    doc.addFeature(sk);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 20.0));
    auto sk2 = std::make_shared<fw::Sketch>("Skizze2", fw::SketchPlane::XY, 18.0);
    sk2->addRectangle(0, 0, 40, 10);
    doc.addFeature(sk2);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion2", sk2, 4.0));
    CHECK(doc.recompute());

    fw::PrinterProfile p;
    auto countSupport = [](const fw::SliceResult& r, size_t layer) {
        int c = 0;
        for (const auto& tp : r.layers.at(layer).paths) c += tp.type == fw::PathType::Support;
        return c;
    };
    fw::SliceResult none = fw::slice(doc.body(), p);
    CHECK(none.ok && countSupport(none, 10) == 0);

    p.supportMode = static_cast<int>(fw::SupportMode::Everywhere);
    fw::SliceResult r = fw::slice(doc.body(), p);
    CHECK(r.ok);
    CHECK(countSupport(r, 0) > 0);
    CHECK(countSupport(r, 50) > 0);
    CHECK(countSupport(r, 88) > 0);
    CHECK(countSupport(r, 89) == 0); // Abstandsschicht unter der Platte (Platte ab Schicht 90)
    CHECK(countSupport(r, 95) == 0); // in der Platte selbst
    CHECK(r.gcode.find(";TYPE:SUPPORT") != std::string::npos);
    // Stuetzen nie innerhalb der Saeule (Bettmitte 110/110, Saeule x 105..115)
    for (const auto& tp : r.layers[50].paths)
        if (tp.type == fw::PathType::Support)
            for (const auto& v : tp.points) CHECK(v.x < 105.0 - 0.5 || v.x > 115.0 + 0.5);

    // Baumstuetzen: Dach unter der Platte, Stamm bis aufs Bett, nie in der Saeule, weniger Material
    auto supportLen = [](const fw::SliceResult& res) {
        double len = 0;
        for (const auto& L : res.layers)
            for (const auto& tp : L.paths) {
                if (tp.type != fw::PathType::Support) continue;
                for (size_t i = 1; i < tp.points.size(); ++i)
                    len += std::hypot(tp.points[i].x - tp.points[i - 1].x, tp.points[i].y - tp.points[i - 1].y);
            }
        return len;
    };
    p.supportType = 1;
    fw::SliceResult t = fw::slice(doc.body(), p);
    CHECK(t.ok);
    CHECK(countSupport(t, 0) > 0);
    CHECK(countSupport(t, 88) > 0);
    CHECK(countSupport(t, 95) == 0);
    for (size_t li : {size_t(10), size_t(50), size_t(80)})
        for (const auto& tp : t.layers[li].paths)
            if (tp.type == fw::PathType::Support)
                for (const auto& v : tp.points) CHECK(v.x < 105.0 - 0.5 || v.x > 115.0 + 0.5);
    std::printf("Stuetzen: Linien %.0f mm, Baum %.0f mm\n", supportLen(r), supportLen(t));
    CHECK(supportLen(t) < supportLen(r));
}

static void testFileRoundtrip()
{
    fw::PartDocument doc("Halter");
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XZ, 2.5);
    sk->addRectangle(0, 0, 10.25, 20);
    sk->addCircle(5, 5, 1.5);
    doc.addFeature(sk);
    auto ex = std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, -7.5, fw::BooleanOp::Join, true);
    ex->setSuppressed(true);
    doc.addFeature(ex);
    doc.addFeature(std::make_shared<fw::RevolveFeature>("Drehung1", sk, fw::RevolveAxis::SketchX, 90.0));
    const std::string text = doc.toText();

    fw::PartDocument copy;
    std::string err;
    CHECK(copy.fromText(text, &err));
    CHECK(copy.toText() == text);
    CHECK(copy.name() == "Halter" && copy.features().size() == 3);
    auto e2 = std::dynamic_pointer_cast<fw::ExtrudeFeature>(copy.features()[1]);
    CHECK(e2 && e2->isSuppressed() && e2->symmetric() && e2->sketch() == copy.features()[0]);
    CHECK(!copy.fromText("format = 1\nextrude = E;sketch=Fehlt;distance=1;op=0\n", &err));
    CHECK(copy.features().size() == 3); // bei Fehler unveraendert
}

static void testCancel()
{
    fw::PartDocument doc;
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    sk->addRectangle(0, 0, 20, 20);
    doc.addFeature(sk);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 5.0));
    CHECK(doc.recompute());
    int calls = 0;
    fw::SliceResult r = fw::slice(doc.body(), fw::PrinterProfile{}, [&calls](double) { return ++calls < 5; });
    CHECK(!r.ok && r.cancelled);
}

static void testSketchSolver()
{
    using namespace fw;
    // Rechteck: Masse aendern -> Geometrie folgt
    Sketch sk("Skizze1", SketchPlane::XY);
    RectangleRefs r = sk.addRectangle(0, 0, 20, 10);
    auto& g = sk.geometry();
    CHECK(g.solve().status == SolveStatus::Ok);
    CHECK(g.degreesOfFreedom() == 2); // nur noch Lage frei
    // linke untere Ecke auf den Ursprung -> vollstaendig bestimmt
    const int p0 = g.entities[r.lines[0]].p0;
    CHECK(g.canAdd({ConType::Coincident, 0, p0}));
    g.addConstraint({ConType::Coincident, 0, p0});
    SolveResult res = g.solve();
    CHECK(res.status == SolveStatus::Ok && res.dof == 0);
    g.constraints[r.widthDim].value = 35;
    CHECK(g.solve().status == SolveStatus::Ok);
    const int p2 = g.entities[r.lines[1]].p1;
    CHECK(std::abs(g.points[p2].x - 35) < 1e-6 && std::abs(g.points[p2].y - 10) < 1e-6);
    // Redundant: weitere Horizontal-Bedingung auf schon waagrechter Linie
    CHECK(!g.canAdd({ConType::Horizontal, r.lines[0]}));
    // Ziehen eines voll bestimmten Punktes aendert nichts
    g.drag(p2, 50, 50);
    CHECK(std::abs(g.points[p2].x - 35) < 1e-6);

    // Langloch: zwei Linien + zwei Boegen, Breite 10, Mittenabstand 30
    Sketch slot("Skizze2", SketchPlane::XY);
    auto& s = slot.geometry();
    const int c1 = s.addPoint(0, 0), c2 = s.addPoint(30, 0);
    const int a = s.addPoint(0, -5), b = s.addPoint(30, -5), c = s.addPoint(30, 5), d = s.addPoint(0, 5);
    const int l1 = s.addLine(a, b), l2 = s.addLine(c, d);
    s.addArc(c2, b, c);
    s.addArc(c1, d, a);
    s.addConstraint({ConType::Horizontal, l1});
    s.addConstraint({ConType::Horizontal, l2});
    CHECK(s.solve().status == SolveStatus::Ok);
    PartDocument doc;
    auto sp = std::make_shared<Sketch>(slot);
    doc.addFeature(sp);
    doc.addFeature(std::make_shared<ExtrudeFeature>("Extrusion1", sp, 2.0));
    CHECK(doc.recompute());
    const double expected = (30 * 10 + M_PI * 25) * 2;
    CHECK(std::abs(volume(doc.body()) - expected) < 0.5);

    // Datei-Rundweg mit Abhaengigkeiten
    const std::string text = doc.toText();
    PartDocument copy;
    CHECK(copy.fromText(text));
    CHECK(copy.toText() == text);
    CHECK(copy.recompute() && std::abs(volume(copy.body()) - expected) < 0.5);

    // Offene Kontur -> verstaendlicher Fehler
    Sketch open("Skizze3", SketchPlane::XY);
    auto& o = open.geometry();
    o.addLine(o.addPoint(0, 0), o.addPoint(10, 0));
    bool threw = false;
    try { open.profile(); } catch (const std::exception&) { threw = true; }
    CHECK(threw);
}

static void testModifiers()
{
    // Saeule mit auskragender Platte (wie testSupports), Bauteilkoordinaten: Saeule x 15..25, Platte x 0..40
    fw::PartDocument doc;
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    sk->addRectangle(15, 0, 10, 10);
    doc.addFeature(sk);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 20.0));
    auto sk2 = std::make_shared<fw::Sketch>("Skizze2", fw::SketchPlane::XY, 18.0);
    sk2->addRectangle(0, 0, 40, 10);
    doc.addFeature(sk2);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion2", sk2, 4.0));
    CHECK(doc.recompute());
    auto supportCount = [](const fw::SliceResult& r, size_t layer) {
        int c = 0;
        for (const auto& tp : r.layers.at(layer).paths) c += tp.type == fw::PathType::Support;
        return c;
    };
    auto maxSupportX = [](const fw::SliceResult& r, size_t layer) {
        double m = -1e9;
        for (const auto& tp : r.layers.at(layer).paths)
            if (tp.type == fw::PathType::Support) for (const auto& v : tp.points) m = std::max(m, v.x);
        return m;
    };
    fw::PrinterProfile p;

    // Stuetze nur per "erzwingen" links der Saeule (Stuetzmodus aus)
    fw::PrintModifier enf;
    enf.role = fw::PrintModifier::Role::SupportEnforcer;
    enf.cx = 7; enf.cy = 5; enf.cz = 10; enf.sx = 14; enf.sy = 10; enf.sz = 30;
    fw::SliceResult r1 = fw::slice(doc.body(), p, {}, {enf});
    CHECK(r1.ok && supportCount(r1, 50) > 0);
    CHECK(maxSupportX(r1, 50) < 110 - 5); // nur links der Saeule (Bettmitte 110 = Bauteil x 20)

    // Stuetzen ueberall, rechte Seite gesperrt
    p.supportMode = static_cast<int>(fw::SupportMode::Everywhere);
    fw::PrintModifier blk = enf;
    blk.role = fw::PrintModifier::Role::SupportBlocker;
    blk.cx = 33; blk.sx = 20;
    fw::SliceResult r2 = fw::slice(doc.body(), p, {}, {blk});
    CHECK(r2.ok && supportCount(r2, 50) > 0 && maxSupportX(r2, 50) < 110 - 5);

    // Infill-Zone mit 100 % im oberen Teil der Platte -> mehr Fuellung als ohne
    fw::PrinterProfile q;
    q.topLayers = 0; q.bottomLayers = 0;
    fw::PrintModifier zone;
    zone.cx = 20; zone.cy = 5; zone.cz = 10; zone.sx = 10; zone.sy = 10; zone.sz = 8;
    zone.infillDensity = 1.0;
    auto infillLen = [](const fw::SliceResult& r, size_t layer) {
        double len = 0;
        for (const auto& tp : r.layers.at(layer).paths)
            if (tp.type == fw::PathType::Infill)
                for (size_t k = 1; k < tp.points.size(); ++k)
                    len += std::hypot(tp.points[k].x - tp.points[k - 1].x, tp.points[k].y - tp.points[k - 1].y);
        return len;
    };
    fw::SliceResult a = fw::slice(doc.body(), q);
    fw::SliceResult b = fw::slice(doc.body(), q, {}, {zone});
    CHECK(a.ok && b.ok);
    CHECK(infillLen(b, 50) > 3 * infillLen(a, 50));
    CHECK(std::abs(infillLen(b, 80) - infillLen(a, 80)) < 1e-6); // ausserhalb der Zone unveraendert

    // Modifikatoren werden mit dem Bauteil gespeichert
    doc.modifiers() = {enf, zone};
    fw::PartDocument copy;
    CHECK(copy.fromText(doc.toText()));
    CHECK(copy.modifiers().size() == 2 && copy.modifiers()[1].infillDensity == 1.0 && copy.modifiers()[0].sz == 30);
}

void testCustomPlane()
{
    // Skizze auf der rechten Seitenflaeche eines Quaders (Normale +X), Zapfen nach aussen
    fw::PartDocument doc;
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    sk->addRectangle(0, 0, 20, 20);
    doc.addFeature(sk);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 10.0));
    auto side = std::make_shared<fw::Sketch>("Skizze2", gp_Ax3(gp_Pnt(20, 0, 0), gp::DX(), gp::DY()));
    side->addCircle(10, 5, 3);
    doc.addFeature(side);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion2", side, 5.0));
    CHECK(doc.recompute());
    const double expected = 20.0 * 20.0 * 10.0 + M_PI * 9.0 * 5.0;
    CHECK(std::abs(volume(doc.body()) - expected) < 1.0);

    // Speichern und Laden erhaelt die Ebene
    fw::PartDocument copy;
    CHECK(copy.fromText(doc.toText()));
    CHECK(copy.toText() == doc.toText());
    CHECK(copy.recompute());
    CHECK(std::abs(volume(copy.body()) - expected) < 1.0);
}

static void testModifyFeatures()
{
    fw::PartDocument doc;
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    sk->addRectangle(0, 0, 40, 40);
    doc.addFeature(sk);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 10.0));
    auto hs = std::make_shared<fw::Sketch>("Skizze2", fw::SketchPlane::XY, 10.0);
    hs->geometry().points[static_cast<size_t>(hs->geometry().addPoint(10, 10))].center = true;
    doc.addFeature(hs);
    auto hole = std::make_shared<fw::HoleFeature>("Bohrung1", hs);
    hole->throughAll = true;
    doc.addFeature(hole);
    CHECK(doc.recompute());
    double v = 16000 - M_PI * 9 * 10;
    CHECK(std::abs(volume(doc.body()) - v) < 1.0);

    // Sackloch 5 mm tief mit Bohrspitze
    hole->throughAll = false;
    hole->depth = 5;
    CHECK(doc.recompute());
    const double cone = M_PI * 9 * (3 / std::tan(59 * M_PI / 180)) / 3;
    CHECK(std::abs(volume(doc.body()) - (16000 - M_PI * 9 * 5 - cone)) < 1.0);
    hole->throughAll = true;

    // Senkung
    hole->kind = fw::HoleFeature::Kind::Counterbore;
    hole->cbDiameter = 10; hole->cbDepth = 3;
    CHECK(doc.recompute());
    CHECK(std::abs(volume(doc.body()) - (v - M_PI * (25 - 9) * 3)) < 1.0);
    hole->kind = fw::HoleFeature::Kind::Simple;

    auto pat = std::make_shared<fw::PatternFeature>("Rechteckige Anordnung1", fw::PatternFeature::Kind::Rectangular);
    pat->sources = {hole};
    pat->count1 = 2; pat->spacing1 = 20;
    pat->useDir2 = true; pat->count2 = 2; pat->spacing2 = 20;
    doc.addFeature(pat);
    CHECK(doc.recompute());
    v = 16000 - 4 * M_PI * 9 * 10;
    CHECK(std::abs(volume(doc.body()) - v) < 1.0);
    CHECK(!doc.removeFeature(hole));

    auto fil = std::make_shared<fw::FilletFeature>("Rundung1", 2.0);
    fil->edges = {gp_Pnt(40, 40, 5)};
    doc.addFeature(fil);
    auto cha = std::make_shared<fw::ChamferFeature>("Fase1", 1.0);
    cha->edges = {gp_Pnt(20, 0, 10)};
    doc.addFeature(cha);
    CHECK(doc.recompute());
    v -= (4 - M_PI) * 10 + 0.5 * 40;
    CHECK(std::abs(volume(doc.body()) - v) < 1.0);

    auto mir = std::make_shared<fw::MirrorFeature>("Spiegeln1");
    mir->plane = 2;
    doc.addFeature(mir);
    CHECK(doc.recompute());
    CHECK(std::abs(volume(doc.body()) - 2 * v) < 2.0);

    // Parameter: Bohrungsdurchmesser per Gleichung
    doc.assignParameterNames();
    std::string diaParam;
    for (const auto& p : doc.parameters()) if (p.owner == "Bohrung1: Durchmesser") diaParam = p.name;
    CHECK(!diaParam.empty());
    CHECK(doc.setModelExpression(diaParam, "4 mm"));
    CHECK(doc.recompute());
    CHECK(std::abs(hole->diameter - 4) < 1e-9);

    // Speichern/Laden
    fw::PartDocument copy;
    std::string err;
    CHECK(copy.fromText(doc.toText(), &err));
    CHECK(copy.toText() == doc.toText());
    CHECK(copy.recompute());
    CHECK(std::abs(volume(copy.body()) - volume(doc.body())) < 0.1);

    // Runde Anordnung um Z: 6 Bohrungen
    fw::PartDocument d2;
    auto s1 = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    s1->addCircle(0, 0, 30);
    d2.addFeature(s1);
    d2.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", s1, 5.0));
    auto s2 = std::make_shared<fw::Sketch>("Skizze2", fw::SketchPlane::XY, 5.0);
    s2->geometry().points[static_cast<size_t>(s2->geometry().addPoint(20, 0))].center = true;
    d2.addFeature(s2);
    auto h2 = std::make_shared<fw::HoleFeature>("Bohrung1", s2);
    h2->throughAll = true; h2->diameter = 4;
    d2.addFeature(h2);
    auto cp = std::make_shared<fw::PatternFeature>("Runde Anordnung1", fw::PatternFeature::Kind::Circular);
    cp->sources = {h2};
    cp->count = 6;
    d2.addFeature(cp);
    CHECK(d2.recompute());
    CHECK(std::abs(volume(d2.body()) - (M_PI * 900 * 5 - 6 * M_PI * 4 * 5)) < 2.0);
}

static void testShell()
{
    fw::PartDocument doc;
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    sk->addRectangle(0, 0, 40, 30);
    doc.addFeature(sk);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 20.0));
    auto sh = std::make_shared<fw::ShellFeature>("Wandung1", 2.0);
    sh->faces = {gp_Pnt(20, 15, 20)}; // Deckel offen
    doc.addFeature(sh);
    CHECK(doc.recompute());
    CHECK(std::abs(volume(doc.body()) - (40 * 30 * 20 - 36 * 26 * 18)) < 1.0);
    // ohne offene Flaeche: geschlossener Hohlkoerper
    sh->faces.clear();
    CHECK(doc.recompute());
    CHECK(std::abs(volume(doc.body()) - (40 * 30 * 20 - 36 * 26 * 16)) < 1.0);
    sh->faces = {gp_Pnt(20, 15, 20)};
    fw::PartDocument copy;
    CHECK(copy.fromText(doc.toText()));
    CHECK(copy.toText() == doc.toText());
    // Punkt auf einer Flaeche
    TopExp_Explorer ex(doc.body(), TopAbs_FACE);
    const TopoDS_Face f = TopoDS::Face(ex.Current());
    CHECK(fw::faceAt(doc.body(), fw::facePoint(f)).IsSame(f));
}

static void testImportExport()
{
    fw::PartDocument doc;
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    sk->addRectangle(0, 0, 20, 10);
    doc.addFeature(sk);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 5.0));
    CHECK(doc.recompute());
    const auto tmp = std::filesystem::temp_directory_path();
    const std::string step = (tmp / "formwerk_test.step").string(), stl = (tmp / "formwerk_test.stl").string();
    CHECK(doc.exportStep(step));
    CHECK(doc.exportStl(stl));
    for (const auto& path : {step, stl}) {
        fw::PartDocument d2;
        TopoDS_Shape s;
        try { s = fw::importShape(path); } catch (const std::exception& e) { std::printf("Import: %s\n", e.what()); }
        CHECK(!s.IsNull());
        d2.addFeature(std::make_shared<fw::ImportFeature>("Import1", s, path));
        CHECK(d2.recompute());
        CHECK(std::abs(volume(d2.body()) - 1000.0) < 1.0);
        fw::PartDocument d3;
        CHECK(d3.fromText(d2.toText(true)));
        CHECK(d2.toText(true).size() > d2.toText().size() + 1000);
        CHECK(d3.recompute());
        CHECK(std::abs(volume(d3.body()) - 1000.0) < 1.0);
    }
}

void testEndOfPart()
{
    fw::PartDocument doc;
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    sk->addRectangle(0, 0, 10, 10);
    doc.addFeature(sk);
    auto e1 = std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 10.0);
    doc.addFeature(e1);
    auto sk2 = std::make_shared<fw::Sketch>("Skizze2", fw::SketchPlane::XY, 10.0);
    sk2->addRectangle(0, 0, 10, 10);
    doc.addFeature(sk2);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion2", sk2, 5.0));
    CHECK(doc.recompute());
    CHECK(std::abs(volume(doc.body()) - 1500.0) < 1.0);

    // Bauteilende hinter Extrusion1: nur 1000 mm³
    doc.setEndOfPart(2);
    CHECK(doc.recompute());
    CHECK(std::abs(volume(doc.body()) - 1000.0) < 1.0);
    CHECK(doc.isAfterEndOfPart(doc.features()[3]));

    // Neues Feature landet am Bauteilende, Bauteilende rutscht mit
    auto sk3 = std::make_shared<fw::Sketch>("Skizze3", fw::SketchPlane::XY);
    doc.addFeature(sk3);
    CHECK(doc.features()[2] == sk3);
    CHECK(doc.endOfPart() == 3);

    // Speichern/Laden, Umbenennen, Sichtbarkeit
    sk->setVisibility(fw::Sketch::Visibility::Shown);
    CHECK(!doc.rename(e1, "Skizze2"));
    CHECK(doc.rename(e1, "Grundplatte"));
    fw::PartDocument copy;
    CHECK(copy.fromText(doc.toText()));
    CHECK(copy.endOfPart() == 3);
    CHECK(copy.features()[1]->name() == "Grundplatte");
    CHECK(std::dynamic_pointer_cast<fw::Sketch>(copy.features()[0])->visibility() == fw::Sketch::Visibility::Shown);
    CHECK(copy.toText() == doc.toText());
    doc.setEndOfPart(-1);
    CHECK(doc.endOfPart() == 5);
}

void testParameters()
{
    // Ausdruecke
    auto none = fw::ParamLookup{};
    CHECK(std::abs(fw::evaluate("2 + 3 * 4", none) - 14.0) < 1e-12);
    CHECK(std::abs(fw::evaluate("12,5 mm", none) - 12.5) < 1e-12);
    CHECK(std::abs(fw::evaluate("1 cm + 2 mm", none) - 12.0) < 1e-12);
    CHECK(std::abs(fw::evaluate("(2 + 3) ^ 2", none) - 25.0) < 1e-12);
    CHECK(std::abs(fw::evaluate("sin(30)", none) - 0.5) < 1e-12);
    CHECK(std::abs(fw::evaluate("max(3; 7; 5)", none) - 7.0) < 1e-12);
    CHECK(std::abs(fw::evaluate("-PI", none) + M_PI) < 1e-12);
    bool threw = false;
    try { fw::evaluate("1 / 0", none); } catch (const std::exception&) { threw = true; }
    CHECK(threw);
    CHECK(fw::isPlainNumber("12,5 mm"));
    CHECK(fw::isPlainNumber("-3"));
    CHECK(!fw::isPlainNumber("d0 * 2"));
    CHECK(!fw::isPlainNumber("2 * 3"));
    CHECK(fw::isValidParamName("Breite_2"));
    CHECK(!fw::isValidParamName("2Breite"));
    CHECK(!fw::isValidParamName("mm"));

    // Rechteck 20 x 10 (d0, d1), Extrusion (d2); Breite per Benutzerparameter, Hoehe = d0 / 2
    fw::PartDocument doc;
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    sk->addRectangle(0, 0, 20, 10);
    doc.addFeature(sk);
    auto ex = std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 5.0);
    doc.addFeature(ex);
    CHECK(doc.recompute());
    auto params = doc.parameters();
    CHECK(params.size() == 3);
    CHECK(params[0].name == "d0" && params[1].name == "d1" && params[2].name == "d2");
    CHECK(std::abs(volume(doc.body()) - 1000.0) < 1.0);

    doc.userParameters().push_back({"Breite", "30 mm", "Gesamtbreite"});
    CHECK(doc.setModelExpression("d0", "Breite"));
    CHECK(doc.setModelExpression("d1", "d0 / 2"));
    CHECK(doc.setModelExpression("d2", "4"));
    CHECK(doc.recompute());
    CHECK(std::abs(volume(doc.body()) - 30.0 * 15.0 * 4.0) < 1.0);
    CHECK(std::abs(ex->distance() - 4.0) < 1e-9);

    // Speichern/Laden erhaelt Gleichungen
    fw::PartDocument copy;
    CHECK(copy.fromText(doc.toText()));
    CHECK(copy.toText() == doc.toText());
    copy.userParameters()[0].expr = "40";
    CHECK(copy.recompute());
    CHECK(std::abs(volume(copy.body()) - 40.0 * 20.0 * 4.0) < 1.0);

    // Zirkelbezug wird gemeldet
    CHECK(doc.setModelExpression("d0", "d1 * 2"));
    CHECK(!doc.recompute());
    CHECK(doc.errorMessage().find("Zirkelbezug") != std::string::npos);
}

static double faceArea(const TopoDS_Shape& s)
{
    GProp_GProps p;
    BRepGProp::SurfaceProperties(s, p);
    return p.Mass();
}

static void testEmboss()
{
    // Platte 60 x 20 x 5, Text "FW" auf der Deckflaeche
    fw::PartDocument doc;
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    sk->addRectangle(0, 0, 60, 20);
    doc.addFeature(sk);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 5.0));
    auto ts = std::make_shared<fw::Sketch>("Skizze2", fw::SketchPlane::XY, 5.0);
    auto& g = ts->geometry();
    const int t = g.addText(g.addPoint(5, 5), "FW; a=b", 8.0);
    doc.addFeature(ts);
    CHECK(ts->hasText());

    // Versalhoehe wie eingestellt, Text faengt am Einfuegepunkt an
    double box[4];
    CHECK(fw::textBounds(g, g.entities[static_cast<size_t>(t)], box));
    std::printf("Text: %.2f %.2f %.2f %.2f\n", box[0], box[1], box[2], box[3]);
    CHECK(box[0] > 4.5 && box[0] < 6.5 && std::abs(box[1] - 5) < 2.5 && box[2] > 30 && box[2] < 58);
    const double area = faceArea(ts->profile());
    CHECK(area > 20 && area < 25 * 8);

    const double plate = 60.0 * 20 * 5;
    auto em = std::make_shared<fw::EmbossFeature>("Praegung1", ts);
    em->depth = 1.0;
    doc.addFeature(em);
    CHECK(doc.recompute());
    CHECK(std::abs(volume(doc.body()) - (plate + area)) < 0.5);
    CHECK(em->lastDirection().IsEqual(gp::DZ(), 1e-9));
    Bnd_Box bb;
    BRepBndLib::Add(doc.body(), bb);
    double x0, y0, z0, x1, y1, z1;
    bb.Get(x0, y0, z0, x1, y1, z1);
    CHECK(std::abs(z1 - 6) < 0.1);

    em->mode = fw::EmbossFeature::Mode::Engrave;
    CHECK(doc.recompute());
    CHECK(std::abs(volume(doc.body()) - (plate - area)) < 0.5);
    CHECK(em->lastDirection().IsEqual(-gp::DZ(), 1e-9));

    // Gedreht um 90 Grad: Text steht senkrecht
    g.entities[static_cast<size_t>(t)].angle = 90;
    CHECK(fw::textBounds(g, g.entities[static_cast<size_t>(t)], box));
    CHECK(box[2] - box[0] < box[3] - box[1]);
    g.entities[static_cast<size_t>(t)].angle = 0;

    // Text zusammen mit Rechteck: Buchstaben werden ausgespart (Schablone)
    auto st = std::make_shared<fw::Sketch>("Skizze3", fw::SketchPlane::XY);
    st->addRectangle(0, 30, 60, 20);
    st->geometry().addText(st->geometry().addPoint(5, 35), "FW; a=b", 8.0);
    CHECK(std::abs(faceArea(st->profile()) - (1200 - area)) < 0.5);

    // Datei: Text, Schrift und Praegung bleiben erhalten
    const std::string text = doc.toText();
    fw::PartDocument copy;
    std::string err;
    CHECK(copy.fromText(text, &err));
    CHECK(copy.toText() == text);
    auto s2 = std::dynamic_pointer_cast<fw::Sketch>(copy.features()[2]);
    CHECK(s2 && s2->geometry().entities.back().text == "FW; a=b" && s2->geometry().entities.back().font == "Arial");
    auto e2 = std::dynamic_pointer_cast<fw::EmbossFeature>(copy.features()[3]);
    CHECK(e2 && e2->mode == fw::EmbossFeature::Mode::Engrave && e2->sketch == s2);
    CHECK(copy.recompute());
    CHECK(std::abs(volume(copy.body()) - (plate - area)) < 0.5);
}

static void testSweepLoft()
{
    // Sweeping: Kreis r=2 auf XY entlang eines Pfades in XZ (20 mm hoch, Bogen r=10, 15 mm waagerecht)
    fw::PartDocument doc;
    auto prof = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    prof->addCircle(0, 0, 2);
    doc.addFeature(prof);
    auto path = std::make_shared<fw::Sketch>("Skizze2", fw::SketchPlane::XZ);
    auto& g = path->geometry();
    // XZ-Skizze: Skizzen-X = Welt-X, Skizzen-Y = Welt-Z
    const int a = g.addPoint(0, 0), b = g.addPoint(0, 20), c = g.addPoint(10, 20), d = g.addPoint(10, 30), e = g.addPoint(25, 30);
    g.addLine(a, b);
    g.addArc(c, d, b);   // Viertelbogen um (10, 20) von (10, 30) nach (0, 20)
    g.addLine(d, e);
    doc.addFeature(path);
    auto sw = std::make_shared<fw::SweepFeature>("Sweeping1", prof, path);
    doc.addFeature(sw);
    CHECK(doc.recompute());
    std::printf("Sweeping: %s\n", doc.errorMessage().c_str());
    const double len = 20 + M_PI * 10 / 2 + 15;
    std::printf("Sweeping Volumen %.2f (erwartet %.2f)\n", volume(doc.body()), M_PI * 4 * len);
    CHECK(std::abs(volume(doc.body()) - M_PI * 4 * len) < 0.01 * M_PI * 4 * len);
    CHECK(BRepCheck_Analyzer(doc.body()).IsValid());

    // Erhebung: Quadrat 20x20 unten, Kreis r=8 in 30 mm Hoehe
    fw::PartDocument d2;
    auto s1 = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    s1->addRectangle(-10, -10, 20, 20);
    auto s2 = std::make_shared<fw::Sketch>("Skizze2", fw::SketchPlane::XY, 30.0);
    s2->addCircle(0, 0, 8);
    d2.addFeature(s1);
    d2.addFeature(s2);
    auto lo = std::make_shared<fw::LoftFeature>("Erhebung1");
    lo->sections = {s1, s2};
    lo->ruled = true;
    d2.addFeature(lo);
    CHECK(d2.recompute());
    std::printf("Erhebung: %s, Volumen %.1f\n", d2.errorMessage().c_str(), volume(d2.body()));
    const double vr = volume(d2.body());
    CHECK(vr > M_PI * 64 * 30 && vr < 400.0 * 30);
    lo->ruled = false;
    CHECK(d2.recompute());
    CHECK(BRepCheck_Analyzer(d2.body()).IsValid());

    // Datei
    for (fw::PartDocument* pd : {&doc, &d2}) {
        const std::string text = pd->toText();
        fw::PartDocument copy;
        std::string err;
        CHECK(copy.fromText(text, &err));
        CHECK(copy.toText() == text);
        CHECK(copy.recompute());
        CHECK(std::abs(volume(copy.body()) - volume(pd->body())) < 1e-3 * volume(pd->body()));
    }
}

static void testRibDraft()
{
    // Winkel: Boden 40x20x5, Wand 5x20x40; Rippe in der Mitte (y = 10) quer ueber die Innenecke
    fw::PartDocument doc;
    auto s1 = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    s1->addRectangle(0, 0, 40, 20);
    doc.addFeature(s1);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", s1, 5.0));
    auto s2 = std::make_shared<fw::Sketch>("Skizze2", fw::SketchPlane::XY);
    s2->addRectangle(0, 0, 5, 20);
    doc.addFeature(s2);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion2", s2, 40.0));
    CHECK(doc.recompute());
    const double v0 = volume(doc.body());
    auto rs = std::make_shared<fw::Sketch>("Skizze3", gp_Ax3(gp_Pnt(0, 10, 0), -gp::DY(), gp::DX()));
    auto& g = rs->geometry();
    g.addLine(g.addPoint(5, 25), g.addPoint(25, 5));
    doc.addFeature(rs);
    auto rib = std::make_shared<fw::RibFeature>("Rippe1", rs);
    doc.addFeature(rib);
    CHECK(doc.recompute());
    std::printf("Rippe: %s, +%.1f (erwartet 400)\n", doc.errorMessage().c_str(), volume(doc.body()) - v0);
    CHECK(std::abs(volume(doc.body()) - v0 - 400) < 1.0);

    // Rippe senkrecht zur Skizze: Linie in 20 mm Hoehe ueber dem Boden, nach unten bis zum Boden
    fw::PartDocument d2;
    auto b1 = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    b1->addRectangle(0, 0, 40, 40);
    d2.addFeature(b1);
    d2.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", b1, 3.0));
    auto b2 = std::make_shared<fw::Sketch>("Skizze2", fw::SketchPlane::XY, 20.0);
    b2->geometry().addLine(b2->geometry().addPoint(5, 20), b2->geometry().addPoint(35, 20));
    d2.addFeature(b2);
    auto rib2 = std::make_shared<fw::RibFeature>("Rippe1", b2);
    rib2->direction = fw::RibFeature::Direction::Perpendicular;
    d2.addFeature(rib2);
    CHECK(d2.recompute());
    const double add = volume(d2.body()) - 40.0 * 40 * 3;
    std::printf("Rippe senkrecht: %s, +%.1f (erwartet 1020..1080)\n", d2.errorMessage().c_str(), add);
    CHECK(add > 1015 && add < 1080);

    // Formschraege: Wuerfel 20, rechte Seite um 5 Grad gegen die Zugrichtung +Z geneigt
    fw::PartDocument d3;
    auto c1 = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    c1->addRectangle(0, 0, 20, 20);
    d3.addFeature(c1);
    d3.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", c1, 20.0));
    auto dr = std::make_shared<fw::DraftFeature>("Verjuengung1");
    dr->faces = {gp_Pnt(20, 10, 10)};
    dr->angle = 5;
    d3.addFeature(dr);
    CHECK(d3.recompute());
    const double dv = std::abs(volume(d3.body()) - 8000);
    std::printf("Formschraege: %s, Volumen-Aenderung %.1f (erwartet 350)\n", d3.errorMessage().c_str(), dv);
    CHECK(std::abs(dv - 0.5 * 20 * 20 * std::tan(5 * M_PI / 180) * 20) < 2);

    for (fw::PartDocument* pd : {&doc, &d2, &d3}) {
        const std::string text = pd->toText();
        fw::PartDocument copy;
        std::string err;
        CHECK(copy.fromText(text, &err));
        CHECK(copy.toText() == text);
        CHECK(copy.recompute());
        CHECK(std::abs(volume(copy.body()) - volume(pd->body())) < 1e-3 * volume(pd->body()));
    }
}

static void testBridges()
{
    // Tisch: zwei Pfeiler, darueber eine Platte; die Luecke wird ueberbrueckt (Richtung X)
    TopoDS_Shape body = BRepAlgoAPI_Fuse(BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 10, 20, 10).Shape(),
                                         BRepPrimAPI_MakeBox(gp_Pnt(50, 0, 0), 10, 20, 10).Shape()).Shape();
    body = BRepAlgoAPI_Fuse(body, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 10), 60, 20, 4).Shape()).Shape();
    fw::PrinterProfile pp;
    pp.skirtLoops = 0;
    const auto r = fw::slice(body, pp);
    CHECK(r.ok);
    int bridgeLayers = 0, alongX = 0, across = 0;
    for (const auto& L : r.layers) {
        bool has = false;
        for (const auto& tp : L.paths) {
            if (tp.type != fw::PathType::Bridge) continue;
            has = true;
            const double dx = std::abs(tp.points.back().x - tp.points.front().x), dy = std::abs(tp.points.back().y - tp.points.front().y);
            (dx > dy ? alongX : across)++;
        }
        if (has) { ++bridgeLayers; CHECK(std::abs(L.z - L.height - 10.0) < 1e-6); }
    }
    std::printf("Bruecken: %d Schicht(en), %d Linien in X, %d quer\n", bridgeLayers, alongX, across);
    CHECK(bridgeLayers == 1);
    CHECK(alongX > 20 && across == 0);
    CHECK(r.gcode.find(";TYPE:BRIDGE") != std::string::npos);
    pp.bridgeDetect = false;
    const auto r2 = fw::slice(body, pp);
    CHECK(r2.ok && r2.gcode.find(";TYPE:BRIDGE") == std::string::npos);
    // Einstellungen werden gespeichert
    fw::PrinterProfile q;
    pp.bridgeSpeed = 18;
    CHECK(fw::deserializeProfile(fw::serializeProfile(pp), q) && !q.bridgeDetect && q.bridgeSpeed == 18);
}

static void testOverhangs()
{
    auto countOverhang = [](const fw::SliceResult& r) {
        size_t over = 0, segs = 0;
        for (size_t i = 1; i < r.layers.size(); ++i)
            for (const auto& tp : r.layers[i].paths) {
                if (tp.type != fw::PathType::OuterWall) continue;
                segs += tp.closed ? tp.points.size() : tp.points.size() - 1;
                for (auto f : tp.overhang) over += f;
            }
        return std::pair<size_t, size_t>(over, segs);
    };
    fw::PrinterProfile pp;
    // Umgedrehter Kegel, Wand 61 Grad geneigt: ueberall Ueberhang
    const auto cone = fw::slice(BRepPrimAPI_MakeCone(2, 20, 10).Shape(), pp);
    // Senkrechter Zylinder: kein Ueberhang
    const auto cyl = fw::slice(BRepPrimAPI_MakeCylinder(10, 10).Shape(), pp);
    // Steiler Kegel (30 Grad): unter 45 Grad, kein Ueberhang
    const auto steep = fw::slice(BRepPrimAPI_MakeCone(5, 5 + 10 * std::tan(30 * M_PI / 180), 10).Shape(), pp);
    CHECK(cone.ok && cyl.ok && steep.ok);
    const auto c = countOverhang(cone), z = countOverhang(cyl), s = countOverhang(steep);
    std::printf("Ueberhang: Kegel %zu/%zu, Zylinder %zu/%zu, steil %zu/%zu\n", c.first, c.second, z.first, z.second, s.first, s.second);
    CHECK(c.first > c.second * 9 / 10);
    CHECK(z.first == 0 && s.first == 0);
    CHECK(cone.gcode.find("G1 F900 ") != std::string::npos);  // 15 mm/s
    CHECK(cone.estimatedSeconds > cyl.estimatedSeconds);
    pp.overhangDetect = false;
    const auto off = fw::slice(BRepPrimAPI_MakeCone(2, 20, 10).Shape(), pp);
    CHECK(countOverhang(off).first == 0);
}

static void testIroning()
{
    // Stufe: unten 40x20x5, oben 20x20x5 -> zwei Oberseiten (z=5 rechts, z=10)
    const TopoDS_Shape body = BRepAlgoAPI_Fuse(BRepPrimAPI_MakeBox(40, 20, 5).Shape(),
                                               BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 5), 20, 20, 5).Shape()).Shape();
    fw::PrinterProfile pp;
    auto ironLayers = [&](int mode, double* len) {
        pp.ironingMode = mode;
        const auto r = fw::slice(body, pp);
        CHECK(r.ok);
        std::vector<double> zs;
        *len = 0;
        for (const auto& L : r.layers) {
            bool has = false;
            for (const auto& tp : L.paths)
                if (tp.type == fw::PathType::Ironing) {
                    has = true;
                    for (size_t k = 1; k < tp.points.size(); ++k) *len += std::sqrt(std::pow(tp.points[k].x - tp.points[k - 1].x, 2) + std::pow(tp.points[k].y - tp.points[k - 1].y, 2));
                }
            if (has) zs.push_back(L.z);
        }
        return std::make_pair(zs, r);
    };
    double lenOff = 0, lenAll = 0, lenTop = 0;
    const auto off = ironLayers(0, &lenOff);
    const auto all = ironLayers(1, &lenAll);
    const auto top = ironLayers(2, &lenTop);
    std::printf("Glaetten: alle %zu Schicht(en) %.0f mm, oberste %zu Schicht(en) %.0f mm\n", all.first.size(), lenAll, top.first.size(), lenTop);
    CHECK(off.first.empty() && lenOff == 0);
    CHECK(all.first.size() == 2 && std::abs(all.first[0] - 5.0) < 1e-6 && std::abs(all.first[1] - 10.0) < 1e-6);
    CHECK(top.first.size() == 2); // die rechte Haelfte bei z=5 ist ebenfalls oberste Flaeche
    // 0,1 mm Abstand: ca. Flaeche / 0,1 an Weglaenge (2 x 20x20 abzueglich Rand)
    CHECK(lenAll > 2 * 18 * 18 / 0.1 * 0.8 && lenAll < 2 * 20 * 20 / 0.1 * 1.1);
    CHECK(all.second.gcode.find(";TYPE:IRONING") != std::string::npos);
    CHECK(all.second.estimatedSeconds > off.second.estimatedSeconds);
    // Wenig Material: Filament steigt nur wenig
    CHECK(all.second.filamentMm - off.second.filamentMm < 0.2 * off.second.filamentMm);
}

static void testAdaptiveLayers()
{
    fw::PrinterProfile pp;
    pp.adaptiveLayers = true;
    // Kugel: oben/unten flach -> duenne Schichten, am Aequator senkrecht -> dicke
    const auto r = fw::slice(BRepPrimAPI_MakeSphere(gp_Pnt(0, 0, 10), 10).Shape(), pp);
    CHECK(r.ok);
    double hEq = 0, hTop = 0, hMinSeen = 1, hMaxSeen = 0;
    for (const auto& L : r.layers) {
        const double zMid = L.z - L.height / 2;
        if (std::abs(zMid - 10) < 0.3) hEq = std::max(hEq, L.height);
        if (zMid > 18.5 && zMid < 19.5) hTop = std::max(hTop, L.height);
        hMinSeen = std::min(hMinSeen, L.height);
        hMaxSeen = std::max(hMaxSeen, L.height);
    }
    std::printf("Variable Schichthoehe Kugel: %zu Schichten, Aequator %.2f, oben %.2f, %.2f..%.2f mm\n",
                r.layers.size(), hEq, hTop, hMinSeen, hMaxSeen);
    CHECK(std::abs(r.layers.back().z - 20.0) < 1e-6);
    CHECK(hEq > 0.25 && hTop < 0.1);
    CHECK(hMinSeen >= 0.04 && hMaxSeen <= 0.28 + 1e-9);
    CHECK(r.layers.size() > 20 / 0.28 && r.layers.size() < 20 / 0.08);
    // Senkrechter Zylinder: alles in der groessten Schichthoehe
    const auto c = fw::slice(BRepPrimAPI_MakeCylinder(10, 14).Shape(), pp);
    CHECK(c.ok);
    int thick = 0;
    for (size_t i = 1; i < c.layers.size(); ++i) if (std::abs(c.layers[i].height - 0.28) < 1e-6) ++thick;
    std::printf("Variable Schichthoehe Zylinder: %zu Schichten, %d mit 0,28 mm\n", c.layers.size(), thick);
    CHECK(thick >= static_cast<int>(c.layers.size()) - 3);
    CHECK(c.gcode.find("Variable Schichthoehe") != std::string::npos);
}

static void testCombing()
{
    // U-Form: zwei Arme, dazwischen 20 mm Luft; Fahrwege zwischen den Armen muessen ueber den Steg
    TopoDS_Shape body = BRepPrimAPI_MakeBox(50, 10, 3).Shape();
    body = BRepAlgoAPI_Fuse(body, BRepPrimAPI_MakeBox(gp_Pnt(0, 10, 0), 15, 40, 3).Shape()).Shape();
    body = BRepAlgoAPI_Fuse(body, BRepPrimAPI_MakeBox(gp_Pnt(35, 10, 0), 15, 40, 3).Shape()).Shape();
    fw::PrinterProfile pp;
    pp.skirtLoops = 0;
    pp.combMaxNoRetract = 0;
    auto count = [](const std::string& g, const std::string& what) {
        size_t c = 0;
        for (size_t pos = g.find(what); pos != std::string::npos; pos = g.find(what, pos + 1)) ++c;
        return c;
    };
    const auto with = fw::slice(body, pp);
    pp.combing = false;
    const auto without = fw::slice(body, pp);
    CHECK(with.ok && without.ok);
    const std::string retract = "G1 F2700 E";
    const size_t rw = count(with.gcode, retract), ro = count(without.gcode, retract);
    // Leerfahrten ueber den Luftspalt (x 15..35, y > 10) zaehlen
    auto crossesGap = [](const std::string& gcode) {
        std::istringstream in(gcode);
        std::string line;
        double x = 0, y = 0;
        bool crosses = false;
        while (std::getline(in, line)) {
            if (line.rfind("G0 ", 0) != 0 && line.rfind("G1 ", 0) != 0) continue;
            double nx = x, ny = y;
            const auto px = line.find(" X"), py = line.find(" Y");
            if (px != std::string::npos) nx = std::stod(line.substr(px + 2));
            if (py != std::string::npos) ny = std::stod(line.substr(py + 2));
            if (line.rfind("G0 ", 0) == 0 && px != std::string::npos && line.find(" Z") == std::string::npos) {
                // Bettkoordinaten: Teil (50 x 50) mittig auf 220 x 220
                for (double t : {0.25, 0.5, 0.75}) {
                    const double mx = x + (nx - x) * t - 85, my = y + (ny - y) * t - 85;
                    if (mx > 15.5 && mx < 34.5 && my > 10.5 && my < 50) crosses = true;
                }
            }
            x = nx; y = ny;
        }
        return crosses;
    };
    const bool crosses = crossesGap(with.gcode);
    CHECK(crossesGap(without.gcode)); // Gegenprobe: ohne Combing wird der Spalt ueberfahren
    std::printf("Combing: %zu Rueckzuege (ohne Combing %zu), Luftspalt gekreuzt: %d\n", rw, ro, crosses ? 1 : 0);
    CHECK(rw * 3 < ro);
    CHECK(!crosses);
}

static void testMinLayerTime()
{
    fw::PrinterProfile pp;
    pp.skirtLoops = 0;
    // Duenner Turm: jede Schicht waere in unter einer Sekunde fertig
    const TopoDS_Shape tower = BRepPrimAPI_MakeBox(6, 6, 10).Shape();
    const auto slow = fw::slice(tower, pp);
    pp.minLayerTime = 0;
    const auto fast = fw::slice(tower, pp);
    CHECK(slow.ok && fast.ok);
    int slowed = 0;
    double minFactor = 1;
    for (const auto& L : slow.layers) if (L.slowdown < 0.999) { ++slowed; minFactor = std::min(minFactor, L.slowdown); }
    std::printf("Mindestschichtzeit: %d von %zu Schichten langsamer (bis %.0f %%), %.0f s statt %.0f s\n", slowed,
                slow.layers.size(), minFactor * 100, slow.estimatedSeconds, fast.estimatedSeconds);
    CHECK(slowed >= static_cast<int>(slow.layers.size()) - 2);
    CHECK(slow.estimatedSeconds > fast.estimatedSeconds * 1.5);
    CHECK(slow.gcode.find(";Mindestschichtzeit") != std::string::npos && fast.gcode.find(";Mindestschichtzeit") == std::string::npos);
    // Nie langsamer als die Untergrenze
    CHECK(slow.gcode.find("G1 F540 ") == std::string::npos); // 9 mm/s
    // Grosse Schichten bleiben schnell
    pp.minLayerTime = 8;
    const auto big = fw::slice(BRepPrimAPI_MakeBox(80, 80, 2).Shape(), pp);
    int bigSlowed = 0;
    for (const auto& L : big.layers) if (L.slowdown < 0.999) ++bigSlowed;
    CHECK(big.ok && bigSlowed == 0);
}

static void testPrintCheck()
{
    // Sockel 30x30x5, darauf eine 0,6 mm duenne Wand, ein Ueberhang-Steg und ein 1,5-mm-Loch
    TopoDS_Shape base = BRepPrimAPI_MakeBox(30, 30, 5).Shape();
    TopoDS_Shape wall = BRepPrimAPI_MakeBox(gp_Pnt(2, 2, 5), 20, 0.6, 10).Shape();
    TopoDS_Shape post = BRepPrimAPI_MakeBox(gp_Pnt(24, 2, 5), 4, 4, 10).Shape();
    TopoDS_Shape shelf = BRepPrimAPI_MakeBox(gp_Pnt(24, 6, 12), 4, 10, 3).Shape();
    TopoDS_Shape body = BRepAlgoAPI_Fuse(BRepAlgoAPI_Fuse(BRepAlgoAPI_Fuse(base, wall).Shape(), post).Shape(), shelf).Shape();
    TopoDS_Shape hole = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(15, 20, -1), gp_Dir(0, 0, 1)), 0.75, 10).Shape();
    body = BRepAlgoAPI_Cut(body, hole).Shape();
    const auto t0 = std::chrono::steady_clock::now();
    const auto r = fw::checkPrintability(body, fw::PrintCheckOptions());
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("Druckpruefung: %zu Dreiecke, Ueberhang %.1f mm², duenn %.1f mm², knapp %.1f mm², Bett %.1f mm², min %.2f mm, Loecher %zu, %.0f ms\n",
                r.cls.size(), r.overhangArea, r.thinArea, r.warnArea, r.bedArea, r.minThickness, r.smallHoles.size(), ms);
    CHECK(std::abs(r.overhangArea - 40) < 2);           // Unterseite des Stegs 4 x 10
    CHECK(r.thinArea > 2 * 20 * 10 * 0.9);              // beide Seiten der duennen Wand
    CHECK(std::abs(r.minThickness - 0.6) < 0.01);
    CHECK(r.smallHoles.size() == 1 && std::abs(r.smallHoles[0].diameter - 1.5) < 1e-6 && !r.smallHoles[0].horizontal);
    CHECK(std::abs(r.bedArea - (900 - M_PI * 0.75 * 0.75)) < 3);
    CHECK(!r.ok());

    // Auf die Seite gelegt: Loch liegt waagerecht, Bettflaeche ist eine Seitenwand
    fw::PrintPlacement pl;
    pl.rx = 90;
    const auto r2 = fw::checkPrintability(body, fw::PrintCheckOptions(), fw::placementRotation(pl, body));
    CHECK(r2.smallHoles.size() == 1 && r2.smallHoles[0].horizontal);
    CHECK(std::abs(r2.height - 30) < 0.1);

    // Ein einfacher Wuerfel ist in Ordnung
    const auto r3 = fw::checkPrintability(BRepPrimAPI_MakeBox(20, 20, 20).Shape(), fw::PrintCheckOptions());
    CHECK(r3.ok() && r3.overhangArea == 0 && r3.thinArea == 0 && std::abs(r3.bedArea - 400) < 0.5);
}

static void testCalibration()
{
    fw::PrinterProfile pp;
    // Passungstest: Platte mit sechs Bohrungen plus Bolzen, slicebar
    {
        const auto ft = fw::fitTest(pp);
        const double expect = 86 * 18 * 5 - [] { double a = 0; for (int i = 0; i < 6; ++i) a += M_PI * std::pow((10 + fw::fitTestClearance(i)) / 2, 2) * 5; return a; }()
                              + M_PI * 25 * 11.5 + M_PI * 0.5 / 3 * (25 + 22.5 + 20.25);
        std::printf("Passungstest: Volumen %.1f (ohne Ziffern %.1f)\n", volume(ft.shape), expect);
        CHECK(volume(ft.shape) < expect && volume(ft.shape) > expect - 60);
        CHECK(std::abs(fw::fitTestClearance(3) - 0.3) < 1e-9);
        CHECK(fw::slice(ft.shape, ft.profile).ok);
    }
    // Temperaturturm 220 -> 190 in 5er-Schritten: 7 Bloecke
    const auto tt = fw::temperatureTower(pp, 220, 190, 5);
    CHECK(tt.sections.size() == 7);
    CHECK(tt.profile.nozzleTemp == 220 && tt.profile.events.size() == 6);
    Bnd_Box bb;
    BRepBndLib::AddOptimal(tt.shape, bb, Standard_False, Standard_False);
    double x0, y0, z0, x1, y1, z1;
    bb.Get(x0, y0, z0, x1, y1, z1);
    CHECK(std::abs(z1 - 71) < 0.01);
    BRepCheck_Analyzer ana(tt.shape);
    CHECK(ana.IsValid());
    // Ohne Beschriftung waeren es 7 * 2580 + 560 mm³; die eingepraegten Zahlen nehmen etwas weg
    std::printf("Temperaturturm: Volumen %.1f mm³\n", volume(tt.shape));
    CHECK(volume(tt.shape) < 18620 - 5 && volume(tt.shape) > 18620 - 200);
    const auto r = fw::slice(tt.shape, tt.profile);
    CHECK(r.error.empty());
    CHECK(r.gcode.find("M104 S215") != std::string::npos && r.gcode.find("M104 S190") != std::string::npos);
    // Die Temperatur wechselt genau an der Blockgrenze
    const size_t ev = r.gcode.find("M104 S215");
    const size_t layer = r.gcode.rfind(";LAYER:", ev);
    CHECK(layer != std::string::npos);
    if (layer != std::string::npos) {
        const int li = std::stoi(r.gcode.substr(layer + 7));
        std::printf("Temperaturturm: %zu Schichten, 215 °C ab Schicht %d (Z %.2f)\n", r.layers.size(), li, r.layers[static_cast<size_t>(li)].z);
        CHECK(r.layers[static_cast<size_t>(li)].z > 11.0 && r.layers[static_cast<size_t>(li)].z < 11.25);
    }

    // Rueckzugstest 2..6 mm: 5 Abschnitte, Rueckzugslaengen im G-Code
    const auto rt = fw::retractionTest(pp, 2, 6, 1);
    CHECK(rt.sections.size() == 5 && !rt.profile.combing);
    const auto rr = fw::slice(rt.shape, rt.profile);
    CHECK(rr.error.empty());
    CHECK(rr.gcode.find(";Rueckzug ab hier: 6.000 mm") != std::string::npos || rr.gcode.find(";Rueckzug ab hier: 6") != std::string::npos);
    // Nach dem Wechsel auf 6 mm zieht ein Rueckzug genau 6 mm zurueck
    {
        const size_t at = rr.gcode.find(";Rueckzug ab hier: 6");
        std::istringstream in(rr.gcode.substr(at));
        std::string line;
        double lastE = -1e9, retract = 0;
        while (std::getline(in, line) && retract == 0) {
            const size_t e = line.find(" E");
            if (line.rfind("G1", 0) != 0 || e == std::string::npos) continue;
            const double val = std::stod(line.substr(e + 2));
            if (line.find(" X") == std::string::npos && lastE > -1e8 && val < lastE) retract = lastE - val;
            lastE = val;
        }
        CHECK(std::abs(retract - 6.0) < 1e-3);
    }

    // Fluss: 0,8 mm erwartet, 0,86 gemessen -> 93 %
    CHECK(std::abs(fw::flowFromMeasurement(100, 0.8, 0.86) - 93.02) < 0.01);
    const auto fc = fw::flowCube(pp);
    CHECK(fc.profile.topLayers == 0 && fc.profile.infillDensity == 0 && fc.profile.perimeters == 2);
    // E-Schritte: 93 Schritte, 100 angefordert, 95 gefoerdert -> 97,89
    CHECK(std::abs(fw::eStepsFromMeasurement(93, 100, 95) - 97.894) < 0.01);
    CHECK(fw::eStepsSaveGcode(97.89).find("M92 E97.89") != std::string::npos);

    // Kostenrechnung: 100 g bei 25 EUR/kg, 5 h bei 120 W und 0,30 EUR/kWh, 0,10 EUR/h Verschleiss, 10 % Aufschlag, 4 Teile
    {
        fw::PrinterProfile cp;
        cp.filamentCostPerKg = 25;
        cp.printerWatts = 120;
        cp.electricityPrice = 0.30;
        cp.machineCostPerHour = 0.10;
        cp.costSurchargePercent = 10;
        const auto c = fw::printCost(100, 5 * 3600, cp, 4);
        CHECK(std::abs(c.filament - 2.5) < 1e-9 && std::abs(c.kWh - 0.6) < 1e-9 && std::abs(c.energy - 0.18) < 1e-9);
        CHECK(std::abs(c.machine - 0.5) < 1e-9 && std::abs(c.total - 3.498) < 1e-9 && std::abs(c.perPart() - 0.8745) < 1e-9);
        const std::string rep = fw::costReport(c, cp);
        CHECK(rep.find("Summe: 3,50") != std::string::npos && rep.find("Je Teil (4 Stück): 0,87") != std::string::npos);
        // Profil speichert die Kostenwerte
        fw::PrinterProfile back;
        CHECK(fw::deserializeProfile(fw::serializeProfile(cp), back) && back.printerWatts == 120 && back.costSurchargePercent == 10);
    }
    // Linear Advance (Marlin): K 0..0,1 in 0,02er-Schritten -> 6 Abschnitte, M900 im G-Code
    {
        const auto pa = fw::pressureAdvanceTower(pp, 1, 0, 0.1, 0.02);
        CHECK(pa.sections.size() == 6 && pa.profile.pressureAdvanceMode == 1);
        const auto r = fw::slice(pa.shape, pa.profile);
        CHECK(r.error.empty());
        CHECK(r.gcode.find("M900 K0") != std::string::npos && r.gcode.find("M900 K0.1") != std::string::npos);
        std::printf("Linear-Advance-Turm: %zu Abschnitte, %zu Schichten\n", pa.sections.size(), r.layers.size());
        // Klipper
        const auto pk = fw::pressureAdvanceTower(pp, 2, 0, 0.05, 0.01);
        const auto rk = fw::slice(pk.shape, pk.profile);
        CHECK(rk.gcode.find("SET_PRESSURE_ADVANCE ADVANCE=0.05") != std::string::npos);
        CHECK(rk.gcode.find("M900") == std::string::npos);
    }
}

static void testDimensionalAccuracy()
{
    // 30 x 30 x 5 mit 10-mm-Loch in der Mitte
    TopoDS_Shape body = BRepAlgoAPI_Cut(BRepPrimAPI_MakeBox(30, 30, 5).Shape(),
                                        BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(15, 15, -1), gp_Dir(0, 0, 1)), 5, 7).Shape()).Shape();
    auto measure = [](const fw::SliceResult& r, size_t layer, double& outer, double& holeR) {
        outer = 0;
        holeR = 0;
        double xmin = 1e9, xmax = -1e9;
        for (const auto& tp : r.layers[layer].paths)
            if (tp.type == fw::PathType::OuterWall)
                for (const auto& p : tp.points) { xmin = std::min(xmin, p.x); xmax = std::max(xmax, p.x); }
        outer = xmax - xmin;
        const double cx = (xmin + xmax) / 2;
        double ymin = 1e9, ymax = -1e9;
        for (const auto& tp : r.layers[layer].paths)
            if (tp.type == fw::PathType::OuterWall)
                for (const auto& p : tp.points) { ymin = std::min(ymin, p.y); ymax = std::max(ymax, p.y); }
        const double cy = (ymin + ymax) / 2;
        // Wandlinie am Loch: der Aussenwand-Pfad, dessen Punkte nahe der Mitte liegen
        for (const auto& tp : r.layers[layer].paths) {
            if (tp.type != fw::PathType::OuterWall || tp.points.empty()) continue;
            double sum = 0;
            for (const auto& p : tp.points) sum += std::hypot(p.x - cx, p.y - cy);
            const double mean = sum / static_cast<double>(tp.points.size());
            if (mean < 10) holeR = mean;
        }
    };
    fw::PrinterProfile pp;
    pp.skirtLoops = 0;
    const auto r = fw::slice(body, pp);
    CHECK(r.ok);
    double o0, h0, o5, h5;
    measure(r, 0, o0, h0);
    measure(r, 5, o5, h5);
    std::printf("Massgenauigkeit: Schicht 1 aussen %.3f, Loch-Wandradius %.3f; Schicht 6 aussen %.3f, Loch %.3f\n", o0, h0, o5, h5);
    CHECK(std::abs(o0 - (30 - 0.4 - 0.4)) < 0.02);  // Elefantenfuss 0,2 je Seite
    CHECK(std::abs(o5 - (30 - 0.4)) < 0.02);
    CHECK(std::abs(h0 - (5 + 0.1 + 0.2 + 0.2)) < 0.03);
    CHECK(std::abs(h5 - (5 + 0.1 + 0.2)) < 0.03);
    // Alles aus: Masse wie modelliert
    pp.elephantFoot = 0;
    pp.holeExpansion = 0;
    const auto r2 = fw::slice(body, pp);
    measure(r2, 0, o0, h0);
    CHECK(std::abs(o0 - 29.6) < 0.02 && std::abs(h0 - 5.2) < 0.03);
    // Loch kleiner und Aussenmass groesser
    pp.holeExpansion = -0.1;
    pp.xyCompensation = 0.1;
    const auto r3 = fw::slice(body, pp);
    measure(r3, 5, o5, h5);
    CHECK(std::abs(o5 - 29.8) < 0.02 && std::abs(h5 - 5.0) < 0.03); // Aussenmass schrumpft das Loch mit
}

static void testInfillPatterns()
{
    const TopoDS_Shape cube = BRepPrimAPI_MakeBox(40, 40, 10).Shape();
    const char* names[] = {"Linien", "Gitter", "Gyroid", "Wabe", "Kubisch"};
    for (int pat = 0; pat <= 4; ++pat) {
        fw::PrinterProfile pp;
        pp.infillPattern = pat;
        pp.infillDensity = 0.2;
        const auto t0 = std::chrono::steady_clock::now();
        const auto r = fw::slice(cube, pp);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        CHECK(r.ok);
        if (!r.ok) continue;
        // Mittlere Schicht: Fuellungsanteil an der Innenflaeche
        auto infillLen = [&](size_t li) {
            double len = 0;
            for (const auto& tp : r.layers[li].paths)
                if (tp.type == fw::PathType::Infill)
                    for (size_t k = 1; k < tp.points.size(); ++k)
                        len += std::hypot(tp.points[k].x - tp.points[k - 1].x, tp.points[k].y - tp.points[k - 1].y);
            return len;
        };
        const size_t mid = r.layers.size() / 2;
        const double inner = std::pow(40 - 2 * 2 * pp.lineWidth, 2);
        const double density = infillLen(mid) * pp.lineWidth / inner;
        // Muster, die mit der Hoehe wandern, sehen in zwei Schichten verschieden aus
        auto firstPoint = [&](size_t li) {
            for (const auto& tp : r.layers[li].paths)
                if (tp.type == fw::PathType::Infill && !tp.points.empty()) return tp.points.front();
            return fw::Vec2{0, 0};
        };
        const auto a = firstPoint(mid), b = firstPoint(mid + 3);
        const bool moves = std::hypot(a.x - b.x, a.y - b.y) > 1e-3;
        std::printf("Fuellung %-8s Dichte %.3f, %s, %.0f ms\n", names[pat], density, moves ? "wandert" : "fest", ms);
        CHECK(density > 0.14 && density < 0.27);
        if (pat == 2 || pat == 4) CHECK(moves);
    }
}

static void testSeamModes()
{
    // L-Form: eine Innenecke bei (10, 10)
    const TopoDS_Shape L = BRepAlgoAPI_Fuse(BRepPrimAPI_MakeBox(30, 10, 4).Shape(), BRepPrimAPI_MakeBox(10, 30, 4).Shape()).Shape();
    auto outerSeams = [](const fw::SliceResult& r) {
        std::vector<fw::Vec2> s;
        for (const auto& layer : r.layers)
            for (const auto& tp : layer.paths)
                if (tp.type == fw::PathType::OuterWall && tp.closed && !tp.points.empty()) { s.push_back(tp.points.front()); break; }
        return s;
    };
    fw::PrinterProfile pp;
    pp.skirtLoops = 0;
    pp.seamPosition = static_cast<int>(fw::SeamPosition::Corner);
    const auto r = fw::slice(L, pp);
    CHECK(r.ok);
    // Bettlage: Teil ist zentriert, Innenecke liegt relativ zur Teil-Ecke (min x, min y) bei (10, 10) minus halbe Linienbreite
    double x0 = 1e9, y0 = 1e9;
    for (const auto& tp : r.layers[3].paths)
        if (tp.type == fw::PathType::OuterWall) for (const auto& p : tp.points) { x0 = std::min(x0, p.x); y0 = std::min(y0, p.y); }
    int atCorner = 0;
    const auto seams = outerSeams(r);
    for (const auto& p : seams) {
        // Wandmitte der Innenecke: (10 - 0,2) ab Teilecke, x0 liegt 0,2 innen
        if (std::hypot(p.x - (x0 + 9.6), p.y - (y0 + 9.6)) < 0.3) ++atCorner;
    }
    std::printf("Naht in Ecken: %d von %zu Schichten in der Innenecke\n", atCorner, seams.size());
    CHECK(atCorner >= static_cast<int>(seams.size()) - 1);

    // Zufaellig am Zylinder: Nahtwinkel streuen ueber den Umfang
    pp.seamPosition = static_cast<int>(fw::SeamPosition::Random);
    const auto rc = fw::slice(BRepPrimAPI_MakeCylinder(10, 6).Shape(), pp);
    CHECK(rc.ok);
    double cx = 0, cy = 0;
    {
        double a = 1e9, b = -1e9, c = 1e9, d = -1e9;
        for (const auto& tp : rc.layers[5].paths)
            if (tp.type == fw::PathType::OuterWall) for (const auto& p : tp.points) { a = std::min(a, p.x); b = std::max(b, p.x); c = std::min(c, p.y); d = std::max(d, p.y); }
        cx = (a + b) / 2; cy = (c + d) / 2;
    }
    int quadrants[4] = {0, 0, 0, 0};
    for (const auto& p : outerSeams(rc)) {
        const int q = (p.x > cx ? 1 : 0) + (p.y > cy ? 2 : 0);
        ++quadrants[q];
    }
    std::printf("Naht zufaellig: Quadranten %d %d %d %d\n", quadrants[0], quadrants[1], quadrants[2], quadrants[3]);
    for (int q : quadrants) CHECK(q >= 2);

    // Zum Punkt: rechts vorne auf dem Bett
    pp.seamPosition = static_cast<int>(fw::SeamPosition::Point);
    pp.seamX = 220;
    pp.seamY = 0;
    const auto rp = fw::slice(BRepPrimAPI_MakeCylinder(10, 6).Shape(), pp);
    for (const auto& p : outerSeams(rp)) CHECK(p.x > cx + 6 && p.y < cy - 6);
}

static void testScaleCalibration()
{
    // Gedruckt mit 100 %, Soll 80, gemessen 79,2 -> 101,01 %; danach mit 101,01 % gedruckt und 80,1 gemessen
    CHECK(std::abs(fw::scaleFromMeasurement(100, 80, 79.2) - 101.0101) < 1e-3);
    CHECK(std::abs(fw::scaleFromMeasurement(101.0101, 80, 80.1) - 100.8840) < 1e-3);
    fw::PrinterProfile pp;
    pp.skirtLoops = 0;
    pp.elephantFoot = 0;
    pp.scaleX = 102;
    pp.scaleY = 99;
    pp.scaleZ = 100;
    const auto r = fw::slice(BRepPrimAPI_MakeBox(50, 40, 10).Shape(), pp);
    CHECK(r.ok);
    std::printf("Massstab: Teil %.3f x %.3f x %.3f mm\n", r.sizeX, r.sizeY, r.sizeZ);
    CHECK(std::abs(r.sizeX - 51) < 0.01 && std::abs(r.sizeY - 39.6) < 0.01 && std::abs(r.sizeZ - 10) < 0.01);
    double x0 = 1e9, x1 = -1e9;
    for (const auto& tp : r.layers[10].paths)
        if (tp.type == fw::PathType::OuterWall) for (const auto& p : tp.points) { x0 = std::min(x0, p.x); x1 = std::max(x1, p.x); }
    CHECK(std::abs((x1 - x0) - (51 - 0.4)) < 0.02);
    // Gleichmaessig: exakte Skalierung, auch Z
    pp.scaleX = pp.scaleY = pp.scaleZ = 101;
    const auto r2 = fw::slice(BRepPrimAPI_MakeCylinder(10, 20).Shape(), pp);
    CHECK(r2.ok && std::abs(r2.sizeZ - 20.2) < 0.01 && std::abs(r2.sizeX - 20.2) < 0.01);
    // Kreuz fuer die Kalibrierung
    const auto cross = fw::scaleCross(pp);
    Bnd_Box bb;
    BRepBndLib::AddOptimal(cross.shape, bb, Standard_False, Standard_False);
    double a, b, c, d, e, f;
    bb.Get(a, b, c, d, e, f);
    CHECK(std::abs(d - a - 80) < 1e-6 && std::abs(e - b - 80) < 1e-6 && std::abs(f - c - 20) < 1e-6);
}

static void testFuzzySkin()
{
    // Zylinder r = 10 mit 4-mm-Loch in der Mitte
    const TopoDS_Shape body = BRepAlgoAPI_Cut(BRepPrimAPI_MakeCylinder(10, 5).Shape(),
                                              BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -1), gp_Dir(0, 0, 1)), 2, 7).Shape()).Shape();
    fw::PrinterProfile pp;
    pp.skirtLoops = 0;
    pp.fuzzySkin = true;
    const auto r = fw::slice(body, pp);
    CHECK(r.ok);
    const double cx = pp.bedX / 2, cy = pp.bedY / 2;
    double minR = 1e9, maxR = 0, holeMin = 1e9, holeMax = 0;
    size_t pts = 0;
    for (const auto& tp : r.layers[10].paths) {
        if (tp.type != fw::PathType::OuterWall) continue;
        for (const auto& p : tp.points) {
            const double d = std::hypot(p.x - cx, p.y - cy);
            if (d > 5) { minR = std::min(minR, d); maxR = std::max(maxR, d); ++pts; }
            else { holeMin = std::min(holeMin, d); holeMax = std::max(holeMax, d); }
        }
    }
    std::printf("Fuzzy Skin: aussen %zu Punkte, Radius %.3f..%.3f; Loch %.3f..%.3f\n", pts, minR, maxR, holeMin, holeMax);
    CHECK(pts > 2 * M_PI * 9.8 / 0.8 * 0.8);
    CHECK(minR > 9.8 - 0.16 && maxR < 9.8 + 0.16 && maxR - minR > 0.2);
    CHECK(holeMax - holeMin < 0.02); // Loch bleibt glatt
    // Erste Schicht bleibt glatt
    double r0min = 1e9, r0max = 0;
    for (const auto& tp : r.layers[0].paths)
        if (tp.type == fw::PathType::OuterWall)
            for (const auto& p : tp.points) { const double d = std::hypot(p.x - cx, p.y - cy); if (d > 5) { r0min = std::min(r0min, d); r0max = std::max(r0max, d); } }
    CHECK(r0max - r0min < 0.02);
}

static void testThinWalls()
{
    // Sockel 20 x 20 x 2, darauf zwei Rippen: 0,6 mm und 0,3 mm breit, 15 mm lang, 4 mm hoch
    TopoDS_Shape body = BRepPrimAPI_MakeBox(20, 20, 2).Shape();
    body = BRepAlgoAPI_Fuse(body, BRepPrimAPI_MakeBox(gp_Pnt(2, 4, 2), 15, 0.6, 4).Shape()).Shape();
    body = BRepAlgoAPI_Fuse(body, BRepPrimAPI_MakeBox(gp_Pnt(2, 12, 2), 15, 0.3, 4).Shape()).Shape();
    fw::PrinterProfile pp;
    pp.skirtLoops = 0;
    const auto r = fw::slice(body, pp);
    CHECK(r.ok);
    const auto& L = r.layers[20]; // z = 4,2: nur Rippen
    int thin = 0, outer = 0;
    std::vector<double> widths;
    double len = 0;
    for (const auto& tp : L.paths) {
        if (tp.type == fw::PathType::OuterWall) ++outer;
        if (tp.type != fw::PathType::ThinWall) continue;
        ++thin;
        double wsum = 0;
        for (float wd : tp.width) wsum += wd;
        widths.push_back(wsum / static_cast<double>(tp.width.size()));
        for (size_t k = 1; k < tp.points.size(); ++k)
            len += std::hypot(tp.points[k].x - tp.points[k - 1].x, tp.points[k].y - tp.points[k - 1].y);
    }
    std::sort(widths.begin(), widths.end());
    std::printf("Duenne Waende: %d Linien (Breiten", thin);
    for (double wd : widths) std::printf(" %.2f", wd);
    std::printf(" mm), Laenge %.1f mm, %d Aussenwand-Schleifen\n", len, outer);
    CHECK(thin == 2 && outer == 0);
    if (widths.size() == 2) {
        CHECK(std::abs(widths[0] - 0.3) < 0.08);
        CHECK(std::abs(widths[1] - 0.6) < 0.08);
    }
    CHECK(len > 2 * 15 * 0.85 && len < 2 * 15 * 1.02);
    // Ohne die Funktion: die 0,3-mm-Rippe fehlt, die 0,6er wird als doppelte Schleife gedruckt
    pp.thinWalls = false;
    const auto r2 = fw::slice(body, pp);
    int outer2 = 0;
    for (const auto& tp : r2.layers[20].paths) outer2 += tp.type == fw::PathType::OuterWall;
    CHECK(outer2 == 1);
    // G-Code: duenne Linien foerdern weniger
    CHECK(r.gcode.find(";TYPE:WALL-OUTER") != std::string::npos);
}

static void testColorChange()
{
    fw::PrinterProfile pp;
    pp.startColor = "#ffffff";
    fw::HeightEvent e;
    e.z = 3.0;
    e.type = fw::HeightEventType::FilamentChange;
    e.color = "#d03030";
    pp.events.push_back(e);
    const auto r = fw::slice(BRepPrimAPI_MakeBox(20, 20, 6).Shape(), pp);
    CHECK(r.ok);
    CHECK(r.gcode.find("M600") != std::string::npos && r.gcode.find("#d03030") != std::string::npos);
    CHECK(r.colors.size() == 2);
    if (r.colors.size() == 2) {
        std::printf("Farbwechsel: %s %.2f g ab Schicht %d, %s %.2f g ab Schicht %d\n", r.colors[0].color.c_str(), r.colors[0].grams,
                    r.colors[0].fromLayer, r.colors[1].color.c_str(), r.colors[1].grams, r.colors[1].fromLayer);
        CHECK(r.colors[0].color == "#ffffff" && r.colors[1].color == "#d03030");
        CHECK(r.colors[1].fromLayer == 15);
        CHECK(std::abs(r.colors[0].grams + r.colors[1].grams - r.filamentGrams) < 0.01);
        CHECK(r.colors[0].grams > 0.3 * r.filamentGrams && r.colors[1].grams > 0.3 * r.filamentGrams);
    }
    // Farbe und Startfarbe werden gespeichert
    fw::PrinterProfile q;
    CHECK(fw::deserializeProfile(fw::serializeProfile(pp), q));
    CHECK(q.startColor == "#ffffff" && q.events.size() == 1 && q.events[0].color == "#d03030");
    // Alte Profile (event = ...) lassen sich weiter lesen
    fw::PrinterProfile o;
    CHECK(fw::deserializeProfile("event = 5;1;0;\n", o) && o.events.size() == 1 && o.events[0].type == fw::HeightEventType::FilamentChange);
}

static void testArrange()
{
    // Vier Quader 60x40x10, einer 150x30x5 (laenger als die halbe Breite), einer zu gross
    std::vector<TopoDS_Shape> parts;
    for (int i = 0; i < 4; ++i) parts.push_back(BRepPrimAPI_MakeBox(gp_Pnt(i * 100, 50, 7), 60, 40, 10).Shape());
    parts.push_back(BRepPrimAPI_MakeBox(gp_Pnt(-20, -20, -3), 30, 150, 5).Shape()); // muss quer liegen
    parts.push_back(BRepPrimAPI_MakeBox(300, 300, 10).Shape());
    const auto r = fw::arrangeOnBed(parts, 200, 200, 250, 5);
    CHECK(r.tooBig.size() == 1 && r.tooBig[0] == 5);
    CHECK(r.plates.size() == 1);
    if (r.plates.size() == 1) {
        const auto& p = r.plates[0];
        CHECK(p.parts.size() == 5);
        CHECK(p.sizeX <= 200 + 1e-6 && p.sizeY <= 200 + 1e-6);
        // Alle Teile auf Z=0, keine Ueberschneidungen (Abstand >= 5)
        std::vector<Bnd_Box> boxes;
        for (size_t k = 0; k < p.parts.size(); ++k) {
            Bnd_Box b;
            BRepBndLib::Add(BRepBuilderAPI_Transform(parts[static_cast<size_t>(p.parts[k])], p.moves[k], true).Shape(), b);
            double x0, y0, z0, x1, y1, z1;
            b.Get(x0, y0, z0, x1, y1, z1);
            CHECK(std::abs(z0) < 1e-3);
            b.Enlarge(2.4);
            boxes.push_back(b);
        }
        for (size_t a = 0; a < boxes.size(); ++a)
            for (size_t b = a + 1; b < boxes.size(); ++b) CHECK(boxes[a].IsOut(boxes[b]));
        CHECK(std::abs(volume(p.shape) - (4 * 60 * 40 * 10 + 30 * 150 * 5)) < 1.0);
        // Ein Druck fuer alle Teile
        fw::PrinterProfile pp;
        const auto s = fw::slice(p.shape, pp);
        CHECK(s.ok);
        CHECK(s.layers.size() == 50);
    }
    // Zu viele Teile fuer ein Bett: zweites Bett
    std::vector<TopoDS_Shape> many(12, BRepPrimAPI_MakeBox(60, 60, 5).Shape());
    const auto r2 = fw::arrangeOnBed(many, 200, 200, 250, 5);
    CHECK(r2.plates.size() == 2);
    CHECK(r2.plates.size() == 2 && r2.plates[0].parts.size() == 9 && r2.plates[1].parts.size() == 3);
    // Gemischte Lage: zwei Teile hochkant, eines quer passen auf ein Bett
    std::vector<TopoDS_Shape> three(3, BRepPrimAPI_MakeBox(110, 70, 25).Shape());
    const auto r3 = fw::arrangeOnBed(three, 208, 208, 250, 6);
    CHECK(r3.plates.size() == 1);
}

static void testMeasure()
{
    // Quader 30 x 20 x 10 mit Bohrung d = 8 (Mitte 15, 10)
    TopoDS_Shape box = BRepPrimAPI_MakeBox(30, 20, 10).Shape();
    box = BRepAlgoAPI_Cut(box, BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(15, 10, -1), gp::DZ()), 4, 12).Shape()).Shape();
    auto find = [](const fw::MeasureLines& l, const std::string& k) {
        for (const auto& [a, b] : l) if (a == k) return b;
        return std::string();
    };
    TopoDS_Shape top, bottom, side, cyl, circleEdge;
    for (TopExp_Explorer ex(box, TopAbs_FACE); ex.More(); ex.Next()) {
        GProp_GProps g;
        BRepGProp::SurfaceProperties(ex.Current(), g);
        const gp_Pnt c = g.CentreOfMass();
        if (std::abs(c.Z() - 10) < 1e-6) top = ex.Current();
        if (std::abs(c.Z()) < 1e-6) bottom = ex.Current();
        if (std::abs(c.X() - 30) < 1e-6) side = ex.Current();
        if (std::abs(c.X() - 15) < 1e-3 && std::abs(c.Y() - 10) < 1e-3 && std::abs(c.Z() - 5) < 1e-3) cyl = ex.Current();
    }
    for (TopExp_Explorer ex(top, TopAbs_EDGE); ex.More(); ex.Next())
        if (BRepAdaptor_Curve(TopoDS::Edge(ex.Current())).GetType() == GeomAbs_Circle) circleEdge = ex.Current();
    CHECK(!top.IsNull() && !bottom.IsNull() && !side.IsNull() && !cyl.IsNull() && !circleEdge.IsNull());
    CHECK(fw::shapeLabel(cyl) == "Fläche (Zylinder)");
    CHECK(find(fw::measureOne(top), "Flächeninhalt") == fw::formatNumber(600 - M_PI * 16, 3) + " mm²");
    CHECK(find(fw::measureOne(cyl), "Durchmesser") == "8,000 mm");
    CHECK(find(fw::measureOne(circleEdge), "Radius") == "4,000 mm");
    CHECK(find(fw::measureTwo(top, bottom), "Abstand") == "10,000 mm");
    CHECK(find(fw::measureTwo(top, bottom), "Winkel") == "0,00 °");
    CHECK(find(fw::measureTwo(top, side), "Winkel") == "90,00 °");
    CHECK(find(fw::measureTwo(side, cyl), "Abstand") == "11,000 mm");
    const auto mp = fw::massProperties(box, fw::materialDensity("PETG"));
    CHECK(std::abs(mp.volume - (6000 - M_PI * 16 * 10)) < 1e-3);
    CHECK(std::abs(mp.mass - mp.volume / 1000 * 1.27) < 1e-6);
    CHECK(std::abs(mp.size[0] - 30) < 1e-3 && std::abs(mp.size[2] - 10) < 1e-3);

    // Werkstoff wird im Bauteil gespeichert
    fw::PartDocument doc;
    doc.setMaterial("PETG");
    fw::PartDocument copy;
    CHECK(copy.fromText(doc.toText()));
    CHECK(copy.material() == "PETG");
    CHECK(copy.toText() == doc.toText());
}

static void testWorkFeatures()
{
    using fw::GeomRef;
    fw::PartDocument doc;
    auto sk = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    sk->addRectangle(0, 0, 40, 40);
    doc.addFeature(sk);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk, 10.0));
    auto cs = std::make_shared<fw::Sketch>("Skizze2", fw::SketchPlane::XY, 10.0);
    cs->addCircle(20, 20, 5);
    doc.addFeature(cs);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion2", cs, 10.0));

    // Versatz von der Deckflaeche
    auto wp1 = std::make_shared<fw::WorkPlaneFeature>("Arbeitsebene1");
    wp1->plane = GeomRef::faceRef(gp_Pnt(5, 5, 10));
    wp1->distance = 5;
    doc.addFeature(wp1);
    // Mittelebene zwischen linker und rechter Seitenflaeche
    auto wp2 = std::make_shared<fw::WorkPlaneFeature>("Arbeitsebene2", fw::WorkPlaneFeature::Kind::Midplane);
    wp2->plane = GeomRef::faceRef(gp_Pnt(0, 20, 5));
    wp2->plane2 = GeomRef::faceRef(gp_Pnt(40, 20, 5));
    doc.addFeature(wp2);
    // XY-Ebene um die X-Achse um 90 Grad gedreht
    auto wp3 = std::make_shared<fw::WorkPlaneFeature>("Arbeitsebene3", fw::WorkPlaneFeature::Kind::Angle);
    wp3->plane = GeomRef::originRef(0);
    wp3->axis = GeomRef::originRef(0);
    wp3->angle = 90;
    doc.addFeature(wp3);
    // Achse durch den Zylinder und Schnitt zweier Ebenen
    auto wa1 = std::make_shared<fw::WorkAxisFeature>("Arbeitsachse1");
    wa1->ref = GeomRef::faceRef(gp_Pnt(25, 20, 15));
    doc.addFeature(wa1);
    auto wa2 = std::make_shared<fw::WorkAxisFeature>("Arbeitsachse2", fw::WorkAxisFeature::Kind::TwoPlanes);
    wa2->ref = GeomRef::workRef(wp2);
    wa2->plane2 = GeomRef::originRef(1);
    doc.addFeature(wa2);
    // Skizze auf einer Ebene 20 mm ueber XY, Zapfen oben auf dem Zylinder
    auto wp4 = std::make_shared<fw::WorkPlaneFeature>("Arbeitsebene4");
    wp4->plane = GeomRef::originRef(0);
    wp4->distance = 20;
    doc.addFeature(wp4);
    auto top = std::make_shared<fw::Sketch>("Skizze3", fw::SketchPlane::XY);
    top->setWorkPlane(wp4);
    top->addCircle(20, 20, 2);
    doc.addFeature(top);
    doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion3", top, 3.0));
    CHECK(doc.recompute());
    std::printf("Arbeitselemente: %s\n", doc.errorMessage().c_str());

    CHECK(std::abs(wp1->frame().Location().Z() - 15) < 1e-6 && wp1->frame().Direction().IsParallel(gp::DZ(), 1e-9));
    CHECK(std::abs(wp2->frame().Location().X() - 20) < 1e-6 && wp2->frame().Direction().IsParallel(gp::DX(), 1e-9));
    CHECK(wp3->frame().Direction().IsEqual(-gp::DY(), 1e-9));
    CHECK(wa1->axis().Direction().IsParallel(gp::DZ(), 1e-9));
    CHECK(wa1->axis().Location().Distance(gp_Pnt(20, 20, 15)) < 1e-6 && std::abs(wa1->displayLength() - 10) < 1e-6);
    CHECK(wa2->axis().Direction().IsParallel(gp::DZ(), 1e-9));
    CHECK(gp_Lin(wa2->axis()).Distance(gp_Pnt(20, 0, 0)) < 1e-6);
    const double v1 = 40.0 * 40 * 10 + M_PI * 25 * 10 + M_PI * 4 * 3;
    CHECK(std::abs(volume(doc.body()) - v1) < 1.0);

    // Ebene verschieben: Skizze folgt
    wp4->distance = 25;
    CHECK(doc.recompute());
    CHECK(std::abs(top->plane().Location().Z() - 25) < 1e-6);
    wp4->distance = 20;

    // Benutzte Arbeitsebene laesst sich nicht loeschen
    CHECK(!doc.removeFeature(wp4));
    CHECK(!doc.removeFeature(wp2));

    // Ganzen Koerper an einer Ebene 50 mm neben YZ spiegeln -> doppeltes Volumen
    auto wp5 = std::make_shared<fw::WorkPlaneFeature>("Arbeitsebene5");
    wp5->plane = GeomRef::originRef(2);
    wp5->distance = 50;
    doc.addFeature(wp5);
    auto m = std::make_shared<fw::MirrorFeature>("Spiegeln1");
    m->workPlane = wp5;
    doc.addFeature(m);
    CHECK(doc.recompute());
    CHECK(std::abs(volume(doc.body()) - 2 * v1) < 2.0);
    Bnd_Box bb;
    BRepBndLib::Add(doc.body(), bb);
    double x0, y0, z0, x1, y1, z1;
    bb.Get(x0, y0, z0, x1, y1, z1);
    CHECK(std::abs(x1 - 100) < 0.1);

    // Rundes Muster um die Zylinderachse: Zapfen 6 mal
    auto ps = std::make_shared<fw::Sketch>("Skizze4", fw::SketchPlane::XY, 10.0);
    ps->addCircle(32, 20, 1.5);
    doc.addFeature(ps);
    auto boss = std::make_shared<fw::ExtrudeFeature>("Extrusion4", ps, 2.0);
    doc.addFeature(boss);
    auto pat = std::make_shared<fw::PatternFeature>("Muster1", fw::PatternFeature::Kind::Circular);
    pat->sources = {boss};
    pat->count = 4;
    pat->workAxis = wa1;
    doc.addFeature(pat);
    CHECK(doc.recompute());
    std::printf("Muster um Arbeitsachse: %s\n", doc.errorMessage().c_str());
    const double v2 = 2 * v1 + 4 * M_PI * 2.25 * 2;
    CHECK(std::abs(volume(doc.body()) - v2) < 2.0);

    // Speichern und Laden
    fw::PartDocument copy;
    std::string err;
    CHECK(copy.fromText(doc.toText(), &err));
    if (!err.empty()) std::printf("%s\n", err.c_str());
    CHECK(copy.toText() == doc.toText());
    CHECK(copy.recompute());
    CHECK(std::abs(volume(copy.body()) - v2) < 2.0);
}


static void testSketchTools()
{
    using namespace fw;
    auto P = [](const SketchGeometry& g, int i) { return g.points[static_cast<size_t>(i)]; };
    {   // Stutzen am Kreuz: rechte Haelfte weg
        SketchGeometry g;
        const int a = g.addLine(g.addPoint(-10, 0), g.addPoint(10, 0));
        g.addLine(g.addPoint(0, -10), g.addPoint(0, 10));
        CHECK(trimEntity(g, a, 5, 0));
        CHECK(g.entities.size() == 2);
        const auto& e = g.entities[0];
        CHECK(std::abs(P(g, e.p0).x + 10) < 1e-6 && std::abs(P(g, e.p1).x) < 1e-6);
    }
    {   // Stutzen in der Mitte: zwei Stuecke bleiben
        SketchGeometry g;
        const int a = g.addLine(g.addPoint(-10, 0), g.addPoint(10, 0));
        g.addLine(g.addPoint(-5, -5), g.addPoint(-5, 5));
        g.addLine(g.addPoint(5, -5), g.addPoint(5, 5));
        CHECK(trimEntity(g, a, 0, 0));
        CHECK(g.entities.size() == 4);
    }
    {   // Kreis an einer Geraden stutzen -> untere Haelfte bleibt als Bogen
        SketchGeometry g;
        const int c = g.addCircle(g.addPoint(0, 0), 5);
        g.addLine(g.addPoint(-10, 0), g.addPoint(10, 0));
        CHECK(trimEntity(g, c, 0, 5));
        const auto& e = g.entities[0];
        CHECK(e.type == SkType::Arc);
        const auto poly = entityPolyline(g, 0, 8);
        CHECK(!poly.empty() && poly[4].second < -4.9);
    }
    {   // Dehnen bis zur senkrechten Linie
        SketchGeometry g;
        const int a = g.addLine(g.addPoint(0, 0), g.addPoint(5, 0));
        g.addLine(g.addPoint(10, -5), g.addPoint(10, 5));
        CHECK(extendEntity(g, a, 4, 0));
        CHECK(std::abs(P(g, g.entities[0].p1).x - 10) < 1e-6);
    }
    {   // Versatz eines Rechtecks nach aussen
        Sketch sk("S", SketchPlane::XY);
        const auto r = sk.addRectangle(0, 0, 20, 10);
        auto& g = sk.geometry();
        double used = 0;
        const auto made = offsetChain(g, r.lines[0], 10, -5, 2.0, &used);
        CHECK(made.size() == 4);
        CHECK(std::abs(used - 2) < 1e-9);
        double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
        for (int e : made)
            for (int p : {g.entities[static_cast<size_t>(e)].p0, g.entities[static_cast<size_t>(e)].p1}) {
                x0 = std::min(x0, P(g, p).x); x1 = std::max(x1, P(g, p).x);
                y0 = std::min(y0, P(g, p).y); y1 = std::max(y1, P(g, p).y);
            }
        CHECK(std::abs(x0 + 2) < 1e-6 && std::abs(x1 - 22) < 1e-6 && std::abs(y0 + 2) < 1e-6 && std::abs(y1 - 12) < 1e-6);
        // Rahmen: aeussere minus innere Flaeche
        CHECK(std::abs(faceArea(sk.profile()) - (24.0 * 14 - 20.0 * 10)) < 1e-3);
    }
    {   // Spiegeln an der Y-Achse
        SketchGeometry g;
        const int m = g.addLine(g.addPoint(0, -10), g.addPoint(0, 10), true);
        const int l = g.addLine(g.addPoint(1, 1), g.addPoint(3, 4));
        const auto made = mirrorEntities(g, {l, m}, m);
        CHECK(made.size() == 1);
        const auto& e = g.entities[static_cast<size_t>(made[0])];
        CHECK(std::abs(P(g, e.p0).x + 1) < 1e-9 && std::abs(P(g, e.p1).x + 3) < 1e-9 && std::abs(P(g, e.p1).y - 4) < 1e-9);
    }
    {   // Rundes Muster: 4 Kreise
        SketchGeometry g;
        const int c = g.addCircle(g.addPoint(10, 0), 1);
        const auto made = circPatternEntities(g, {c}, 0, 0, 4, 360);
        CHECK(made.size() == 3);
        const auto& e = g.entities[static_cast<size_t>(made[0])];
        CHECK(std::abs(P(g, e.p0).x) < 1e-9 && std::abs(P(g, e.p0).y - 10) < 1e-9);
        const auto rect = rectPatternEntities(g, {c}, 3, 5, 0, 2, 0, 5);
        CHECK(rect.size() == 5);
    }
    {   // Ellipse und geschlossener Spline als Profil, Speichern und Laden
        PartDocument doc;
        auto sk = std::make_shared<Sketch>("Skizze1", SketchPlane::XY);
        auto& g = sk->geometry();
        g.addEllipse(g.addPoint(0, 0), g.addPoint(10, 0), 5);
        doc.addFeature(sk);
        CHECK(std::abs(faceArea(sk->profile()) - M_PI * 50) < 1e-3);
        const int a = g.addPoint(30, 0), b = g.addPoint(40, 5), c = g.addPoint(30, 10), d = g.addPoint(20, 5);
        g.addSpline({a, b, c, d, a});
        const double area = faceArea(sk->profile());
        CHECK(area > M_PI * 50 + 50 && area < M_PI * 50 + 200);
        auto ex = std::make_shared<ExtrudeFeature>("Extrusion1", sk, 2.0);
        doc.addFeature(ex);
        CHECK(doc.recompute());
        PartDocument copy;
        std::string err;
        CHECK(copy.fromText(doc.toText(), &err));
        CHECK(copy.toText() == doc.toText());
        CHECK(copy.recompute());
        CHECK(std::abs(volume(copy.body()) - area * 2) < 0.05);
        // offener Spline als Teil einer Kontur: Spline + Linie
        Sketch s2("S2", SketchPlane::XY);
        auto& h = s2.geometry();
        const int p0 = h.addPoint(0, 0), p1 = h.addPoint(10, 5), p2 = h.addPoint(20, 0);
        h.addSpline({p0, p1, p2});
        h.addLine(p2, p0);
        CHECK(faceArea(s2.profile()) > 50);
    }
}

static void testThumbnail()
{
    using namespace fw;
    for (size_t n = 0; n < 7; ++n) {
        std::vector<unsigned char> d;
        for (size_t i = 0; i < n; ++i) d.push_back(static_cast<unsigned char>(i * 97 + 3));
        CHECK(base64Decode(base64Encode(d)) == d);
    }
    CHECK(base64Encode({'M', 'a', 'n'}) == "TWFu");
    // Vorschau einsetzen, ersetzen, entfernen; Bauteil bleibt lesbar
    PartDocument doc;
    auto sk = std::make_shared<Sketch>("Skizze1", SketchPlane::XY);
    sk->addRectangle(0, 0, 20, 10);
    doc.addFeature(sk);
    doc.addFeature(std::make_shared<ExtrudeFeature>("Extrusion1", sk, 5.0));
    const std::string text = doc.toText();
    const std::vector<unsigned char> png1 = {0x89, 'P', 'N', 'G', 1, 2, 3}, png2 = {9, 8, 7, 6, 5};
    std::string t1 = withThumbnail(text, png1);
    CHECK(thumbnailOf(t1) == png1);
    CHECK(t1.rfind("# FormWerk-Bauteil\n# vorschau = ", 0) == 0);
    std::string t2 = withThumbnail(t1, png2);
    CHECK(thumbnailOf(t2) == png2);
    CHECK(t2.size() < t1.size() + 8);
    CHECK(withThumbnail(t2, {}) == text);
    CHECK(thumbnailOf(text).empty());
    PartDocument back;
    CHECK(back.fromText(t2));
    CHECK(back.recompute());
    CHECK(std::abs(volume(back.body()) - 1000.0) < 0.5);
    // Windows-Zeilenenden
    std::string crlf = "# FormWerk-Bauteil\r\n# vorschau = " + base64Encode(png1) + "\r\nformat = 1\r\n";
    CHECK(thumbnailOf(crlf) == png1);

    CHECK(compareVersions("0.2.0", "0.1.0") > 0);
    CHECK(compareVersions("v0.10.0", "0.9.9") > 0);
    CHECK(compareVersions("0.2", "0.2.0") == 0);
    CHECK(compareVersions("0.2.0-beta", "0.2.0") == 0);
    CHECK(compareVersions("1.0.0", "1.0.1") < 0);
}

static void testFem()
{
    using namespace fw;
    // Einheitssteifigkeit: symmetrisch, Starrkoerperverschiebung erzeugt keine Kraft
    const std::vector<double> KE = femUnitStiffness(0.3);
    double asym = 0, rigid = 0;
    for (int i = 0; i < 24; ++i) {
        double s = 0;
        for (int j = 0; j < 24; ++j) {
            asym = std::max(asym, std::abs(KE[i * 24 + j] - KE[j * 24 + i]));
            if (j % 3 == 0) s += KE[i * 24 + j];
        }
        rigid = std::max(rigid, std::abs(s));
    }
    CHECK(asym < 1e-9);
    CHECK(rigid < 1e-9);

    // Kragbalken 100 x 10 x 10 mm, links eingespannt, rechts 10 N nach unten
    const TopoDS_Shape beam = BRepPrimAPI_MakeBox(100, 10, 10).Shape();
    TopoDS_Face left, right;
    for (TopExp_Explorer ex(beam, TopAbs_FACE); ex.More(); ex.Next()) {
        const TopoDS_Face f = TopoDS::Face(ex.Current());
        GProp_GProps g;
        BRepGProp::SurfaceProperties(f, g);
        if (std::abs(g.CentreOfMass().X()) < 1e-6) left = f;
        if (std::abs(g.CentreOfMass().X() - 100) < 1e-6) right = f;
    }
    FemSetup s;
    s.body = beam;
    s.fixed = {left};
    s.loads = {FemLoad{{right}, gp_Vec(0, 0, -10)}};
    s.material = femMaterials()[0]; // PLA, E = 3500
    s.resolution = 50;
    const FemResult r = solveFem(s);
    CHECK(r.ok);
    // Biegelinie: w = F L^3 / (3 E I), I = b h^3 / 12; Schub erhoeht leicht
    const double I = 10.0 * 1000.0 / 12.0;
    const double w = 10.0 * 1e6 / (3 * 3500.0 * I);
    std::printf("FEM Kragbalken: %d Elemente, %d Iterationen, Durchbiegung %.4f mm (Theorie %.4f), Spannung %.2f MPa (Theorie %.2f)\n",
                r.elements, r.iterations, r.maxDisplacement, w, r.maxStress, 10.0 * 100 * 5 / I);
    CHECK(r.maxDisplacement > 0.9 * w && r.maxDisplacement < 1.15 * w);
    // Biegespannung an der Einspannung M c / I = 6 MPa (die Querdehnungsbehinderung dort erhoeht etwas)
    CHECK(r.maxStress > 5.4 && r.maxStress < 7.2);
    CHECK(std::abs(r.mass - 12.4) < 0.1); // 10 cm3 PLA
    CHECK(r.displacementAt(gp_Pnt(100, 5, 5)).Z() < -0.9 * w);
    CHECK(r.stressAt(gp_Pnt(50, 5, 10)) > 2.6 && r.stressAt(gp_Pnt(50, 5, 10)) < 3.4); // 3 MPa in der Mitte oben

    FemSetup none = s;
    none.fixed.clear();
    CHECK(!solveFem(none).ok);
}

int main()
{
    testParameters();
    testEndOfPart();
    testModifyFeatures();
    testShell();
    testImportExport();
    testCustomPlane();
    testModifiers();
    testSketchSolver();
    testFileRoundtrip();
    testCancel();
    testSupports();
    testProfilesAndEvents();
    testSketchTools();
    testEmboss();
    testSweepLoft();
    testRibDraft();
    testMeasure();
    testArrange();
    testBridges();
    testOverhangs();
    testIroning();
    testAdaptiveLayers();
    testCombing();
    testMinLayerTime();
    testColorChange();
    testPrintCheck();
    testCalibration();
    testDimensionalAccuracy();
    testInfillPatterns();
    testSeamModes();
    testScaleCalibration();
    testFuzzySkin();
    testThinWalls();
    testWorkFeatures();
    testThread();
    testFits();
    testVariants();
    testDrawing();
    testAssembly();
    testStandardParts();
    testSheetMetal();
    testThreeMF();
    testSpaceMouse();
    testVaseMode();
    testLithophane();
    testRecovery();
    testGears();
    testBoltConnection();
    testPrintJobs();
    testThumbnail();
    testFem();
    testAutoOrient();
    testPlacement();
    testSplit();
    testBranchedProfile();
    testTangentArc();
    testExtrudeWithHole();
    testRevolve();
    testRevolveCases();
    testSlice();
    if (g_failed) { std::printf("%d Pruefung(en) fehlgeschlagen\n", g_failed); return 1; }
    std::printf("Alle Tests bestanden\n");
    return 0;
}
