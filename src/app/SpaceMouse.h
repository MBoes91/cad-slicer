#pragma once

#include "core/SpaceMouseHid.h"

#include <QAbstractNativeEventFilter>
#include <QElapsedTimer>
#include <QObject>
#include <QString>

class QTimer;
class QWidget;

// 3Dconnexion SpaceMouse ueber Windows Raw Input (ohne Treiber-SDK).
// Ein Exemplar fuer die ganze Anwendung; jede 3D-Ansicht im aktiven Fenster folgt den Bewegungen.
class SpaceMouse : public QObject, public QAbstractNativeEventFilter {
    Q_OBJECT
public:
    static SpaceMouse* instance();

    // Raw Input fuer dieses Fenster anmelden (einmal beim Start, mit dem Hauptfenster)
    void attach(QWidget* window);
    bool supported() const;          // nur unter Windows
    QString deviceName() const { return m_device; } // leer = kein Geraet gefunden
    void rescan();

    const fw::SpaceMouseOptions& options() const { return m_opt; }
    void setOptions(const fw::SpaceMouseOptions& o);
    const fw::SpaceMouseState& state() const { return m_state; }

    // Fuer Tests ohne Geraet: Rohzustand vorgeben
    void inject(const fw::SpaceMouseState& st);
    bool testMode() const { return m_test; }

    bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) override;

signals:
    // Bewegung fuer diesen Zeitschritt (Werte je Sekunde mal dt), siehe fw::SpaceMouseMotion
    void motion(double tx, double ty, double tz, double rx, double ry, double rz, double dt);
    void buttonPressed(int bit);
    void rawChanged();

private:
    SpaceMouse();
    void tick();
    void handleReport(const unsigned char* data, size_t size);

    fw::SpaceMouseOptions m_opt;
    fw::SpaceMouseState m_state;
    QTimer* m_timer = nullptr;
    QElapsedTimer m_clock;
    QString m_device;
    bool m_attached = false;
    bool m_test = false;
};
