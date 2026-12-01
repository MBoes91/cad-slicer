#include "app/PrinterMonitor.h"

#include <QApplication>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

const QColor kTool(214, 84, 40);
const QColor kBed(46, 110, 190);

QString hm(int seconds)
{
    if (seconds < 0) return QString::fromUtf8("–");
    return QString("%1:%2 h").arg(seconds / 3600).arg((seconds / 60) % 60, 2, 10, QChar('0'));
}

QString temp(double actual, double target)
{
    if (actual < 0) return QString::fromUtf8("–");
    if (target > 0) return QString::fromUtf8("%1 / %2 °C").arg(actual, 0, 'f', 0).arg(target, 0, 'f', 0);
    return QString::fromUtf8("%1 °C (aus)").arg(actual, 0, 'f', 0);
}

} // namespace

TempChart::TempChart(QWidget* parent) : QWidget(parent)
{
    setMinimumHeight(90);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void TempChart::add(double tool, double toolTarget, double bed, double bedTarget)
{
    m_samples.push_back({tool, toolTarget, bed, bedTarget});
    while (m_samples.size() > 300) m_samples.pop_front(); // 10 Minuten bei 2 s
    update();
}

void TempChart::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(28, 6, -4, -6);
    p.fillRect(rect(), palette().base());
    double top = 60;
    for (const auto& s : m_samples) top = std::max({top, s.tool, s.toolTarget, s.bed, s.bedTarget});
    top = std::ceil((top + 10) / 50.0) * 50.0;
    p.setFont(QFont(font().family(), 7));
    for (double v = 0; v <= top; v += 50) {
        const double y = r.bottom() - v / top * r.height();
        p.setPen(QPen(QColor(0, 0, 0, 28), 1));
        p.drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
        p.setPen(palette().color(QPalette::PlaceholderText));
        p.drawText(QRectF(0, y - 7, 25, 14), Qt::AlignRight | Qt::AlignVCenter, QString::number(static_cast<int>(v)));
    }
    if (m_samples.size() < 2) {
        p.setPen(palette().color(QPalette::PlaceholderText));
        p.drawText(r, Qt::AlignCenter, QString::fromUtf8("Temperaturverlauf"));
        return;
    }
    // Anfangs auf die vorhandenen Werte strecken, spaeter die letzten 10 Minuten zeigen
    const double span = static_cast<double>(std::max<size_t>(30, m_samples.size()) - 1);
    const double dx = r.width() / span;
    const double x0 = r.right() - (static_cast<double>(m_samples.size()) - 1) * dx;
    auto line = [&](auto get, const QColor& c, bool dashed) {
        QPainterPath path;
        bool started = false;
        for (size_t i = 0; i < m_samples.size(); ++i) {
            const double v = get(m_samples[i]);
            if (v < 0) { started = false; continue; }
            const QPointF pt(x0 + static_cast<double>(i) * dx, r.bottom() - v / top * r.height());
            if (!started) path.moveTo(pt); else path.lineTo(pt);
            started = true;
        }
        p.setPen(QPen(c, dashed ? 1.0 : 1.8, dashed ? Qt::DashLine : Qt::SolidLine));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
    };
    line([](const Sample& s) { return s.toolTarget > 0 ? s.toolTarget : -1; }, kTool, true);
    line([](const Sample& s) { return s.bedTarget > 0 ? s.bedTarget : -1; }, kBed, true);
    line([](const Sample& s) { return s.tool; }, kTool, false);
    line([](const Sample& s) { return s.bed; }, kBed, false);
}

