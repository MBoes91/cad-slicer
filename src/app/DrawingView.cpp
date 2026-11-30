#include "app/DrawingView.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <map>

namespace {

// Blattaufteilung nach DIN: Heftrand links 20 mm, sonst 10 mm, Schriftfeld 180 x 30 mm unten rechts
constexpr double kLeft = 20, kMargin = 10, kTitleW = 180, kTitleH = 30;

QString num(double v)
{
    QString s = QString::number(std::round(v * 100) / 100, 'f', 2);
    while (s.contains('.') && (s.endsWith('0') || s.endsWith('.'))) s.chop(1);
    s.replace('.', ',');
    return s;
}

QPen pen(double w, Qt::PenStyle st = Qt::SolidLine)
{
    QPen p(Qt::black, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    if (st == Qt::DashLine) p.setDashPattern({3.0 / w, 1.5 / w});
    else if (st == Qt::DashDotLine) p.setDashPattern({8.0 / w, 1.5 / w, 0.5 / w, 1.5 / w});
    return p;
}

// Text mit Schrifthoehe h (mm, Grossbuchstaben). align: Qt::AlignLeft/HCenter/Right | AlignBottom/VCenter/Top
void text(QPainter& p, QPointF at, const QString& t, double h, int align, double angle = 0, bool bold = false)
{
    constexpr double k = 20; // Unterteilung, damit die Schrift ganzzahlige Pixelgroessen bekommt
    p.save();
    p.translate(at);
    p.rotate(angle);
    p.scale(1 / k, 1 / k);
    QFont f(QStringLiteral("DejaVu Sans"));
    f.setStyleHint(QFont::SansSerif);
    f.setPixelSize(std::max(1, static_cast<int>(std::lround(h * k / 0.72))));
    f.setBold(bold);
    p.setFont(f);
    const QFontMetricsF fm(f);
    const double w = fm.horizontalAdvance(t), cap = fm.capHeight();
    double x = 0, y = 0;
    if (align & Qt::AlignHCenter) x = -w / 2;
    else if (align & Qt::AlignRight) x = -w;
    if (align & Qt::AlignVCenter) y = cap / 2;
    else if (align & Qt::AlignTop) y = cap;
    p.setPen(Qt::black);
    p.drawText(QPointF(x, y), t);
    p.restore();
}

void arrowHead(QPainter& p, QPointF tip, QPointF from)
{
    const QPointF d = tip - from;
    const double len = std::hypot(d.x(), d.y());
    if (len < 1e-9) return;
    const QPointF u = d / len, n(-u.y(), u.x());
    QPolygonF tri;
    tri << tip << tip - u * 3.0 + n * 0.5 << tip - u * 3.0 - n * 0.5;
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::black);
    p.drawPolygon(tri);
    p.restore();
}

// Waagerechtes Mass zwischen x1 und x2; Bezugskante bei yRef, Masslinie bei yLine
void dimH(QPainter& p, double x1, double x2, double yRef, double yLine, double value)
{
    p.setPen(pen(0.25));
    const double s = yLine < yRef ? -1 : 1;
    for (double x : {x1, x2}) p.drawLine(QPointF(x, yRef + s * 1.0), QPointF(x, yLine + s * 2.0));
    p.drawLine(QPointF(x1, yLine), QPointF(x2, yLine));
    arrowHead(p, QPointF(x1, yLine), QPointF(x2, yLine));
    arrowHead(p, QPointF(x2, yLine), QPointF(x1, yLine));
    text(p, QPointF((x1 + x2) / 2, yLine - 1.0), num(value), 3.5, Qt::AlignHCenter | Qt::AlignBottom);
}

// Senkrechtes Mass zwischen y1 und y2; Bezugskante bei xRef, Masslinie bei xLine (Text von rechts lesbar)
void dimV(QPainter& p, double y1, double y2, double xRef, double xLine, double value)
{
    p.setPen(pen(0.25));
    const double s = xLine < xRef ? -1 : 1;
    for (double y : {y1, y2}) p.drawLine(QPointF(xRef + s * 1.0, y), QPointF(xLine + s * 2.0, y));
    p.drawLine(QPointF(xLine, y1), QPointF(xLine, y2));
    arrowHead(p, QPointF(xLine, y1), QPointF(xLine, y2));
    arrowHead(p, QPointF(xLine, y2), QPointF(xLine, y1));
    text(p, QPointF(xLine - 1.0, (y1 + y2) / 2), num(value), 3.5, Qt::AlignHCenter | Qt::AlignBottom, -90);
}

// Verschiedene Lagen der Kreismitten (x bzw. y), aufsteigend
std::vector<double> centerPositions(const fw::ProjectedView& v, bool xAxis)
{
    std::vector<double> out;
    for (const auto& c : v.circles) {
        const double d = xAxis ? c.cx - v.xmin : c.cy - v.ymin;
        if (d < 1e-3 || d > (xAxis ? v.width() : v.height()) - 1e-3) continue;
        bool dup = false;
        for (double o : out) dup = dup || std::abs(o - d) < 0.01;
        if (!dup) out.push_back(d);
    }
    std::sort(out.begin(), out.end());
    return out;
}

void titleBlock(QPainter& p, const DrawingSheet& s)
{
    const double x0 = s.width - kMargin - kTitleW, y0 = s.height - kMargin - kTitleH;
    p.setPen(pen(0.7));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(x0, y0, kTitleW, kTitleH));
    p.setPen(pen(0.25));
    p.drawLine(QPointF(x0, y0 + 10), QPointF(x0 + kTitleW, y0 + 10));
    p.drawLine(QPointF(x0, y0 + 20), QPointF(x0 + kTitleW, y0 + 20));
    // Zeile 1: Gezeichnet | Datum | Werkstoff
    p.drawLine(QPointF(x0 + 60, y0), QPointF(x0 + 60, y0 + 10));
    p.drawLine(QPointF(x0 + 100, y0), QPointF(x0 + 100, y0 + 10));
    // Zeile 2: Benennung | Massstab
    p.drawLine(QPointF(x0 + 140, y0 + 10), QPointF(x0 + 140, y0 + 30));
    // Zeile 3: Zeichnungsnummer | Masse | Blatt
    p.drawLine(QPointF(x0 + 100, y0 + 20), QPointF(x0 + 100, y0 + 30));
    auto cell = [&](double x, double y, const QString& label, const QString& value, double h = 3.5, bool bold = false) {
        text(p, QPointF(x + 1.5, y + 1.5), label, 1.8, Qt::AlignLeft | Qt::AlignTop);
        text(p, QPointF(x + 1.5, y + (h > 4 ? 9.3 : 8.5)), value, h, Qt::AlignLeft | Qt::AlignBottom, 0, bold);
    };
    cell(x0, y0, "Gezeichnet", s.author);
    cell(x0 + 60, y0, "Datum", s.date);
    cell(x0 + 100, y0, "Werkstoff", s.material);
    cell(x0, y0 + 10, "Benennung", s.title, 5, true);
    cell(x0 + 140, y0 + 10, QString::fromUtf8("Maßstab"), s.scaleText, 5);
    cell(x0, y0 + 20, "Zeichnungsnummer", s.number);
    cell(x0 + 100, y0 + 20, "Masse", s.mass);
    cell(x0 + 140, y0 + 20, "Blatt", QString::fromUtf8("1 / 1   %1").arg(s.format));
    text(p, QPointF(x0 + kTitleW - 1.5, y0 - 1.5), "FormWerk", 1.8, Qt::AlignRight | Qt::AlignBottom);
}

} // namespace

