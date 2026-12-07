#include "app/SketchCanvas.h"

#include <QDialog>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QToolButton>
#include <QLineEdit>
#include <QMessageBox>

#include "app/PropertyPanel.h"
#include "core/Expression.h"
#include "core/SketchOps.h"
#include "core/SketchText.h"
#include <QCheckBox>
#include <QComboBox>
#include <QFontComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QSpinBox>
#include <QKeyEvent>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <map>

using namespace fw;

namespace {

const QColor kUnderColor(31, 95, 191);    // noch nicht voll bestimmt
const QColor kFullColor(25, 25, 30);      // voll bestimmt
const QColor kConstructionColor(230, 130, 30);
const QColor kSelectColor(220, 40, 40);
const QColor kHoverColor(60, 170, 250);
const QColor kDimColor(30, 110, 60);

double distToSegment(const QPointF& p, const QPointF& a, const QPointF& b)
{
    const QPointF ab = b - a;
    const double len2 = ab.x() * ab.x() + ab.y() * ab.y();
    double t = len2 > 0 ? ((p - a).x() * ab.x() + (p - a).y() * ab.y()) / len2 : 0;
    t = std::clamp(t, 0.0, 1.0);
    const QPointF q = a + ab * t;
    return std::hypot(p.x() - q.x(), p.y() - q.y());
}

double angleOf(const SkPoint& c, const SkPoint& p) { return std::atan2(p.y - c.y, p.x - c.x); }

QString fmt(double v)
{
    QString s = QString::number(v, 'f', 3);
    while (s.contains('.') && (s.endsWith('0') || s.endsWith('.'))) s.chop(1);
    return s;
}

bool isRoundEntity(const SkEntity& e) { return e.type == SkType::Circle || e.type == SkType::Arc; }

QString glyph(ConType t)
{
    switch (t) {
    case ConType::Horizontal: return "H";
    case ConType::Vertical: return "V";
    case ConType::Parallel: return QString::fromUtf8("∥");
    case ConType::Perpendicular: return QString::fromUtf8("⊥");
    case ConType::Equal: return "=";
    case ConType::Tangent: return "T";
    case ConType::Fix: return "F";
    case ConType::Midpoint: return "M";
    case ConType::PointOnEntity: return QString::fromUtf8("•");
    default: return {};
    }
}

} // namespace

namespace {

// Anzahl und Abstaende fuer Skizzenmuster
bool patternDialog(QWidget* parent, bool circular, int& n1, double& s1, int& n2, double& s2, double& angle)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(circular ? QString::fromUtf8("Rundes Muster") : QString::fromUtf8("Rechteckiges Muster"));
    auto* form = new QFormLayout(&dlg);
    auto spin = [&](int v) { auto* b = new QSpinBox; b->setRange(1, 500); b->setValue(v); return b; };
    auto dbl = [&](double v, const QString& suffix, double lo, double hi) {
        auto* b = new QDoubleSpinBox; b->setRange(lo, hi); b->setDecimals(3); b->setValue(v); b->setSuffix(suffix); return b;
    };
    QSpinBox *c1 = spin(n1), *c2 = spin(n2);
    QDoubleSpinBox *d1 = dbl(s1, " mm", -10000, 10000), *d2 = dbl(s2, " mm", -10000, 10000);
    QDoubleSpinBox* ang = dbl(angle, QString::fromUtf8(" °"), 1, 360);
    if (circular) {
        c1->setMinimum(2);
        form->addRow("Anzahl", c1);
        form->addRow("Winkel", ang);
        form->addRow(new QLabel(QString::fromUtf8("360° = gleichmäßig rundum")));
    } else {
        form->addRow("Anzahl in X", c1);
        form->addRow("Abstand in X", d1);
        form->addRow("Anzahl in Y", c2);
        form->addRow("Abstand in Y", d2);
    }
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(bb);
    if (dlg.exec() != QDialog::Accepted) return false;
    n1 = c1->value(); n2 = c2->value(); s1 = d1->value(); s2 = d2->value(); angle = ang->value();
    return true;
}

// Textformat wie in Inventor: Text, Schrift, Hoehe, Drehung, Stil, Ausrichtung (mit Vorschau)
bool textDialog(QWidget* parent, SkEntity& e, const std::function<void(const SkEntity&)>& preview)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(QString::fromUtf8("Textformat"));
    auto* form = new QFormLayout(&dlg);
    auto* text = new QLineEdit(QString::fromStdString(e.text));
    text->setMinimumWidth(280);
    auto* font = new QFontComboBox;
    font->setCurrentFont(QFont(QString::fromStdString(e.font.empty() ? std::string("Arial") : e.font)));
    auto* height = new QDoubleSpinBox;
    height->setRange(0.5, 1000); height->setDecimals(2); height->setSuffix(" mm"); height->setValue(e.r);
    height->setToolTip(QString::fromUtf8("Höhe der Großbuchstaben. Für den Druck mit 0,4-mm-Düse mindestens 4 mm."));
    auto* angle = new QDoubleSpinBox;
    angle->setRange(-360, 360); angle->setDecimals(1); angle->setSuffix(QString::fromUtf8(" °")); angle->setValue(e.angle);
    auto* bold = new QCheckBox("Fett");
    bold->setChecked(e.style & SkBold);
    auto* italic = new QCheckBox("Kursiv");
    italic->setChecked(e.style & SkItalic);
    auto* styleRow = new QWidget;
    auto* sl = new QHBoxLayout(styleRow);
    sl->setContentsMargins(0, 0, 0, 0);
    sl->addWidget(bold); sl->addWidget(italic); sl->addStretch();
    auto* align = new QComboBox;
    align->addItems({"Links", "Mittig", "Rechts"});
    align->setCurrentIndex(std::clamp(e.align, 0, 2));
    form->addRow("Text", text);
    form->addRow("Schrift", font);
    form->addRow(QString::fromUtf8("Höhe"), height);
    form->addRow("Drehung", angle);
    form->addRow("Stil", styleRow);
    form->addRow(QString::fromUtf8("Ausrichtung"), align);
    auto* hint = new QLabel(QString::fromUtf8("Erhaben oder vertieft wird der Text mit „Prägen“ im Bauteil."));
    hint->setStyleSheet("color: gray");
    form->addRow(hint);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(bb);
    const SkEntity original = e;
    auto read = [&]() {
        SkEntity n = e;
        n.text = text->text().toStdString();
        n.font = font->currentFont().family().toStdString();
        n.r = height->value();
        n.angle = angle->value();
        n.style = (bold->isChecked() ? SkBold : 0) | (italic->isChecked() ? SkItalic : 0);
        n.align = align->currentIndex();
        return n;
    };
    auto live = [&]() { if (preview) preview(read()); };
    QObject::connect(text, &QLineEdit::textChanged, &dlg, live);
    QObject::connect(font, &QFontComboBox::currentFontChanged, &dlg, live);
    QObject::connect(height, &QDoubleSpinBox::valueChanged, &dlg, live);
    QObject::connect(angle, &QDoubleSpinBox::valueChanged, &dlg, live);
    QObject::connect(bold, &QCheckBox::toggled, &dlg, live);
    QObject::connect(italic, &QCheckBox::toggled, &dlg, live);
    QObject::connect(align, &QComboBox::currentIndexChanged, &dlg, live);
    text->selectAll();
    text->setFocus();
    if (dlg.exec() != QDialog::Accepted || text->text().trimmed().isEmpty()) {
        if (preview) preview(original);
        return false;
    }
    e = read();
    return true;
}

// Umriss eines Textes als Rechteck (fuer Rahmenauswahl und Anzeige der Auswahl)
std::vector<std::pair<double, double>> textBox(const SketchGeometry& g, const SkEntity& e)
{
    double b[4];
    if (!textBounds(g, e, b)) return {};
    return {{b[0], b[1]}, {b[2], b[1]}, {b[2], b[3]}, {b[0], b[3]}, {b[0], b[1]}};
}

double distToPolyline(const QPointF& screen, const std::vector<std::pair<double, double>>& poly,
                      const std::function<QPointF(double, double)>& toScreen)
{
    double d = 1e9;
    for (size_t k = 1; k < poly.size(); ++k)
        d = std::min(d, distToSegment(screen, toScreen(poly[k - 1].first, poly[k - 1].second), toScreen(poly[k].first, poly[k].second)));
    return d;
}

} // namespace

SketchCanvas::SketchCanvas(QWidget* parent) : QWidget(parent)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(400, 300);
    setAutoFillBackground(false);
}

void SketchCanvas::begin(const Sketch& sketch)
{
    m_geo = sketch.geometry();
    m_tool = sketch.isEmpty() ? Tool::Line : Tool::Select;
    cancelOperation();
    m_selected = {};
    m_multi.clear();
    m_lastSolve = m_geo.solve();
    fit();
    QTimer::singleShot(0, this, [this] { fit(); }); // nach dem Layout nochmals einpassen
    updateStatus();
    emit toolChanged();
}

void SketchCanvas::setTool(Tool t)
{
    cancelOperation();
    m_tool = t;
    m_selected = {};
    if (t != Tool::Select && !isCopyTool()) m_multi.clear();
    m_copyStep2 = isCopyTool() && !m_multi.empty();
    if (m_copyStep2 && t == Tool::RectPattern) QTimer::singleShot(0, this, [this] { if (m_copyStep2 && m_tool == Tool::RectPattern) { copyStep({}); update(); } });
    m_dyn.clear();
    updateDynFields();
    updateStatus();
    emit toolChanged();
    update();
}

void SketchCanvas::cancelOperation()
{
    m_pending.clear();
    m_rectDirSet = false;
    m_picked.clear();
    m_dragPoint = -1;
    m_dragLabel = -1;
    m_offsetEntity = -1;
    m_banding = false;
    m_copyStep2 = false;
    m_dyn.clear();
    updateDynFields();
}

// --- Koordinaten ------------------------------------------------------------------

QPointF SketchCanvas::toScreen(double x, double y) const
{
    return {(x - m_center.x()) * m_scale + width() / 2.0, height() / 2.0 - (y - m_center.y()) * m_scale};
}

QPointF SketchCanvas::toSketch(const QPointF& s) const
{
    return {(s.x() - width() / 2.0) / m_scale + m_center.x(), (height() / 2.0 - s.y()) / m_scale + m_center.y()};
}

void SketchCanvas::fit()
{
    double x0 = -10, y0 = -10, x1 = 10, y1 = 10;
    bool any = false;
    for (const auto& e : m_geo.entities) {
        auto grow = [&](double x, double y) {
            if (!any) { x0 = x1 = x; y0 = y1 = y; any = true; }
            x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
        };
        for (int p : {e.p0, e.p1, e.p2})
            if (p >= 0) grow(m_geo.points[p].x, m_geo.points[p].y);
        if (e.type == SkType::Circle) {
            const auto& c = m_geo.points[e.p0];
            grow(c.x - e.r, c.y - e.r);
            grow(c.x + e.r, c.y + e.r);
        }
        if (e.type == SkType::Text)
            for (const auto& [x, y] : textBox(m_geo, e)) grow(x, y);
    }
    for (const auto& c : m_geo.constraints) {
        if (!isDimension(c.type) || !any) continue;
        const QPointF a = constraintAnchor(c);
        x0 = std::min(x0, a.x() + c.labelX); x1 = std::max(x1, a.x() + c.labelX);
        y0 = std::min(y0, a.y() + c.labelY); y1 = std::max(y1, a.y() + c.labelY);
    }
    for (const auto& r : m_reference)
        for (const QPointF& q : r.pts) {
            if (!any) { x0 = x1 = q.x(); y0 = y1 = q.y(); any = true; }
            x0 = std::min(x0, q.x()); x1 = std::max(x1, q.x()); y0 = std::min(y0, q.y()); y1 = std::max(y1, q.y());
        }
    if (any) { x0 = std::min(x0, 0.0); y0 = std::min(y0, 0.0); x1 = std::max(x1, 0.0); y1 = std::max(y1, 0.0); }
    const double w = std::max(x1 - x0, 1.0), h = std::max(y1 - y0, 1.0);
    m_center = {(x0 + x1) / 2, (y0 + y1) / 2};
    if (width() > 50 && height() > 50)
        m_scale = std::min((width() - 100) / w, (height() - 100) / h);
    m_scale = std::clamp(m_scale, 0.05, 2000.0);
    update();
}

void SketchCanvas::resizeEvent(QResizeEvent*) { update(); }

// --- Treffertest ----------------------------------------------------------------------

int SketchCanvas::pointAt(const QPointF& screen) const
{
    int best = -1;
    double bestD = 7.0;
    for (size_t i = 0; i < m_geo.points.size(); ++i) {
        const QPointF s = toScreen(m_geo.points[i].x, m_geo.points[i].y);
        const double d = std::hypot(s.x() - screen.x(), s.y() - screen.y());
        if (d < bestD) { bestD = d; best = static_cast<int>(i); }
    }
    return best;
}

