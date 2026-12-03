#include "app/Icons.h"

#include <QFont>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QRadialGradient>

#include <cmath>
#include <functional>
#include <utility>

namespace {

// ---------------------------------------------------------------------------
// Farben
// ---------------------------------------------------------------------------
const QColor kInk(38, 50, 68);            // Umrisse
const QColor kSketch(28, 92, 170);        // Skizzengeometrie
const QColor kSketchLight(120, 165, 220);
const QColor kAmber(242, 150, 24);        // Aktion / betroffene Geometrie
const QColor kAmberDark(170, 92, 0);
const QColor kGreen(46, 150, 80);
const QColor kRed(206, 56, 44);
const QColor kConstr(214, 120, 20);       // Konstruktionslinien

struct Tone {
    QColor top, left, right;
};
const Tone kBody{QColor(226, 234, 244), QColor(160, 184, 214), QColor(112, 140, 180)};
const Tone kAmberTone{QColor(255, 214, 140), QColor(246, 166, 52), QColor(214, 120, 18)};
const Tone kWarm{QColor(250, 222, 190), QColor(232, 172, 112), QColor(196, 128, 70)};
const Tone kBed{QColor(98, 106, 120), QColor(64, 70, 82), QColor(48, 54, 64)};
const Tone kGrey{QColor(236, 238, 242), QColor(196, 200, 208), QColor(160, 166, 176)};

double kPen = 1.6; // Strichstaerke der Umrisse (64er-Raster)
double kBold = 1.0; // Verstaerkung von Skizzenlinien bei kleinen Groessen

QBrush faceBrush(const QColor& c, const QPolygonF& poly)
{
    const QRectF r = poly.boundingRect();
    QLinearGradient g(r.topLeft(), r.bottomRight());
    g.setColorAt(0, c.lighter(108));
    g.setColorAt(1, c.darker(104));
    return g;
}

// Isometrische Abbildung: x nach rechts unten, y nach links unten, z nach oben
struct Iso {
    QPointF o;
    double s = 1.0;
    QPointF operator()(double x, double y, double z) const
    {
        return o + QPointF((x - y) * 0.866 * s, ((x + y) * 0.5 - z) * s);
    }
};

void drawFace(QPainter& p, const QPolygonF& poly, const QColor& c, double pen = kPen)
{
    p.setPen(QPen(kInk, pen, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(faceBrush(c, poly));
    p.drawPolygon(poly);
}

void isoBox(QPainter& p, const Iso& iso, double x, double y, double z, double w, double d, double h,
            const Tone& t = kBody, double pen = kPen)
{
    drawFace(p, QPolygonF({iso(x, y + d, z), iso(x + w, y + d, z), iso(x + w, y + d, z + h), iso(x, y + d, z + h)}), t.left, pen);
    drawFace(p, QPolygonF({iso(x + w, y, z), iso(x + w, y + d, z), iso(x + w, y + d, z + h), iso(x + w, y, z + h)}), t.right, pen);
    drawFace(p, QPolygonF({iso(x, y, z + h), iso(x + w, y, z + h), iso(x + w, y + d, z + h), iso(x, y + d, z + h)}), t.top, pen);
}

// Weicher Schatten unter Koerpern
void shadow(QPainter& p, const QPointF& c, double rx, double ry)
{
    QRadialGradient g(c, rx);
    g.setColorAt(0, QColor(0, 0, 0, 60));
    g.setColorAt(1, QColor(0, 0, 0, 0));
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.translate(c);
    p.scale(1.0, ry / rx);
    p.drawEllipse(QPointF(0, 0), rx, rx);
    p.restore();
}

// Gefuellter Pfeil mit Umriss (Aktion)
void arrow(QPainter& p, const QPointF& from, const QPointF& to, double width = 6, const QColor& c = kAmber,
           const QColor& edge = kAmberDark)
{
    const QPointF d = to - from;
    const double len = std::hypot(d.x(), d.y());
    if (len < 1e-6) return;
    const QPointF u = d / len, n(-u.y(), u.x());
    const double head = std::min(len * 0.55, width * 2.2), hw = width * 1.25;
    const QPointF b = to - u * head;
    QPolygonF poly({from + n * width / 2, b + n * width / 2, b + n * hw, to, b - n * hw, b - n * width / 2, from - n * width / 2});
    QLinearGradient g(from + n * hw, from - n * hw);
    g.setColorAt(0, c.lighter(125));
    g.setColorAt(1, c.darker(105));
    p.setPen(QPen(edge, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(g);
    p.drawPolygon(poly);
}

// Gebogener Pfeil auf einer Ellipse (Grad wie QPainter: 0 = rechts, gegen den Uhrzeigersinn)
void arcArrow(QPainter& p, const QRectF& r, double startDeg, double spanDeg, double width = 4.5, const QColor& c = kAmber)
{
    p.setPen(QPen(kAmberDark, width + 2.2, Qt::SolidLine, Qt::FlatCap));
    p.setBrush(Qt::NoBrush);
    const double trim = spanDeg > 0 ? -7 : 7;
    p.drawArc(r, int(startDeg * 16), int((spanDeg + trim) * 16));
    p.setPen(QPen(c, width, Qt::SolidLine, Qt::FlatCap));
    p.drawArc(r, int(startDeg * 16), int((spanDeg + trim) * 16));
    auto at = [&](double deg) {
        const double a = deg * M_PI / 180.0;
        return QPointF(r.center().x() + r.width() / 2 * std::cos(a), r.center().y() - r.height() / 2 * std::sin(a));
    };
    const QPointF tip = at(startDeg + spanDeg), back = at(startDeg + spanDeg + trim * 1.6);
    arrow(p, back, tip, 0.1, c);
    const QPointF d = tip - back;
    const double len = std::hypot(d.x(), d.y());
    const QPointF u = d / len, n(-u.y(), u.x());
    p.setPen(QPen(kAmberDark, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(c);
    p.drawPolygon(QPolygonF({tip + u * 2, back + n * width * 1.3, back - n * width * 1.3}));
}

// Skizzenlinie und Endpunkte
void sketchPen(QPainter& p, double w = 3.2, Qt::PenStyle style = Qt::SolidLine, const QColor& c = kSketch)
{
    p.setPen(QPen(c, w * kBold, style, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
}

void vertex(QPainter& p, const QPointF& q, double r = 3.2, const QColor& fill = Qt::white)
{
    r *= std::sqrt(kBold);
    p.setPen(QPen(kInk, 1.4 * kBold));
    p.setBrush(fill);
    p.drawRect(QRectF(q.x() - r, q.y() - r, 2 * r, 2 * r));
}

void dot(QPainter& p, const QPointF& q, double r = 3.6, const QColor& fill = kAmber)
{
    p.setPen(QPen(kAmberDark, 1.2));
    p.setBrush(fill);
    p.drawEllipse(q, r, r);
}

// Isometrische Ebene (Skizzierebene, Druckbett)
QPolygonF isoPlane(const Iso& iso, double x, double y, double w, double d, double z = 0)
{
    return QPolygonF({iso(x, y, z), iso(x + w, y, z), iso(x + w, y + d, z), iso(x, y + d, z)});
}

void bed(QPainter& p, const Iso& iso, double x, double y, double w, double d, double t = 3)
{
    isoBox(p, iso, x, y, -t, w, d, t, kBed, 1.2);
    // feines Raster
    p.setPen(QPen(QColor(255, 255, 255, 40), 0.8));
    for (int i = 1; i < 4; ++i) {
        p.drawLine(iso(x + w * i / 4, y, 0), iso(x + w * i / 4, y + d, 0));
        p.drawLine(iso(x, y + d * i / 4, 0), iso(x + w, y + d * i / 4, 0));
    }
}

// Senkrechter Zylinder (isometrisch)
void isoCylinder(QPainter& p, const QPointF& base, double r, double h, const Tone& t = kBody, double pen = kPen)
{
    const double ry = r * 0.5;
    QPainterPath body;
    body.moveTo(base + QPointF(-r, 0));
    body.lineTo(base + QPointF(-r, -h));
    body.arcTo(QRectF(base.x() - r, base.y() - h - ry, 2 * r, 2 * ry), 180, 180);
    body.lineTo(base + QPointF(r, 0));
    body.arcTo(QRectF(base.x() - r, base.y() - ry, 2 * r, 2 * ry), 0, -180);
    body.closeSubpath();
    QLinearGradient g(base + QPointF(-r, 0), base + QPointF(r, 0));
    g.setColorAt(0, t.left.lighter(105));
    g.setColorAt(0.35, t.top);
    g.setColorAt(1, t.right);
    p.setPen(QPen(kInk, pen, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(g);
    p.drawPath(body);
    p.setBrush(t.top);
    p.drawEllipse(QRectF(base.x() - r, base.y() - h - ry, 2 * r, 2 * ry));
}

// Blatt Papier mit Eselsohr
void page(QPainter& p, const QRectF& r)
{
    const double f = r.width() * 0.3;
    QPolygonF poly({r.topLeft(), QPointF(r.right() - f, r.top()), QPointF(r.right(), r.top() + f), r.bottomRight(), r.bottomLeft()});
    QLinearGradient g(r.topLeft(), r.bottomRight());
    g.setColorAt(0, Qt::white);
    g.setColorAt(1, QColor(222, 228, 236));
    p.setPen(QPen(kInk, kPen, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(g);
    p.drawPolygon(poly);
    p.setBrush(QColor(205, 212, 222));
    p.drawPolygon(QPolygonF({QPointF(r.right() - f, r.top()), QPointF(r.right() - f, r.top() + f), QPointF(r.right(), r.top() + f)}));
}

// Diskette
void floppy(QPainter& p, const QRectF& r, const QColor& c = QColor(52, 104, 178))
{
    QPainterPath body;
    const double k = r.width() * 0.16;
    body.moveTo(r.topLeft());
    body.lineTo(r.right() - k, r.top());
    body.lineTo(r.right(), r.top() + k);
    body.lineTo(r.bottomRight());
    body.lineTo(r.bottomLeft());
    body.closeSubpath();
    QLinearGradient g(r.topLeft(), r.bottomRight());
    g.setColorAt(0, c.lighter(135));
    g.setColorAt(1, c.darker(115));
    p.setPen(QPen(kInk, kPen, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(g);
    p.drawPath(body);
    // Metallschieber
    const QRectF sh(r.left() + r.width() * 0.22, r.top(), r.width() * 0.5, r.height() * 0.32);
    QLinearGradient m(sh.topLeft(), sh.bottomRight());
    m.setColorAt(0, QColor(236, 240, 245));
    m.setColorAt(1, QColor(170, 178, 190));
    p.setBrush(m);
    p.setPen(QPen(kInk, 1.2));
    p.drawRect(sh);
    p.setBrush(c.darker(120));
    p.setPen(Qt::NoPen);
    p.drawRect(QRectF(sh.left() + sh.width() * 0.62, sh.top() + sh.height() * 0.18, sh.width() * 0.2, sh.height() * 0.64));
    // Etikett
    const QRectF lb(r.left() + r.width() * 0.14, r.top() + r.height() * 0.5, r.width() * 0.72, r.height() * 0.44);
    p.setPen(QPen(kInk, 1.0));
    p.setBrush(QColor(250, 251, 253));
    p.drawRoundedRect(lb, 1.5, 1.5);
    p.setPen(QPen(QColor(180, 188, 200), 1.0));
    for (int i = 1; i < 3; ++i) p.drawLine(QPointF(lb.left() + 3, lb.top() + lb.height() * i / 3), QPointF(lb.right() - 3, lb.top() + lb.height() * i / 3));
}

// Zahnrad
void gear(QPainter& p, const QPointF& c, double ro, double ri, int teeth, const QColor& col)
{
    QPainterPath path;
    const int n = teeth * 4;
    for (int i = 0; i <= n; ++i) {
        const double a = i * 2 * M_PI / n - M_PI / n;
        const double r = (i % 4 == 0 || i % 4 == 1) ? ro : ri;
        const QPointF q = c + QPointF(r * std::cos(a), r * std::sin(a));
        if (i == 0) path.moveTo(q); else path.lineTo(q);
    }
    path.closeSubpath();
    QPainterPath hole;
    hole.addEllipse(c, ri * 0.42, ri * 0.42);
    path = path.subtracted(hole);
    QLinearGradient g(c - QPointF(ro, ro), c + QPointF(ro, ro));
    g.setColorAt(0, col.lighter(140));
    g.setColorAt(1, col.darker(115));
    p.setPen(QPen(kInk, kPen, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(g);
    p.drawPath(path);
}

// Kleines Werkzeug-Abzeichen unten rechts (z. B. Plus)
void badgePlus(QPainter& p, const QPointF& c, double r = 8)
{
    QRadialGradient g(c - QPointF(r / 3, r / 3), r * 1.4);
    g.setColorAt(0, QColor(110, 205, 130));
    g.setColorAt(1, kGreen.darker(110));
    p.setPen(QPen(QColor(20, 90, 45), 1.2));
    p.setBrush(g);
    p.drawEllipse(c, r, r);
    p.setPen(QPen(Qt::white, 2.4, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(c - QPointF(r * 0.5, 0), c + QPointF(r * 0.5, 0));
    p.drawLine(c - QPointF(0, r * 0.5), c + QPointF(0, r * 0.5));
}

void checkMark(QPainter& p, const QPolygonF& line, double w, const QColor& c)
{
    p.setPen(QPen(c.darker(150), w + 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPolyline(line);
    p.setPen(QPen(c, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPolyline(line);
}

void cross(QPainter& p, const QPointF& c, double r, double w, const QColor& col)
{
    for (const QColor& cc : {col.darker(150), col}) {
        p.setPen(QPen(cc, cc == col ? w : w + 2.4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(c + QPointF(-r, -r), c + QPointF(r, r));
        p.drawLine(c + QPointF(r, -r), c + QPointF(-r, r));
    }
}

// Rahmen fuer Abhaengigkeits-Symbole (wie kleine Kacheln)
void glyphTile(QPainter& p)
{
    QLinearGradient g(0, 6, 0, 58);
    g.setColorAt(0, QColor(255, 255, 255));
    g.setColorAt(1, QColor(228, 233, 240));
    p.setPen(QPen(QColor(150, 160, 175), 1.4));
    p.setBrush(g);
    p.drawRoundedRect(QRectF(5, 5, 54, 54), 8, 8);
}

void paint(Icon kind, QPainter& p)
{
    const Iso iso{QPointF(32, 30), 1.0};
    switch (kind) {
    // --- Skizze -------------------------------------------------------------
    case Icon::Sketch: {
        // Skizzierebene mit Profil und Stift
        const Iso s{QPointF(32, 14), 1.0};
        QPolygonF plane = isoPlane(s, 0, 0, 30, 30);
        QLinearGradient g(plane.boundingRect().topLeft(), plane.boundingRect().bottomRight());
        g.setColorAt(0, QColor(236, 243, 252, 235));
        g.setColorAt(1, QColor(196, 214, 238, 235));
        p.setPen(QPen(kSketchLight.darker(120), 1.4));
        p.setBrush(g);
        p.drawPolygon(plane);
        sketchPen(p, 2.6);
        p.drawPolygon(isoPlane(s, 6, 6, 18, 12));
        // Stift
        p.save();
        p.translate(44, 30);
        p.rotate(40);
        QLinearGradient b(-4, 0, 4, 0);
        b.setColorAt(0, QColor(255, 214, 90));
        b.setColorAt(1, QColor(222, 160, 20));
        p.setPen(QPen(kInk, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(b);
        p.drawRect(QRectF(-4, -22, 8, 22));
        p.setBrush(QColor(240, 150, 150));
        p.drawRect(QRectF(-4, -27, 8, 5));
        p.setBrush(QColor(240, 214, 170));
        p.drawPolygon(QPolygonF({QPointF(-4, 0), QPointF(4, 0), QPointF(0, 9)}));
        p.setBrush(kInk);
        p.drawPolygon(QPolygonF({QPointF(-1.3, 6), QPointF(1.3, 6), QPointF(0, 9)}));
        p.restore();
        break;
    }
    case Icon::Line:
        sketchPen(p);
        p.drawLine(QPointF(12, 50), QPointF(52, 14));
        vertex(p, {12, 50});
        vertex(p, {52, 14});
        break;
    case Icon::Arc:
        sketchPen(p);
        p.drawArc(QRectF(10, 16, 44, 44), 0, 180 * 16);
        p.setPen(QPen(kInk, 1.2, Qt::DashLine));
        p.drawLine(QPointF(32, 38), QPointF(10, 38));
        vertex(p, {10, 38});
        vertex(p, {54, 38});
        dot(p, {32, 38}, 2.6, Qt::white);
        break;
    case Icon::Arc3:
        sketchPen(p);
        p.drawArc(QRectF(10, 16, 44, 44), 0, 180 * 16);
        vertex(p, {10, 38});
        vertex(p, {54, 38});
        dot(p, {32, 16});
        break;
    case Icon::ArcTangent:
        sketchPen(p, 2.6, Qt::SolidLine, kInk);
        p.drawLine(QPointF(6, 50), QPointF(30, 50));
        sketchPen(p);
        p.drawArc(QRectF(12, 14, 36, 36), 270 * 16, 180 * 16);
        vertex(p, {6, 50});
        dot(p, {30, 50});
        break;
    case Icon::Rect:
        sketchPen(p);
        p.drawRect(QRectF(10, 16, 44, 32));
        vertex(p, {10, 16});
        vertex(p, {54, 48});
        break;
    case Icon::Rect3: {
        sketchPen(p);
        const QPolygonF r({{8, 38}, {32, 14}, {56, 38}, {32, 62}});
        p.drawPolygon(r);
        vertex(p, r[0]);
        vertex(p, r[1]);
        dot(p, r[2]);
        break;
    }
    case Icon::RectCenter:
    case Icon::Rect3Center:
        sketchPen(p);
        p.drawRect(QRectF(10, 16, 44, 32));
        p.setPen(QPen(kConstr, 1.4, Qt::DashLine));
        p.drawLine(QPointF(10, 16), QPointF(54, 48));
        p.drawLine(QPointF(54, 16), QPointF(10, 48));
        vertex(p, {32, 32});
        if (kind == Icon::Rect3Center) vertex(p, {54, 32});
        dot(p, {54, 48});
        break;
    case Icon::Circle:
        sketchPen(p);
        p.drawEllipse(QPointF(32, 32), 21, 21);
        p.setPen(QPen(kInk, 1.2));
        p.drawLine(QPointF(27, 32), QPointF(37, 32));
        p.drawLine(QPointF(32, 27), QPointF(32, 37));
        vertex(p, {32, 32}, 2.4);
        dot(p, {47, 17}, 3.2);
        break;
    case Icon::CircleTangent:
        sketchPen(p, 2.2, Qt::SolidLine, kInk);
        p.drawLine(QPointF(4, 54), QPointF(60, 54));
        p.drawLine(QPointF(8, 60), QPointF(32, 6));
        p.drawLine(QPointF(56, 60), QPointF(32, 6));
        sketchPen(p);
        p.drawEllipse(QPointF(32, 40.5), 13.5, 13.5);
        dot(p, {32, 54}, 2.8);
        break;
    case Icon::Polygon:
    case Icon::PolygonOut: {
        const double r = kind == Icon::Polygon ? 24 : 26;
        QPolygonF poly;
        for (int i = 0; i < 6; ++i) poly << QPointF(32 + r * std::cos(i * M_PI / 3), 32 + r * std::sin(i * M_PI / 3));
        p.setPen(QPen(kConstr, 1.4, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(32, 32), kind == Icon::Polygon ? 24.0 : 22.5, kind == Icon::Polygon ? 24.0 : 22.5);
        sketchPen(p);
        p.drawPolygon(poly);
        for (const QPointF& q : poly) vertex(p, q, 2.6);
        break;
    }
    case Icon::Slot:
        sketchPen(p);
        p.drawRoundedRect(QRectF(6, 20, 52, 24), 12, 12);
        p.setPen(QPen(kConstr, 1.4, Qt::DashLine));
        p.drawLine(QPointF(18, 32), QPointF(46, 32));
        vertex(p, {18, 32}, 2.6);
        vertex(p, {46, 32}, 2.6);
        break;
    case Icon::SketchFillet:
        sketchPen(p);
        p.drawLine(QPointF(10, 58), QPointF(10, 32));
        p.drawLine(QPointF(32, 10), QPointF(58, 10));
        p.setPen(QPen(kInk, 1.0, Qt::DashLine));
        p.drawLine(QPointF(10, 32), QPointF(10, 10));
        p.drawLine(QPointF(10, 10), QPointF(32, 10));
        p.setPen(QPen(kAmberDark, 5.2, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(QRectF(10, 10, 44, 44), 90 * 16, 90 * 16);
        p.setPen(QPen(kAmber, 3.2, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(QRectF(10, 10, 44, 44), 90 * 16, 90 * 16);
        break;
    case Icon::Point:
        p.setPen(QPen(kSketch, 2.4 * kBold));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(32, 32), 11, 11);
        p.drawLine(QPointF(14, 32), QPointF(50, 32));
        p.drawLine(QPointF(32, 14), QPointF(32, 50));
        vertex(p, {32, 32}, 3.6);
        break;
    case Icon::Construction:
        p.setPen(QPen(kConstr, 3.0, Qt::DashLine, Qt::FlatCap));
        p.drawLine(QPointF(10, 52), QPointF(54, 12));
        vertex(p, {10, 52});
        vertex(p, {54, 12});
        break;
    case Icon::Dim: {
        p.setPen(QPen(kInk, 1.4));
        p.drawLine(QPointF(10, 56), QPointF(10, 30));
        p.drawLine(QPointF(54, 56), QPointF(54, 30));
        p.setPen(QPen(kSketch, 3.0, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(10, 56), QPointF(54, 56));
        p.setPen(QPen(kInk, 1.6));
        p.drawLine(QPointF(14, 38), QPointF(50, 38));
        p.setPen(Qt::NoPen);
        p.setBrush(kInk);
        p.drawPolygon(QPolygonF({{10, 38}, {18, 34.5}, {18, 41.5}}));
        p.drawPolygon(QPolygonF({{54, 38}, {46, 34.5}, {46, 41.5}}));
        QFont f("Sans");
        f.setPixelSize(17);
        f.setBold(true);
        p.setFont(f);
        p.setPen(kInk);
        p.drawText(QRectF(8, 6, 48, 26), Qt::AlignCenter, "25");
        break;
    }
    case Icon::Finish: {
        // Skizze beenden: Haken ueber Skizzenrahmen
        sketchPen(p, 2.4, Qt::DashLine, kSketchLight);
        p.drawRect(QRectF(8, 18, 38, 34));
        checkMark(p, QPolygonF({{18, 34}, {30, 47}, {56, 14}}), 6.5, kGreen);
        break;
    }
    case Icon::Cancel:
        cross(p, {32, 32}, 15, 6.5, kRed);
        break;
    case Icon::Select: {
        QPolygonF a({{18, 8}, {18, 52}, {29, 42}, {37, 58}, {45, 54}, {37, 38}, {52, 38}});
        p.save();
        p.translate(2, 2);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 50));
        p.drawPolygon(a);
        p.restore();
        QLinearGradient g(18, 8, 45, 58);
        g.setColorAt(0, Qt::white);
        g.setColorAt(1, QColor(214, 222, 232));
        p.setPen(QPen(kInk, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(g);
        p.drawPolygon(a);
        break;
    }

    // --- Abhaengigkeiten ----------------------------------------------------
    case Icon::Coincident:
        glyphTile(p);
        sketchPen(p, 3.0);
        p.drawLine(QPointF(12, 46), QPointF(32, 30));
        p.drawLine(QPointF(32, 30), QPointF(52, 42));
        dot(p, {32, 30}, 5);
        break;
    case Icon::Horizontal:
        glyphTile(p);
        sketchPen(p, 3.4);
        p.drawLine(QPointF(13, 36), QPointF(51, 36));
        vertex(p, {13, 36});
        vertex(p, {51, 36});
        p.setPen(QPen(kAmberDark, 1.4));
        p.setBrush(kAmber);
        p.drawRoundedRect(QRectF(25, 15, 14, 10), 2, 2);
        break;
    case Icon::Vertical:
        glyphTile(p);
        sketchPen(p, 3.4);
        p.drawLine(QPointF(30, 13), QPointF(30, 51));
        vertex(p, {30, 13});
        vertex(p, {30, 51});
        p.setPen(QPen(kAmberDark, 1.4));
        p.setBrush(kAmber);
        p.drawRoundedRect(QRectF(38, 25, 10, 14), 2, 2);
        break;
    case Icon::Parallel:
        glyphTile(p);
        sketchPen(p, 3.4);
        p.drawLine(QPointF(14, 44), QPointF(36, 14));
        p.drawLine(QPointF(28, 50), QPointF(50, 20));
        break;
    case Icon::Perpendicular:
        glyphTile(p);
        sketchPen(p, 3.4);
        p.drawLine(QPointF(12, 48), QPointF(52, 48));
        p.drawLine(QPointF(32, 48), QPointF(32, 12));
        p.setPen(QPen(kAmber, 2.0));
        p.drawPolyline(QPolygonF({{32, 39}, {41, 39}, {41, 48}}));
        break;
    case Icon::Tangent:
        glyphTile(p);
        sketchPen(p, 3.0);
        p.drawEllipse(QPointF(32, 34), 13, 13);
        p.drawLine(QPointF(10, 21), QPointF(54, 21));
        dot(p, {32, 21}, 3.6);
        break;
    case Icon::Equal:
        glyphTile(p);
        sketchPen(p, 3.0);
        p.drawLine(QPointF(12, 20), QPointF(36, 20));
        p.drawLine(QPointF(28, 46), QPointF(52, 46));
        p.setPen(QPen(kAmber, 3.0, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(38, 28), QPointF(50, 28));
        p.drawLine(QPointF(38, 35), QPointF(50, 35));
        break;
    case Icon::Fix: {
        glyphTile(p);
        // Vorhaengeschloss
        p.setPen(QPen(kInk, 3.2, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(22, 12, 20, 22), 0, 180 * 16);
        p.drawLine(QPointF(22, 23), QPointF(22, 29));
        p.drawLine(QPointF(42, 23), QPointF(42, 29));
        QLinearGradient g(16, 28, 48, 52);
        g.setColorAt(0, kAmberTone.top);
        g.setColorAt(1, kAmberTone.right);
        p.setPen(QPen(kAmberDark, 1.4));
        p.setBrush(g);
        p.drawRoundedRect(QRectF(16, 28, 32, 24), 3, 3);
        p.setBrush(kInk);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(32, 38), 3, 3);
        p.drawRect(QRectF(31, 39, 2, 7));
        break;
    }
    case Icon::Midpoint:
        glyphTile(p);
        sketchPen(p, 3.0);
        p.drawLine(QPointF(12, 44), QPointF(52, 24));
        p.setPen(QPen(kAmberDark, 1.2));
        p.setBrush(kAmber);
        p.drawPolygon(QPolygonF({{32, 26}, {39, 38}, {25, 38}}));
        vertex(p, {12, 44}, 2.6);
        vertex(p, {52, 24}, 2.6);
        break;
    case Icon::ShowConstraints:
        glyphTile(p);
        sketchPen(p, 3.0);
        p.drawLine(QPointF(12, 46), QPointF(52, 46));
        p.drawLine(QPointF(12, 46), QPointF(12, 16));
        for (const QRectF& r : {QRectF(24, 30, 12, 10), QRectF(16, 20, 10, 12)}) {
            p.setPen(QPen(kAmberDark, 1.2));
            p.setBrush(kAmber);
            p.drawRoundedRect(r, 2, 2);
        }
        p.setPen(QPen(kInk, 1.6));
        p.drawLine(QPointF(27, 35), QPointF(33, 35));
        p.drawLine(QPointF(21, 23), QPointF(21, 29));
        break;
    case Icon::Params: {
        glyphTile(p);
        QFont f("Serif");
        f.setPixelSize(28);
        f.setItalic(true);
        f.setBold(true);
        p.setFont(f);
        p.setPen(kSketch);
        p.drawText(QRectF(5, 3, 54, 54), Qt::AlignCenter, "fx");
        break;
    }

    // --- Koerper / Features -------------------------------------------------
    case Icon::Extrude: {
        const Iso s{QPointF(30, 30), 1.0};
        // Profil unten
        p.setPen(QPen(kSketch, 2.0, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(isoPlane(s, 0, 0, 22, 18, -6));
        shadow(p, s(11, 9, -6) + QPointF(0, 3), 24, 9);
        isoBox(p, s, 0, 0, -6, 22, 18, 20);
        arrow(p, s(11, 9, 14) + QPointF(0, 0), s(11, 9, 14) + QPointF(0, -16), 5.5);
        break;
    }
    case Icon::Revolve: {
        // Rotationskoerper mit Achse und Drehpfeil
        p.setPen(QPen(kInk, 1.4, Qt::DashDotLine));
        p.drawLine(QPointF(32, 2), QPointF(32, 62));
        shadow(p, {32, 54}, 22, 7);
        isoCylinder(p, {32, 50}, 18, 22);
        isoCylinder(p, {32, 28}, 10, 10);
        arcArrow(p, QRectF(6, 8, 52, 18), 200, 140, 4.0);
        break;
    }
    case Icon::Hole: {
        const Iso s{QPointF(32, 20), 1.0};
        shadow(p, s(14, 14, 0) + QPointF(0, 16), 28, 10);
        isoBox(p, s, 0, 0, -14, 28, 28, 14);
        // Bohrung in der Oberseite
        const QPointF c = s(14, 14, 0);
        const QRectF e(c.x() - 10, c.y() - 5.8, 20, 11.6);
        QLinearGradient g(e.topLeft(), e.bottomLeft());
        g.setColorAt(0, QColor(40, 48, 60));
        g.setColorAt(1, QColor(110, 124, 146));
        p.setPen(QPen(kInk, kPen));
        p.setBrush(g);
        p.drawEllipse(e);
        arrow(p, c + QPointF(0, -26), c + QPointF(0, -6), 4.5);
        break;
    }
    case Icon::Fillet: {
        // Block mit gerundeter Kante (vorne oben)
        const Iso s{QPointF(32, 18), 1.0};
        shadow(p, s(13, 13, -18) + QPointF(0, 4), 26, 9);
        const double w = 26, d = 26, h = 20, r = 8;
        // linke Seite (y = d) mit Rundung oben rechts
        auto leftFace = [&](double yy) {
            QPolygonF q;
            q << s(0, yy, -h) << s(w, yy, -h) << s(w, yy, -r);
            for (int i = 1; i <= 8; ++i) {
                const double a = i * M_PI / 2 / 8;
                q << s(w - r + r * std::cos(a), yy, -r + r * std::sin(a));
            }
            q << s(0, yy, 0);
            return q;
        };
        drawFace(p, leftFace(d), kBody.left);
        drawFace(p, QPolygonF({s(w, 0, -h), s(w, d, -h), s(w, d, -r), s(w, 0, -r)}), kBody.right);
        // gerundete Flaeche (Bernstein)
        QPolygonF round;
        for (int i = 0; i <= 8; ++i) {
            const double a = i * M_PI / 2 / 8;
            round << s(w - r + r * std::cos(a), d, -r + r * std::sin(a));
        }
        for (int i = 8; i >= 0; --i) {
            const double a = i * M_PI / 2 / 8;
            round << s(w - r + r * std::cos(a), 0, -r + r * std::sin(a));
        }
        drawFace(p, round, kAmberTone.left);
        drawFace(p, QPolygonF({s(0, 0, 0), s(w - r, 0, 0), s(w - r, d, 0), s(0, d, 0)}), kBody.top);
        break;
    }
    case Icon::Chamfer: {
        const Iso s{QPointF(32, 18), 1.0};
        shadow(p, s(13, 13, -18) + QPointF(0, 4), 26, 9);
        const double w = 26, d = 26, h = 20, c = 8;
        drawFace(p, QPolygonF({s(0, d, -h), s(w, d, -h), s(w, d, -c), s(w - c, d, 0), s(0, d, 0)}), kBody.left);
        drawFace(p, QPolygonF({s(w, 0, -h), s(w, d, -h), s(w, d, -c), s(w, 0, -c)}), kBody.right);
        drawFace(p, QPolygonF({s(w - c, 0, 0), s(w, 0, -c), s(w, d, -c), s(w - c, d, 0)}), kAmberTone.left);
        drawFace(p, QPolygonF({s(0, 0, 0), s(w - c, 0, 0), s(w - c, d, 0), s(0, d, 0)}), kBody.top);
        break;
    }
    case Icon::Shell: {
        // offene Schale: Wandung sichtbar
        const Iso s{QPointF(32, 20), 1.0};
        shadow(p, s(14, 14, -18) + QPointF(0, 4), 28, 10);
        const double w = 28, d = 28, h = 18, t = 4;
        isoBox(p, s, 0, 0, -h, w, d, h);
        // Innenraum (offen): dunkler Boden und Innenwaende
        drawFace(p, QPolygonF({s(t, t, 0), s(w - t, t, 0), s(w - t, d - t, 0), s(t, d - t, 0)}), QColor(150, 168, 194), 1.2);
        drawFace(p, QPolygonF({s(t, t, 0), s(w - t, t, 0), s(w - t, t, -h + t), s(t, t, -h + t)}), QColor(120, 142, 176), 1.0);
        drawFace(p, QPolygonF({s(t, t, 0), s(t, d - t, 0), s(t, d - t, -h + t), s(t, t, -h + t)}), QColor(98, 120, 156), 1.0);
        drawFace(p, QPolygonF({s(t, t, -h + t), s(w - t, t, -h + t), s(w - t, d - t, -h + t), s(t, d - t, -h + t)}), QColor(170, 186, 210), 1.0);
        // entfernte Flaeche hervorheben
        p.setPen(QPen(kAmber, 2.6));
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(isoPlane(s, 0, 0, w, d, 0));
        break;
    }
    case Icon::Explode: {
        // drei Teile auseinandergezogen mit Bewegungslinien
        const Iso s{QPointF(32, 30), 1.0};
        p.setPen(QPen(QColor(120, 134, 154), 1.2, Qt::DashLine));
        p.drawLine(s(8, 8, -18), s(8, 8, 18));
        isoBox(p, s, 0, 0, -22, 16, 16, 6);
        isoBox(p, s, 2, 2, -6, 12, 12, 6, kAmberTone);
        isoBox(p, s, 0, 0, 10, 16, 16, 6);
        break;
    }
    case Icon::Drive: {
        // Gelenk: Bolzen mit Drehpfeil
        p.setPen(QPen(kInk, kPen));
        isoCylinder(p, QPointF(32, 44), 8, 26);
        p.setPen(QPen(QColor(36, 86, 160), 3.0, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(10, 24, 44, 20), 200 * 16, 260 * 16);
        p.setBrush(QColor(36, 86, 160));
        p.setPen(Qt::NoPen);
        p.drawPolygon(QPolygonF({{50, 26}, {58, 32}, {48, 34}}));
        break;
    }
    case Icon::History: {
        // Liste von Arbeitsschritten mit Uhr
        p.setPen(QPen(kInk, kPen));
        p.setBrush(QColor(246, 248, 252));
        p.drawRoundedRect(QRectF(8, 8, 36, 46), 3, 3);
        for (int i = 0; i < 5; ++i) {
            p.setPen(QPen(i == 2 ? QColor(36, 86, 160) : QColor(120, 134, 154), i == 2 ? 3.0 : 2.0, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(14, 16 + i * 8), QPointF(i == 2 ? 38 : 34, 16 + i * 8));
        }
        p.setPen(QPen(kInk, kPen));
        p.setBrush(QColor(255, 255, 255));
        p.drawEllipse(QPointF(46, 46), 13, 13);
        p.setPen(QPen(QColor(36, 86, 160), 2.4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(46, 46), QPointF(46, 38));
        p.drawLine(QPointF(46, 46), QPointF(52, 49));
        break;
    }
    case Icon::Lithophane: {
        // Bilderrahmen mit Landschaft, von hinten beleuchtet (Verlauf)
        QLinearGradient sky(QPointF(0, 10), QPointF(0, 50));
        sky.setColorAt(0, QColor(255, 236, 190));
        sky.setColorAt(1, QColor(214, 170, 110));
        p.setPen(QPen(kInk, kPen));
        p.setBrush(QColor(196, 150, 96));
        p.drawRoundedRect(QRectF(6, 8, 52, 46), 3, 3);
        p.setBrush(sky);
        p.drawRect(QRectF(12, 14, 40, 34));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 250, 225));
        p.drawEllipse(QPointF(42, 23), 4.5, 4.5);
        p.setBrush(QColor(120, 80, 44));
        p.drawPolygon(QPolygonF({QPointF(12, 48), QPointF(24, 30), QPointF(32, 40), QPointF(38, 34), QPointF(52, 48)}));
        break;
    }
    case Icon::Gear: {
        // Stirnrad mit 12 Zaehnen und Bohrung, kleines Gegenrad oben rechts
        auto gear = [&](QPointF c, double ra, double rf, int z, double rot) {
            QPolygonF poly;
            for (int k = 0; k < z; ++k) {
                const double a = rot + 2 * M_PI * k / z, w = M_PI / z;
                for (double f : {-0.55, -0.3, 0.3, 0.55}) {
                    const double r = std::abs(f) < 0.4 ? ra : rf;
                    poly << QPointF(c.x() + r * std::cos(a + f * w), c.y() + r * std::sin(a + f * w));
                }
            }
            p.drawPolygon(poly);
        };
        p.setPen(QPen(kInk, kPen));
        p.setBrush(QColor(176, 188, 204));
        gear(QPointF(44, 18), 13, 10, 8, 0.2);
        p.setBrush(QColor(236, 160, 60));
        gear(QPointF(26, 38), 22, 17.5, 12, 0);
        p.setBrush(QColor(255, 255, 255));
        p.drawEllipse(QPointF(26, 38), 6, 6);
        p.drawEllipse(QPointF(44, 18), 3.5, 3.5);
        break;
    }
    case Icon::Bolt: {
        // Zwei Platten im Schnitt, Zylinderschraube hindurch, Mutter unten
        p.setPen(QPen(kInk, kPen));
        p.setBrush(QColor(176, 188, 204));
        p.drawRect(QRectF(4, 20, 22, 12));
        p.drawRect(QRectF(38, 20, 22, 12));
        p.setBrush(QColor(236, 160, 60));
        p.drawRect(QRectF(4, 32, 22, 12));
        p.drawRect(QRectF(38, 32, 22, 12));
        p.setBrush(QColor(150, 160, 175));
        p.drawRect(QRectF(27, 20, 10, 32));             // Schaft
        p.drawRoundedRect(QRectF(21, 9, 22, 11), 2, 2);  // Kopf
        p.drawRect(QRectF(20, 46, 24, 9));              // Mutter
        p.setPen(QPen(kInk, 1.2));
        for (int i = 0; i < 4; ++i) p.drawLine(QPointF(27, 36 + i * 4), QPointF(37, 34 + i * 4)); // Gewinde
        break;
    }
    case Icon::Queue: {
        // Stapel von Auftragskarten mit Uhr-Zeigern, vorderste mit Fortschrittsbalken
        p.setPen(QPen(kInk, kPen));
        for (int i = 2; i >= 0; --i) {
            p.setBrush(i == 0 ? QColor(255, 255, 255) : QColor(222, 228, 236));
            p.drawRoundedRect(QRectF(8 + i * 5, 26 - i * 9, 40, 26), 3, 3);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(220, 226, 234));
        p.drawRect(QRectF(13, 42, 30, 5));
        p.setBrush(QColor(47, 111, 191));
        p.drawRect(QRectF(13, 42, 18, 5));
        p.setBrush(QColor(236, 160, 60));
        p.drawRect(QRectF(13, 31, 22, 4));
        break;
    }
    case Icon::Stats: {
        // Saeulendiagramm
        p.setPen(QPen(kInk, kPen));
        p.drawLine(QPointF(8, 8), QPointF(8, 56));
        p.drawLine(QPointF(8, 56), QPointF(58, 56));
        const double hs[] = {16, 28, 22, 38};
        for (int i = 0; i < 4; ++i) {
            p.setBrush(i == 3 ? QColor(236, 160, 60) : QColor(47, 111, 191));
            p.drawRect(QRectF(14 + i * 11, 56 - hs[i], 8, hs[i]));
        }
        break;
    }
    case Icon::Fem: {
        // Kragbalken an einer Wand, Spannungsfarben von rot (Einspannung) nach blau, Kraftpfeil
        p.setPen(QPen(kInk, kPen));
        p.setBrush(QColor(150, 156, 168));
        p.drawRect(QRectF(4, 10, 8, 46));
        for (int i = 0; i < 4; ++i) p.drawLine(QPointF(4, 16 + i * 11), QPointF(0, 21 + i * 11));
        QLinearGradient g(QPointF(12, 0), QPointF(56, 0));
        g.setColorAt(0, QColor(230, 40, 30));
        g.setColorAt(0.35, QColor(250, 215, 30));
        g.setColorAt(0.65, QColor(50, 200, 70));
        g.setColorAt(1, QColor(30, 70, 220));
        p.setBrush(g);
        QPainterPath beam;
        beam.moveTo(12, 26);
        beam.quadTo(36, 27, 56, 34);
        beam.lineTo(56, 42);
        beam.quadTo(36, 37, 12, 38);
        beam.closeSubpath();
        p.drawPath(beam);
        p.setPen(QPen(QColor(200, 30, 20), 3, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(52, 8), QPointF(52, 26));
        p.setBrush(QColor(200, 30, 20));
        p.setPen(Qt::NoPen);
        p.drawPolygon(QPolygonF({QPointF(46, 22), QPointF(58, 22), QPointF(52, 32)}));
        break;
    }
    case Icon::Render: {
        // Glaenzende Kugel mit Glanzpunkt und weichem Schatten, Licht oben links
        QRadialGradient sh(QPointF(36, 54), 22);
        sh.setColorAt(0, QColor(60, 66, 80, 150));
        sh.setColorAt(1, QColor(60, 66, 80, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(sh);
        p.drawEllipse(QRectF(14, 46, 44, 14));
        QRadialGradient g(QPointF(28, 26), 26, QPointF(24, 22));
        g.setColorAt(0, QColor(255, 236, 200));
        g.setColorAt(0.25, QColor(240, 150, 60));
        g.setColorAt(1, QColor(150, 70, 20));
        p.setBrush(g);
        p.setPen(QPen(QColor(120, 60, 20), 1.2));
        p.drawEllipse(QRectF(16, 14, 36, 36));
        p.setPen(QPen(QColor(236, 180, 40), 2.4, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(QColor(255, 214, 80));
        p.drawEllipse(QRectF(4, 4, 9, 9));
        break;
    }
    case Icon::Spring: {
        // Schraubenfeder in Seitenansicht mit Endringen
        p.setPen(QPen(QColor(110, 122, 140), 3.2, Qt::SolidLine, Qt::RoundCap));
        for (int i = 0; i < 5; ++i) {
            const double y = 12 + i * 8;
            p.drawLine(QPointF(48, y), QPointF(16, y + 4)); // hintere Haelfte (dunkler)
        }
        p.setPen(QPen(QColor(64, 96, 140), 3.6, Qt::SolidLine, Qt::RoundCap));
        for (int i = 0; i < 5; ++i) {
            const double y = 16 + i * 8;
            p.drawLine(QPointF(16, y), QPointF(48, y + 4));
        }
        p.setPen(QPen(kInk, kPen));
        p.setBrush(QColor(196, 208, 224));
        p.drawRoundedRect(QRectF(12, 6, 40, 6), 2, 2);
        p.drawRoundedRect(QRectF(12, 54, 40, 6), 2, 2);
        break;
    }
    case Icon::SpaceMouse: {
        // 3D-Maus: flacher Sockel, Kappe darauf, Drehpfeil darueber
        p.setPen(QPen(kInk, kPen));
        p.setBrush(QColor(52, 58, 68));
        p.drawEllipse(QRectF(6, 38, 52, 18));
        p.drawRect(QRectF(6, 44, 52, 3));
        p.setPen(Qt::NoPen);
        p.drawRect(QRectF(7, 40, 50, 6));
        p.setPen(QPen(kInk, kPen));
        p.setBrush(QColor(150, 160, 175));
        p.drawRect(QRectF(19, 30, 26, 14));
        p.drawEllipse(QRectF(19, 38, 26, 10));
        p.setPen(Qt::NoPen);
        p.drawRect(QRectF(20, 34, 24, 9));
        p.setPen(QPen(kInk, kPen));
        p.setBrush(QColor(196, 204, 216));
        p.drawEllipse(QRectF(19, 25, 26, 10));
        p.setPen(QPen(QColor(36, 86, 160), 2.6, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(12, 6, 40, 18), 200 * 16, 140 * 16);
        p.drawLine(QPointF(48.5, 19), QPointF(52, 13));
        p.drawLine(QPointF(48.5, 19), QPointF(43, 17));
        break;
    }
    case Icon::Monitor: {
        // Bildschirm mit Kamerabild (Teil auf dem Bett) und Fortschrittsbalken, Kamera oben rechts
        p.setPen(QPen(kInk, kPen));
        p.setBrush(QColor(40, 46, 56));
        p.drawRoundedRect(QRectF(4, 12, 46, 36), 4, 4);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(92, 104, 122));
        p.drawRect(QRectF(9, 34, 36, 4));               // Druckbett
        p.setBrush(QColor(236, 150, 60));
        p.drawRect(QRectF(20, 24, 14, 10));             // Druckteil
        p.setBrush(QColor(200, 206, 216));
        p.drawRect(QRectF(23, 17, 8, 4));               // Duese
        p.setBrush(QColor(70, 170, 95));
        p.drawRect(QRectF(9, 41, 24, 3));               // Fortschritt
        p.setBrush(QColor(120, 130, 146));
        p.drawRect(QRectF(33, 41, 12, 3));
        p.setPen(QPen(kInk, kPen));
        p.setBrush(QColor(246, 248, 252));
        p.drawEllipse(QPointF(50, 14), 10, 10);
        p.setBrush(QColor(36, 86, 160));
        p.drawEllipse(QPointF(50, 14), 4.5, 4.5);
        p.drawLine(QPointF(27, 48), QPointF(27, 56));
        p.drawLine(QPointF(18, 56), QPointF(36, 56));
        break;
    }
    case Icon::Cost: {
        // Filamentrolle mit Euro-Muenze davor
        p.setPen(QPen(kInk, kPen));
        p.setBrush(QColor(70, 150, 90));
        p.drawEllipse(QPointF(26, 28), 20, 20);
        p.setBrush(QColor(246, 248, 252));
        p.drawEllipse(QPointF(26, 28), 7, 7);
        p.setPen(QPen(QColor(150, 210, 165), 1.4));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(26, 28), 14, 14);
        p.drawEllipse(QPointF(26, 28), 11, 11);
        p.setPen(QPen(kInk, kPen));
        p.setBrush(QColor(236, 186, 60));
        p.drawEllipse(QPointF(44, 44), 15, 15);
        p.setPen(QPen(QColor(150, 100, 10), 2.6, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(QRectF(37, 36, 16, 16), 50 * 16, 260 * 16);
        p.drawLine(QPointF(35, 42), QPointF(46, 42));
        p.drawLine(QPointF(35, 47), QPointF(45, 47));
        break;
    }
    case Icon::SheetFace: {
        const Iso s{QPointF(30, 30), 1.0};
        shadow(p, s(14, 14, -4) + QPointF(0, 4), 28, 10);
        isoBox(p, s, -4, -4, -4, 36, 32, 4);
        break;
    }
    case Icon::Flange: {
        // Grundblech, Biegung (hervorgehoben) und hochstehende Lasche
        const Iso s{QPointF(28, 34), 1.0};
        isoBox(p, s, 0, 0, -4, 26, 26, 4);
        isoBox(p, s, 26, 0, 4, 4, 26, 22, kAmberTone);
        drawFace(p, QPolygonF({s(26, 26, -4), s(30, 26, -4), s(30, 26, 4), s(26, 26, 0)}), kAmberTone.left);
        break;
    }
    case Icon::FlatPattern: {
        // abgewickelter Kasten: Kreuzform mit gestrichelten Biegelinien
        QPolygonF cross({{22, 6}, {42, 6}, {42, 22}, {58, 22}, {58, 42}, {42, 42}, {42, 58}, {22, 58}, {22, 42}, {6, 42}, {6, 22}, {22, 22}});
        drawFace(p, cross, kBody.top);
        p.setPen(QPen(kAmber, 1.6, Qt::DashLine));
        p.drawLine(QPointF(22, 22), QPointF(42, 22));
        p.drawLine(QPointF(22, 42), QPointF(42, 42));
        p.drawLine(QPointF(22, 22), QPointF(22, 42));
        p.drawLine(QPointF(42, 22), QPointF(42, 42));
        break;
    }
    case Icon::RectPattern: {
        const Iso s{QPointF(32, 18), 1.0};
        p.setPen(QPen(kInk, 1.0, Qt::DashLine));
        p.drawLine(s(3, 3, 0), s(33, 3, 0));
        p.drawLine(s(3, 3, 0), s(3, 33, 0));
        for (int i = 2; i >= 0; --i)
            for (int j = 2; j >= 0; --j) {
                if (i + j > 3) continue;
                isoBox(p, s, i * 15, j * 15, 0, 7, 7, 7, (i == 0 && j == 0) ? kAmberTone : kBody, 1.2);
            }
        arrow(p, s(26, -2, 0), s(42, -2, 0), 2.6);
        arrow(p, s(-2, 26, 0), s(-2, 42, 0), 2.6);
        break;
    }
    case Icon::CircPattern: {
        p.setPen(QPen(kInk, 1.2, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(32, 34), 22, 13);
        // hinten zuerst zeichnen
        const int order[] = {2, 1, 3, 0, 4, 5};
        for (int k : order) {
            const double a = k * M_PI / 3 + M_PI / 6;
            const QPointF c(32 + 22 * std::cos(a), 34 - 13 * std::sin(a));
            isoCylinder(p, c + QPointF(0, 4), 5, 9, k == 5 ? kAmberTone : kBody, 1.2);
        }
        dot(p, {32, 34}, 2.2, kInk);
        break;
    }
    case Icon::Mirror: {
        const Iso s{QPointF(32, 22), 1.0};
        // Spiegelebene
        QPolygonF plane({s(14, -6, 16), s(14, 30, 16), s(14, 30, -16), s(14, -6, -16)});
        p.setPen(QPen(kAmberDark, 1.2));
        p.setBrush(QColor(255, 196, 100, 110));
        isoBox(p, s, 0, 2, -12, 10, 20, 14);
        p.drawPolygon(plane);
        QColor ghostTop = kBody.top, ghostL = kBody.left, ghostR = kBody.right;
        ghostTop.setAlpha(150); ghostL.setAlpha(150); ghostR.setAlpha(150);
        isoBox(p, s, 18, 2, -12, 10, 20, 14, Tone{ghostTop, ghostL, ghostR}, 1.2);
        break;
    }
    case Icon::Split: {
        const Iso s{QPointF(30, 20), 1.0};
        shadow(p, s(16, 10, -14) + QPointF(0, 4), 30, 9);
        isoBox(p, s, 0, 0, -14, 14, 22, 14);
        isoBox(p, s, 22, 0, -14, 14, 22, 14, kWarm);
        // Passstifte zwischen den Haelften
        p.setPen(QPen(kInk, 1.2));
        for (double y : {6.0, 16.0}) {
            QLinearGradient g(s(14, y, -7), s(22, y, -7));
            g.setColorAt(0, QColor(220, 224, 230));
            g.setColorAt(1, QColor(150, 156, 166));
            p.setPen(QPen(kInk, 3.6, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(s(13, y, -7), s(23, y, -7));
            p.setPen(QPen(QColor(210, 214, 222), 2.0, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(s(13, y, -7), s(23, y, -7));
        }
        // Schnittlinie
        p.setPen(QPen(kAmber, 2.0, Qt::DashLine));
        p.drawLine(s(18, -6, 4), s(18, 28, 4));
        break;
    }
    case Icon::Place: {
        const Iso s{QPointF(32, 30), 1.0};
        bed(p, s, -14, -14, 38, 38);
        shadow(p, s(5, 5, 0), 14, 6);
        isoBox(p, s, -2, -2, 0, 14, 14, 14);
        arcArrow(p, QRectF(8, 4, 48, 18), 210, 125, 3.8);
        break;
    }
    case Icon::LayFlat: {
        const Iso s{QPointF(32, 32), 1.0};
        bed(p, s, -14, -14, 38, 38);
        // gekippter Block schwebt, Unterseite (Bernstein) zeigt nach unten
        const Iso u{QPointF(32, 8), 1.0};
        drawFace(p, QPolygonF({u(0, 0, 0), u(14, 0, 0), u(14, 14, 0), u(0, 14, 0)}), kAmberTone.left);
        isoBox(p, u, 0, 0, 0, 14, 14, 8);
        arrow(p, QPointF(32, 24), QPointF(32, 40), 4.5);
        break;
    }
    case Icon::Slice: {
        const Iso s{QPointF(32, 28), 1.0};
        for (int i = 0; i < 5; ++i) {
            const Tone t = i % 2 ? kBody : Tone{kBody.top.lighter(103), kBody.left.lighter(110), kBody.right.lighter(110)};
            isoBox(p, s, 0, 0, -18 + i * 5.5, 22, 22, 4, t, 1.1);
        }
        // Schnittebene
        QPolygonF plane = isoPlane(s, -6, -6, 34, 34, 0);
        p.setPen(QPen(kAmberDark, 1.2));
        p.setBrush(QColor(255, 180, 60, 120));
        p.drawPolygon(plane);
        break;
    }
    case Icon::Preview: {
        const Iso s{QPointF(32, 34), 1.0};
        bed(p, s, -6, -6, 34, 34, 2);
        // Bahnen: Aussenwand rot, Fuellung gruen
        for (int k = 0; k < 4; ++k) {
            const double z = k * 3.5;
            p.setPen(QPen(QColor(214, 70, 56), 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            p.drawPolygon(isoPlane(s, 2, 2, 18, 18, z));
        }
        p.setPen(QPen(QColor(60, 168, 90), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        QPolygonF zig;
        for (int i = 0; i <= 6; ++i) {
            const double x = 4 + i * 2.33;
            zig << s(x, i % 2 ? 4 : 18, 10.5) << s(x + 1.16, i % 2 ? 4 : 18, 10.5);
        }
        p.drawPolyline(zig);
        p.setPen(QPen(QColor(214, 70, 56), 2.2));
        p.drawPolygon(isoPlane(s, 2, 2, 18, 18, 10.5));
        break;
    }
    case Icon::Pause: {
        const Iso s{QPointF(26, 34), 1.0};
        for (int i = 0; i < 3; ++i) isoBox(p, s, 0, 0, -12 + i * 5, 18, 18, 4, kBody, 1.1);
        // Pausenzeichen
        QRadialGradient g(QPointF(44, 18), 16);
        g.setColorAt(0, kAmberTone.top);
        g.setColorAt(1, kAmberTone.right);
        p.setPen(QPen(kAmberDark, 1.4));
        p.setBrush(g);
        p.drawEllipse(QPointF(46, 18), 13, 13);
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::white);
        p.drawRoundedRect(QRectF(40.5, 11, 4, 14), 1, 1);
        p.drawRoundedRect(QRectF(47.5, 11, 4, 14), 1, 1);
        break;
    }
    case Icon::PrintEnv: {
        // Drucker: Rahmen, Bett, Duese, Teil
        const Iso s{QPointF(32, 40), 1.0};
        bed(p, s, -12, -12, 32, 32, 3);
        isoBox(p, s, 0, 0, 0, 10, 10, 8, kAmberTone, 1.2);
        p.setPen(QPen(kInk, 3.2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(8, 38), QPointF(8, 6));
        p.drawLine(QPointF(56, 38), QPointF(56, 6));
        p.drawLine(QPointF(8, 8), QPointF(56, 8));
        // Druckkopf
        QLinearGradient g(24, 8, 40, 22);
        g.setColorAt(0, QColor(110, 120, 136));
        g.setColorAt(1, QColor(56, 64, 78));
        p.setPen(QPen(kInk, 1.2));
        p.setBrush(g);
        p.drawRoundedRect(QRectF(24, 8, 16, 11), 2, 2);
        p.setBrush(kAmber);
        p.drawPolygon(QPolygonF({{28, 19}, {36, 19}, {32, 25}}));
        break;
    }
    case Icon::Shaded:
    case Icon::Edges:
    case Icon::Wire: {
        const Iso s{QPointF(32, 22), 1.0};
        if (kind == Icon::Wire) {
            p.setPen(QPen(kInk, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            const double w = 24, h = 24;
            p.setPen(QPen(QColor(120, 130, 146), 1.2, Qt::DashLine));
            p.drawLine(s(0, 0, -h), s(w, 0, -h));
            p.drawLine(s(0, 0, -h), s(0, w, -h));
            p.drawLine(s(0, 0, -h), s(0, 0, 0));
            p.setPen(QPen(kInk, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolygon(isoPlane(s, 0, 0, w, w, 0));
            p.drawPolyline(QPolygonF({s(w, 0, 0), s(w, 0, -h), s(w, w, -h), s(0, w, -h), s(0, w, 0)}));
            p.drawLine(s(w, w, 0), s(w, w, -h));
        } else {
            shadow(p, s(12, 12, -24) + QPointF(0, 3), 26, 9);
            if (kind == Icon::Edges) {
                isoBox(p, s, 0, 0, -24, 24, 24, 24, kBody, 2.2);
            } else {
                const Tone t{QColor(196, 214, 238), QColor(120, 154, 200), QColor(70, 104, 156)};
                p.save();
                const double w = 24;
                for (const auto& [q, c] : {std::pair{QPolygonF({s(0, w, -w), s(w, w, -w), s(w, w, 0), s(0, w, 0)}), t.left},
                                           std::pair{QPolygonF({s(w, 0, -w), s(w, w, -w), s(w, w, 0), s(w, 0, 0)}), t.right},
                                           std::pair{isoPlane(s, 0, 0, w, w, 0), t.top}}) {
                    p.setPen(QPen(c, 0.8));
                    p.setBrush(faceBrush(c, q));
                    p.drawPolygon(q);
                }
                p.restore();
            }
        }
        break;
    }
    case Icon::Persp: {
        QPolygonF front({{8, 18}, {34, 22}, {34, 52}, {8, 58}});
        QPolygonF side({{34, 22}, {56, 26}, {56, 46}, {34, 52}});
        QPolygonF top({{8, 18}, {30, 10}, {56, 26}, {34, 22}});
        top = QPolygonF({{8, 18}, {28, 12}, {56, 26}, {34, 22}});
        drawFace(p, front, kBody.left);
        drawFace(p, side, kBody.right);
        drawFace(p, top, kBody.top);
        break;
    }

    case Icon::Section: {
        // Wuerfel, obere Haelfte weggeschnitten, Schnittflaeche schraffiert
        const Iso iso{QPointF(32, 34), 1.0};
        p.setPen(QPen(kInk, 1.2, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(QPolygonF({iso(-14, -14, 8), iso(-14, -14, 26), iso(14, -14, 26), iso(14, 14, 26), iso(14, 14, 8)}));
        drawFace(p, QPolygonF({iso(-14, 14, -14), iso(14, 14, -14), iso(14, 14, 8), iso(-14, 14, 8)}), kBody.left);
        drawFace(p, QPolygonF({iso(14, -14, -14), iso(14, 14, -14), iso(14, 14, 8), iso(14, -14, 8)}), kBody.right);
        const QPolygonF cut({iso(-14, -14, 8), iso(14, -14, 8), iso(14, 14, 8), iso(-14, 14, 8)});
        p.setPen(QPen(kInk, kPen, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(QColor(232, 128, 90));
        p.drawPolygon(cut);
        p.save();
        QPainterPath clip;
        clip.addPolygon(cut);
        p.setClipPath(clip);
        p.setPen(QPen(QColor(150, 60, 30), 1.4));
        for (int k = -40; k < 40; k += 6) p.drawLine(QPointF(k, 60), QPointF(k + 50, 10));
        p.restore();
        break;
    }

    // --- Ansicht / Navigation ----------------------------------------------
    case Icon::Home: {
        QPolygonF roof({{6, 32}, {32, 8}, {58, 32}, {52, 32}, {32, 14}, {12, 32}});
        QLinearGradient w(14, 30, 50, 58);
        w.setColorAt(0, QColor(236, 242, 250));
        w.setColorAt(1, QColor(190, 206, 228));
        p.setPen(QPen(kInk, kPen, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(w);
        p.drawPolygon(QPolygonF({{14, 30}, {32, 14}, {50, 30}, {50, 56}, {14, 56}}));
        QLinearGradient r(6, 8, 58, 32);
        r.setColorAt(0, QColor(80, 136, 210));
        r.setColorAt(1, QColor(36, 86, 160));
        p.setBrush(r);
        p.drawPolygon(roof);
        p.setBrush(QColor(80, 136, 210));
        p.drawRect(QRectF(27, 40, 10, 16));
        break;
    }
    case Icon::Fit: {
        const Iso s{QPointF(32, 24), 1.0};
        isoBox(p, s, 0, 0, -12, 12, 12, 12);
        p.setPen(QPen(kSketch, 3.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPolyline(QPolygonF({{6, 18}, {6, 6}, {18, 6}}));
        p.drawPolyline(QPolygonF({{46, 6}, {58, 6}, {58, 18}}));
        p.drawPolyline(QPolygonF({{58, 46}, {58, 58}, {46, 58}}));
        p.drawPolyline(QPolygonF({{18, 58}, {6, 58}, {6, 46}}));
        break;
    }
    case Icon::Top:
    case Icon::Front:
    case Icon::Right: {
        const Iso s{QPointF(32, 12), 1.0};
        const Tone t = kGrey;
        const double w = 26;
        drawFace(p, QPolygonF({s(0, w, -w), s(w, w, -w), s(w, w, 0), s(0, w, 0)}), kind == Icon::Front ? kAmberTone.left : t.left);
        drawFace(p, QPolygonF({s(w, 0, -w), s(w, w, -w), s(w, w, 0), s(w, 0, 0)}), kind == Icon::Right ? kAmberTone.right : t.right);
        drawFace(p, isoPlane(s, 0, 0, w, w, 0), kind == Icon::Top ? kAmberTone.top : t.top);
        break;
    }
    case Icon::Pan: {
        p.setPen(QPen(kInk, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const QColor c(70, 130, 205);
        arrow(p, {32, 32}, {32, 4}, 5, c, kInk);
        arrow(p, {32, 32}, {32, 60}, 5, c, kInk);
        arrow(p, {32, 32}, {4, 32}, 5, c, kInk);
        arrow(p, {32, 32}, {60, 32}, 5, c, kInk);
        p.setPen(Qt::NoPen);
        p.setBrush(c.lighter(125));
        p.drawRect(QRectF(29.5, 29.5, 5, 5));
        break;
    }
    case Icon::Zoom: {
        QRadialGradient g(QPointF(20, 18), 22);
        g.setColorAt(0, QColor(250, 252, 255));
        g.setColorAt(1, QColor(176, 204, 236));
        p.setPen(QPen(kInk, 4.0));
        p.setBrush(g);
        p.drawEllipse(QPointF(26, 26), 17, 17);
        p.setPen(QPen(kInk, 9, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(39, 39), QPointF(55, 55));
        p.setPen(QPen(QColor(110, 120, 136), 5, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(41, 41), QPointF(54, 54));
        p.setPen(QPen(Qt::white, 2.4, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(QRectF(15, 15, 22, 22), 100 * 16, 70 * 16);
        break;
    }
    case Icon::Orbit: {
        QRadialGradient g(QPointF(26, 26), 18);
        g.setColorAt(0, QColor(236, 244, 252));
        g.setColorAt(1, QColor(110, 150, 205));
        p.setPen(QPen(kInk, kPen));
        p.setBrush(g);
        p.drawEllipse(QPointF(32, 32), 14, 14);
        arcArrow(p, QRectF(4, 20, 56, 24), 200, 290, 3.6, QColor(70, 130, 205));
        break;
    }
    case Icon::PrevView: {
        const Iso s{QPointF(38, 22), 1.0};
        isoBox(p, s, 0, 0, -14, 14, 14, 14, kGrey);
        arcArrow(p, QRectF(6, 14, 34, 34), 60, 150, 4.0, QColor(70, 130, 205));
        break;
    }

    // --- Datei --------------------------------------------------------------
    case Icon::NewDoc:
        page(p, QRectF(12, 6, 38, 52));
        badgePlus(p, {46, 48}, 10);
        break;
    case Icon::OpenDoc: {
        QLinearGradient back(6, 12, 54, 52);
        back.setColorAt(0, QColor(238, 190, 70));
        back.setColorAt(1, QColor(206, 150, 30));
        p.setPen(QPen(QColor(130, 86, 10), kPen, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(back);
        p.drawPolygon(QPolygonF({{6, 14}, {24, 14}, {29, 20}, {54, 20}, {54, 52}, {6, 52}}));
        page(p, QRectF(14, 16, 32, 24));
        QLinearGradient front(10, 28, 54, 52);
        front.setColorAt(0, QColor(255, 222, 120));
        front.setColorAt(1, QColor(240, 180, 50));
        p.setPen(QPen(QColor(130, 86, 10), kPen, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(front);
        p.drawPolygon(QPolygonF({{6, 52}, {15, 28}, {60, 28}, {54, 52}}));
        break;
    }
    case Icon::Disk:
        floppy(p, QRectF(8, 8, 48, 48));
        break;
    case Icon::Save: {
        // G-Code speichern: Diskette mit Druckbahnen
        floppy(p, QRectF(8, 8, 48, 48), QColor(46, 128, 86));
        QFont f("Sans");
        f.setPixelSize(13);
        f.setBold(true);
        p.setFont(f);
        p.setPen(kInk);
        p.drawText(QRectF(14, 33, 36, 20), Qt::AlignCenter, "G1");
        break;
    }
    case Icon::SaveAll:
        floppy(p, QRectF(18, 4, 40, 40), QColor(46, 128, 86));
        floppy(p, QRectF(6, 18, 40, 40), QColor(46, 128, 86));
        break;
    case Icon::Export: {
        page(p, QRectF(8, 6, 36, 50));
        const Iso s{QPointF(24, 30), 0.7};
        isoBox(p, s, 0, 0, -8, 12, 12, 12, kBody, 1.2);
        arrow(p, {32, 44}, {60, 44}, 6);
        break;
    }
    case Icon::Settings:
        gear(p, {32, 32}, 26, 19, 9, QColor(110, 126, 150));
        break;
    case Icon::Measure: {
        // Messschieber-artiges Lineal
        p.save();
        p.translate(32, 32);
        p.rotate(-30);
        QLinearGradient g(0, -10, 0, 10);
        g.setColorAt(0, QColor(255, 226, 120));
        g.setColorAt(1, QColor(226, 176, 40));
        p.setPen(QPen(QColor(130, 96, 10), kPen));
        p.setBrush(g);
        p.drawRoundedRect(QRectF(-28, -9, 56, 18), 2, 2);
        p.setPen(QPen(kInk, 1.4));
        for (int i = 0; i < 11; ++i) {
            const double x = -24 + i * 4.8;
            p.drawLine(QPointF(x, -9), QPointF(x, i % 5 == 0 ? 0 : i % 2 ? -5 : -3));
        }
        p.restore();
        break;
    }
    case Icon::Update: {
        arcArrow(p, QRectF(10, 10, 44, 44), 100, 150, 5.0, kGreen);
        arcArrow(p, QRectF(10, 10, 44, 44), 280, 150, 5.0, kGreen);
        break;
    }
    case Icon::EndOfPart: {
        QLinearGradient g(8, 22, 8, 42);
        g.setColorAt(0, QColor(232, 92, 76));
        g.setColorAt(1, QColor(178, 40, 30));
        p.setPen(QPen(QColor(120, 24, 16), 1.4));
        p.setBrush(g);
        p.drawRoundedRect(QRectF(6, 22, 52, 20), 4, 4);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 230));
        p.drawRoundedRect(QRectF(13, 29.5, 38, 5), 2, 2);
        break;
    }
    case Icon::Close: {
        QLinearGradient g(6, 6, 6, 58);
        g.setColorAt(0, QColor(236, 96, 80));
        g.setColorAt(1, QColor(180, 38, 28));
        p.setPen(QPen(QColor(120, 24, 16), 1.4));
        p.setBrush(g);
        p.drawRoundedRect(QRectF(6, 6, 52, 52), 9, 9);
        p.setPen(QPen(Qt::white, 6.5, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(21, 21), QPointF(43, 43));
        p.drawLine(QPointF(43, 21), QPointF(21, 43));
        break;
    }
    case Icon::Thread: {
        // Gewindebolzen mit Gaengen, Bernstein-Pfeil fuer die Drehrichtung
        shadow(p, {30, 58}, 18, 5);
        isoCylinder(p, {30, 56}, 11, 40, kBody);
        for (int k = 0; k < 7; ++k) {
            const double y = 22 + k * 5.2;
            p.save();
            p.translate(30, y);
            p.rotate(-9);
            p.setPen(QPen(kInk, 1.7, Qt::SolidLine, Qt::RoundCap));
            p.setBrush(Qt::NoBrush);
            p.drawArc(QRectF(-11, -4.5, 22, 9), 185 * 16, 170 * 16);
            p.setPen(QPen(QColor(255, 255, 255, 170), 1.2, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(QRectF(-11, -3, 22, 9), 200 * 16, 100 * 16);
            p.restore();
        }
        arcArrow(p, QRectF(10, 6, 44, 16), 200, 150, 3.6);
        break;
    }
    case Icon::WorkPlane: {
        // Bernsteinfarbene Arbeitsebene im Abstand ueber einem Koerper
        const Iso s{QPointF(32, 26), 1.0};
        shadow(p, s(10, 10, -16) + QPointF(0, 4), 22, 7);
        isoBox(p, s, 0, 0, -16, 20, 20, 8, kGrey, 1.3);
        const QPolygonF pl = isoPlane(s, -8, -8, 36, 36, 6);
        p.setPen(QPen(kAmberDark, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        QColor fill = kAmber;
        fill.setAlpha(150);
        p.setBrush(fill);
        p.drawPolygon(pl);
        p.setPen(QPen(QColor(255, 255, 255, 190), 1.2));
        p.drawLine(s(-6, -6, 6), s(26, -6, 6));
        arrow(p, s(10, 10, -8), s(10, 10, 4), 4.0, kSketch);
        break;
    }
    case Icon::WorkAxis: {
        // Zylinder mit Arbeitsachse
        shadow(p, {32, 54}, 16, 5);
        isoCylinder(p, {32, 52}, 12, 30, kGrey, 1.3);
        p.setPen(QPen(kAmberDark, 4.4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(32, 6), QPointF(32, 60));
        p.setPen(QPen(kAmber, 2.6, Qt::DashDotLine, Qt::RoundCap));
        p.drawLine(QPointF(32, 6), QPointF(32, 60));
        dot(p, {32, 6}, 3.2);
        dot(p, {32, 60}, 3.2);
        break;
    }
    case Icon::PrintCheck: {
        // Koerper mit farbig markierten Problemstellen und gruenem Pruefhaken
        const Iso s{QPointF(26, 30), 1.0};
        shadow(p, s(10, 10, -16) + QPointF(0, 6), 24, 7);
        isoBox(p, s, 0, 0, -16, 20, 20, 14);                 // Sockel
        isoBox(p, s, 0, 0, -2, 20, 8, 14);                   // schmale Wand
        // Ueberhang/duenne Stelle: rechte Wandflaeche rot-orange
        drawFace(p, QPolygonF({s(20, 0, -2), s(20, 8, -2), s(20, 8, 12), s(20, 0, 12)}), QColor(236, 96, 60), 1.2);
        drawFace(p, QPolygonF({s(0, 8, -2), s(20, 8, -2), s(20, 8, 12), s(0, 8, 12)}), QColor(250, 196, 70), 1.2);
        QRadialGradient g(QPointF(46, 44), 14);
        g.setColorAt(0, QColor(120, 210, 140));
        g.setColorAt(1, kGreen);
        p.setPen(QPen(QColor(24, 96, 48), 1.4));
        p.setBrush(g);
        p.drawEllipse(QPointF(47, 45), 12, 12);
        checkMark(p, QPolygonF({{41, 45}, {45.5, 50}, {53, 40}}), 3.4, Qt::white);
        break;
    }
    case Icon::Calibrate: {
        // Temperaturturm: drei Bloecke von warm (unten) nach kuehl (oben), daneben ein Thermometer
        const Tone hot{QColor(255, 190, 170), QColor(236, 110, 84), QColor(190, 70, 50)};
        const Tone mid{QColor(255, 226, 160), QColor(240, 176, 64), QColor(200, 132, 30)};
        const Tone cool{QColor(190, 220, 255), QColor(110, 160, 228), QColor(70, 116, 188)};
        const Iso s{QPointF(24, 34), 1.0};
        shadow(p, s(8, 8, -20) + QPointF(0, 5), 18, 6);
        isoBox(p, s, 0, 0, -20, 16, 16, 11, hot, 1.2);
        isoBox(p, s, 0, 0, -9, 16, 16, 11, mid, 1.2);
        isoBox(p, s, 0, 0, 2, 16, 16, 11, cool, 1.2);
        // Thermometer
        p.setPen(QPen(kInk, 1.4));
        p.setBrush(QColor(250, 252, 255));
        p.drawRoundedRect(QRectF(48, 8, 8, 38), 4, 4);
        p.setBrush(kRed);
        p.drawEllipse(QPointF(52, 50), 6, 6);
        p.setPen(Qt::NoPen);
        p.drawRect(QRectF(50.5, 22, 3, 26));
        break;
    }
    case Icon::SdCard: {
        // SD-Karte mit abgeschraegter Ecke und Kontakten
        QPainterPath card;
        card.moveTo(16, 8); card.lineTo(44, 8); card.lineTo(52, 16); card.lineTo(52, 56); card.lineTo(16, 56); card.closeSubpath();
        QLinearGradient g(16, 8, 52, 56);
        g.setColorAt(0, QColor(80, 96, 120));
        g.setColorAt(1, QColor(40, 50, 66));
        p.setPen(QPen(kInk, 1.4));
        p.setBrush(g);
        p.drawPath(card);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(236, 196, 90));
        for (int i = 0; i < 5; ++i) p.drawRoundedRect(QRectF(20 + i * 6, 12, 4, 9), 1, 1);
        p.setBrush(QColor(255, 255, 255, 220));
        p.drawRoundedRect(QRectF(21, 32, 26, 16), 2, 2);
        p.setPen(QPen(kSketch, 2.2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(25, 37), QPointF(42, 37));
        p.drawLine(QPointF(25, 43), QPointF(36, 43));
        break;
    }
    case Icon::Assembly: {
        // Zwei Bauteile, ineinandergesteckt: Platte mit Bolzen
        const Iso s{QPointF(32, 30), 1.0};
        shadow(p, s(13, 13, -8) + QPointF(0, 6), 28, 9);
        isoBox(p, s, 0, 0, -8, 26, 26, 8, kGrey, 1.4);
        isoCylinder(p, s(13, 13, 0) + QPointF(0, 1), 6.5, 22, kAmberTone, 1.4);
        break;
    }
    case Icon::PlaceComp: {
        // Bauteil wird von oben in die Baugruppe gesetzt
        const Iso s{QPointF(32, 40), 1.0};
        shadow(p, s(10, 10, -6) + QPointF(0, 4), 24, 8);
        p.setPen(QPen(kSketch, 1.6, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(isoPlane(s, 0, 0, 20, 20, -6));
        isoBox(p, Iso{QPointF(32, 16), 1.0}, 0, 0, -10, 20, 20, 10, kAmberTone, 1.4);
        arrow(p, QPointF(52, 10), QPointF(52, 38), 5.0, kSketch);
        break;
    }
    case Icon::Mate: {
        // Zwei Bloecke, deren Flaechen aufeinander zu gefuehrt werden
        isoBox(p, Iso{QPointF(30, 38), 1.0}, 0, 0, -10, 22, 22, 10, kGrey, 1.4);
        isoBox(p, Iso{QPointF(30, 8), 1.0}, 0, 0, -10, 22, 22, 10, kAmberTone, 1.4);
        p.setPen(QPen(kSketch, 2.2, Qt::SolidLine, Qt::RoundCap));
        arrow(p, QPointF(54, 18), QPointF(54, 36), 4.5, kSketch);
        arrow(p, QPointF(8, 52), QPointF(8, 34), 4.5, kSketch);
        break;
    }
    case Icon::Library: {
        // Normteile: Zylinderschraube und Sechskantmutter
        const QColor steel(150, 160, 172), steelLight(205, 212, 222), steelDark(96, 106, 120);
        p.setPen(QPen(kInk, 1.4));
        QLinearGradient g(14, 0, 34, 0);
        g.setColorAt(0, steelDark);
        g.setColorAt(0.45, steelLight);
        g.setColorAt(1, steel);
        p.setBrush(g);
        p.drawRect(QRectF(19, 22, 10, 34));                 // Schaft
        for (int y = 26; y < 56; y += 4) p.drawLine(QPointF(19, y), QPointF(29, y + 2)); // Gewinde
        p.drawRoundedRect(QRectF(12, 8, 24, 15), 3, 3);     // Kopf
        p.setBrush(steelDark);
        p.drawRect(QRectF(20, 10, 8, 5));                   // Innensechskant
        QPolygonF hex;
        for (int i = 0; i < 6; ++i) {
            const double a = i * M_PI / 3.0 + M_PI / 6.0;
            hex << QPointF(47 + 13 * std::cos(a), 42 + 13 * std::sin(a));
        }
        QLinearGradient g2(34, 30, 60, 54);
        g2.setColorAt(0, QColor(245, 190, 90));
        g2.setColorAt(1, QColor(214, 140, 40));
        p.setBrush(g2);
        p.drawPolygon(hex);
        p.setBrush(QColor(255, 255, 255));
        p.drawEllipse(QPointF(47, 42), 5.5, 5.5);
        break;
    }
    case Icon::Bom: {
        // Stueckliste: Tabelle mit Positionsnummern
        p.setPen(QPen(kInk, 1.6));
        p.setBrush(Qt::white);
        p.drawRoundedRect(QRectF(10, 6, 44, 52), 3, 3);
        p.setBrush(QColor(47, 111, 191));
        p.drawRect(QRectF(10, 6, 44, 10));
        p.setPen(QPen(QColor(150, 160, 175), 1.2));
        for (int y = 26; y <= 50; y += 8) p.drawLine(QPointF(14, y), QPointF(50, y));
        p.drawLine(QPointF(22, 16), QPointF(22, 56));
        p.setPen(QPen(kInk, 2.0, Qt::SolidLine, Qt::RoundCap));
        for (int y = 22; y <= 46; y += 8) p.drawLine(QPointF(26, y), QPointF(26 + (y % 16 == 6 ? 20 : 14), y));
        break;
    }
    case Icon::Ground: {
        // Reissnagel: Bauteil fixiert
        const Iso s{QPointF(30, 34), 1.0};
        shadow(p, s(11, 11, -8) + QPointF(0, 5), 24, 8);
        isoBox(p, s, 0, 0, -8, 22, 22, 8, kGrey, 1.3);
        p.setPen(QPen(kInk, 2.4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(38, 30), QPointF(31, 44));
        p.setPen(QPen(QColor(150, 20, 20), 1.4));
        p.setBrush(QColor(214, 48, 40));
        p.drawEllipse(QRectF(34, 12, 16, 16));
        p.setBrush(QColor(255, 255, 255, 160));
        p.setPen(Qt::NoPen);
        p.drawEllipse(QRectF(38, 15, 5, 4));
        break;
    }
    case Icon::Drawing: {
        // Zeichnungsblatt mit Schriftfeld und zwei Ansichten
        shadow(p, {32, 58}, 22, 4);
        const QRectF sheet(10, 8, 44, 48);
        p.setPen(QPen(kInk, kPen));
        p.setBrush(QColor(252, 252, 250));
        p.drawRect(sheet);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(kInk, 1.0));
        p.drawRect(QRectF(13, 11, 38, 42));
        p.drawRect(QRectF(31, 44, 20, 9));
        p.drawLine(QPointF(31, 48.5), QPointF(51, 48.5));
        p.setPen(QPen(kSketch, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawRect(QRectF(17, 15, 14, 10));
        p.drawRect(QRectF(17, 30, 14, 8));
        p.drawRect(QRectF(35, 15, 10, 10));
        p.setPen(QPen(kAmberDark, 1.2, Qt::DashLine));
        p.drawLine(QPointF(24, 15), QPointF(24, 25));
        break;
    }
    case Icon::Variants: {
        // Drei gleiche Teile in den Groessen S, M, L, das mittlere aktiv
        shadow(p, {34, 58}, 28, 5);
        isoBox(p, Iso{QPointF(44, 12), 1.0}, 0, 0, -18, 18, 18, 18, kGrey, 1.4);
        isoBox(p, Iso{QPointF(30, 24), 1.0}, 0, 0, -14, 14, 14, 14, kAmberTone, 1.5);
        isoBox(p, Iso{QPointF(16, 37), 1.0}, 0, 0, -10, 10, 10, 10, kGrey, 1.4);
        break;
    }
    case Icon::Clearance: {
        // Bolzen ueber einer Bohrung, der bernsteinfarbene Ring zeigt das Spiel
        const Iso s{QPointF(32, 30), 1.0};
        shadow(p, s(13, 13, 0) + QPointF(0, 14), 28, 9);
        isoBox(p, s, 0, 0, -10, 26, 26, 10);
        const QPointF c = s(13, 13, 0);
        const QRectF e(c.x() - 10.5, c.y() - 6, 21, 12);
        QLinearGradient g(e.topLeft(), e.bottomLeft());
        g.setColorAt(0, QColor(40, 48, 60));
        g.setColorAt(1, QColor(110, 124, 146));
        p.setPen(QPen(kInk, kPen));
        p.setBrush(g);
        p.drawEllipse(e);
        p.setPen(QPen(kAmber, 2.4));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(e.adjusted(1.2, 0.8, -1.2, -0.8));
        isoCylinder(p, c + QPointF(0, -8), 7.5, 26, kGrey, 1.3);
        break;
    }
    case Icon::PrintSend: {
        // Drucker mit Funkwellen
        const Iso s{QPointF(26, 40), 1.0};
        bed(p, s, -4, -4, 26, 26);
        isoBox(p, s, 4, 4, 0, 14, 14, 10, kAmberTone);
        p.setPen(QPen(kSketch, 3.0, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        for (int i = 0; i < 3; ++i) p.drawArc(QRectF(40 - i * 6, 6 - i * 6 + 6, 12 + i * 12, 12 + i * 12), 0 * 16, 90 * 16);
        p.setPen(Qt::NoPen);
        p.setBrush(kSketch);
        p.drawEllipse(QPointF(46, 18), 3, 3);
        break;
    }
    case Icon::ColorChange: {
        // Zweifarbiger Stapel: unten hell, oben rot, dazu ein Wechselpfeil
        const Tone red{QColor(250, 170, 160), QColor(222, 86, 72), QColor(176, 52, 42)};
        const Iso s{QPointF(26, 36), 1.0};
        isoBox(p, s, 0, 0, -12, 18, 18, 4, kGrey, 1.1);
        isoBox(p, s, 0, 0, -7, 18, 18, 4, kGrey, 1.1);
        isoBox(p, s, 0, 0, -2, 18, 18, 4, red, 1.1);
        QRadialGradient g(QPointF(44, 18), 16);
        g.setColorAt(0, kAmberTone.top);
        g.setColorAt(1, kAmberTone.right);
        p.setPen(QPen(kAmberDark, 1.4));
        p.setBrush(g);
        p.drawEllipse(QPointF(46, 18), 13, 13);
        p.setPen(QPen(Qt::white, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(39, 11, 14, 14), 30 * 16, 240 * 16);
        p.setBrush(Qt::white);
        p.setPen(Qt::NoPen);
        p.drawPolygon(QPolygonF({QPointF(50.5, 8.5), QPointF(54.5, 15.5), QPointF(47, 15)}));
        break;
    }
    case Icon::Properties: {
        // Koerper auf einer Waage (Masse und Volumen)
        const Iso s{QPointF(32, 26), 1.25};
        shadow(p, {32, 58}, 24, 5);
        // Waage: Platte und Fuss
        p.setPen(QPen(kInk, kPen, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        QLinearGradient g(QPointF(0, 40), QPointF(0, 58));
        g.setColorAt(0, QColor(250, 252, 255));
        g.setColorAt(1, QColor(170, 182, 198));
        p.setBrush(g);
        p.drawRoundedRect(QRectF(8, 44, 48, 13), 3, 3);
        p.setBrush(QColor(40, 52, 70));
        p.drawRoundedRect(QRectF(20, 47, 24, 7), 1.5, 1.5);
        p.setPen(QPen(QColor(120, 230, 140), 1.6));
        p.drawLine(QPointF(24, 50.5), QPointF(40, 50.5));
        isoBox(p, s, -9, -9, 0, 18, 18, 15);
        break;
    }
    case Icon::Rib: {
        // Winkel aus Boden und Wand, dreieckige Rippe (bernstein) in der Ecke
        const Iso s{QPointF(26, 30), 1.0};
        shadow(p, s(16, 10, -14) + QPointF(0, 6), 28, 8);
        isoBox(p, s, 0, 0, -14, 6, 22, 34);                  // Wand
        // Rippe: Dreieck in der Mitte der Wand, Dicke 6
        const double y0 = 8, y1 = 14, z0 = -8, h = 18, l = 18;
        isoBox(p, s, 6, 0, -14, 30, 22, 6);                  // Boden
        drawFace(p, QPolygonF({s(6, y1, z0), s(6 + l, y1, z0), s(6, y1, z0 + h)}), kAmberTone.left, 1.4);
        drawFace(p, QPolygonF({s(6, y0, z0 + h), s(6, y1, z0 + h), s(6 + l, y1, z0), s(6 + l, y0, z0)}), kAmberTone.top, 1.4);
        break;
    }
    case Icon::Draft: {
        // Quader, dessen rechte Seite nach innen geneigt ist; Zugrichtung als Pfeil, Winkel als Bogen
        const Iso s{QPointF(28, 30), 1.0};
        shadow(p, s(12, 12, -14) + QPointF(0, 6), 26, 8);
        const double w = 24, d = 24, h = 26, k = 7;   // k: Rueckversatz oben
        drawFace(p, QPolygonF({s(0, d, -14), s(w, d, -14), s(w - k, d, -14 + h), s(0, d, -14 + h)}), kBody.left, kPen);
        drawFace(p, QPolygonF({s(w, 0, -14), s(w, d, -14), s(w - k, d, -14 + h), s(w - k, 0, -14 + h)}), kAmberTone.right, kPen);
        drawFace(p, QPolygonF({s(0, 0, -14 + h), s(w - k, 0, -14 + h), s(w - k, d, -14 + h), s(0, d, -14 + h)}), kBody.top, kPen);
        p.setPen(QPen(kInk, 1.0, Qt::DashLine));
        p.drawLine(s(w, d, -14), s(w, d, -14 + h));
        arrow(p, s(-2, -2, -4) + QPointF(-10, 6), s(-2, -2, -4) + QPointF(-10, -20), 4.5);
        break;
    }
    case Icon::Sweep: {
        // Rohr, das einem gebogenen Pfad folgt; Profilkreis am Anfang, Pfad gestrichelt
        QPainterPath path(QPointF(12, 58));
        path.lineTo(QPointF(12, 34));
        path.cubicTo(QPointF(12, 14), QPointF(26, 10), QPointF(56, 10));
        shadow(p, {34, 58}, 24, 5);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(kInk, 15, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
        p.drawPath(path);
        QLinearGradient g(QPointF(4, 0), QPointF(60, 64));
        g.setColorAt(0, kBody.top);
        g.setColorAt(1, kBody.right);
        p.setPen(QPen(QBrush(g), 12, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
        p.drawPath(path);
        p.setPen(QPen(kSketch, 1.8, Qt::DashLine));
        p.drawPath(path);
        // Profil am Anfang (Kreis, quer zum Pfad) und Ende
        p.setPen(QPen(kSketch, 2.2));
        p.setBrush(QColor(kSketchLight.red(), kSketchLight.green(), kSketchLight.blue(), 140));
        p.drawEllipse(QPointF(12, 58), 7.5, 3.0);
        p.setPen(QPen(kInk, kPen));
        p.setBrush(kBody.top);
        p.drawEllipse(QPointF(56, 10), 3.0, 7.0);
        break;
    }
    case Icon::Loft: {
        // Uebergang vom Quadrat (unten) zum Kreis (oben)
        const QPointF a(8, 46), b(32, 58), c(56, 46), d(32, 34);   // Quadrat isometrisch
        const QRectF top(19, 8, 26, 12);
        shadow(p, {32, 58}, 26, 6);
        QPainterPath body;
        body.moveTo(a);
        body.lineTo(b);
        body.lineTo(c);
        body.lineTo(top.right(), top.center().y());
        body.arcTo(top, 0, -180);
        body.closeSubpath();
        QLinearGradient g(QPointF(8, 0), QPointF(56, 0));
        g.setColorAt(0, kBody.left);
        g.setColorAt(0.4, kBody.top);
        g.setColorAt(1, kBody.right);
        p.setPen(QPen(kInk, kPen, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(g);
        p.drawPath(body);
        p.setPen(QPen(kInk, 1.0, Qt::SolidLine));
        p.drawLine(b, QPointF(top.center().x(), top.bottom()));
        p.setPen(QPen(kSketch, 2.2));
        p.setBrush(QColor(kSketchLight.red(), kSketchLight.green(), kSketchLight.blue(), 150));
        p.drawEllipse(top);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(kSketch, 2.2, Qt::DashLine));
        p.drawLine(a, d);
        p.drawLine(d, c);
        p.setPen(QPen(kSketch, 2.2));
        p.drawLine(a, b);
        p.drawLine(b, c);
        break;
    }
    case Icon::Text: {
        // Grosses "A" als Skizzenumriss mit Einfuegepunkt unten links
        QPainterPath a;
        a.moveTo(8, 54); a.lineTo(27, 8); a.lineTo(37, 8); a.lineTo(56, 54); a.lineTo(46, 54);
        a.lineTo(41.5, 42); a.lineTo(22.5, 42); a.lineTo(18, 54); a.closeSubpath();
        a.moveTo(26, 33); a.lineTo(38, 33); a.lineTo(32, 17); a.closeSubpath();
        p.setPen(QPen(kSketch, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(QColor(kSketchLight.red(), kSketchLight.green(), kSketchLight.blue(), 60));
        p.drawPath(a);
        p.setPen(QPen(kConstr, 1.3, Qt::DashLine));
        p.drawLine(QPointF(4, 58), QPointF(60, 58));
        vertex(p, {8, 58}, 3.0);
        break;
    }
    case Icon::Emboss: {
        // Platte mit erhabenem Buchstaben "T" (bernstein) obenauf
        const Iso s{QPointF(30, 30), 1.0};
        shadow(p, s(14, 14, -8) + QPointF(0, 5), 28, 9);
        isoBox(p, s, -2, -2, -8, 32, 32, 7);
        isoBox(p, s, 2, 3, -1, 24, 7, 8, kAmberTone, 1.4);
        isoBox(p, s, 11, 10, -1, 7, 16, 8, kAmberTone, 1.4);
        break;
    }
    case Icon::Spline: {
        QPainterPath path(QPointF(8, 48));
        path.cubicTo(QPointF(16, 6), QPointF(30, 12), QPointF(34, 32));
        path.cubicTo(QPointF(38, 52), QPointF(52, 56), QPointF(57, 16));
        sketchPen(p);
        p.drawPath(path);
        for (const QPointF& q : {QPointF(8, 48), QPointF(22, 18), QPointF(34, 32), QPointF(48, 46), QPointF(57, 16)}) vertex(p, q, 2.8);
        break;
    }
    case Icon::Ellipse:
        sketchPen(p);
        p.drawEllipse(QPointF(32, 32), 25, 14);
        p.setPen(QPen(kConstr, 1.4, Qt::DashLine));
        p.drawLine(QPointF(32, 32), QPointF(57, 32));
        p.drawLine(QPointF(32, 32), QPointF(32, 18));
        vertex(p, {32, 32}, 2.4);
        dot(p, {57, 32}, 3.0);
        break;
    case Icon::Trim:
        sketchPen(p);
        p.drawLine(QPointF(20, 6), QPointF(20, 58));
        p.drawLine(QPointF(44, 6), QPointF(44, 58));
        p.drawLine(QPointF(6, 32), QPointF(20, 32));
        p.setPen(QPen(kRed, 2.4, Qt::DashLine, Qt::RoundCap));
        p.drawLine(QPointF(20, 32), QPointF(44, 32));
        p.drawLine(QPointF(44, 32), QPointF(58, 32));
        cross(p, {32, 32}, 6, 3.2, kRed);
        break;
    case Icon::Extend:
        sketchPen(p);
        p.drawLine(QPointF(52, 6), QPointF(52, 58));
        p.drawLine(QPointF(8, 32), QPointF(28, 32));
        p.setPen(QPen(kAmber, 2.6, Qt::DashLine, Qt::RoundCap));
        p.drawLine(QPointF(28, 32), QPointF(50, 32));
        arrow(p, {30, 44}, {48, 44}, 4.5);
        vertex(p, {8, 32});
        dot(p, {52, 32}, 3.0);
        break;
    case Icon::Offset: {
        sketchPen(p);
        QPainterPath a(QPointF(8, 56));
        a.lineTo(8, 30);
        a.arcTo(QRectF(8, 14, 32, 32), 180, -90);
        a.lineTo(56, 14);
        p.drawPath(a);
        p.setPen(QPen(kAmber, 2.6, Qt::SolidLine, Qt::RoundCap));
        QPainterPath b(QPointF(20, 56));
        b.lineTo(20, 30);
        b.arcTo(QRectF(20, 26, 8, 8), 180, -90);
        b.lineTo(56, 26);
        p.drawPath(b);
        p.setPen(QPen(kInk, 1.0));
        p.drawLine(QPointF(8, 44), QPointF(20, 44));
        break;
    }
    case Icon::SketchMirror: {
        p.setPen(QPen(kConstr, 1.6, Qt::DashDotLine));
        p.drawLine(QPointF(32, 4), QPointF(32, 60));
        sketchPen(p);
        const QPolygonF tri({{26, 14}, {26, 50}, {8, 46}});
        p.drawPolygon(tri);
        sketchPen(p, 2.4, Qt::SolidLine, kAmber);
        p.drawPolygon(QPolygonF({{38, 14}, {38, 50}, {56, 46}}));
        for (const QPointF& q : tri) vertex(p, q, 2.4);
        break;
    }
    case Icon::SketchRectPattern:
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 2; ++j) {
                sketchPen(p, 2.2, Qt::SolidLine, i == 0 && j == 0 ? kSketch : kAmber);
                p.drawRect(QRectF(6 + i * 19, 14 + j * 21, 13, 13));
            }
        vertex(p, {6, 14}, 2.4);
        break;
    case Icon::SketchCircPattern:
        p.setPen(QPen(kConstr, 1.2, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(32, 32), 20, 20);
        for (int k = 0; k < 6; ++k) {
            const QPointF c(32 + 20 * std::cos(k * M_PI / 3 - M_PI / 2), 32 + 20 * std::sin(k * M_PI / 3 - M_PI / 2));
            sketchPen(p, 2.2, Qt::SolidLine, k == 0 ? kSketch : kAmber);
            p.drawEllipse(c, 6, 6);
        }
        vertex(p, {32, 32}, 2.6);
        break;
    case Icon::Undo:
    case Icon::Redo: {
        p.save();
        if (kind == Icon::Redo) {
            p.translate(64, 0);
            p.scale(-1, 1);
        }
        const QColor c(70, 130, 205);
        QPainterPath path;
        path.moveTo(22, 18);
        path.lineTo(36, 18);
        path.arcTo(QRectF(20, 18, 34, 34), 90, -180);
        path.lineTo(18, 52);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(kInk, 10, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
        p.drawPath(path);
        p.setPen(QPen(c, 7, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
        p.drawPath(path);
        p.setPen(QPen(kInk, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(c);
        p.drawPolygon(QPolygonF({{6, 18}, {24, 5}, {24, 31}}));
        p.restore();
        break;
    }
    }
}

QIcon render(const std::function<void(QPainter&)>& draw)
{
    QIcon icon;
    for (int size : {16, 20, 24, 32, 48, 64, 96, 128}) {
        QPixmap pm(size, size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::TextAntialiasing);
        p.scale(size / 64.0, size / 64.0);
        // Kleine Groessen: Umrisse etwas kraeftiger, damit sie nicht verschwimmen
        kPen = size <= 24 ? 2.2 : 1.6;
        kBold = size <= 24 ? 1.5 : size <= 32 ? 1.3 : 1.0;
        draw(p);
        p.end();
        icon.addPixmap(pm);
    }
    kPen = 1.6;
    kBold = 1.0;
    return icon;
}

} // namespace

QIcon makeIcon(Icon kind)
{
    // Kompakte Koerper etwas groesser, damit alle Symbole den Rahmen aehnlich fuellen
    double zoom = 1.0;
    switch (kind) {
    case Icon::Extrude: case Icon::Hole: case Icon::Fillet: case Icon::Chamfer: case Icon::Shell:
    case Icon::Shaded: case Icon::Edges: case Icon::Wire: case Icon::Slice:
        zoom = 1.12;
        break;
    default:
        break;
    }
    return render([kind, zoom](QPainter& p) {
        p.translate(32, 32);
        p.scale(zoom, zoom);
        p.translate(-32, -32);
        paint(kind, p);
    });
}

QIcon modifierIcon(const QColor& c)
{
    return render([c](QPainter& p) {
        const Iso s{QPointF(32, 14), 1.0};
        QColor top = c.lighter(150), left = c, right = c.darker(125);
        top.setAlpha(150); left.setAlpha(150); right.setAlpha(150);
        const double w = 24, h = 26;
        // gestrichelter, durchscheinender Quader
        auto face = [&](const QPolygonF& q, const QColor& col) {
            p.setPen(QPen(c.darker(140), 1.6, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(col);
            p.drawPolygon(q);
        };
        face(QPolygonF({s(0, w, -h), s(w, w, -h), s(w, w, 0), s(0, w, 0)}), left);
        face(QPolygonF({s(w, 0, -h), s(w, w, -h), s(w, w, 0), s(w, 0, 0)}), right);
        face(isoPlane(s, 0, 0, w, w, 0), top);
    });
}

QIcon textIcon(const QString& text)
{
    return render([text](QPainter& p) {
        glyphTile(p);
        QFont f("Sans");
        f.setPixelSize(text.size() > 2 ? 17 : 26);
        f.setBold(true);
        p.setFont(f);
        p.setPen(kSketch.darker(110));
        p.drawText(QRectF(5, 5, 54, 54), Qt::AlignCenter, text);
    });
}

QIcon opIcon(fw::BooleanOp op)
{
    return render([op](QPainter& p) {
        QPainterPath r1, r2;
        r1.addEllipse(QRectF(8, 14, 30, 30));
        r2.addEllipse(QRectF(26, 20, 30, 30));
        QLinearGradient g(8, 14, 56, 50);
        g.setColorAt(0, kBody.top);
        g.setColorAt(1, kBody.right);
        const QPainterPath shape = op == fw::BooleanOp::Join ? r1.united(r2)
                                 : op == fw::BooleanOp::Cut ? r1.subtracted(r2) : r1.intersected(r2);
        p.setPen(QPen(kInk, 1.0, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawPath(r1);
        p.drawPath(r2);
        p.setPen(QPen(kInk, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(g);
        p.drawPath(shape);
    });
}

QIcon directionIcon(int kind)
{
    return render([kind](QPainter& p) {
        // Skizzierebene als Linie, Koerper darueber/darunter/beidseitig, Pfeil
        const double top = kind == 0 ? 10 : kind == 1 ? 32 : 18;
        QLinearGradient g(14, top, 50, top + 22);
        g.setColorAt(0, kBody.top);
        g.setColorAt(1, kBody.right);
        p.setPen(QPen(kInk, 2.0));
        p.setBrush(g);
        p.drawRect(QRectF(16, top, 32, 22));
        p.setPen(QPen(kSketch, 3.2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(6, 32), QPointF(58, 32));
        if (kind == 0) arrow(p, {54, 30}, {54, 8}, 4);
        else if (kind == 1) arrow(p, {54, 34}, {54, 56}, 4);
        else { arrow(p, {54, 32}, {54, 12}, 4); arrow(p, {54, 32}, {54, 52}, 4); }
    });
}

QIcon holeTypeIcon(int kind)
{
    return render([kind](QPainter& p) {
        // Querschnitt: Material mit Bohrung
        QPolygonF hole;
        if (kind == 0) hole = QPolygonF({{26, 8}, {38, 8}, {38, 46}, {32, 53}, {26, 46}});
        else if (kind == 1) hole = QPolygonF({{18, 8}, {46, 8}, {46, 20}, {38, 20}, {38, 46}, {32, 53}, {26, 46}, {26, 20}, {18, 20}});
        else if (kind == 2) hole = QPolygonF({{16, 8}, {48, 8}, {38, 20}, {38, 46}, {32, 53}, {26, 46}, {26, 20}});
        else hole = QPolygonF({{20, 8}, {44, 8}, {44, 17}, {38, 17}, {38, 46}, {32, 53}, {26, 46}, {26, 17}, {20, 17}});
        QPainterPath mat;
        mat.addRect(QRectF(6, 8, 52, 50));
        QPainterPath h;
        h.addPolygon(hole);
        h.closeSubpath();
        QLinearGradient g(6, 8, 58, 58);
        g.setColorAt(0, kBody.top);
        g.setColorAt(1, kBody.left);
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawPath(mat.subtracted(h));
        // Schraffur
        p.save();
        p.setClipPath(mat.subtracted(h));
        p.setPen(QPen(QColor(110, 136, 172), 1.0));
        for (int i = -60; i < 70; i += 7) p.drawLine(QPointF(i, 64), QPointF(i + 56, 8));
        p.restore();
        p.setPen(QPen(kInk, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPath(mat.subtracted(h));
        p.setPen(QPen(kAmber, 1.4, Qt::DashDotLine));
        p.drawLine(QPointF(32, 2), QPointF(32, 60));
        if (kind == 3) {
            // Sechskant-Symbol (Muttertasche)
            QPolygonF hex;
            for (int i = 0; i < 6; ++i) {
                const double a = i * M_PI / 3.0;
                hex << QPointF(50 + 9 * std::cos(a), 50 + 9 * std::sin(a));
            }
            p.setPen(QPen(kInk, 1.6));
            p.setBrush(QColor(255, 255, 255, 230));
            p.drawPolygon(hex);
        }
    });
}