DrawingSheet layoutDrawing(const TopoDS_Shape& body, bool a3, double scale, bool hidden, bool iso, bool dims)
{
    DrawingSheet s;
    s.width = a3 ? 420 : 297;
    s.height = a3 ? 297 : 210;
    s.format = a3 ? "A3" : "A4";
    s.dims = dims;
    if (body.IsNull()) return s;
    const fw::ProjectedView front = fw::projectView(body, fw::DrawingDir::Front, hidden);
    const fw::ProjectedView top = fw::projectView(body, fw::DrawingDir::Top, hidden);
    const fw::ProjectedView left = fw::projectView(body, fw::DrawingDir::Left, hidden);
    if (front.empty()) return s;

    const double g = dims ? 22 : 12;
    const double below = dims ? 7.0 * static_cast<double>(centerPositions(top, true).size()) : 0;
    const double right = dims ? 7.0 * static_cast<double>(centerPositions(top, false).size()) : 0;
    const double areaL = kLeft, areaT = kMargin, areaR = s.width - kMargin, areaB = s.height - kMargin;
    const double titleTop = areaB - kTitleH, titleLeft = areaR - kTitleW;
    if (scale <= 0) {
        scale = std::min(fw::standardScale(front.width() + left.width(), areaR - areaL - 3 * g - right),
                         fw::standardScale(front.height() + top.height(), areaB - areaT - 3 * g - below));
        // Seitenansicht darf nicht ins Schriftfeld ragen
        scale = std::min(scale, fw::standardScale(front.height(), titleTop - areaT - 2 * g));
        // Draufsicht samt Lagemassen darf das Schriftfeld nicht beruehren: sonst naechstkleinerer Massstab
        for (int guard = 0; guard < 10; ++guard) {
            const double bottom = areaT + g + (front.height() + top.height()) * scale + g + below + 4;
            const double rightEdge = areaL + g + front.width() * scale + right + 4;
            if (bottom <= titleTop || rightEdge <= titleLeft) break;
            const double smaller = fw::standardScale(1.0, scale * 0.99);
            if (smaller >= scale) break;
            scale = smaller;
        }
    }
    s.scaleText = QString::fromStdString(fw::scaleText(scale));
    const double x0 = areaL + g, y0 = areaT + g;

    DrawingSheet::View vf{front, scale, x0, y0 + front.height() * scale};
    vf.dimWidth = vf.dimHeight = true;
    DrawingSheet::View vt{top, scale, x0, y0 + front.height() * scale + g + top.height() * scale};
    vt.dimHeight = true;
    vt.dimPositions = dims;
    DrawingSheet::View vl{left, scale, x0 + front.width() * scale + std::max(g, right + 8), vf.oy};
    s.views = {vf, vt, vl};

    if (iso) {
        const fw::ProjectedView pi = fw::projectView(body, fw::DrawingDir::Iso, false);
        // Platz rechts: unter der Seitenansicht bis zum Schriftfeld, sonst neben der Draufsicht
        double rx0 = std::max(vl.ox, x0 + front.width() * scale + right + 12), ry0 = vl.oy + g * 0.6, rx1 = areaR - 5, ry1 = titleTop - 5;
        if (rx1 - rx0 < 30 || ry1 - ry0 < 30) {
            rx0 = x0 + front.width() * scale + g;
            ry0 = vf.oy + g;
            rx1 = titleLeft - 5;
            ry1 = areaB - 5;
        }
        const double rw = rx1 - rx0, rh = ry1 - ry0;
        if (!pi.empty() && rw > 25 && rh > 25) {
            const double si = std::min({scale, fw::standardScale(pi.width(), rw), fw::standardScale(pi.height(), rh)});
            DrawingSheet::View vi{pi, si, rx0 + (rw - pi.width() * si) / 2, ry0 + (rh + pi.height() * si) / 2};
            if (std::abs(si - scale) > 1e-9) vi.label = QString::fromUtf8("(%1)").arg(QString::fromStdString(fw::scaleText(si)));
            s.views.push_back(vi);
        }
    }
    return s;
}