SketchCanvas::Hit SketchCanvas::hitTest(const QPointF& screen, bool pointsFirst) const
{
    if (pointsFirst) {
        const int p = pointAt(screen);
        if (p >= 0) return {Hit::Point, p};
    }
    for (size_t i = 0; i < m_geo.constraints.size(); ++i)
        if (isDimension(m_geo.constraints[i].type) && dimensionTextRect(static_cast<int>(i)).adjusted(-3, -3, 3, 3).contains(screen))
            return {Hit::Constraint, static_cast<int>(i)};

    int best = -1;
    double bestD = 6.0;
    for (size_t i = 0; i < m_geo.entities.size(); ++i) {
        const auto& e = m_geo.entities[i];
        const auto& P = m_geo.points;
        double d = 1e9;
        if (e.type == SkType::Line) {
            d = distToSegment(screen, toScreen(P[e.p0].x, P[e.p0].y), toScreen(P[e.p1].x, P[e.p1].y));
        } else if (e.type == SkType::Text) {
            // Innerhalb des Textrahmens zaehlt als Treffer
            const auto box = textBox(m_geo, e);
            if (box.size() == 5) {
                const QRectF r = QRectF(toScreen(box[0].first, box[0].second), toScreen(box[2].first, box[2].second)).normalized();
                if (r.adjusted(-3, -3, 3, 3).contains(screen)) d = 3.0;
            }
        } else if (e.type == SkType::Ellipse || e.type == SkType::Spline) {
            d = distToPolyline(screen, entityPolyline(m_geo, static_cast<int>(i), 96), [this](double x, double y) { return toScreen(x, y); });
        } else {
            const QPointF c = toScreen(P[e.p0].x, P[e.p0].y);
            const double r = m_geo.radius(static_cast<int>(i)) * m_scale;
            d = std::abs(std::hypot(screen.x() - c.x(), screen.y() - c.y()) - r);
            if (e.type == SkType::Arc) {
                const QPointF sp = toSketch(screen);
                const double a = std::atan2(sp.y() - P[e.p0].y, sp.x() - P[e.p0].x);
                double a0 = angleOf(P[e.p0], P[e.p1]), a1 = angleOf(P[e.p0], P[e.p2]);
                auto norm = [](double v) { while (v < 0) v += 2 * M_PI; while (v >= 2 * M_PI) v -= 2 * M_PI; return v; };
                if (norm(a - a0) > norm(a1 - a0)) d = 1e9;
            }
        }
        if (d < bestD) { bestD = d; best = static_cast<int>(i); }
    }
    if (best >= 0) return {Hit::Entity, best};
    if (!pointsFirst) {
        const int p = pointAt(screen);
        if (p >= 0) return {Hit::Point, p};
    }
    return {};
}

int SketchCanvas::pickOrCreatePoint(const QPointF& screen)
{
    const int existing = pointAt(screen);
    if (existing >= 0) return existing;
    const QPointF s = toSketch(screen);
    const int p = m_geo.addPoint(s.x(), s.y());
    // Auf vorhandener Geometrie abgesetzt -> "Punkt auf Objekt"
    const Hit h = hitTest(screen, false);
    if (h.kind == Hit::Entity && isConstrainable(m_geo.entities[static_cast<size_t>(h.index)])) {
        SkConstraint c{ConType::PointOnEntity, p, h.index};
        if (m_geo.canAdd(c)) m_geo.addConstraint(c);
    }
    return p;
}

// --- Abhaengigkeiten -------------------------------------------------------------------

void SketchCanvas::addAutoHV(int line)
{
    const auto& e = m_geo.entities[static_cast<size_t>(line)];
    const auto& a = m_geo.points[e.p0];
    const auto& b = m_geo.points[e.p1];
    const double dx = std::abs(b.x - a.x), dy = std::abs(b.y - a.y);
    const double tol = std::tan(4.0 * M_PI / 180.0);
    SkConstraint c;
    if (dy <= dx * tol) c = {ConType::Horizontal, line};
    else if (dx <= dy * tol) c = {ConType::Vertical, line};
    else return;
    if (m_geo.canAdd(c)) m_geo.addConstraint(c);
}

bool SketchCanvas::evaluate(const QString& text, double& value, QString& error) const
{
    // Bemassungen dieser Skizze zuerst (aktuelle Werte), dann Parameter des Bauteils
    const fw::ParamLookup lookup = [this](const std::string& n, double& v) {
        for (const auto& c : m_geo.constraints)
            if (c.driving && c.ref.param == n) { v = std::abs(c.value); return true; }
        return m_docLookup && m_docLookup(n, v);
    };
    try {
        value = fw::evaluate(text.toStdString(), lookup);
        return true;
    } catch (const std::exception& e) {
        error = QString::fromUtf8(e.what());
        return false;
    }
}

void SketchCanvas::nameDimension(SkConstraint& c)
{
    if (!isDimension(c.type) || !c.ref.param.empty()) return;
    // Naechste Nummer, die weder im Bauteil noch in dieser Skizze vergeben ist
    int next = m_nextParam;
    for (const auto& o : m_geo.constraints) {
        const auto& n = o.ref.param;
        if (n.size() > 1 && n[0] == 'd' && n.find_first_not_of("0123456789", 1) == std::string::npos)
            next = std::max(next, std::stoi(n.substr(1)) + 1);
    }
    c.ref.param = "d" + std::to_string(next);
}

bool SketchCanvas::tryAdd(SkConstraint c, bool allowDriven)
{
    nameDimension(c);
    if (m_geo.canAdd(c)) {
        m_geo.addConstraint(c);
        resolve();
        if (m_lastSolve.status != SolveStatus::Ok) {
            m_geo.constraints.pop_back();
            resolve();
            m_message = QString::fromUtf8("Abhängigkeit lässt sich nicht erfüllen und wurde nicht eingefügt.");
            updateStatus();
            return false;
        }
        return true;
    }
    if (allowDriven) {
        const auto answer = QMessageBox::question(this, QString::fromUtf8("Bemaßung"),
            QString::fromUtf8("Diese Bemaßung würde die Skizze überbestimmen.\n"
                              "Soll sie als getriebene Bemaßung (nur zur Anzeige) eingefügt werden?"));
        if (answer == QMessageBox::Yes) {
            c.driving = false;
            c.value = m_geo.measure(c);
            m_geo.addConstraint(c);
            update();
            return true;
        }
        return false;
    }
    m_message = QString::fromUtf8("Nicht möglich: Diese Abhängigkeit würde die Skizze überbestimmen.");
    updateStatus();
    return false;
}

void SketchCanvas::resolve()
{
    m_lastSolve = m_geo.solve();
    updateStatus();
    update();
}

void SketchCanvas::handleConstraintTool(const Hit& h)
{
    if (h.kind == Hit::None || h.kind == Hit::Constraint) return;
    if (h.kind == Hit::Entity && !isConstrainable(m_geo.entities[static_cast<size_t>(h.index)])) {
        m_message = QString::fromUtf8("Ellipsen und Splines bekommen Abhängigkeiten nur über ihre Punkte.");
        return;
    }
    auto isLine = [this](const Hit& x) { return x.kind == Hit::Entity && m_geo.entities[static_cast<size_t>(x.index)].type == SkType::Line; };
    auto isRound = [this](const Hit& x) { return x.kind == Hit::Entity && isRoundEntity(m_geo.entities[static_cast<size_t>(x.index)]); };

    switch (m_tool) {
    case Tool::Horizontal:
    case Tool::Vertical:
        if (isLine(h)) tryAdd({m_tool == Tool::Horizontal ? ConType::Horizontal : ConType::Vertical, h.index});
        return;
    case Tool::Fix:
        if (h.kind == Hit::Point && h.index > 0) {
            SkConstraint c{ConType::Fix, h.index};
            c.value = m_geo.points[h.index].x;
            c.value2 = m_geo.points[h.index].y;
            tryAdd(c);
        }
        return;
    default: break;
    }

    m_picked.push_back(h);
    if (m_picked.size() < 2) { m_selected = h; update(); return; }
    const Hit a = m_picked[0], b = m_picked[1];
    m_picked.clear();
    m_selected = {};

    switch (m_tool) {
    case Tool::Coincident:
        if (a.kind == Hit::Point && b.kind == Hit::Point && a.index != b.index) tryAdd({ConType::Coincident, a.index, b.index});
        else if (a.kind == Hit::Point && b.kind == Hit::Entity) tryAdd({ConType::PointOnEntity, a.index, b.index});
        else if (b.kind == Hit::Point && a.kind == Hit::Entity) tryAdd({ConType::PointOnEntity, b.index, a.index});
        break;
    case Tool::Parallel:
    case Tool::Perpendicular:
        if (isLine(a) && isLine(b) && a.index != b.index)
            tryAdd({m_tool == Tool::Parallel ? ConType::Parallel : ConType::Perpendicular, a.index, b.index});
        break;
    case Tool::Equal:
        if (a.index != b.index && ((isLine(a) && isLine(b)) || (isRound(a) && isRound(b))))
            tryAdd({ConType::Equal, a.index, b.index});
        break;
    case Tool::Tangent:
        if (isLine(a) && isRound(b)) tryAdd({ConType::Tangent, a.index, b.index});
        else if (isRound(a) && isLine(b)) tryAdd({ConType::Tangent, b.index, a.index});
        else if (isRound(a) && isRound(b) && a.index != b.index) tryAdd({ConType::Tangent, a.index, b.index});
        break;
    case Tool::Midpoint:
        if (a.kind == Hit::Point && isLine(b)) tryAdd({ConType::Midpoint, a.index, b.index});
        else if (b.kind == Hit::Point && isLine(a)) tryAdd({ConType::Midpoint, b.index, a.index});
        break;
    default: break;
    }
    updateStatus();
}

bool SketchCanvas::dimensionPreview(const QPointF& sp, SkConstraint& c) const
{
    if (m_picked.empty()) return false;
    const auto& P = m_geo.points;
    const Hit a = m_picked[0];
    // Zwei Punkte: Lage der Maus bestimmt die Art (wie in Inventor)
    auto twoPoints = [&](int p, int q) {
        const double mx = (P[p].x + P[q].x) / 2, my = (P[p].y + P[q].y) / 2;
        const double dx = P[q].x - P[p].x, dy = P[q].y - P[p].y;
        const double len = std::hypot(dx, dy);
        ConType t = ConType::Distance;
        if (len > 1e-9) {
            const double ox = sp.x() - mx, oy = sp.y() - my;
            const double along = std::abs(ox * dx + oy * dy) / len; // Abstand entlang der Strecke
            const bool slanted = std::abs(dx) > 1e-9 && std::abs(dy) > 1e-9;
            if (slanted && along <= len / 2) t = ConType::Distance;          // senkrecht daneben: ausgerichtet
            else if (std::abs(dx) > 1e-9 && (std::abs(oy) > std::abs(ox) || std::abs(dy) < 1e-9)) t = ConType::DistanceX;
            else if (std::abs(dy) > 1e-9) t = ConType::DistanceY;
        }
        c = SkConstraint{};
        c.type = t; c.a = p; c.b = q;
    };
    if (a.kind == Hit::Entity) {
        const auto& e = m_geo.entities[static_cast<size_t>(a.index)];
        c = SkConstraint{};
        if (isRoundEntity(e)) {
            c.type = e.type == SkType::Arc ? ConType::Radius : ConType::Diameter;
            c.a = a.index;
        } else if (m_picked.size() == 2) {
            c.type = ConType::Angle; c.a = a.index; c.b = m_picked[1].index;
        } else {
            twoPoints(e.p0, e.p1);
        }
    } else if (m_picked.size() == 2) {
        twoPoints(a.index, m_picked[1].index);
    } else {
        return false;
    }
    c.driving = true;
    c.value = m_geo.measure(c);
    const QPointF anchor = constraintAnchor(c);
    c.labelX = sp.x() - anchor.x();
    c.labelY = sp.y() - anchor.y();
    return true;
}

void SketchCanvas::handleDimensionTool(const Hit& h, const QPointF& screen)
{
    const QPointF sp = toSketch(screen);
    if (h.kind == Hit::Entity && !isConstrainable(m_geo.entities[static_cast<size_t>(h.index)])) {
        m_message = QString::fromUtf8("Ellipsen und Splines: bitte ihre Punkte bemaßen.");
        return;
    }
    if (m_picked.empty()) {
        if (h.kind == Hit::Entity || h.kind == Hit::Point) {
            m_picked.push_back(h);
            m_selected = h;
        }
        updateStatus();
        update();
        return;
    }

    const Hit a = m_picked[0];
    if (m_picked.size() == 1) {
        const bool aLine = a.kind == Hit::Entity && m_geo.entities[static_cast<size_t>(a.index)].type == SkType::Line;
        // Zweites Objekt: Linie zu Linie = Winkel, Punkt zu Punkt = Abstand
        if (aLine && h.kind == Hit::Entity && h.index != a.index
            && m_geo.entities[static_cast<size_t>(h.index)].type == SkType::Line) {
            m_picked.push_back(h);
            m_message = QString::fromUtf8("Klicken, um die Winkelbemaßung zu platzieren");
            updateStatus();
            update();
            return;
        }
        if (a.kind == Hit::Point && h.kind == Hit::Point && h.index != a.index) {
            m_picked.push_back(h);
            m_message = QString::fromUtf8("Klicken, um die Bemaßung zu platzieren (über/unter = horizontal, links/rechts = vertikal)");
            updateStatus();
            update();
            return;
        }
    }

    SkConstraint c;
    const bool ok = dimensionPreview(sp, c);
    m_picked.clear();
    m_selected = {};
    if (!ok) { update(); return; }

    // Masszahl bleibt sichtbar, waehrend der Wert eingegeben wird
    m_placedDim = c;
    m_placingDim = true;
    update();
    const double measured = m_geo.measure(c);
    double entered = 0;
    std::string expr;
    const QPointF labelAt = toScreen(sp.x(), sp.y());
    const bool accepted = askValue(QString::fromUtf8("Bemaßung"), QString::fromUtf8(constraintName(c.type)),
                                   ValueEdit::format(std::abs(measured)), entered, expr, &labelAt);
    m_placingDim = false;
    if (!accepted) { update(); return; }
    c.ref.expr = expr;
    c.value = (c.type == ConType::DistanceX || c.type == ConType::DistanceY || c.type == ConType::Angle)
        ? (measured < 0 ? -entered : entered) : entered;
    tryAdd(c, true);
    updateStatus();
    update();
}

// --- Darstellung ---------------------------------------------------------------------------

QPointF SketchCanvas::constraintAnchor(const SkConstraint& c) const
{
    const auto& P = m_geo.points;
    auto mid = [&](int e) {
        const auto& en = m_geo.entities[static_cast<size_t>(e)];
        if (en.type == SkType::Line) return QPointF((P[en.p0].x + P[en.p1].x) / 2, (P[en.p0].y + P[en.p1].y) / 2);
        return QPointF(P[en.p0].x, P[en.p0].y);
    };
    switch (c.type) {
    case ConType::Distance: case ConType::DistanceX: case ConType::DistanceY: case ConType::Coincident:
        return {(P[c.a].x + P[c.b].x) / 2, (P[c.a].y + P[c.b].y) / 2};
    case ConType::Fix: case ConType::PointOnEntity: case ConType::Midpoint:
        return {P[c.a].x, P[c.a].y};
    case ConType::Angle: case ConType::Parallel: case ConType::Perpendicular: case ConType::Equal: case ConType::Tangent:
        return (mid(c.a) + mid(c.b)) / 2;
    default:
        return mid(c.a);
    }
}

