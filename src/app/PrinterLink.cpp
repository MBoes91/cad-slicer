#include "app/PrinterLink.h"

#include <QHttpMultiPart>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QStorageInfo>
#include <QUrl>
#include <QUrlQuery>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

PrinterLink::PrinterLink(QObject* parent) : QObject(parent), m_net(new QNetworkAccessManager(this))
{
    m_cfg = load();
}

PrinterLink::Config PrinterLink::load()
{
    QSettings s;
    Config c;
    c.kind = static_cast<Kind>(s.value("drucker/art", 0).toInt());
    c.url = s.value("drucker/adresse").toString();
    c.apiKey = s.value("drucker/schluessel").toString();
    c.cameraUrl = s.value("drucker/kamera").toString();
    return c;
}

void PrinterLink::save(const Config& c)
{
    QSettings s;
    s.setValue("drucker/art", static_cast<int>(c.kind));
    s.setValue("drucker/adresse", c.url.trimmed());
    s.setValue("drucker/schluessel", c.apiKey.trimmed());
    s.setValue("drucker/kamera", c.cameraUrl.trimmed());
}

QString PrinterLink::kindName(Kind k)
{
    switch (k) {
    case Kind::OctoPrint: return "OctoPrint";
    case Kind::Moonraker: return "Klipper (Moonraker)";
    case Kind::None: break;
    }
    return QString::fromUtf8("Keine");
}

QNetworkRequest PrinterLink::request(const QString& path) const
{
    QString base = m_cfg.url.trimmed();
    if (!base.contains("://")) base = "http://" + base;
    while (base.endsWith('/')) base.chop(1);
    QNetworkRequest req(QUrl(base + path));
    req.setTransferTimeout(15000);
    if (m_cfg.kind == Kind::OctoPrint && !m_cfg.apiKey.isEmpty()) req.setRawHeader("X-Api-Key", m_cfg.apiKey.trimmed().toUtf8());
    if (m_cfg.kind == Kind::Moonraker && !m_cfg.apiKey.isEmpty()) req.setRawHeader("X-Api-Key", m_cfg.apiKey.trimmed().toUtf8());
    return req;
}

QString PrinterLink::errorText(QNetworkReply* r)
{
    const int code = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (code == 401 || code == 403) return QString::fromUtf8("Zugriff verweigert – API-Schlüssel prüfen (HTTP %1)").arg(code);
    if (code == 404) return QString::fromUtf8("Adresse gefunden, aber keine passende Schnittstelle (HTTP 404) – Art des Druckers prüfen");
    if (code == 409) return QString::fromUtf8("Der Drucker ist gerade beschäftigt oder nicht verbunden (HTTP 409)");
    if (code >= 400) return QString::fromUtf8("Fehler vom Drucker: HTTP %1").arg(code);
    return r->errorString();
}

void PrinterLink::test(std::function<void(bool, QString)> done)
{
    if (!configured()) {
        done(false, QString::fromUtf8("Keine Druckerverbindung eingerichtet"));
        return;
    }
    const bool octo = m_cfg.kind == Kind::OctoPrint;
    QNetworkReply* r = m_net->get(request(octo ? "/api/version" : "/server/info"));
    connect(r, &QNetworkReply::finished, this, [r, done, octo] {
        r->deleteLater();
        if (r->error() != QNetworkReply::NoError) {
            done(false, errorText(r));
            return;
        }
        const QJsonObject o = QJsonDocument::fromJson(r->readAll()).object();
        if (octo) {
            const QString text = o.value("text").toString();
            done(!text.isEmpty() || o.contains("api"), text.isEmpty() ? QString("OctoPrint") : text);
        } else {
            const QJsonObject res = o.value("result").toObject();
            const QString state = res.value("klippy_state").toString();
            done(o.contains("result"), QString::fromUtf8("Moonraker %1 · Klipper: %2")
                                           .arg(res.value("moonraker_version").toString(), state.isEmpty() ? "?" : state));
        }
    });
}

void PrinterLink::upload(const QByteArray& gcode, const QString& fileName, bool startPrint,
                         std::function<void(bool, QString)> done)
{
    if (!configured()) {
        done(false, QString::fromUtf8("Keine Druckerverbindung eingerichtet"));
        return;
    }
    const bool octo = m_cfg.kind == Kind::OctoPrint;
    auto* mp = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart file;
    file.setHeader(QNetworkRequest::ContentDispositionHeader,
                   QString("form-data; name=\"file\"; filename=\"%1\"").arg(fileName));
    file.setHeader(QNetworkRequest::ContentTypeHeader, "application/octet-stream");
    file.setBody(gcode);
    mp->append(file);
    auto field = [mp](const char* name, const char* value) {
        QHttpPart p;
        p.setHeader(QNetworkRequest::ContentDispositionHeader, QString("form-data; name=\"%1\"").arg(name));
        p.setBody(value);
        mp->append(p);
    };
    if (octo) {
        field("select", startPrint ? "true" : "false");
        field("print", startPrint ? "true" : "false");
    } else {
        field("root", "gcodes");
        field("print", startPrint ? "true" : "false");
    }
    QNetworkRequest req = request(octo ? "/api/files/local" : "/server/files/upload");
    req.setTransferTimeout(120000);
    QNetworkReply* r = m_net->post(req, mp);
    mp->setParent(r);
    connect(r, &QNetworkReply::finished, this, [r, done, startPrint, fileName] {
        r->deleteLater();
        if (r->error() != QNetworkReply::NoError) {
            done(false, errorText(r));
            return;
        }
        done(true, startPrint ? QString::fromUtf8("%1 hochgeladen, Druck startet").arg(fileName)
                              : QString::fromUtf8("%1 hochgeladen").arg(fileName));
    });
}

