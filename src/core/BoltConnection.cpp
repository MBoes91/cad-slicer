#include "core/BoltConnection.h"
#include "core/StandardParts.h"

#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

namespace fw {

namespace {

std::string fmt(double v)
{
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << std::fixed << std::setprecision(1) << v;
    std::string s = o.str();
    if (s.size() > 2 && s.compare(s.size() - 2, 2, ".0") == 0) s.resize(s.size() - 2);
    for (char& c : s)
        if (c == '.') c = ',';
    return s;
}

std::string line(int count, const StdPartSpec& spec) { return std::to_string(count) + " x " + spec.displayName(); }

} // namespace

BoltPlan planBolt(const BoltJoint& j, double t, int count)
{
    BoltPlan p;
    const MetricSize* m = metricSize(j.size);
    if (!m) {
        p.ok = false;
        p.note = "Unbekannte Gewindegröße " + j.size;
        return p;
    }
    count = std::max(1, count);

    if (j.mate == BoltJoint::Mate::Plastic) {
        // Kernloch fuer Schrauben direkt in Kunststoff (gewindeformend)
        p.diameter = std::round(m->d * 0.85 * 10) / 10;
        p.depth = std::round(m->d * 2.5 * 10) / 10;
        p.through = false;
        if (t > 0 && p.depth > t - 0.8) p.depth = std::max(m->d, t - 0.8);
        p.note = "Kernloch " + fmt(p.diameter) + " mm, " + fmt(p.depth) + " mm tief. Schraubenlänge = Dicke des Gegenteils + ca. "
                 + fmt(std::min(p.depth - 0.5, 2.0 * m->d)) + " mm. Für öfteres Lösen besser Einschmelzmuttern verwenden.";
        return p;
    }
    if (j.mate == BoltJoint::Mate::HeatInsert) {
        if (m->insertLen <= 0) {
            p.ok = false;
            p.note = "Für " + j.size + " sind keine Einschmelzmuttern hinterlegt.";
            return p;
        }
        p.diameter = m->insertHole;
        p.depth = m->insertLen + 1.0;
        p.through = false;
        p.flatBottom = true;
        if (t > 0 && p.depth > t - 0.8) {
            p.ok = false;
            p.note = "Material zu dünn für die Einschmelzmutter (braucht " + fmt(p.depth + 0.8) + " mm, vorhanden " + fmt(t) + " mm).";
            return p;
        }
        StdPartSpec ins;
        ins.kind = StdKind::HeatInsert;
        ins.size = j.size;
        p.bom.push_back(line(count, ins));
        p.note = "Aufnahme " + fmt(p.diameter) + " mm, " + fmt(p.depth) + " mm tief (Richtwert, je nach Hersteller). "
                 "Schraubenlänge = Dicke des Gegenteils + ca. " + fmt(m->insertLen * 0.8) + " mm.";
        return p;
    }

    // Durchgangsverbindungen
    p.diameter = m->clearance;
    p.through = true;
    StdPartSpec screw;
    screw.size = j.size;
    switch (j.head) {
    case BoltJoint::Head::Socket:
        screw.kind = StdKind::SocketScrew;
        if (j.sinkHead) {
            p.holeKind = 1;
            p.cbDiameter = m->headD + 1.0;
            p.cbDepth = m->headK + 0.4;
            p.headSink = p.cbDepth;
        }
        break;
    case BoltJoint::Head::Hex:
        screw.kind = StdKind::HexScrew;
        if (j.sinkHead) {
            p.holeKind = 1;
            p.cbDiameter = std::round((m->hexS * 1.1547 + 1.5) * 10) / 10; // ueber Eck + Luft fuer den Schluessel
            p.cbDepth = m->hexK + 0.4;
            p.headSink = p.cbDepth;
        }
        break;
    case BoltJoint::Head::Countersunk:
        screw.kind = StdKind::CountersunkScrew;
        p.holeKind = 2;
        p.csDiameter = m->cskD + 0.4;
        p.headSink = 0; // Länge einer Senkschraube zaehlt ab Kopfoberseite
        break;
    }
    if (t <= 0) {
        p.ok = false;
        p.note = "An dieser Stelle wurde kein Material gefunden (Bohrrichtung prüfen).";
        return p;
    }
    if (p.headSink > 0 && t - p.headSink < 1.2) {
        p.ok = false;
        p.note = "Zu dünn, um den Kopf zu versenken (" + fmt(t) + " mm).";
        return p;
    }
    const double clamp = t - p.headSink; // von der Kopfauflage bis zur Austrittsflaeche
    if (j.mate == BoltJoint::Mate::NutPocket) {
        p.exitPocket = true;
        p.exitWidth = m->nutS + 0.3;
        p.exitDepth = m->nutM + 0.3;
        if (clamp - p.exitDepth < 1.2) {
            p.ok = false;
            p.note = "Zu dünn für Kopf und Muttertasche (" + fmt(t) + " mm, braucht mind. "
                     + fmt(p.headSink + p.exitDepth + 1.2) + " mm).";
            return p;
        }
        p.neededLength = clamp - 0.3; // Schraube muss durch die ganze Mutter reichen
    } else {
        p.neededLength = clamp + m->washerH + m->nutM + std::max(1.0, 0.4 * m->d); // Scheibe, Mutter, 1-2 Gaenge Ueberstand
    }
    for (double l : screwLengths(*m))
        if (l + 1e-9 >= p.neededLength) { p.screwLength = l; break; }
    // Schraube darf in der Tasche nicht zu weit ueberstehen: lieber die naechstkuerzere, wenn sie die Mutter noch zu 80 % fasst
    if (j.mate == BoltJoint::Mate::NutPocket && p.screwLength > 0) {
        double shorter = 0;
        for (double l : screwLengths(*m))
            if (l < p.screwLength) shorter = l;
        if (shorter > 0 && shorter >= clamp - 0.3 - 0.2 * m->nutM && p.screwLength - clamp > 0.5 * m->d) p.screwLength = shorter;
    }
    if (p.screwLength <= 0) {
        p.ok = true;
        p.note = "Keine Normlänge passt (nötig " + fmt(p.neededLength) + " mm) - Gewindestange oder andere Größe wählen.";
    } else {
        screw.length = p.screwLength;
        p.protrusion = p.screwLength - clamp;
        p.bom.push_back(line(count, screw));
        StdPartSpec nut;
        nut.kind = StdKind::HexNut;
        nut.size = j.size;
        if (j.mate == BoltJoint::Mate::NutOutside) {
            StdPartSpec washer;
            washer.kind = StdKind::Washer;
            washer.size = j.size;
            p.bom.push_back(line(count, washer));
        }
        p.bom.push_back(line(count, nut));
        std::string n = "Klemmlänge " + fmt(clamp) + " mm, Schraube " + j.size + "x" + fmt(p.screwLength) + " mm";
        if (j.mate == BoltJoint::Mate::NutPocket) {
            if (p.protrusion > 0.05) n += ", steht " + fmt(p.protrusion) + " mm aus der Mutter";
            else if (p.protrusion < -0.05) n += ", endet " + fmt(-p.protrusion) + " mm vor der Fläche";
            n += ". Mutter vor dem Anziehen in die Tasche drücken.";
        } else {
            n += ".";
        }
        p.note = n;
    }
    return p;
}

} // namespace fw