bool SketchCanvas::askValue(const QString& title, const QString& label, const QString& initial, double& value, std::string& expr,
                            const QPointF* at)
{
    QString text = initial;
    for (;;) {
        bool ok = false;
        if (at) {
            // Kleines Eingabefeld direkt an der Masszahl; Enter uebernimmt, Esc bricht ab
            QDialog dlg(this, Qt::Popup | Qt::FramelessWindowHint);
            dlg.setStyleSheet("QDialog { background: white; border: 1px solid #2f6fd0; }");
            auto* lay = new QHBoxLayout(&dlg);
            lay->setContentsMargins(3, 3, 3, 3);
            lay->setSpacing(3);
            auto* edit = new QLineEdit(text);
            edit->setMinimumWidth(110);
            edit->setToolTip(label + QString::fromUtf8(": Zahl oder Gleichung, z. B. d0 * 2"));
            auto* okButton = new QToolButton;
            okButton->setText(QString::fromUtf8("✓"));
            okButton->setToolTip("OK (Enter)");
            lay->addWidget(edit);
            lay->addWidget(okButton);
            connect(edit, &QLineEdit::returnPressed, &dlg, &QDialog::accept);
            connect(okButton, &QToolButton::clicked, &dlg, &QDialog::accept);
            dlg.adjustSize();
            dlg.move(mapToGlobal(at->toPoint()) - QPoint(dlg.width() / 2, dlg.height() / 2));
            edit->selectAll();
            edit->setFocus();
            ok = dlg.exec() == QDialog::Accepted;
            text = edit->text();
        } else {
            text = QInputDialog::getText(this, title,
                label + QString::fromUtf8(":\n(Zahl oder Gleichung, z. B. d0 * 2)"), QLineEdit::Normal, text, &ok);
        }
        if (!ok) return false;
        const std::string st = text.trimmed().toStdString();
        if (fw::isPlainNumber(st)) {
            value = std::abs(fw::evaluate(st, {}));
            expr.clear();
            return true;
        }
        QString err;
        if (evaluate(text.trimmed(), value, err)) {
            value = std::abs(value);
            expr = st;
            return true;
        }
        QMessageBox::warning(this, title, QString::fromUtf8("Die Eingabe ist ungültig: %1").arg(err));
    }
}

QString SketchCanvas::dimensionText(const SkConstraint& c) const
{
    const double v = c.driving ? c.value : m_geo.measure(c);
    QString t;
    switch (c.type) {
    case ConType::Diameter: t = QString::fromUtf8("⌀") + fmt(std::abs(v)); break;
    case ConType::Radius: t = "R" + fmt(std::abs(v)); break;
    case ConType::Angle: t = fmt(std::abs(v)) + QString::fromUtf8("°"); break;
    default: t = fmt(std::abs(v)); break;
    }
    if (!c.ref.expr.empty()) t = "fx:" + t; // durch Gleichung bestimmt, wie in Inventor
    return c.driving ? t : "(" + t + ")";
}

QRectF SketchCanvas::dimensionTextRect(int index, QPainter*) const
{
    const auto& c = m_geo.constraints[static_cast<size_t>(index)];
    const QPointF a = constraintAnchor(c);
    const QPointF s = toScreen(a.x() + c.labelX, a.y() + c.labelY);
    QFont f = font();
    f.setPointSizeF(10);
    const QFontMetricsF fm(f);
    const QString text = dimensionText(c);
    const double w = fm.horizontalAdvance(text) + 8, h = fm.height() + 2;
    return {s.x() - w / 2, s.y() - h / 2, w, h};
}

void SketchCanvas::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), QColor(250, 251, 253));

    // Raster
    double step = 1.0;
    for (double s : {1.0, 2.0, 5.0, 10.0, 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0}) {
        step = s;
        if (s * m_scale >= 18) break;
    }
    const QPointF tl = toSketch({0, 0}), br = toSketch({static_cast<double>(width()), static_cast<double>(height())});
    p.setPen(QPen(QColor(232, 235, 240), 1));
    for (double x = std::floor(tl.x() / step) * step; x <= br.x(); x += step) {
        const double sx = toScreen(x, 0).x();
        p.drawLine(QPointF(sx, 0), QPointF(sx, height()));
    }
    for (double y = std::floor(br.y() / step) * step; y <= tl.y(); y += step) {
        const double sy = toScreen(0, y).y();
        p.drawLine(QPointF(0, sy), QPointF(width(), sy));
    }
    const QPointF o = toScreen(0, 0);
    p.setPen(QPen(QColor(220, 120, 120), 1, Qt::DashDotLine));
    p.drawLine(QPointF(0, o.y()), QPointF(width(), o.y()));
    p.setPen(QPen(QColor(110, 180, 110), 1, Qt::DashDotLine));
    p.drawLine(QPointF(o.x(), 0), QPointF(o.x(), height()));

    // Bauteilkanten als Bezug
    for (const auto& r : m_reference) {
        p.setPen(r.inPlane ? QPen(QColor(95, 105, 120), 1.6) : QPen(QColor(190, 196, 205), 1.0));
        QPolygonF poly;
        poly.reserve(r.pts.size());
        for (const QPointF& q : r.pts) poly << toScreen(q.x(), q.y());
        p.drawPolyline(poly);
    }

    const bool full = m_lastSolve.dof == 0;
    const auto& P = m_geo.points;

    // Geometrie
    for (size_t i = 0; i < m_geo.entities.size(); ++i) {
        const auto& e = m_geo.entities[i];
        QColor col = e.construction ? kConstructionColor : (full ? kFullColor : kUnderColor);
        double width = e.construction ? 1.2 : 2.0;
        const bool sel = (m_selected.kind == Hit::Entity && m_selected.index == static_cast<int>(i))
            || m_multi.count(static_cast<int>(i)) || m_offsetEntity == static_cast<int>(i)
            || std::any_of(m_picked.begin(), m_picked.end(), [i](const Hit& h) { return h.kind == Hit::Entity && h.index == static_cast<int>(i); });
        if (sel) col = kSelectColor;
        else if (m_hover.kind == Hit::Entity && m_hover.index == static_cast<int>(i)) { col = kHoverColor; width += 1; }
        p.setPen(QPen(col, width, e.construction ? Qt::DashLine : Qt::SolidLine));
        p.setBrush(Qt::NoBrush);
        if (e.type == SkType::Text) {
            p.setPen(QPen(col, sel ? 1.8 : 1.3, e.construction ? Qt::DashLine : Qt::SolidLine));
            const auto outl = textOutlines(m_geo, e);
            for (const auto& pl : outl) {
                QPolygonF poly;
                for (const auto& [x, y] : pl) poly << toScreen(x, y);
                p.drawPolyline(poly);
            }
            if (outl.empty()) {   // Schrift fehlt: wenigstens den Text anzeigen
                p.setFont(font());
                p.drawText(toScreen(P[e.p0].x, P[e.p0].y), QString::fromStdString(e.text));
            }
            if (sel || (m_hover.kind == Hit::Entity && m_hover.index == static_cast<int>(i))) {
                QPolygonF box;
                for (const auto& [x, y] : textBox(m_geo, e)) box << toScreen(x, y);
                p.setPen(QPen(col, 1, Qt::DotLine));
                p.drawPolyline(box);
            }
        } else if (e.type == SkType::Ellipse || e.type == SkType::Spline) {
            QPolygonF poly;
            for (const auto& [x, y] : entityPolyline(m_geo, static_cast<int>(i), 96)) poly << toScreen(x, y);
            p.drawPolyline(poly);
        } else if (e.type == SkType::Line) {
            p.drawLine(toScreen(P[e.p0].x, P[e.p0].y), toScreen(P[e.p1].x, P[e.p1].y));
        } else {
            const QPointF c = toScreen(P[e.p0].x, P[e.p0].y);
            const double r = m_geo.radius(static_cast<int>(i)) * m_scale;
            if (e.type == SkType::Circle) {
                p.drawEllipse(c, r, r);
            } else {
                const double a0 = angleOf(P[e.p0], P[e.p1]) * 180 / M_PI;
                double span = (angleOf(P[e.p0], P[e.p2]) - angleOf(P[e.p0], P[e.p1])) * 180 / M_PI;
                while (span <= 0) span += 360;
                p.drawArc(QRectF(c.x() - r, c.y() - r, 2 * r, 2 * r), static_cast<int>(a0 * 16), static_cast<int>(span * 16));
            }
        }
    }

    // Punkte
    for (size_t i = 0; i < P.size(); ++i) {
        const QPointF s = toScreen(P[i].x, P[i].y);
        QColor col = i == 0 ? QColor(240, 180, 0) : (full ? kFullColor : kUnderColor);
        const bool sel = (m_selected.kind == Hit::Point && m_selected.index == static_cast<int>(i))
            || std::any_of(m_picked.begin(), m_picked.end(), [i](const Hit& h) { return h.kind == Hit::Point && h.index == static_cast<int>(i); });
        if (sel) col = kSelectColor;
        else if (m_hover.kind == Hit::Point && m_hover.index == static_cast<int>(i)) col = kHoverColor;
        const double r = (i == 0 || sel || (m_hover.kind == Hit::Point && m_hover.index == static_cast<int>(i))) ? 4.5 : 2.5;
        p.setPen(Qt::NoPen);
        p.setBrush(col);
        p.drawRect(QRectF(s.x() - r, s.y() - r, 2 * r, 2 * r));
        if (P[i].center) { // Mittelpunkt: Kreuz wie bei Bohrungsmitten
            p.setPen(QPen(col, 1.5));
            p.drawLine(QPointF(s.x() - 8, s.y()), QPointF(s.x() + 8, s.y()));
            p.drawLine(QPointF(s.x(), s.y() - 8), QPointF(s.x(), s.y() + 8));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(s, 5.0, 5.0);
        }
    }

    // Abhaengigkeits-Symbole
    QFont small = font();
    small.setPointSizeF(8);
    small.setBold(true);
    p.setFont(small);
    if (m_showConstraints) {
        std::map<std::pair<int, int>, int> stack;
        for (const auto& c : m_geo.constraints) {
            if (isDimension(c.type)) continue;
            const QPointF a = toScreen(constraintAnchor(c).x(), constraintAnchor(c).y());
            if (c.type == ConType::Coincident) {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(240, 180, 0));
                p.drawEllipse(a, 3.5, 3.5);
                continue;
            }
            const auto key = std::make_pair(static_cast<int>(a.x()) / 6, static_cast<int>(a.y()) / 6);
            const int n = stack[key]++;
            const QRectF box(a.x() + 6 + n * 16, a.y() + 6, 14, 14);
            p.setPen(QPen(QColor(120, 130, 145), 1));
            p.setBrush(QColor(255, 255, 255, 230));
            p.drawRoundedRect(box, 2, 2);
            p.setPen(QColor(60, 70, 90));
            p.drawText(box, Qt::AlignCenter, glyph(c.type));
        }
    }

    // Bemassungen (die gerade entstehende haengt an der Maus und wird kurz mitgezeichnet)
    QFont dimFont = font();
    dimFont.setPointSizeF(10);
    SkConstraint previewDim;
    bool hasPreviewDim = m_placingDim;
    if (m_placingDim) previewDim = m_placedDim;
    else if (m_tool == Tool::Dimension && !m_picked.empty()) hasPreviewDim = dimensionPreview(toSketch(m_mouse), previewDim);
    if (hasPreviewDim) m_geo.constraints.push_back(previewDim);
    const size_t previewIndex = hasPreviewDim ? m_geo.constraints.size() - 1 : static_cast<size_t>(-1);
    for (size_t i = 0; i < m_geo.constraints.size(); ++i) {
        const auto& c = m_geo.constraints[i];
        if (!isDimension(c.type)) continue;
        const bool sel = (m_selected.kind == Hit::Constraint && m_selected.index == static_cast<int>(i))
            || (m_hover.kind == Hit::Constraint && m_hover.index == static_cast<int>(i));
        const QColor col = i == previewIndex ? kHoverColor : sel ? kSelectColor : kDimColor;
        p.setPen(QPen(col, 1));
        const QPointF anchor = constraintAnchor(c);
        const QPointF label(anchor.x() + c.labelX, anchor.y() + c.labelY);
        const QPointF L = toScreen(label.x(), label.y());
        switch (c.type) {
        case ConType::DistanceX: {
            const QPointF a = toScreen(P[c.a].x, P[c.a].y), b = toScreen(P[c.b].x, P[c.b].y);
            p.drawLine(a, QPointF(a.x(), L.y()));
            p.drawLine(b, QPointF(b.x(), L.y()));
            p.drawLine(QPointF(a.x(), L.y()), QPointF(b.x(), L.y()));
            break;
        }
        case ConType::DistanceY: {
            const QPointF a = toScreen(P[c.a].x, P[c.a].y), b = toScreen(P[c.b].x, P[c.b].y);
            p.drawLine(a, QPointF(L.x(), a.y()));
            p.drawLine(b, QPointF(L.x(), b.y()));
            p.drawLine(QPointF(L.x(), a.y()), QPointF(L.x(), b.y()));
            break;
        }
        case ConType::Distance: {
            const double dx = P[c.b].x - P[c.a].x, dy = P[c.b].y - P[c.a].y;
            const double len = std::hypot(dx, dy);
            if (len < 1e-9) break;
            const double nx = -dy / len, ny = dx / len;
            const double off = c.labelX * nx + c.labelY * ny;
            const QPointF a = toScreen(P[c.a].x, P[c.a].y), b = toScreen(P[c.b].x, P[c.b].y);
            const QPointF a2 = toScreen(P[c.a].x + nx * off, P[c.a].y + ny * off);
            const QPointF b2 = toScreen(P[c.b].x + nx * off, P[c.b].y + ny * off);
            p.drawLine(a, a2);
            p.drawLine(b, b2);
            p.drawLine(a2, b2);
            break;
        }
        case ConType::Radius:
        case ConType::Diameter: {
            const auto& e = m_geo.entities[static_cast<size_t>(c.a)];
            const QPointF ctr = toScreen(P[e.p0].x, P[e.p0].y);
            p.drawLine(ctr, L);
            break;
        }
        default: break;
        }
        const QRectF r = dimensionTextRect(static_cast<int>(i));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(250, 251, 253, 235));
        p.drawRect(r);
        p.setFont(dimFont);
        p.setPen(col);
        p.drawText(r, Qt::AlignCenter, dimensionText(c));
    }
    if (hasPreviewDim) m_geo.constraints.pop_back();

    // Vorschau des laufenden Werkzeugs (getippte Werte der dynamischen Eingabe gelten)
    p.setPen(QPen(kHoverColor, 1.5, Qt::DashLine));
    p.setBrush(Qt::NoBrush);
    const QPointF target = m_dyn.empty() ? m_mouse : toScreen(dynTarget().x(), dynTarget().y());
    if (!m_pending.empty()) {
        const auto& a = P[m_pending.front()];
        const QPointF as = toScreen(a.x, a.y);
        switch (m_tool) {
        case Tool::Line: {
            const auto& last = P[m_pending.back()];
            p.drawLine(toScreen(last.x, last.y), target);
            break;
        }
        case Tool::Rectangle: {
            if (m_rectMode == 0) { p.drawRect(QRectF(as, target).normalized()); break; }
            std::array<QPointF, 4> c;
            if (rectVariantCorners(toSketch(m_mouse), c)) {
                QPolygonF poly;
                for (const auto& q : c) poly << toScreen(q.x(), q.y());
                p.drawPolygon(poly);
                if (m_rectMode >= 2) {
                    p.setPen(QPen(kHoverColor, 1, Qt::DotLine));
                    p.drawLine(poly[0], poly[2]);
                    p.drawLine(poly[1], poly[3]);
                }
            } else {
                p.drawLine(m_rectMode == 3 && m_rectDirSet ? toScreen(m_rectDir.x(), m_rectDir.y()) : toScreen(P[m_pending.back()].x, P[m_pending.back()].y), m_mouse);
            }
            break;
        }
        case Tool::Circle: {
            const double r = std::hypot(target.x() - as.x(), target.y() - as.y());
            p.drawEllipse(as, r, r);
            break;
        }
        case Tool::Polygon: {
            const QPointF cm = toSketch(m_mouse);
            const bool outer = m_polyMode == 1;
            const double rr = std::hypot(cm.x() - a.x, cm.y() - a.y) / (outer ? std::cos(M_PI / m_polySides) : 1.0);
            const double a0 = std::atan2(cm.y() - a.y, cm.x() - a.x) - (outer ? M_PI / m_polySides : 0.0);
            QPolygonF poly;
            for (int i = 0; i <= m_polySides; ++i) {
                const double ang = a0 + 2 * M_PI * i / m_polySides;
                poly << toScreen(a.x + rr * std::cos(ang), a.y + rr * std::sin(ang));
            }
            p.drawPolyline(poly);
            break;
        }
        case Tool::Slot: {
            if (m_pending.size() == 1) { p.drawLine(as, m_mouse); break; }
            const auto& b = P[m_pending[1]];
            const QPointF bs = toScreen(b.x, b.y);
            const double len = std::hypot(bs.x() - as.x(), bs.y() - as.y());
            if (len < 1e-6) break;
            const QPointF n(-(bs.y() - as.y()) / len, (bs.x() - as.x()) / len);
            const double w = std::abs((m_mouse - as).x() * n.x() + (m_mouse - as).y() * n.y());
            QPainterPathStroker st;
            st.setWidth(2 * w);
            st.setCapStyle(Qt::RoundCap);
            QPainterPath line(as);
            line.lineTo(bs);
            p.drawPath(st.createStroke(line));
            break;
        }
        case Tool::Arc: {
            if (m_arcMode != 1) {
                QPointF ctr; double r, a0, sweep;
                if (arcPreview(toSketch(m_mouse), ctr, r, a0, sweep)) {
                    QPolygonF poly;
                    const int steps = 48;
                    for (int i = 0; i <= steps; ++i) {
                        const double a = a0 + sweep * i / steps;
                        poly << toScreen(ctr.x() + r * std::cos(a), ctr.y() + r * std::sin(a));
                    }
                    p.drawPolyline(poly);
                } else {
                    p.drawLine(toScreen(P[m_pending.back()].x, P[m_pending.back()].y), m_mouse);
                }
                break;
            }
            if (m_pending.size() == 1) {
                p.drawLine(as, m_mouse);
            } else {
                const auto& s = P[m_pending[1]];
                const double r = std::hypot(s.x - a.x, s.y - a.y) * m_scale;
                const QPointF m = toSketch(m_mouse);
                const double a0 = angleOf(a, s) * 180 / M_PI;
                double span = (std::atan2(m.y() - a.y, m.x() - a.x) - angleOf(a, s)) * 180 / M_PI;
                while (span <= 0) span += 360;
                p.drawArc(QRectF(as.x() - r, as.y() - r, 2 * r, 2 * r), static_cast<int>(a0 * 16), static_cast<int>(span * 16));
            }
            break;
        }
        default: break;
        }
    }

    // Vorschau der neuen Werkzeuge
    p.setPen(QPen(kHoverColor, 1.5, Qt::DashLine));
    p.setBrush(Qt::NoBrush);
    auto drawEntities = [&](const SketchGeometry& g, const std::vector<int>& ents) {
        for (int k : ents) {
            QPolygonF poly;
            for (const auto& [x, y] : entityPolyline(g, k, 96)) poly << toScreen(x, y);
            p.drawPolyline(poly);
        }
    };
    if (m_tool == Tool::Spline && !m_pending.empty()) {
        SketchGeometry g = m_geo;
        std::vector<int> pts = m_pending;
        const QPointF mm = toSketch(target);
        pts.push_back(g.addPoint(mm.x(), mm.y()));
        if (pts.size() >= 2) drawEntities(g, {g.addSpline(pts)});
    }
    if (m_tool == Tool::Ellipse && !m_pending.empty()) {
        const auto& c = P[m_pending[0]];
        if (m_pending.size() == 1) {
            p.drawLine(toScreen(c.x, c.y), target);
        } else {
            const auto& a = P[m_pending[1]];
            const QPointF mm = toSketch(m_mouse);
            const double dx = a.x - c.x, dy = a.y - c.y, l = std::hypot(dx, dy);
            if (l > 1e-9) {
                SketchGeometry g = m_geo;
                const double minor = std::abs((mm.x() - c.x) * -dy / l + (mm.y() - c.y) * dx / l);
                if (minor > 1e-6) drawEntities(g, {g.addEllipse(m_pending[0], m_pending[1], minor)});
            }
        }
    }
    if (m_tool == Tool::Offset && m_offsetEntity >= 0) {
        SketchGeometry g = m_geo;
        const QPointF mm = toSketch(m_mouse);
        drawEntities(g, offsetChain(g, m_offsetEntity, mm.x(), mm.y(), -1));
    }
    if (m_banding) {
        p.setPen(QPen(kHoverColor, 1, Qt::DashLine));
        p.setBrush(QColor(60, 170, 250, 30));
        p.drawRect(QRectF(m_bandStart, m_mouse).normalized());
    }

    // Koordinatenanzeige
    const QPointF m = toSketch(m_mouse);
    p.setFont(font());
    p.setPen(QColor(90, 100, 115));
    p.drawText(QRectF(8, height() - 24, 300, 20), Qt::AlignLeft | Qt::AlignVCenter,
               QString("X %1  Y %2 mm").arg(m.x(), 0, 'f', 2).arg(m.y(), 0, 'f', 2));

    // Dynamische Eingabe: Felder neben dem Mauszeiger
    if (!m_dyn.empty() && underMouse()) {
        QFont f = font();
        f.setPointSizeF(f.pointSizeF() * 0.95);
        p.setFont(f);
        const QFontMetrics fm(f);
        QPointF at = m_mouse + QPointF(18, 18);
        for (size_t i = 0; i < m_dyn.size(); ++i) {
            const auto& d = m_dyn[i];
            const bool active = static_cast<int>(i) == m_dynActive;
            const bool typed = !d.text.isEmpty();
            const bool angle = d.label == "Winkel";
            const QString value = typed ? d.text + (active ? "|" : "")
                                        : ValueEdit::format(d.live) + (angle ? QString::fromUtf8("°") : QString());
            const QString label = d.label + ":";
            const double lw = fm.horizontalAdvance(label) + 6, vw = std::max(60, fm.horizontalAdvance(value) + 12);
            const QRectF box(at, QSizeF(lw + vw, fm.height() + 6));
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 255, 255, 235));
            p.drawRoundedRect(box, 3, 3);
            p.setPen(QColor(90, 100, 115));
            p.drawText(QRectF(box.left() + 4, box.top(), lw, box.height()), Qt::AlignVCenter, label);
            const QRectF vr(box.left() + lw, box.top() + 2, vw - 2, box.height() - 4);
            p.setPen(QPen(active ? QColor(47, 111, 191) : QColor(185, 192, 202), active ? 1.5 : 1));
            p.setBrush(typed ? QColor(232, 242, 255) : Qt::white);
            p.drawRect(vr);
            QFont vf = f;
            vf.setBold(typed);
            p.setFont(vf);
            p.setPen(QColor(30, 40, 55));
            p.drawText(vr.adjusted(4, 0, -2, 0), Qt::AlignVCenter | Qt::AlignLeft, value);
            p.setFont(f);
            at.ry() += box.height() + 3;
        }
    }
}