void PrinterLink::status(std::function<void(Status)> done)
{
    if (!configured()) {
        Status s;
        s.error = QString::fromUtf8("Keine Druckerverbindung eingerichtet");
        done(s);
        return;
    }
    const bool octo = m_cfg.kind == Kind::OctoPrint;
    QNetworkReply* r = m_net->get(request(octo ? "/api/job" : "/printer/objects/query?print_stats&virtual_sdcard&extruder&heater_bed&toolhead"));
    connect(r, &QNetworkReply::finished, this, [this, r, done, octo] {
        r->deleteLater();
        Status s;
        if (r->error() != QNetworkReply::NoError) {
            s.error = errorText(r);
            done(s);
            return;
        }
        const QJsonObject o = QJsonDocument::fromJson(r->readAll()).object();
        s.ok = true;
        if (octo) {
            const QString st = o.value("state").toString();
            s.printing = st.startsWith("Printing");
            s.state = s.printing ? QString::fromUtf8("Druckt") : st.startsWith("Paus") ? QString::fromUtf8("Pausiert")
                    : st.startsWith("Operational") ? QString::fromUtf8("Bereit") : st;
            const QJsonObject prog = o.value("progress").toObject();
            s.progress = prog.value("completion").toDouble() / 100.0;
            if (!prog.value("printTimeLeft").isNull()) s.secondsLeft = prog.value("printTimeLeft").toInt(-1);
            if (!prog.value("printTime").isNull()) s.secondsElapsed = prog.value("printTime").toInt(-1);
            s.file = o.value("job").toObject().value("file").toObject().value("name").toString();
            // Temperaturen kommen bei OctoPrint aus einer zweiten Abfrage
            QNetworkReply* t = m_net->get(request("/api/printer?exclude=sd"));
            connect(t, &QNetworkReply::finished, this, [t, done, s]() mutable {
                t->deleteLater();
                if (t->error() == QNetworkReply::NoError) {
                    const QJsonObject p = QJsonDocument::fromJson(t->readAll()).object();
                    const QJsonObject temp = p.value("temperature").toObject();
                    const QJsonObject tool = temp.value("tool0").toObject(), bed = temp.value("bed").toObject();
                    if (tool.contains("actual")) { s.toolTemp = tool.value("actual").toDouble(); s.toolTarget = tool.value("target").toDouble(); }
                    if (bed.contains("actual")) { s.bedTemp = bed.value("actual").toDouble(); s.bedTarget = bed.value("target").toDouble(); }
                }
                done(s);
            });
            return;
        } else {
            const QJsonObject st = o.value("result").toObject().value("status").toObject();
            const QJsonObject ps = st.value("print_stats").toObject();
            const QString state = ps.value("state").toString();
            s.printing = state == "printing";
            s.state = state == "printing" ? QString::fromUtf8("Druckt") : state == "paused" ? QString::fromUtf8("Pausiert")
                    : state == "complete" ? QString::fromUtf8("Fertig") : state == "standby" ? QString::fromUtf8("Bereit") : state;
            s.progress = st.value("virtual_sdcard").toObject().value("progress").toDouble();
            const double dur = ps.value("print_duration").toDouble();
            if (s.progress > 0.01) s.secondsLeft = static_cast<int>(dur / s.progress - dur);
            if (dur > 0) s.secondsElapsed = static_cast<int>(dur);
            s.file = ps.value("filename").toString();
            const QJsonObject ex = st.value("extruder").toObject(), bed = st.value("heater_bed").toObject();
            if (ex.contains("temperature")) { s.toolTemp = ex.value("temperature").toDouble(); s.toolTarget = ex.value("target").toDouble(); }
            if (bed.contains("temperature")) { s.bedTemp = bed.value("temperature").toDouble(); s.bedTarget = bed.value("target").toDouble(); }
            const QJsonArray pos = st.value("toolhead").toObject().value("position").toArray();
            if (pos.size() >= 3) s.z = pos.at(2).toDouble();
            const QJsonObject info = ps.value("info").toObject();
            if (!info.value("current_layer").isNull() && info.contains("current_layer")) s.layer = info.value("current_layer").toInt(-1);
            if (!info.value("total_layer").isNull() && info.contains("total_layer")) s.layers = info.value("total_layer").toInt(-1);
        }
        done(s);
    });
}