void paintDrawing(QPainter& p, const DrawingSheet& s)
{
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(QRectF(0, 0, s.width, s.height), Qt::white);
    p.setPen(pen(0.7));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(kLeft, kMargin, s.width - kLeft - kMargin, s.height - 2 * kMargin));

    for (const auto& v : s.views) {
        auto map = [&](const gp_Pnt2d& q) {
            return QPointF(v.ox + (q.X() - v.v.xmin) * v.scale, v.oy - (q.Y() - v.v.ymin) * v.scale);
        };
        auto draw = [&](const std::vector<std::vector<gp_Pnt2d>>& lines) {
            for (const auto& l : lines) {
                QPolygonF poly;
                for (const auto& q : l) poly << map(q);
                p.drawPolyline(poly);
            }
        };
        p.setPen(pen(0.25, Qt::DashLine));
        draw(v.v.hidden);
        p.setPen(pen(0.5));
        draw(v.v.visible);
        // Mittellinien der Kreise
        p.setPen(pen(0.18, Qt::DashDotLine));
        for (const auto& c : v.v.circles) {
            const QPointF m = map(gp_Pnt2d(c.cx, c.cy));
            const double r = c.r * v.scale + 2;
            p.drawLine(m - QPointF(r, 0), m + QPointF(r, 0));
            p.drawLine(m - QPointF(0, r), m + QPointF(0, r));
        }
        const double l = v.ox, r = v.ox + v.v.width() * v.scale, b = v.oy, t = v.oy - v.v.height() * v.scale;
        if (s.dims) {
            if (v.dimWidth) dimH(p, l, r, t, t - 10, v.v.width());
            if (v.dimHeight) dimV(p, t, b, l, l - 10, v.v.height());
            if (v.dimPositions) {
                // Kreismitten ab linker Kante (unten gestaffelt) und ab unterer Kante (rechts gestaffelt)
                const auto xs = centerPositions(v.v, true), ys = centerPositions(v.v, false);
                for (size_t i = 0; i < xs.size(); ++i) {
                    const double yl = b + 8 + 7.0 * static_cast<double>(i);
                    dimH(p, l, l + xs[i] * v.scale, b, yl, xs[i]);
                }
                for (size_t i = 0; i < ys.size(); ++i) {
                    const double xl = r + 8 + 7.0 * static_cast<double>(i);
                    dimV(p, b - ys[i] * v.scale, b, r, xl, ys[i]);
                }
            }
            // Durchmesser: je Groesse einmal, mit Anzahl
            std::map<long long, std::vector<fw::DrawingCircle>> bySize;
            for (const auto& c : v.v.circles) bySize[std::llround(c.r * 1000)].push_back(c);
            int k = 0;
            for (const auto& [key, list] : bySize) {
                const auto& c = list.front();
                const QPointF m = map(gp_Pnt2d(c.cx, c.cy));
                const double rr = c.r * v.scale;
                const double a = (k++ % 2 == 0 ? 45.0 : 135.0) * M_PI / 180;
                const QPointF u(std::cos(a), -std::sin(a));
                // Hinweislinie bis knapp ausserhalb der Ansicht fuehren, damit der Text frei steht
                const double tx = u.x() > 0 ? (r - m.x()) / u.x() : (m.x() - l) / -u.x();
                const double ty = u.y() < 0 ? (m.y() - t) / -u.y() : (b - m.y()) / u.y();
                const QPointF onCircle = m + u * rr, knee = m + u * std::max(rr + 5, std::min(tx, ty) + 4);
                const double dir = u.x() >= 0 ? 1 : -1;
                const QString label = (list.size() > 1 ? QString::fromUtf8("%1× ").arg(list.size()) : QString())
                                      + QString::fromUtf8("Ø%1").arg(num(2 * c.r));
                const double tw = label.size() * 2.3 + 2;
                p.setPen(pen(0.25));
                p.drawLine(onCircle, knee);
                p.drawLine(knee, knee + QPointF(dir * tw, 0));
                arrowHead(p, onCircle, knee);
                text(p, knee + QPointF(dir * 1, -0.8), label, 3.5, (dir > 0 ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignBottom);
            }
        }
        if (!v.label.isEmpty()) text(p, QPointF((l + r) / 2, b + 6), v.label, 3.5, Qt::AlignHCenter | Qt::AlignTop);
    }
    titleBlock(p, s);
}