// --- Maus ------------------------------------------------------------------------------------

void SketchCanvas::mousePressEvent(QMouseEvent* e)
{
    setFocus();
    const QPointF pos = e->position();
    m_mouse = pos;
    if (e->button() == Qt::MiddleButton) {
        m_panning = true;
        m_panStart = pos;
        return;
    }
    if (e->button() == Qt::RightButton) {
        // Laufende Eingabe (z. B. Linienzug) beendet der Rechtsklick wie "OK",
        // sonst erscheint das Markierungsmenue
        if (m_tool == Tool::Spline && m_pending.size() >= 2) {
            finishSpline(false);
            updateStatus();
            update();
            return;
        }
        if (isCopyTool() && !m_copyStep2 && !m_multi.empty()) {
            m_copyStep2 = true;
            if (m_tool == Tool::RectPattern) copyStep({});
            updateStatus();
            update();
            return;
        }
        if (!m_pending.empty() || !m_picked.empty() || m_offsetEntity >= 0) {
            cancelOperation();
            m_message.clear();
            updateStatus();
            update();
        } else {
            emit contextMenuAt(e->globalPosition().toPoint());
        }
        return;
    }
    if (e->button() != Qt::LeftButton) return;
    m_message.clear();

    const Hit h = hitTest(pos);
    switch (m_tool) {
    case Tool::Select: {
        const bool ctrl = e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier);
        if (h.kind == Hit::Entity) {
            if (ctrl && m_multi.count(h.index)) m_multi.erase(h.index);
            else if (ctrl) m_multi.insert(h.index);
            else m_multi = {h.index};
        } else if (!ctrl) {
            m_multi.clear();
        }
        if (h.kind == Hit::None) { m_banding = true; m_bandStart = pos; }
        m_selected = h;
        m_dragOffset = {};
        if (h.kind == Hit::Point && h.index > 0) m_dragPoint = h.index;
        if (h.kind == Hit::Entity && !ctrl && m_geo.entities[static_cast<size_t>(h.index)].type == SkType::Text) {
            // Text am Rahmen verschieben: Einfuegepunkt folgt der Maus mit festem Abstand
            const int a = m_geo.entities[static_cast<size_t>(h.index)].p0;
            const QPointF s = toSketch(pos);
            m_dragOffset = QPointF(s.x() - m_geo.points[static_cast<size_t>(a)].x, s.y() - m_geo.points[static_cast<size_t>(a)].y);
            if (a > 0) m_dragPoint = a;
        }
        if (h.kind == Hit::Constraint) m_dragLabel = h.index;
        break;
    }
    case Tool::Spline: {
        const int pa = pointAt(pos);
        if (m_pending.size() >= 3 && pa == m_pending.front()) { finishSpline(true); break; }
        const int pnew = pickOrCreatePoint(pos);
        if (m_pending.empty() || pnew != m_pending.back()) m_pending.push_back(pnew);
        break;
    }
    case Tool::Ellipse: {
        if (m_pending.size() < 2) {
            const int pnew = pickOrCreatePoint(pos);
            if (m_pending.empty() || pnew != m_pending[0]) m_pending.push_back(pnew);
            break;
        }
        const auto c = m_geo.points[static_cast<size_t>(m_pending[0])], a = m_geo.points[static_cast<size_t>(m_pending[1])];
        const QPointF mm = toSketch(pos);
        const double dx = a.x - c.x, dy = a.y - c.y, l = std::hypot(dx, dy);
        const double minor = l > 1e-9 ? std::abs((mm.x() - c.x) * -dy / l + (mm.y() - c.y) * dx / l) : 0.0;
        if (minor > 1e-6) m_geo.addEllipse(m_pending[0], m_pending[1], minor);
        m_pending.clear();
        resolve();
        break;
    }
    case Tool::Trim:
    case Tool::Extend: {
        if (h.kind != Hit::Entity) {
            m_message = m_tool == Tool::Trim ? QString::fromUtf8("Stück einer Linie, eines Kreises oder Bogens anklicken.")
                                             : QString::fromUtf8("Linie oder Bogen nahe dem Ende anklicken, das verlängert werden soll.");
            break;
        }
        std::string err;
        const QPointF sp = toSketch(pos);
        const bool ok = m_tool == Tool::Trim ? trimEntity(m_geo, h.index, sp.x(), sp.y(), &err)
                                             : extendEntity(m_geo, h.index, sp.x(), sp.y(), &err);
        if (!ok) m_message = QString::fromStdString(err);
        m_hover = {};
        m_selected = {};
        m_multi.clear();
        resolve();
        break;
    }
    case Tool::Offset: {
        if (m_offsetEntity < 0) {
            if (h.kind == Hit::Entity) m_offsetEntity = h.index;
            else m_message = QString::fromUtf8("Linie, Bogen oder Kreis anklicken – die ganze verbundene Kontur wird versetzt.");
            break;
        }
        SketchGeometry probe = m_geo;
        double used = 0;
        std::string err;
        const QPointF sp = toSketch(pos);
        if (offsetChain(probe, m_offsetEntity, sp.x(), sp.y(), -1, &used, &err).empty()) {
            m_message = QString::fromStdString(err);
            m_offsetEntity = -1;
            break;
        }
        double v = 0;
        std::string expr;
        const int ent = m_offsetEntity;
        m_offsetEntity = -1;
        if (askValue(QString::fromUtf8("Versatz"), "Abstand", fmt(used), v, expr, &pos) && v > 0)
            if (offsetChain(m_geo, ent, sp.x(), sp.y(), v, nullptr, &err).empty()) m_message = QString::fromStdString(err);
        resolve();
        break;
    }
    case Tool::Mirror:
    case Tool::RectPattern:
    case Tool::CircPattern:
        if (!m_copyStep2) {
            if (h.kind == Hit::Entity) {
                if (m_multi.count(h.index)) m_multi.erase(h.index);
                else m_multi.insert(h.index);
            }
            break;
        }
        copyStep(h);
        break;
    case Tool::Line: {
        if (!m_dyn.empty() && std::any_of(m_dyn.begin(), m_dyn.end(), [](const DynField& f) { return !f.text.isEmpty(); })) {
            commitDynamic(); // getippte Werte gelten auch beim Klick
            break;
        }
        const bool existing = pointAt(pos) >= 0;
        lineTo(pickOrCreatePoint(pos), existing);
        break;
    }
    case Tool::Rectangle:
        if (m_rectMode == 1) {          // drei Punkte: erste Kante, dann Breite
            if (m_pending.size() < 2) {
                const int p = pickOrCreatePoint(pos);
                if (m_pending.empty() || p != m_pending[0]) m_pending.push_back(p);
                break;
            }
            std::array<QPointF, 4> c;
            if (rectVariantCorners(toSketch(pos), c)) addQuad(c, m_pending[0], m_pending[1], -1, false);
            break;
        }
        if (m_rectMode == 2 || m_rectMode == 3) { // vom Mittelpunkt aus
            if (m_pending.empty()) { m_pending.push_back(pickOrCreatePoint(pos)); break; }
            if (m_rectMode == 3 && !m_rectDirSet) { m_rectDir = toSketch(pos); m_rectDirSet = true; break; }
            std::array<QPointF, 4> c;
            if (rectVariantCorners(toSketch(pos), c)) addQuad(c, -1, -1, m_pending[0], m_rectMode == 2);
            break;
        }
        if (!m_dyn.empty() && std::any_of(m_dyn.begin(), m_dyn.end(), [](const DynField& f) { return !f.text.isEmpty(); })) {
            commitDynamic();
            break;
        }
        rectTo(pickOrCreatePoint(pos));
        break;
    case Tool::Circle: {
        if (m_circleMode == 1) {        // tangential an drei Linien
            if (h.kind == Hit::Entity && m_geo.entities[static_cast<size_t>(h.index)].type == SkType::Line
                && std::none_of(m_picked.begin(), m_picked.end(), [&](const Hit& x) { return x.index == h.index; }))
                m_picked.push_back(h);
            if (m_picked.size() == 3) tangentCircle();
            break;
        }
        if (m_pending.empty()) { m_pending.push_back(pickOrCreatePoint(pos)); break; }
        if (!m_dyn.empty() && !m_dyn[0].text.isEmpty()) { commitDynamic(); break; }
        const auto& c = m_geo.points[m_pending[0]];
        const QPointF s = toSketch(pos);
        circleTo(std::hypot(s.x() - c.x, s.y() - c.y));
        break;
    }
    case Tool::Arc: {
        if (m_arcMode == 0 || m_arcMode == 2) {
            if (m_arcMode == 2 && m_pending.empty()) {   // tangential: am Ende einer Linie beginnen
                const int p = pointAt(pos);
                const bool lineEnd = p > 0 && std::any_of(m_geo.entities.begin(), m_geo.entities.end(), [p](const SkEntity& e) {
                    return e.type == SkType::Line && !e.construction && (e.p0 == p || e.p1 == p); });
                if (!lineEnd) { m_message = QString::fromUtf8("Tangentialer Bogen: Endpunkt einer Linie anklicken."); break; }
                m_pending.push_back(p);
                break;
            }
            const size_t need = m_arcMode == 0 ? 2 : 1;
            if (m_pending.size() < need) {
                const int p = pickOrCreatePoint(pos);
                if (m_pending.empty() || p != m_pending.back()) m_pending.push_back(p);
                break;
            }
            QPointF ctr; double r, a0, sweep;
            if (!arcPreview(toSketch(pos), ctr, r, a0, sweep)) break;
            const int start = m_pending[0];
            const int end = m_arcMode == 0 ? m_pending[1] : pickOrCreatePoint(pos);
            if (end == start) break;
            const int cp = m_geo.addPoint(ctr.x(), ctr.y());
            const int arc = sweep > 0 ? m_geo.addArc(cp, start, end) : m_geo.addArc(cp, end, start);
            if (m_arcMode == 2) {
                for (size_t i = 0; i < m_geo.entities.size(); ++i) {
                    const auto& e = m_geo.entities[i];
                    if (e.type == SkType::Line && !e.construction && (e.p0 == start || e.p1 == start)) {
                        if (m_geo.canAdd({ConType::Tangent, static_cast<int>(i), arc})) m_geo.addConstraint({ConType::Tangent, static_cast<int>(i), arc});
                        break;
                    }
                }
            }
            m_pending.clear();
            resolve();
            break;
        }
        if (m_pending.size() < 2) { m_pending.push_back(pickOrCreatePoint(pos)); break; }
        const auto c = m_geo.points[m_pending[0]];
        const auto s = m_geo.points[m_pending[1]];
        int endPoint = pointAt(pos);
        if (endPoint < 0) {
            const QPointF m = toSketch(pos);
            const double r = std::hypot(s.x - c.x, s.y - c.y);
            const double ang = std::atan2(m.y() - c.y, m.x() - c.x);
            endPoint = m_geo.addPoint(c.x + r * std::cos(ang), c.y + r * std::sin(ang));
        }
        if (endPoint != m_pending[1]) m_geo.addArc(m_pending[0], m_pending[1], endPoint);
        m_pending.clear();
        resolve();
        break;
    }
    case Tool::Polygon:
        if (m_pending.empty()) m_pending.push_back(pickOrCreatePoint(pos));
        else polygonTo(toSketch(pos));
        break;
    case Tool::Slot:
        if (m_pending.size() < 2) {
            const int p = pickOrCreatePoint(pos);
            if (m_pending.empty() || p != m_pending[0]) m_pending.push_back(p);
        } else {
            slotTo(toSketch(pos));
        }
        break;
    case Tool::SketchFillet: {
        const int p = pointAt(pos);
        if (p <= 0) { m_message = QString::fromUtf8("Rundung: Eckpunkt anklicken."); break; }
        double r = 0;
        std::string expr;
        if (askValue(QString::fromUtf8("Rundung"), "Radius", "2", r, expr) && r > 0) filletCorner(p, r, expr);
        break;
    }
    case Tool::Point: {
        const int p = pickOrCreatePoint(pos);
        if (p > 0) m_geo.points[static_cast<size_t>(p)].center = true;
        resolve();
        break;
    }
    case Tool::Text: {
        if (h.kind == Hit::Entity && m_geo.entities[static_cast<size_t>(h.index)].type == SkType::Text) {
            editText(h.index, false);
            break;
        }
        const int p = pickOrCreatePoint(pos);
        const int t = m_geo.addText(p, "Text", m_lastTextHeight, m_lastTextFont);
        editText(t, true);
        break;
    }
    case Tool::Dimension:
        handleDimensionTool(h, pos);
        break;
    default:
        handleConstraintTool(h);
        break;
    }
    updateDynFields();
    updateStatus();
    update();
}

