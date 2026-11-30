#include "app/PrinterLink.h"

#include <QHttpMultiPart>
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
    return c;
}

void PrinterLink::save(const Config& c)
{
    QSettings s;
    s.setValue("drucker/art", static_cast<int>(c.kind));
    s.setValue("drucker/adresse", c.url.trimmed());
    s.setValue("drucker/schluessel", c.apiKey.trimmed());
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
    QNetworkReply* r = m_net->get(request(octo ? "/api/job" : "/printer/objects/query?print_stats&virtual_sdcard"));
    connect(r, &QNetworkReply::finished, this, [r, done, octo] {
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
            s.file = o.value("job").toObject().value("file").toObject().value("name").toString();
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
            s.file = ps.value("filename").toString();
        }
        done(s);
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