void PrinterLink::command(Command c, std::function<void(bool, QString)> done)
{
    if (!configured()) {
        done(false, QString::fromUtf8("Keine Druckerverbindung eingerichtet"));
        return;
    }
    const bool octo = m_cfg.kind == Kind::OctoPrint;
    QNetworkReply* r = nullptr;
    if (octo) {
        QJsonObject body;
        body["command"] = c == Command::Cancel ? "cancel" : "pause";
        if (c != Command::Cancel) body["action"] = c == Command::Pause ? "pause" : "resume";
        QNetworkRequest req = request("/api/job");
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        r = m_net->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    } else {
        const char* path = c == Command::Pause ? "/printer/print/pause" : c == Command::Resume ? "/printer/print/resume" : "/printer/print/cancel";
        QNetworkRequest req = request(path);
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        r = m_net->post(req, QByteArray("{}"));
    }
    connect(r, &QNetworkReply::finished, this, [r, done, c] {
        r->deleteLater();
        if (r->error() != QNetworkReply::NoError) {
            done(false, errorText(r));
            return;
        }
        done(true, c == Command::Pause ? QString::fromUtf8("Druck angehalten") : c == Command::Resume ? QString::fromUtf8("Druck läuft weiter")
                                                                                                     : QString::fromUtf8("Druck abgebrochen"));
    });
}

QString PrinterLink::resolveUrl(const QString& url) const
{
    QString base = m_cfg.url.trimmed();
    if (!base.contains("://")) base = "http://" + base;
    const QUrl printer(base);
    QUrl u(url.trimmed());
    if (u.isRelative()) return printer.resolved(u).toString();
    // "http://127.0.0.1:8080/..." meint den Rechner am Drucker, nicht diesen PC
    const QString host = u.host().toLower();
    if (host == "localhost" || host == "127.0.0.1" || host == "::1" || host == "0.0.0.0") u.setHost(printer.host());
    return u.toString();
}

void PrinterLink::cameraUrl(std::function<void(QString)> done)
{
    if (!m_cfg.cameraUrl.trimmed().isEmpty()) {
        done(resolveUrl(m_cfg.cameraUrl));
        return;
    }
    if (!configured()) {
        done(QString());
        return;
    }
    const bool octo = m_cfg.kind == Kind::OctoPrint;
    QNetworkReply* r = m_net->get(request(octo ? "/api/settings" : "/server/webcams/list"));
    connect(r, &QNetworkReply::finished, this, [this, r, done, octo] {
        r->deleteLater();
        QString url;
        if (r->error() == QNetworkReply::NoError) {
            const QJsonObject o = QJsonDocument::fromJson(r->readAll()).object();
            if (octo) {
                const QJsonObject cam = o.value("webcam").toObject();
                if (cam.value("webcamEnabled").toBool(true)) url = cam.value("snapshotUrl").toString();
            } else {
                for (const auto& v : o.value("result").toObject().value("webcams").toArray()) {
                    const QJsonObject cam = v.toObject();
                    if (!cam.value("enabled").toBool(true)) continue;
                    url = cam.value("snapshot_url").toString();
                    if (!url.isEmpty()) break;
                }
            }
        }
        // Ueblicher Pfad von mjpg-streamer/crowsnest, wenn der Drucker nichts meldet
        if (url.isEmpty()) url = "/webcam/?action=snapshot";
        done(resolveUrl(url));
    });
}

void PrinterLink::snapshot(const QString& url, std::function<void(QImage, QString)> done)
{
    QNetworkRequest req{QUrl(url)};
    req.setTransferTimeout(8000);
    if (!m_cfg.apiKey.isEmpty() && QUrl(url).host() == QUrl(m_cfg.url.contains("://") ? m_cfg.url : "http://" + m_cfg.url).host())
        req.setRawHeader("X-Api-Key", m_cfg.apiKey.trimmed().toUtf8());
    QNetworkReply* r = m_net->get(req);
    connect(r, &QNetworkReply::finished, this, [r, done] {
        r->deleteLater();
        if (r->error() != QNetworkReply::NoError) {
            done(QImage(), errorText(r));
            return;
        }
        QImage img;
        if (!img.loadFromData(r->readAll())) {
            done(QImage(), QString::fromUtf8("Die Kamera hat kein Bild geliefert"));
            return;
        }
        done(img, QString());
    });
}

QList<RemovableDrive> removableDrives()
{
    QList<RemovableDrive> out;
    for (const QStorageInfo& v : QStorageInfo::mountedVolumes()) {
        if (!v.isValid() || !v.isReady() || v.isReadOnly()) continue;
        const QString root = v.rootPath();
        bool removable = false;
#ifdef Q_OS_WIN
        removable = GetDriveTypeW(reinterpret_cast<LPCWSTR>(root.utf16())) == DRIVE_REMOVABLE;
#else
        removable = root.startsWith("/media/") || root.startsWith("/run/media/") || root.startsWith("/Volumes/");
#endif
        if (!removable) continue;
        QString name = v.displayName();
        if (name.isEmpty() || name == root) name = QString::fromUtf8("Wechseldatenträger");
        const double gb = v.bytesTotal() / 1e9;
        out.push_back({QString::fromUtf8("%1 (%2, %3 GB)").arg(name, root).arg(gb, 0, 'f', gb < 10 ? 1 : 0), root});
    }
    return out;
}