// --- Zeichenschritte ---------------------------------------------------------------------------

int SketchCanvas::lineTo(int p, bool closeChain)
{
    if (m_pending.empty()) { m_pending.push_back(p); return -1; }
    if (p == m_pending.back()) return -1;
    const int line = m_geo.addLine(m_pending.back(), p);
    addAutoHV(line);
    resolve();
    if (closeChain) m_pending.clear(); // an vorhandenen Punkt angeschlossen: Linienzug beenden
    else m_pending = {p};
    return line;
}

std::array<int, 4> SketchCanvas::rectTo(int p)
{
    if (m_pending.empty()) { m_pending.push_back(p); return {-1, -1, -1, -1}; }
    const auto a = m_geo.points[m_pending[0]];
    const auto c = m_geo.points[p];
    if (std::abs(a.x - c.x) < 1e-6 || std::abs(a.y - c.y) < 1e-6) return {-1, -1, -1, -1};
    const int p1 = m_geo.addPoint(c.x, a.y), p3 = m_geo.addPoint(a.x, c.y);
    const int l0 = m_geo.addLine(m_pending[0], p1), l1 = m_geo.addLine(p1, p);
    const int l2 = m_geo.addLine(p, p3), l3 = m_geo.addLine(p3, m_pending[0]);
    for (auto [l, t] : {std::pair{l0, ConType::Horizontal}, {l2, ConType::Horizontal}, {l1, ConType::Vertical}, {l3, ConType::Vertical}})
        if (m_geo.canAdd({t, l})) m_geo.addConstraint({t, l});
    m_pending.clear();
    resolve();
    return {l0, l1, l2, l3};
}

// Regelmaessiges Vieleck: Ecken auf einem Konstruktionskreis, alle Seiten gleich lang
void SketchCanvas::polygonTo(const QPointF& corner)
{
    if (m_pending.empty()) return;
    const int center = m_pending[0];
    const auto c = m_geo.points[static_cast<size_t>(center)];
    const int n = m_polySides;
    const double rc = std::hypot(corner.x() - c.x, corner.y() - c.y);
    if (rc < 1e-6) return;
    // umschrieben: der Klick liegt auf einer Seitenmitte, die Ecken liegen weiter aussen
    const bool outer = m_polyMode == 1;
    const double r = outer ? rc / std::cos(M_PI / n) : rc;
    const double a0 = std::atan2(corner.y() - c.y, corner.x() - c.x) - (outer ? M_PI / n : 0.0);
    std::vector<int> pts;
    for (int i = 0; i < n; ++i) {
        const double a = a0 + 2 * M_PI * i / n;
        pts.push_back(m_geo.addPoint(c.x + r * std::cos(a), c.y + r * std::sin(a)));
    }
    const int circle = m_geo.addCircle(center, outer ? rc : r, true);
    std::vector<int> lines;
    for (int i = 0; i < n; ++i) lines.push_back(m_geo.addLine(pts[static_cast<size_t>(i)], pts[static_cast<size_t>((i + 1) % n)]));
    auto add = [this](SkConstraint k) { if (m_geo.canAdd(k)) m_geo.addConstraint(k); };
    if (outer) for (int l : lines) add({ConType::Tangent, l, circle});
    else for (int p : pts) add({ConType::PointOnEntity, p, circle});
    for (int i = 1; i < n; ++i) add({ConType::Equal, lines[0], lines[static_cast<size_t>(i)]});
    // Waagerechte Unterkante, wenn die Ecke annaehernd so gesetzt wurde
    addAutoHV(lines[0]);
    m_pending.clear();
    resolve();
}

// Langloch (Mitte zu Mitte): zwei Halbkreise, tangential verbunden
void SketchCanvas::slotTo(const QPointF& side)
{
    if (m_pending.size() < 2) return;
    const int c1 = m_pending[0], c2 = m_pending[1];
    const auto A = m_geo.points[static_cast<size_t>(c1)], B = m_geo.points[static_cast<size_t>(c2)];
    const double dx = B.x - A.x, dy = B.y - A.y, len = std::hypot(dx, dy);
    if (len < 1e-6) return;
    const double nx = -dy / len, ny = dx / len;
    const double w = std::abs((side.x() - A.x) * nx + (side.y() - A.y) * ny);
    if (w < 1e-6) return;
    const int a1 = m_geo.addPoint(A.x + nx * w, A.y + ny * w), a2 = m_geo.addPoint(A.x - nx * w, A.y - ny * w);
    const int b1 = m_geo.addPoint(B.x + nx * w, B.y + ny * w), b2 = m_geo.addPoint(B.x - nx * w, B.y - ny * w);
    const int top = m_geo.addLine(a1, b1), bottom = m_geo.addLine(b2, a2);
    const int arcB = m_geo.addArc(c2, b2, b1), arcA = m_geo.addArc(c1, a1, a2);
    const int axis = m_geo.addLine(c1, c2, true);
    auto add = [this](SkConstraint k) { if (m_geo.canAdd(k)) m_geo.addConstraint(k); };
    for (int l : {top, bottom}) for (int a : {arcA, arcB}) add({ConType::Tangent, l, a});
    add({ConType::Equal, arcA, arcB});
    addAutoHV(axis);
    m_pending.clear();
    resolve();
}