bool writeDrawingPdf(const DrawingSheet& s, const QString& path)
{
    QPdfWriter w(path);
    w.setPageSize(QPageSize(s.format == "A3" ? QPageSize::A3 : QPageSize::A4));
    w.setPageOrientation(QPageLayout::Landscape);
    w.setPageMargins(QMarginsF(0, 0, 0, 0));
    w.setResolution(600);
    w.setTitle(s.title);
    w.setCreator("FormWerk");
    QPainter p;
    if (!p.begin(&w)) return false;
    const double dpm = w.resolution() / 25.4;
    p.scale(dpm, dpm);
    paintDrawing(p, s);
    return p.end();
}

void DrawingPreview::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.fillRect(rect(), QColor(120, 128, 140));
    const double m = 12;
    const double k = std::min((width() - 2 * m) / m_sheet.width, (height() - 2 * m) / m_sheet.height);
    if (k <= 0) return;
    p.translate((width() - m_sheet.width * k) / 2, (height() - m_sheet.height * k) / 2);
    p.scale(k, k);
    paintDrawing(p, m_sheet);
}

DrawingDialog::DrawingDialog(const TopoDS_Shape& body, const QString& partName, const QString& material, double massGrams,
                             QWidget* parent)
    : QDialog(parent), m_body(body), m_mass(massGrams), m_preview(new DrawingPreview)
{
    setWindowTitle(QString::fromUtf8("Zeichnung – %1").arg(partName));
    auto* top = new QHBoxLayout(this);
    auto* side = new QVBoxLayout;
    auto* form = new QFormLayout;
    m_format = new QComboBox;
    m_format->addItems({QString::fromUtf8("A4 quer"), QString::fromUtf8("A3 quer")});
    m_scale = new QComboBox;
    m_scale->addItem("Automatisch", 0.0);
    for (double v : {10.0, 5.0, 2.0, 1.0, 0.5, 0.2, 0.1, 0.05}) m_scale->addItem(QString::fromStdString(fw::scaleText(v)), v);
    m_hidden = new QCheckBox("Verdeckte Kanten");
    m_hidden->setChecked(true);
    m_iso = new QCheckBox("Isometrische Ansicht");
    m_iso->setChecked(true);
    m_dims = new QCheckBox(QString::fromUtf8("Bemaßung"));
    m_dims->setToolTip(QString::fromUtf8("Gesamtmaße, Durchmesser und Lage der Bohrungen"));
    m_dims->setChecked(true);
    QSettings st;
    m_title = new QLineEdit(partName);
    m_number = new QLineEdit;
    m_author = new QLineEdit(st.value("zeichnung/autor").toString());
    m_material = new QLineEdit(material);
    form->addRow("Blatt", m_format);
    form->addRow(QString::fromUtf8("Maßstab"), m_scale);
    form->addRow("", m_hidden);
    form->addRow("", m_iso);
    form->addRow("", m_dims);
    form->addRow("Benennung", m_title);
    form->addRow("Zeichnungsnr.", m_number);
    form->addRow("Gezeichnet", m_author);
    form->addRow("Werkstoff", m_material);
    side->addLayout(form);
    m_info = new QLabel(QString::fromUtf8("Ansichten nach DIN ISO 128 in Erstwinkelprojektion: Draufsicht unter, "
                                          "Seitenansicht von links rechts neben der Vorderansicht."));
    m_info->setWordWrap(true);
    m_info->setStyleSheet("color: palette(mid);");
    side->addWidget(m_info);
    side->addStretch();
    auto* pdf = new QPushButton(QString::fromUtf8("Als PDF speichern …"));
    pdf->setDefault(true);
    auto* close = new QPushButton(QString::fromUtf8("Schließen"));
    side->addWidget(pdf);
    side->addWidget(close);
    auto* sideW = new QWidget;
    sideW->setLayout(side);
    sideW->setFixedWidth(290);
    top->addWidget(sideW);
    top->addWidget(m_preview, 1);
    m_preview->setMinimumSize(640, 460);

    for (auto* c : {m_format, m_scale}) connect(c, &QComboBox::currentIndexChanged, this, [this] { rebuild(); });
    for (auto* c : {m_hidden, m_iso, m_dims}) connect(c, &QCheckBox::toggled, this, [this] { rebuild(); });
    for (auto* e : {m_title, m_number, m_author, m_material})
        connect(e, &QLineEdit::textChanged, this, [this] {
            m_sheet.title = m_title->text();
            m_sheet.number = m_number->text();
            m_sheet.author = m_author->text();
            m_sheet.material = m_material->text();
            m_preview->setSheet(m_sheet);
        });
    connect(pdf, &QPushButton::clicked, this, [this] { savePdf(); });
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    resize(1180, 680);
    rebuild();
}