PrinterMonitor::PrinterMonitor(PrinterLink* link, QWidget* parent)
    : QWidget(parent), m_link(link), m_statusTimer(new QTimer(this)), m_camTimer(new QTimer(this))
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(8, 8, 8, 8);
    m_state = new QLabel(QString::fromUtf8("Verbinde …"));
    m_state->setStyleSheet("font-size: 15px; font-weight: bold;");
    v->addWidget(m_state);
    m_file = new QLabel;
    m_file->setStyleSheet("color: #5a6270");
    m_file->setWordWrap(true);
    v->addWidget(m_file);

    m_camera = new QLabel(QString::fromUtf8("Keine Kamera"));
    m_camera->setAlignment(Qt::AlignCenter);
    m_camera->setMinimumSize(320, 240);
    m_camera->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_camera->setStyleSheet("background: #1c2026; color: #9aa4b2; border-radius: 4px;");
    v->addWidget(m_camera, 1);

    m_progress = new QProgressBar;
    m_progress->setRange(0, 1000);
    m_progress->setFormat("%p %");
    v->addWidget(m_progress);
    m_details = new QLabel;
    m_details->setWordWrap(true);
    v->addWidget(m_details);

    auto* temps = new QHBoxLayout;
    m_tool = new QLabel;
    m_bed = new QLabel;
    m_tool->setStyleSheet(QString("color: %1; font-weight: bold;").arg(kTool.name()));
    m_bed->setStyleSheet(QString("color: %1; font-weight: bold;").arg(kBed.name()));
    temps->addWidget(new QLabel(QString::fromUtf8("Düse")));
    temps->addWidget(m_tool);
    temps->addSpacing(12);
    temps->addWidget(new QLabel("Bett"));
    temps->addWidget(m_bed);
    temps->addStretch();
    v->addLayout(temps);
    m_chart = new TempChart;
    v->addWidget(m_chart);

    auto* buttons = new QHBoxLayout;
    m_pause = new QPushButton(QString::fromUtf8("Anhalten"));
    m_cancel = new QPushButton(QString::fromUtf8("Abbrechen"));
    m_camOn = new QCheckBox("Kamera");
    m_camOn->setChecked(QSettings().value("drucker/kameraAn", true).toBool());
    auto* setup = new QPushButton(QString::fromUtf8("Einrichten …"));
    buttons->addWidget(m_pause);
    buttons->addWidget(m_cancel);
    buttons->addStretch();
    buttons->addWidget(m_camOn);
    buttons->addWidget(setup);
    v->addLayout(buttons);
    m_pause->setEnabled(false);
    m_cancel->setEnabled(false);

    connect(setup, &QPushButton::clicked, this, &PrinterMonitor::setupRequested);
    connect(m_pause, &QPushButton::clicked, this, [this] { send(m_paused ? PrinterLink::Command::Resume : PrinterLink::Command::Pause); });
    connect(m_cancel, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, "Druck abbrechen", QString::fromUtf8("Den laufenden Druck wirklich abbrechen?\nDas lässt sich nicht rückgängig machen."),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
            send(PrinterLink::Command::Cancel);
    });
    connect(m_camOn, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue("drucker/kameraAn", on);
        if (on && isVisible()) m_camTimer->start(1000);
        else {
            m_camTimer->stop();
            m_camera->setPixmap(QPixmap());
            m_camera->setText(QString::fromUtf8("Kamera aus"));
        }
    });
    connect(m_statusTimer, &QTimer::timeout, this, &PrinterMonitor::poll);
    connect(m_camTimer, &QTimer::timeout, this, &PrinterMonitor::grab);
}

void PrinterMonitor::setActive(bool on)
{
    if (!on) {
        m_statusTimer->stop();
        m_camTimer->stop();
        return;
    }
    poll();
    m_statusTimer->start(2000);
    if (m_camOn->isChecked()) {
        grab();
        m_camTimer->start(1000);
    }
}

void PrinterMonitor::reconnect()
{
    m_camResolved = false;
    m_camUrl.clear();
    m_chart->clear();
    if (m_statusTimer->isActive()) setActive(true);
}

void PrinterMonitor::poll()
{
    if (!m_link->configured()) {
        m_state->setText(QString::fromUtf8("Kein Drucker eingerichtet"));
        m_file->setText(QString::fromUtf8("Mit „Einrichten …“ die Adresse von OctoPrint oder Klipper (Moonraker) eintragen."));
        return;
    }
    if (m_statusBusy) return;
    m_statusBusy = true;
    m_link->status([this](PrinterLink::Status s) {
        m_statusBusy = false;
        showStatus(s);
    });
}