// Ecke zweier Linien abrunden: Bogen tangential an beide Linien, Radius bemasst
bool SketchCanvas::filletCorner(int p, double r, const std::string& expr)
{
    std::vector<int> lines;
    for (size_t i = 0; i < m_geo.entities.size(); ++i) {
        const auto& e = m_geo.entities[i];
        if (e.type == SkType::Line && !e.construction && (e.p0 == p || e.p1 == p)) lines.push_back(static_cast<int>(i));
    }
    if (lines.size() != 2) {
        m_message = QString::fromUtf8("Rundung: eine Ecke anklicken, an der genau zwei Linien zusammentreffen.");
        return false;
    }
    const auto P = m_geo.points[static_cast<size_t>(p)];
    auto other = [&](int l) { const auto& e = m_geo.entities[static_cast<size_t>(l)]; return e.p0 == p ? e.p1 : e.p0; };
    const auto A = m_geo.points[static_cast<size_t>(other(lines[0]))], B = m_geo.points[static_cast<size_t>(other(lines[1]))];
    double ux = A.x - P.x, uy = A.y - P.y, vx = B.x - P.x, vy = B.y - P.y;
    const double lu = std::hypot(ux, uy), lv = std::hypot(vx, vy);
    if (lu < 1e-9 || lv < 1e-9) return false;
    ux /= lu; uy /= lu; vx /= lv; vy /= lv;
    const double theta = std::acos(std::clamp(ux * vx + uy * vy, -1.0, 1.0));
    if (theta < 1e-3 || theta > M_PI - 1e-3) { m_message = QString::fromUtf8("Rundung: die Linien sind parallel."); return false; }
    const double t = r / std::tan(theta / 2);
    if (t >= lu || t >= lv) { m_message = QString::fromUtf8("Rundung: Radius ist zu groß für diese Ecke."); return false; }
    const double bx = ux + vx, by = uy + vy, bl = std::hypot(bx, by);
    const double d = r / std::sin(theta / 2);
    const int t1 = m_geo.addPoint(P.x + ux * t, P.y + uy * t);
    const int t2 = m_geo.addPoint(P.x + vx * t, P.y + vy * t);
    const int cp = m_geo.addPoint(P.x + bx / bl * d, P.y + by / bl * d);
    // Linien an die Tangentenpunkte verlegen
    for (int k = 0; k < 2; ++k) {
        auto& e = m_geo.entities[static_cast<size_t>(lines[static_cast<size_t>(k)])];
        (e.p0 == p ? e.p0 : e.p1) = k == 0 ? t1 : t2;
    }
    // Bogen gegen den Uhrzeigersinn: von t1 nach t2, wenn t2 links von (Mitte -> t1) liegt
    const auto C = m_geo.points[static_cast<size_t>(cp)];
    const auto T1 = m_geo.points[static_cast<size_t>(t1)], T2 = m_geo.points[static_cast<size_t>(t2)];
    const double cross = (T1.x - C.x) * (T2.y - C.y) - (T1.y - C.y) * (T2.x - C.x);
    const int arc = cross > 0 ? m_geo.addArc(cp, t1, t2) : m_geo.addArc(cp, t2, t1);
    // Abhaengigkeiten am alten Eckpunkt fallen weg
    std::vector<SkConstraint> kept;
    for (const auto& k : m_geo.constraints) {
        const bool pointCon = k.type == ConType::Coincident || k.type == ConType::Distance || k.type == ConType::DistanceX
            || k.type == ConType::DistanceY || k.type == ConType::Fix || k.type == ConType::PointOnEntity || k.type == ConType::Midpoint;
        if (pointCon && (k.a == p || ((k.type == ConType::Coincident || k.type == ConType::Distance || k.type == ConType::DistanceX
                                       || k.type == ConType::DistanceY) && k.b == p))) continue;
        kept.push_back(k);
    }
    m_geo.constraints = kept;
    m_geo.purgeUnusedPoints();
    // Indizes haben sich evtl. verschoben: Bogen ist die letzte Entitaet
    const int arcIdx = static_cast<int>(m_geo.entities.size()) - 1;
    (void)arc;
    auto add = [this](SkConstraint k) { if (m_geo.canAdd(k)) m_geo.addConstraint(k); };
    add({ConType::Tangent, lines[0], arcIdx});
    add({ConType::Tangent, lines[1], arcIdx});
    SkConstraint rad{ConType::Radius, arcIdx};
    rad.value = r;
    rad.ref.expr = expr;
    rad.labelX = r * 0.7; rad.labelY = r * 0.7;
    tryAdd(rad);
    resolve();
    return true;
}

void SketchCanvas::setVariant(Tool t, int v)
{
    switch (t) {
    case Tool::Rectangle: m_rectMode = std::clamp(v, 0, 3); break;
    case Tool::Circle: m_circleMode = std::clamp(v, 0, 1); break;
    case Tool::Arc: m_arcMode = std::clamp(v, 0, 2); break;
    case Tool::Polygon: m_polyMode = std::clamp(v, 0, 1); break;
    default: return;
    }
    cancelOperation();
    updateStatus();
    update();
}

int SketchCanvas::variant(Tool t) const
{
    switch (t) {
    case Tool::Rectangle: return m_rectMode;
    case Tool::Circle: return m_circleMode;
    case Tool::Arc: return m_arcMode;
    case Tool::Polygon: return m_polyMode;
    default: return 0;
    }
}

// Ecken des Rechtecks fuer die Varianten 1-3 bei Mausposition m (Sketch-Koordinaten)
bool SketchCanvas::rectVariantCorners(const QPointF& m, std::array<QPointF, 4>& out) const
{
    const auto& P = m_geo.points;
    auto pt = [&](int i) { return QPointF(P[static_cast<size_t>(i)].x, P[static_cast<size_t>(i)].y); };
    auto dot = [](QPointF a, QPointF b) { return a.x() * b.x() + a.y() * b.y(); };
    if (m_rectMode == 1 && m_pending.size() == 2) {
        const QPointF A = pt(m_pending[0]), B = pt(m_pending[1]), u = B - A;
        const double len = std::hypot(u.x(), u.y());
        if (len < 1e-9) return false;
        const QPointF n(-u.y() / len, u.x() / len);
        const double w = dot(m - A, n);
        if (std::abs(w) < 1e-6) return false;
        out = {A, B, B + n * w, A + n * w};
        return true;
    }
    if (m_rectMode == 2 && m_pending.size() == 1) {
        const QPointF C = pt(m_pending[0]), d = m - C;
        if (std::abs(d.x()) < 1e-6 || std::abs(d.y()) < 1e-6) return false;
        out = {C - d, QPointF(C.x() + d.x(), C.y() - d.y()), C + d, QPointF(C.x() - d.x(), C.y() + d.y())};
        return true;
    }
    if (m_rectMode == 3 && m_pending.size() == 1 && m_rectDirSet) {
        const QPointF C = pt(m_pending[0]), u = m_rectDir - C;
        const double len = std::hypot(u.x(), u.y());
        if (len < 1e-9) return false;
        const QPointF n(-u.y() / len, u.x() / len);
        const double w = dot(m - C, n);
        if (std::abs(w) < 1e-6) return false;
        out = {C - u - n * w, C + u - n * w, C + u + n * w, C - u + n * w};
        return true;
    }
    return false;
}

void SketchCanvas::addQuad(const std::array<QPointF, 4>& c, int a, int b, int center, bool axisAligned)
{
    std::array<int, 4> p{};
    for (int i = 0; i < 4; ++i) {
        if (i == 0 && a >= 0) p[0] = a;
        else if (i == 1 && b >= 0) p[1] = b;
        else p[static_cast<size_t>(i)] = m_geo.addPoint(c[static_cast<size_t>(i)].x(), c[static_cast<size_t>(i)].y());
    }
    std::array<int, 4> l{};
    for (int i = 0; i < 4; ++i) l[static_cast<size_t>(i)] = m_geo.addLine(p[static_cast<size_t>(i)], p[static_cast<size_t>((i + 1) % 4)]);
    auto add = [this](SkConstraint k) { if (m_geo.canAdd(k)) m_geo.addConstraint(k); };
    if (axisAligned) {
        const bool firstHorizontal = std::abs(c[1].y() - c[0].y()) < 1e-9;
        for (int i = 0; i < 4; ++i)
            add({(i % 2 == 0) == firstHorizontal ? ConType::Horizontal : ConType::Vertical, l[static_cast<size_t>(i)]});
    } else {
        add({ConType::Perpendicular, l[0], l[1]});
        add({ConType::Parallel, l[0], l[2]});
        add({ConType::Parallel, l[1], l[3]});
        addAutoHV(l[0]);
    }
    if (center >= 0) {
        // Konstruktionsdiagonale mit dem Mittelpunkt in ihrer Mitte (wie in Inventor)
        const int d = m_geo.addLine(p[0], p[2], true);
        add({ConType::Midpoint, center, d});
        m_geo.addLine(p[1], p[3], true);
    }
    m_pending.clear();
    m_rectDirSet = false;
    resolve();
}

// Kreis tangential an drei gewaehlte Linien (Inkreis des Dreiecks ihrer Geraden)
void SketchCanvas::tangentCircle()
{
    const auto& P = m_geo.points;
    std::array<int, 3> L{m_picked[0].index, m_picked[1].index, m_picked[2].index};
    m_picked.clear();
    m_selected = {};
    auto line = [&](int i, QPointF& a, QPointF& d) {
        const auto& e = m_geo.entities[static_cast<size_t>(i)];
        a = QPointF(P[e.p0].x, P[e.p0].y);
        d = QPointF(P[e.p1].x, P[e.p1].y) - a;
    };
    auto cut = [&](int i, int j, QPointF& out) {
        QPointF a, d, b, e;
        line(i, a, d);
        line(j, b, e);
        const double den = d.x() * e.y() - d.y() * e.x();
        if (std::abs(den) < 1e-9) return false;
        const double t = ((b.x() - a.x()) * e.y() - (b.y() - a.y()) * e.x()) / den;
        out = a + d * t;
        return true;
    };
    auto addCircleAt = [&](const QPointF& I, double r) {
        const int cp = m_geo.addPoint(I.x(), I.y());
        const int circle = m_geo.addCircle(cp, r);
        for (int l : L)
            if (m_geo.canAdd({ConType::Tangent, l, circle})) m_geo.addConstraint({ConType::Tangent, l, circle});
        resolve();
    };
    QPointF A, B, C; // A gegenueber Linie 0 usw.
    const bool okA = cut(L[1], L[2], A), okB = cut(L[2], L[0], B), okC = cut(L[0], L[1], C);
    if (!okA || !okB || !okC) {
        // Zwei parallele Linien: Kreis liegt mittig dazwischen und beruehrt die dritte
        int i = -1, j = -1, k = -1;
        if (!okC) { i = 0; j = 1; k = 2; } else if (!okA) { i = 1; j = 2; k = 0; } else { i = 2; j = 0; k = 1; }
        QPointF a, d, b, e, c3, f;
        line(L[static_cast<size_t>(i)], a, d);
        line(L[static_cast<size_t>(j)], b, e);
        line(L[static_cast<size_t>(k)], c3, f);
        const double dl = std::hypot(d.x(), d.y()), fl = std::hypot(f.x(), f.y());
        if (dl < 1e-9 || fl < 1e-9 || std::abs(d.x() * f.y() - d.y() * f.x()) < 1e-9 * dl * fl) {
            m_message = QString::fromUtf8("Tangentialer Kreis: die Linien sind alle parallel.");
            return;
        }
        const QPointF n(-d.y() / dl, d.x() / dl);
        const double gap = (b.x() - a.x()) * n.x() + (b.y() - a.y()) * n.y();
        const double r = std::abs(gap) / 2;
        if (r < 1e-9) { m_message = QString::fromUtf8("Tangentialer Kreis: die parallelen Linien liegen aufeinander."); return; }
        const QPointF m0 = a + n * (gap / 2); // Mittellinie: m0 + t*d
        const QPointF nk(-f.y() / fl, f.x() / fl);
        // Mitten der beiden parallelen Linien als Hinweis, auf welcher Seite der dritten der Kreis liegt
        const QPointF hint = (a + d * 0.5 + b + e * 0.5) / 2;
        const double side = ((hint.x() - c3.x()) * nk.x() + (hint.y() - c3.y()) * nk.y()) >= 0 ? 1.0 : -1.0;
        // Mittelpunkt: auf der Mittellinie mit Abstand r von der dritten Linie
        const double den = d.x() * nk.x() + d.y() * nk.y();
        const double t = (side * r - ((m0.x() - c3.x()) * nk.x() + (m0.y() - c3.y()) * nk.y())) / den;
        addCircleAt(m0 + d * t, r);
        return;
    }
    const double a = std::hypot(B.x() - C.x(), B.y() - C.y()), b = std::hypot(C.x() - A.x(), C.y() - A.y()),
                 c = std::hypot(A.x() - B.x(), A.y() - B.y());
    const double per = a + b + c;
    const double area = std::abs((B.x() - A.x()) * (C.y() - A.y()) - (C.x() - A.x()) * (B.y() - A.y())) / 2;
    if (per < 1e-9 || area < 1e-9) { m_message = QString::fromUtf8("Tangentialer Kreis: Linien bilden kein Dreieck."); return; }
    addCircleAt((A * a + B * b + C * c) / per, 2 * area / per);
}