void DrawingDialog::rebuild()
{
    QApplication::setOverrideCursor(Qt::WaitCursor);
    m_sheet = layoutDrawing(m_body, m_format->currentIndex() == 1, m_scale->currentData().toDouble(), m_hidden->isChecked(),
                            m_iso->isChecked(), m_dims->isChecked());
    QApplication::restoreOverrideCursor();
    m_sheet.title = m_title->text();
    m_sheet.number = m_number->text();
    m_sheet.author = m_author->text();
    m_sheet.material = m_material->text();
    m_sheet.date = QDate::currentDate().toString("dd.MM.yyyy");
    m_sheet.mass = m_mass > 0 ? QString::fromUtf8("%1 g").arg(num(m_mass)) : QString();
    m_preview->setSheet(m_sheet);
}

void DrawingDialog::savePdf()
{
    QSettings st;
    st.setValue("zeichnung/autor", m_author->text());
    QString name = m_title->text().trimmed();
    if (name.isEmpty()) name = "Zeichnung";
    const QString dir = st.value("zeichnung/ordner").toString();
    const QString path = QFileDialog::getSaveFileName(this, "Zeichnung als PDF speichern",
                                                      dir.isEmpty() ? name + ".pdf" : dir + "/" + name + ".pdf", "PDF (*.pdf)");
    if (path.isEmpty()) return;
    st.setValue("zeichnung/ordner", QFileInfo(path).absolutePath());
    if (!writeDrawingPdf(m_sheet, path)) {
        QMessageBox::warning(this, "Zeichnung", "Die PDF-Datei konnte nicht geschrieben werden.");
        return;
    }
    m_info->setText(QString::fromUtf8("Gespeichert: %1").arg(QDir::toNativeSeparators(path)));
}
