#pragma once

#include <QObject>
#include <QString>

#include <functional>

class QNetworkAccessManager;
class QWidget;

// Prueft auf GitHub, ob eine neuere FormWerk-Version veroeffentlicht ist, und installiert sie auf Wunsch.
// Unter Windows wird das Setup geladen (SHA-256 geprueft) und still ausgefuehrt; FormWerk startet danach neu.
class Updater : public QObject {
    Q_OBJECT
public:
    explicit Updater(QWidget* window);

    static QString currentVersion();

    // Beim Programmstart: hoechstens einmal am Tag und nur, wenn eingeschaltet; Fehler bleiben still
    void checkOnStartup();
    // Aus dem Menue: meldet auch "aktuell" und Fehler
    void checkNow();

    // Vor dem Installieren: Fenster schliessen (fragt nach ungespeicherten Aenderungen). false = abgebrochen
    std::function<bool()> closeWindow;

private:
    struct Release {
        QString version, notes, page, setupUrl, setupName, sha256;
        qint64 setupSize = 0;
    };
    void check(bool manual);
    void offer(const Release& r);
    void install(const Release& r);
    static QString apiUrl();

    QWidget* m_window;
    QNetworkAccessManager* m_net;
    bool m_busy = false;
};