// Bogen nach drei Punkten bzw. tangential: Mittelpunkt, Radius, Startwinkel und Winkel (positiv = gegen den Uhrzeigersinn)
bool SketchCanvas::arcPreview(const QPointF& m, QPointF& ctr, double& r, double& a0, double& sweep) const
{
    const auto& P = m_geo.points;
    auto pt = [&](int i) { return QPointF(P[static_cast<size_t>(i)].x, P[static_cast<size_t>(i)].y); };
    auto ang = [](QPointF c, QPointF p) { return std::atan2(p.y() - c.y(), p.x() - c.x()); };
    auto norm = [](double x) { while (x < 0) x += 2 * M_PI; while (x >= 2 * M_PI) x -= 2 * M_PI; return x; };
    if (m_arcMode == 0 && m_pending.size() == 2) {
        const QPointF S = pt(m_pending[0]), E = pt(m_pending[1]), M = m;
        const double d = 2 * (S.x() * (E.y() - M.y()) + E.x() * (M.y() - S.y()) + M.x() * (S.y() - E.y()));
        if (std::abs(d) < 1e-9) return false;
        const double s2 = S.x() * S.x() + S.y() * S.y(), e2 = E.x() * E.x() + E.y() * E.y(), m2 = M.x() * M.x() + M.y() * M.y();
        ctr = QPointF((s2 * (E.y() - M.y()) + e2 * (M.y() - S.y()) + m2 * (S.y() - E.y())) / d,
                      (s2 * (M.x() - E.x()) + e2 * (S.x() - M.x()) + m2 * (E.x() - S.x())) / d);
        r = std::hypot(S.x() - ctr.x(), S.y() - ctr.y());
        a0 = ang(ctr, S);
        const double toE = norm(ang(ctr, E) - a0), toM = norm(ang(ctr, M) - a0);
        sweep = toM < toE ? toE : -(2 * M_PI - toE); // durch den dritten Punkt
        return true;
    }
    if (m_arcMode == 2 && m_pending.size() == 1) {
        const int s = m_pending[0];
        QPointF t;
        bool found = false;
        for (const auto& e : m_geo.entities) {
            if (e.type != SkType::Line || e.construction || (e.p0 != s && e.p1 != s)) continue;
            t = pt(s) - pt(e.p0 == s ? e.p1 : e.p0); // Richtung aus der Linie heraus
            found = true;
            break;
        }
        const double tl = std::hypot(t.x(), t.y());
        if (!found || tl < 1e-9) return false;
        t /= tl;
        const QPointF S = pt(s), n(-t.y(), t.x()), D = m - S;
        const double dn = D.x() * n.x() + D.y() * n.y();
        if (std::abs(dn) < 1e-9) return false;
        const double rs = (D.x() * D.x() + D.y() * D.y()) / (2 * dn); // vorzeichenbehaftet: links positiv
        ctr = S + n * rs;
        r = std::abs(rs);
        a0 = ang(ctr, S);
        const double toE = norm(ang(ctr, m) - a0);
        sweep = rs > 0 ? toE : -(2 * M_PI - toE);
        return true;
    }
    return false;
}

int SketchCanvas::circleTo(double r)
{
    if (m_pending.empty() || r <= 1e-6) return -1;
    const int c = m_geo.addCircle(m_pending[0], r);
    m_pending.clear();
    resolve();
    return c;
}

// --- Dynamische Eingabe ------------------------------------------------------------------------

void SketchCanvas::updateDynFields()
{
    std::vector<QString> labels;
    const bool drawing = m_tool == Tool::Line || (m_tool == Tool::Rectangle && m_rectMode == 0) || (m_tool == Tool::Circle && m_circleMode == 0);
    if (drawing && m_pending.empty()) labels = {"X", "Y"};
    else if (m_tool == Tool::Line) labels = {QString::fromUtf8("Länge"), "Winkel"};
    else if (m_tool == Tool::Rectangle && m_rectMode == 0) labels = {"Breite", QString::fromUtf8("Höhe")};
    else if (m_tool == Tool::Circle && m_circleMode == 0) labels = {"Durchmesser"};

    bool same = labels.size() == m_dyn.size();
    for (size_t i = 0; same && i < labels.size(); ++i) same = labels[i] == m_dyn[i].label;
    if (!same) {
        m_dynEngaged = false;
        m_dyn.clear();
        for (const auto& l : labels) m_dyn.push_back({l, {}, 0});
        m_dynActive = 0;
    }
    if (m_dyn.empty()) return;

    const QPointF m = toSketch(m_mouse);
    const auto& P = m_geo.points;
    if (m_pending.empty()) {
        m_dyn[0].live = m.x();
        m_dyn[1].live = m.y();
    } else if (m_tool == Tool::Line) {
        const auto& a = P[m_pending.back()];
        m_dyn[0].live = std::hypot(m.x() - a.x, m.y() - a.y);
        m_dyn[1].live = std::atan2(m.y() - a.y, m.x() - a.x) * 180.0 / M_PI;
    } else if (m_tool == Tool::Rectangle) {
        const auto& a = P[m_pending.front()];
        m_dyn[0].live = std::abs(m.x() - a.x);
        m_dyn[1].live = std::abs(m.y() - a.y);
    } else if (m_tool == Tool::Circle) {
        const auto& a = P[m_pending.front()];
        m_dyn[0].live = 2.0 * std::hypot(m.x() - a.x, m.y() - a.y);
    }
}

bool SketchCanvas::dynValue(int i, double& v, std::string* expr) const
{
    const auto& f = m_dyn[static_cast<size_t>(i)];
    if (f.text.isEmpty()) { v = f.live; return false; }
    const std::string st = f.text.trimmed().toStdString();
    try {
        if (fw::isPlainNumber(st)) {
            v = fw::evaluate(st, {});
            if (expr) expr->clear();
            return true;
        }
    } catch (...) {
        v = f.live;
        return false;
    }
    QString err;
    if (evaluate(f.text.trimmed(), v, err)) {
        if (expr) *expr = st;
        return true;
    }
    v = f.live;
    return false;
}

QPointF SketchCanvas::dynTarget() const
{
    const QPointF m = toSketch(m_mouse);
    if (m_dyn.empty()) return m;
    const auto& P = m_geo.points;
    double v0 = 0, v1 = 0;
    dynValue(0, v0);
    if (m_dyn.size() > 1) dynValue(1, v1);
    if (m_pending.empty()) return {v0, v1};
    if (m_tool == Tool::Line) {
        const auto& a = P[m_pending.back()];
        const double ang = v1 * M_PI / 180.0;
        return {a.x + v0 * std::cos(ang), a.y + v0 * std::sin(ang)};
    }
    if (m_tool == Tool::Rectangle) {
        const auto& a = P[m_pending.front()];
        const double sx = m.x() >= a.x ? 1.0 : -1.0, sy = m.y() >= a.y ? 1.0 : -1.0;
        return {a.x + sx * v0, a.y + sy * v1};
    }
    if (m_tool == Tool::Circle) {
        const auto& a = P[m_pending.front()];
        const double ang = std::atan2(m.y() - a.y, m.x() - a.x);
        return {a.x + v0 / 2.0 * std::cos(ang), a.y + v0 / 2.0 * std::sin(ang)};
    }
    return m;
}

void SketchCanvas::commitDynamic()
{
    if (m_dyn.empty()) return;
    std::string e0;
    double v0 = 0;
    const bool t0 = dynValue(0, v0, &e0);
    const QPointF target = dynTarget();
    auto newPoint = [this](const QPointF& q) {
        // Vorhandenen Punkt an genau dieser Stelle wiederverwenden
        for (size_t i = 0; i < m_geo.points.size(); ++i)
            if (std::hypot(m_geo.points[i].x - q.x(), m_geo.points[i].y - q.y()) < 1e-9) return static_cast<int>(i);
        return m_geo.addPoint(q.x(), q.y());
    };
    auto addDim = [this](SkConstraint c, double value, const std::string& expr) {
        c.value = value;
        c.ref.expr = expr;
        // Masszahl etwas neben die Kante legen
        c.labelX = c.type == ConType::DistanceY ? -18.0 / m_scale : 0.0;
        c.labelY = c.type == ConType::DistanceX ? -18.0 / m_scale : 0.0;
        nameDimension(c);
        if (m_geo.canAdd(c)) m_geo.addConstraint(c);
        resolve();
    };

    if (m_pending.empty()) {
        const int p = newPoint(target);
        m_pending.push_back(p);
    } else if (m_tool == Tool::Line) {
        const int line = lineTo(newPoint(target), false);
        if (line >= 0 && t0) {
            const auto& l = m_geo.entities[static_cast<size_t>(line)];
            addDim({ConType::Distance, l.p0, l.p1}, v0, e0);
        }
    } else if (m_tool == Tool::Rectangle) {
        const auto& a = m_geo.points[m_pending.front()];
        const double dx = target.x() - a.x, dy = target.y() - a.y;
        const auto lines = rectTo(newPoint(target));
        if (lines[0] >= 0) {
            const auto& l0 = m_geo.entities[static_cast<size_t>(lines[0])];
            const auto& l1 = m_geo.entities[static_cast<size_t>(lines[1])];
            const int l1p0 = l1.p0, l1p1 = l1.p1;
            if (t0) addDim({ConType::DistanceX, l0.p0, l0.p1}, dx, e0);
            // Hoehe erst jetzt auswerten: darf sich auf die eben angelegte Breite beziehen ("d0 / 2")
            double h = 0;
            std::string eh;
            if (m_dyn.size() > 1 && dynValue(1, h, &eh)) addDim({ConType::DistanceY, l1p0, l1p1}, dy < 0 ? -h : h, eh);
        }
    } else if (m_tool == Tool::Circle) {
        const int c = circleTo(v0 / 2.0);
        if (c >= 0 && t0) addDim({ConType::Diameter, c}, v0, e0);
    }
    resolve();
    for (auto& f : m_dyn) f.text.clear();
    m_dynActive = 0;
    m_dynEngaged = false;
    updateDynFields();
    updateStatus();
    update();
}

bool SketchCanvas::dynKey(QKeyEvent* e)
{
    if (m_dyn.empty()) return false;
    auto& f = m_dyn[static_cast<size_t>(m_dynActive)];
    const QString t = e->text();
    const bool typing = !f.text.isEmpty() || m_dynEngaged;
    if (e->key() == Qt::Key_Tab || e->key() == Qt::Key_Backtab) {
        m_dynEngaged = true;
        m_dynActive = (m_dynActive + (e->key() == Qt::Key_Tab ? 1 : static_cast<int>(m_dyn.size()) - 1)) % static_cast<int>(m_dyn.size());
        update();
        return true;
    }
    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
        commitDynamic();
        return true;
    }
    if (e->key() == Qt::Key_Backspace && typing) {
        f.text.chop(1);
        update();
        return true;
    }
    if (e->key() == Qt::Key_Escape && m_dynEngaged) {
        for (auto& d : m_dyn) d.text.clear();
        m_dynEngaged = false;
        update();
        return true;
    }
    if (t.size() == 1) {
        const QChar c = t[0];
        // Neue Eingabe beginnt mit Ziffer, Vorzeichen, Komma oder Klammer; danach ist alles erlaubt (Parameternamen)
        const bool starts = c.isDigit() || c == '-' || c == '.' || c == ',' || c == '(';
        if ((typing && c.isPrint()) || (!typing && starts)) {
            m_dynEngaged = true;
            f.text += c;
            update();
            return true;
        }
    }
    return false;
}

void SketchCanvas::mouseMoveEvent(QMouseEvent* e)
{
    const QPointF pos = e->position();
    if (m_panning) {
        const QPointF d = pos - m_panStart;
        m_center -= QPointF(d.x() / m_scale, -d.y() / m_scale);
        m_panStart = pos;
    } else if (m_dragPoint > 0) {
        const QPointF s = toSketch(pos) - m_dragOffset;
        m_lastSolve = m_geo.drag(m_dragPoint, s.x(), s.y());
        updateStatus();
    } else if (m_dragLabel >= 0) {
        auto& c = m_geo.constraints[static_cast<size_t>(m_dragLabel)];
        const QPointF a = constraintAnchor(c);
        const QPointF s = toSketch(pos);
        c.labelX = s.x() - a.x();
        c.labelY = s.y() - a.y();
    } else if (!m_banding) {
        m_hover = hitTest(pos);
    }
    m_mouse = pos;
    updateDynFields();
    update();
}

void SketchCanvas::mouseReleaseEvent(QMouseEvent* e)
{
    if (e->button() == Qt::MiddleButton) m_panning = false;
    if (e->button() == Qt::LeftButton) {
        if (m_banding) {
            m_banding = false;
            const QRectF band = QRectF(m_bandStart, e->position()).normalized();
            if (band.width() > 4 || band.height() > 4) {
                for (size_t i = 0; i < m_geo.entities.size(); ++i) {
                    const auto& en = m_geo.entities[i];
                    const auto poly = en.type == SkType::Text ? textBox(m_geo, en) : entityPolyline(m_geo, static_cast<int>(i), 32);
                    const bool inside = !poly.empty() && std::all_of(poly.begin(), poly.end(), [&](const std::pair<double, double>& q) {
                        return band.contains(toScreen(q.first, q.second)); });
                    if (inside) m_multi.insert(static_cast<int>(i));
                }
            }
            update();
        }
        if (m_dragPoint > 0) resolve();
        m_dragPoint = -1;
        m_dragLabel = -1;
    }
}

void SketchCanvas::mouseDoubleClickEvent(QMouseEvent* e)
{
    if (m_tool == Tool::Spline && m_pending.size() >= 2) {
        finishSpline(false);
        updateStatus();
        update();
        return;
    }
    const Hit h = hitTest(e->position());
    if (h.kind == Hit::Constraint) editDimension(h.index);
    else if (h.kind == Hit::Entity && m_geo.entities[static_cast<size_t>(h.index)].type == SkType::Text) {
        m_dragPoint = -1;
        editText(h.index, false);
    }
}

bool SketchCanvas::editText(int entity, bool isNew)
{
    SkEntity e = m_geo.entities[static_cast<size_t>(entity)];
    const bool ok = textDialog(this, e, [this, entity](const SkEntity& v) {
        m_geo.entities[static_cast<size_t>(entity)] = v;
        update();
    });
    if (!ok) {
        if (isNew) m_geo.removeEntity(entity);
        update();
        return false;
    }
    m_geo.entities[static_cast<size_t>(entity)] = e;
    m_lastTextHeight = e.r;
    m_lastTextFont = e.font;
    resolve();
    updateStatus();
    update();
    return true;
}

void SketchCanvas::editDimension(int index)
{
    auto& c = m_geo.constraints[static_cast<size_t>(index)];
    if (!c.driving) {
        m_message = QString::fromUtf8("Getriebene Bemaßungen zeigen nur den Wert an.");
        updateStatus();
        return;
    }
    double v = 0;
    std::string expr;
    const QString label = QString::fromUtf8(constraintName(c.type)) +
        (c.ref.param.empty() ? QString() : QString(" (%1)").arg(QString::fromStdString(c.ref.param)));
    const QPointF at = dimensionTextRect(index).center();
    if (!askValue(QString::fromUtf8("Bemaßung bearbeiten"), label,
                  c.ref.expr.empty() ? ValueEdit::format(std::abs(c.value)) : QString::fromStdString(c.ref.expr), v, expr, &at))
        return;
    const double old = c.value;
    const std::string oldExpr = c.ref.expr;
    c.value = c.value < 0 ? -v : v;
    c.ref.expr = expr;
    resolve();
    if (m_lastSolve.status != SolveStatus::Ok) {
        m_geo.constraints[static_cast<size_t>(index)].value = old;
        m_geo.constraints[static_cast<size_t>(index)].ref.expr = oldExpr;
        resolve();
        m_message = QString::fromUtf8("Dieser Wert lässt sich nicht erreichen.");
        updateStatus();
    }
}

