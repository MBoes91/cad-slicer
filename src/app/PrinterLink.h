#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QNetworkRequest;

// Verbindung zu einem Drucker im Netzwerk: OctoPrint (REST-API mit API-Schluessel)
// oder Klipper/Moonraker. G-Code hochladen, Druck starten, Fortschritt abfragen.
class PrinterLink : public QObject {
    Q_OBJECT
public:
    enum class Kind { None = 0, OctoPrint = 1, Moonraker = 2 };
    struct Config {
        Kind kind = Kind::None;
        QString url;     // z. B. http://octopi.local
        QString apiKey;  // nur OctoPrint
    };
    struct Status {
        bool ok = false;
        QString state;       // "Druckt", "Bereit", "Pausiert" ...
        bool printing = false;
        double progress = 0; // 0..1
        int secondsLeft = -1;
        QString file;
        QString error;
    };

    explicit PrinterLink(QObject* parent = nullptr);

    static Config load();
    static void save(const Config& c);
    static QString kindName(Kind k);

    void setConfig(const Config& c) { m_cfg = c; }
    const Config& config() const { return m_cfg; }
    bool configured() const { return m_cfg.kind != Kind::None && !m_cfg.url.trimmed().isEmpty(); }

    // Verbindung pruefen; Antwort: ok und eine kurze Beschreibung (Version)
    void test(std::function<void(bool ok, QString info)> done);
    // G-Code hochladen und auf Wunsch sofort drucken
    void upload(const QByteArray& gcode, const QString& fileName, bool startPrint,
                std::function<void(bool ok, QString message)> done);
    void status(std::function<void(Status)> done);

private:
    QNetworkRequest request(const QString& path) const;
    static QString errorText(QNetworkReply* r);

    Config m_cfg;
    QNetworkAccessManager* m_net = nullptr;
};

// Wechseldatentraeger (SD-Karte, USB-Stick), auf die man schreiben kann: Anzeigename und Pfad
struct RemovableDrive {
    QString name;
    QString path;
};
QList<RemovableDrive> removableDrives();
