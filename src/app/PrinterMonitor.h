#pragma once

#include "app/PrinterLink.h"

#include <QWidget>

#include <deque>

class QCheckBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QTimer;

// Temperaturverlauf der letzten Minuten (Duese und Bett, Ist und Soll)
class TempChart : public QWidget {
public:
    explicit TempChart(QWidget* parent = nullptr);
    void add(double tool, double toolTarget, double bed, double bedTarget);
    void clear() { m_samples.clear(); update(); }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    struct Sample { double tool, toolTarget, bed, bedTarget; };
    std::deque<Sample> m_samples;
};

// Druckermonitor: Kamerabild, Fortschritt, Schicht, Temperaturen; Druck anhalten, fortsetzen, abbrechen.
class PrinterMonitor : public QWidget {
    Q_OBJECT
public:
    explicit PrinterMonitor(PrinterLink* link, QWidget* parent = nullptr);
    // Abfragen starten/stoppen (nur solange der Monitor sichtbar ist)
    void setActive(bool on);
    // Nach geaenderter Druckerverbindung neu verbinden
    void reconnect();

signals:
    void setupRequested();
    void message(const QString& text);   // fuer die Statusleiste
    void printFinished(const QString& file);
    void printCancelled();

private:
    void poll();
    void grab();
    void showStatus(const PrinterLink::Status& s);
    void send(PrinterLink::Command c);

    PrinterLink* m_link;
    QTimer* m_statusTimer;
    QTimer* m_camTimer;
    QLabel* m_state;
    QLabel* m_file;
    QLabel* m_camera;
    QProgressBar* m_progress;
    QLabel* m_details;
    QLabel* m_tool;
    QLabel* m_bed;
    TempChart* m_chart;
    QPushButton* m_pause;
    QPushButton* m_cancel;
    QCheckBox* m_camOn;
    QString m_camUrl;
    bool m_camResolved = false;
    bool m_camBusy = false;
    bool m_statusBusy = false;
    bool m_wasPrinting = false;
    bool m_paused = false;
    QString m_lastFile;
};