void SketchCanvas::wheelEvent(QWheelEvent* e)
{
    const QPointF before = toSketch(e->position());
    const double factor = std::pow(1.0015, e->angleDelta().y());
    m_scale = std::clamp(m_scale * factor, 0.05, 2000.0);
    const QPointF after = toSketch(e->position());
    m_center += before - after;
    update();
}

bool SketchCanvas::event(QEvent* e)
{
    // Tab wechselt zwischen den Feldern der dynamischen Eingabe statt den Fokus zu verschieben
    if (e->type() == QEvent::KeyPress && !m_dyn.empty()) {
        auto* k = static_cast<QKeyEvent*>(e);
        if (k->key() == Qt::Key_Tab || k->key() == Qt::Key_Backtab) {
            keyPressEvent(k);
            return true;
        }
    }
    return QWidget::event(e);
}

void SketchCanvas::keyPressEvent(QKeyEvent* e)
{
    if (dynKey(e)) return;
    switch (e->key()) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (m_tool == Tool::Spline && m_pending.size() >= 2) { finishSpline(false); updateStatus(); update(); return; }
        if (isCopyTool() && !m_copyStep2 && !m_multi.empty()) {
            m_copyStep2 = true;
            if (m_tool == Tool::RectPattern) copyStep({});
            updateStatus();
            update();
            return;
        }
        QWidget::keyPressEvent(e);
        return;
    case Qt::Key_Escape:
        if (!m_pending.empty() || !m_picked.empty() || m_offsetEntity >= 0 || m_copyStep2) cancelOperation();
        else setTool(Tool::Select);
        update();
        return;
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        deleteSelection();
        return;
    case Qt::Key_L: setTool(Tool::Line); return;
    case Qt::Key_C: setTool(Tool::Circle); return;
    case Qt::Key_A: setTool(Tool::Arc); return;
    case Qt::Key_R: setTool(Tool::Rectangle); return;
    case Qt::Key_D: setTool(Tool::Dimension); return;
    case Qt::Key_X: setTool(Tool::Trim); return;
    case Qt::Key_O: setTool(Tool::Offset); return;
    case Qt::Key_T: setTool(Tool::Text); return;
    default: QWidget::keyPressEvent(e);
    }
}

void SketchCanvas::deleteSelection()
{
    if (m_multi.size() > 1 || (m_multi.size() == 1 && m_selected.kind != Hit::Point && m_selected.kind != Hit::Constraint)) {
        for (auto it = m_multi.rbegin(); it != m_multi.rend(); ++it) m_geo.removeEntity(*it);
        m_multi.clear();
        m_selected = {};
        m_hover = {};
        resolve();
        return;
    }
    switch (m_selected.kind) {
    case Hit::Entity:
        m_geo.removeEntity(m_selected.index);
        break;
    case Hit::Constraint:
        m_geo.removeConstraint(m_selected.index);
        break;
    case Hit::Point: {
        if (m_selected.index == 0) return;
        m_geo.points[static_cast<size_t>(m_selected.index)].center = false;
        for (int i = static_cast<int>(m_geo.entities.size()) - 1; i >= 0; --i) {
            const auto& en = m_geo.entities[static_cast<size_t>(i)];
            if (en.p0 == m_selected.index || en.p1 == m_selected.index || en.p2 == m_selected.index
                || std::find(en.pts.begin(), en.pts.end(), m_selected.index) != en.pts.end()) m_geo.removeEntity(i);
        }
        m_geo.purgeUnusedPoints();
        break;
    }
    case Hit::None:
        return;
    }
    m_selected = {};
    m_hover = {};
    resolve();
}

void SketchCanvas::toggleConstruction()
{
    if (!m_multi.empty()) {
        for (int i : m_multi) m_geo.entities[static_cast<size_t>(i)].construction = !m_geo.entities[static_cast<size_t>(i)].construction;
        update();
        return;
    }
    if (m_selected.kind != Hit::Entity) {
        m_message = QString::fromUtf8("Zuerst mit „Auswählen“ eine Linie, einen Kreis oder Bogen anklicken.");
        updateStatus();
        return;
    }
    auto& e = m_geo.entities[static_cast<size_t>(m_selected.index)];
    e.construction = !e.construction;
    update();
}

void SketchCanvas::updateStatus()
{
    QString hint;
    switch (m_tool) {
    case Tool::Select: hint = "Auswählen: Punkte ziehen, Maße doppelklicken, Entf löscht"; break;
    case Tool::Line: hint = m_pending.empty() ? "Linie: Startpunkt klicken" : "Linie: nächsten Punkt klicken (Rechtsklick beendet)"; break;
    case Tool::Rectangle:
        if (m_rectMode == 1) hint = m_pending.empty() ? "Rechteck (drei Punkte): erste Ecke klicken" : m_pending.size() == 1 ? "Rechteck (drei Punkte): zweite Ecke klicken (legt die Richtung fest)" : "Rechteck (drei Punkte): Breite festlegen";
        else if (m_rectMode == 2) hint = m_pending.empty() ? "Rechteck (Mittelpunkt): Mittelpunkt klicken" : "Rechteck (Mittelpunkt): Ecke klicken";
        else if (m_rectMode == 3) hint = m_pending.empty() ? "Rechteck (drei Punkte Mittelpunkt): Mittelpunkt klicken" : !m_rectDirSet ? "Rechteck: Mitte einer Seite klicken (legt die Richtung fest)" : "Rechteck: Breite festlegen";
        else hint = m_pending.empty() ? "Rechteck: erste Ecke klicken" : "Rechteck: gegenüberliegende Ecke klicken";
        break;
    case Tool::Circle:
        if (m_circleMode == 1) hint = QString::fromUtf8("Tangentialer Kreis: drei Linien anklicken (%1 von 3)").arg(m_picked.size());
        else hint = m_pending.empty() ? "Kreis: Mittelpunkt klicken" : "Kreis: Radius festlegen";
        break;
    case Tool::Arc:
        if (m_arcMode == 0) hint = m_pending.empty() ? "Bogen (drei Punkte): Startpunkt klicken" : m_pending.size() == 1 ? "Bogen (drei Punkte): Endpunkt klicken" : "Bogen (drei Punkte): Punkt auf dem Bogen klicken";
        else if (m_arcMode == 2) hint = m_pending.empty() ? "Tangentialer Bogen: Endpunkt einer Linie klicken" : "Tangentialer Bogen: Endpunkt klicken";
        else hint = m_pending.empty() ? "Bogen: Mittelpunkt klicken" : (m_pending.size() == 1 ? "Bogen: Startpunkt klicken" : "Bogen: Endpunkt klicken (gegen den Uhrzeigersinn)");
        break;
    case Tool::Polygon: hint = m_pending.empty() ? QString::fromUtf8("Polygon (%1 Ecken): Mittelpunkt klicken").arg(m_polySides)
                                                 : QString::fromUtf8("Polygon: Ecke klicken"); break;
    case Tool::Slot: hint = m_pending.empty() ? QString::fromUtf8("Langloch: ersten Bogenmittelpunkt klicken")
                          : m_pending.size() == 1 ? QString::fromUtf8("Langloch: zweiten Bogenmittelpunkt klicken")
                                                  : QString::fromUtf8("Langloch: Breite festlegen"); break;
    case Tool::SketchFillet: hint = QString::fromUtf8("Rundung: Ecke zwischen zwei Linien anklicken"); break;
    case Tool::Point: hint = QString::fromUtf8("Punkt: Bohrungsmitte klicken (Esc beendet)"); break;
    case Tool::Text: hint = QString::fromUtf8("Text: Einfügepunkt klicken (unten links) · vorhandenen Text anklicken zum Bearbeiten"); break;
    case Tool::Spline: hint = m_pending.empty() ? QString::fromUtf8("Spline: ersten Punkt klicken")
                           : QString::fromUtf8("Spline: weitere Punkte klicken · Doppelklick, Enter oder Rechtsklick beendet · Klick auf den ersten Punkt schließt"); break;
    case Tool::Ellipse: hint = m_pending.empty() ? QString::fromUtf8("Ellipse: Mittelpunkt klicken")
                            : m_pending.size() == 1 ? QString::fromUtf8("Ellipse: Ende der ersten Achse klicken")
                                                    : QString::fromUtf8("Ellipse: Breite festlegen"); break;
    case Tool::Trim: hint = QString::fromUtf8("Stutzen: Stück anklicken, das bis zu den nächsten Schnittpunkten entfernt wird"); break;
    case Tool::Extend: hint = QString::fromUtf8("Dehnen: Linie oder Bogen nahe dem freien Ende anklicken"); break;
    case Tool::Offset: hint = m_offsetEntity < 0 ? QString::fromUtf8("Versatz: Linie, Bogen oder Kreis anklicken")
                                                 : QString::fromUtf8("Versatz: Seite und Abstand mit der Maus wählen, klicken"); break;
    case Tool::Mirror:
    case Tool::RectPattern:
    case Tool::CircPattern:
        if (!m_copyStep2) hint = QString::fromUtf8("%1: Geometrie anklicken (%2 gewählt) · Enter oder Rechtsklick: weiter")
                                     .arg(m_tool == Tool::Mirror ? "Spiegeln" : "Muster").arg(m_multi.size());
        else if (m_tool == Tool::Mirror) hint = QString::fromUtf8("Spiegeln: Spiegellinie anklicken");
        else if (m_tool == Tool::CircPattern) hint = QString::fromUtf8("Rundes Muster: Mittelpunkt anklicken (Punkt, Kreis oder Bogen)");
        else hint = QString::fromUtf8("Rechteckiges Muster");
        break;
    case Tool::Dimension: hint = m_picked.empty() ? "Bemaßung: Linie, Kreis/Bogen oder Punkt wählen" : "Bemaßung: zweites Objekt wählen oder Maß platzieren"; break;
    default:
        hint = QString::fromUtf8("%1: Objekte nacheinander wählen").arg(QString::fromUtf8(constraintName(
            m_tool == Tool::Coincident ? ConType::Coincident : m_tool == Tool::Horizontal ? ConType::Horizontal
            : m_tool == Tool::Vertical ? ConType::Vertical : m_tool == Tool::Parallel ? ConType::Parallel
            : m_tool == Tool::Perpendicular ? ConType::Perpendicular : m_tool == Tool::Tangent ? ConType::Tangent
            : m_tool == Tool::Equal ? ConType::Equal : m_tool == Tool::Fix ? ConType::Fix : ConType::Midpoint)));
        break;
    }
    QString state;
    if (m_lastSolve.status == SolveStatus::Conflict) state = QString::fromUtf8("⚠ Abhängigkeiten widersprechen sich");
    else if (m_lastSolve.dof == 0) state = QString::fromUtf8("Vollständig bestimmt");
    else state = QString::fromUtf8("Noch %1 Freiheitsgrad(e) offen").arg(m_lastSolve.dof);
    QString text = state + "   ·   " + QString::fromUtf8(hint.toUtf8());
    if (!m_message.isEmpty()) text += "   ·   " + m_message;
    emit statusChanged(text);
}

void SketchCanvas::finishSpline(bool closed)
{
    std::vector<int> pts = m_pending;
    if (closed) pts.push_back(pts.front());
    if (pts.size() >= (closed ? 4u : 2u)) m_geo.addSpline(pts);
    m_pending.clear();
    resolve();
}

void SketchCanvas::copyStep(const Hit& h)
{
    std::vector<int> ents(m_multi.begin(), m_multi.end());
    std::vector<int> made;
    if (m_tool == Tool::Mirror) {
        if (h.kind != Hit::Entity || m_geo.entities[static_cast<size_t>(h.index)].type != SkType::Line) {
            m_message = QString::fromUtf8("Bitte eine Linie als Spiegellinie anklicken.");
            return;
        }
        made = mirrorEntities(m_geo, ents, h.index);
    } else if (m_tool == Tool::RectPattern) {
        static int n1 = 3, n2 = 1;
        static double s1 = 10, s2 = 10, ang = 360;
        if (!patternDialog(this, false, n1, s1, n2, s2, ang)) { m_copyStep2 = false; return; }
        made = rectPatternEntities(m_geo, ents, n1, s1, 0, n2, 0, s2);
    } else {
        double cx = 0, cy = 0;
        if (h.kind == Hit::Point) {
            cx = m_geo.points[static_cast<size_t>(h.index)].x;
            cy = m_geo.points[static_cast<size_t>(h.index)].y;
        } else if (h.kind == Hit::Entity && isRoundEntity(m_geo.entities[static_cast<size_t>(h.index)])) {
            const int c = m_geo.entities[static_cast<size_t>(h.index)].p0;
            cx = m_geo.points[static_cast<size_t>(c)].x;
            cy = m_geo.points[static_cast<size_t>(c)].y;
        } else {
            m_message = QString::fromUtf8("Mittelpunkt anklicken: einen Punkt, Kreis oder Bogen (der Ursprung ist auch ein Punkt).");
            return;
        }
        static int n = 6, dummyN = 1;
        static double ang = 360, d1 = 0, d2 = 0;
        if (!patternDialog(this, true, n, d1, dummyN, d2, ang)) { m_copyStep2 = false; return; }
        made = circPatternEntities(m_geo, ents, cx, cy, n, ang);
    }
    m_message = QString::fromUtf8("%1 Objekt(e) erstellt").arg(made.size());
    m_multi.clear();
    m_copyStep2 = false;
    resolve();
    updateStatus();
}