void PrinterMonitor::showStatus(const PrinterLink::Status& s)
{
    if (!s.ok) {
        m_state->setText(QString::fromUtf8("Drucker nicht erreichbar"));
        m_file->setText(s.error);
        m_pause->setEnabled(false);
        m_cancel->setEnabled(false);
        return;
    }
    m_state->setText(s.state.isEmpty() ? QString::fromUtf8("Unbekannt") : s.state);
    m_file->setText(s.file);
    m_paused = s.state == QString::fromUtf8("Pausiert");
    m_progress->setValue(static_cast<int>(std::clamp(s.progress, 0.0, 1.0) * 1000));
    m_progress->setFormat(QString::fromUtf8("%1 %").arg(QLocale().toString(s.progress * 100, 'f', 1)));
    QStringList d;
    if (s.layer >= 0) d << (s.layers > 0 ? QString::fromUtf8("Schicht %1 / %2").arg(s.layer).arg(s.layers) : QString::fromUtf8("Schicht %1").arg(s.layer));
    if (s.z >= 0 && (s.printing || m_paused)) d << QString::fromUtf8("Z %1 mm").arg(QLocale().toString(s.z, 'f', 2));
    if (s.secondsElapsed >= 0) d << QString::fromUtf8("%1 vergangen").arg(hm(s.secondsElapsed));
    if (s.secondsLeft >= 0 && (s.printing || m_paused)) d << QString::fromUtf8("noch %1").arg(hm(s.secondsLeft));
    m_details->setText(d.join(QString::fromUtf8("  ·  ")));
    m_tool->setText(temp(s.toolTemp, s.toolTarget));
    m_bed->setText(temp(s.bedTemp, s.bedTarget));
    if (s.toolTemp >= 0 || s.bedTemp >= 0) m_chart->add(s.toolTemp, s.toolTarget, s.bedTemp, s.bedTarget);
    m_pause->setEnabled(s.printing || m_paused);
    m_pause->setText(m_paused ? QString::fromUtf8("Fortsetzen") : QString::fromUtf8("Anhalten"));
    m_cancel->setEnabled(s.printing || m_paused);
    if (m_wasPrinting && !s.printing && !m_paused && s.progress > 0.99) emit printFinished(m_lastFile.isEmpty() ? s.file : m_lastFile);
    m_wasPrinting = s.printing || m_paused;
    if (!s.file.isEmpty()) m_lastFile = s.file;
}

void PrinterMonitor::send(PrinterLink::Command c)
{
    m_pause->setEnabled(false);
    m_cancel->setEnabled(false);
    m_link->command(c, [this, c](bool ok, QString msg) {
        emit message(msg);
        if (ok && c == PrinterLink::Command::Cancel) emit printCancelled();
        if (!ok) QMessageBox::warning(this, "Drucker", msg);
        poll();
    });
}

void PrinterMonitor::grab()
{
    if (m_camBusy || !m_link->configured()) return;
    m_camBusy = true;
    auto fetch = [this] {
        if (m_camUrl.isEmpty()) {
            m_camBusy = false;
            m_camera->setText(QString::fromUtf8("Keine Kamera gefunden"));
            return;
        }
        m_link->snapshot(m_camUrl, [this](QImage img, QString err) {
            m_camBusy = false;
            if (img.isNull()) {
                m_camera->setPixmap(QPixmap());
                m_camera->setText(QString::fromUtf8("Kamera: %1\n%2").arg(err, m_camUrl));
                return;
            }
            m_camera->setPixmap(QPixmap::fromImage(img.scaled(m_camera->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        });
    };
    if (!m_camResolved) {
        m_link->cameraUrl([this, fetch](QString url) {
            m_camUrl = url;
            m_camResolved = true;
            fetch();
        });
    } else {
        fetch();
    }
}
