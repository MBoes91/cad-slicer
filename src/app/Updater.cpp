#include "app/Updater.h"

#include "core/Version.h"

#include <QApplication>
#include <QCheckBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTextBrowser>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <memory>

#ifndef FORMWERK_VERSION
#define FORMWERK_VERSION "0.0.0"
#endif
#ifndef FORMWERK_REPO
#define FORMWERK_REPO "MBoes91/cad-slicer"
#endif

namespace {
const char* kTitle = "FormWerk aktualisieren";

QNetworkRequest makeRequest(const QUrl& url)
{
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "FormWerk-Updater");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    return req;
}
} // namespace

Updater::Updater(QWidget* window) : QObject(window), m_window(window), m_net(new QNetworkAccessManager(this)) {}

QString Updater::currentVersion()
{
    return QString::fromLatin1(FORMWERK_VERSION);
}

QString Updater::apiUrl()
{
    // Zum Testen laesst sich ein anderer Server angeben
    const QString env = qEnvironmentVariable("FORMWERK_UPDATE_URL");
    if (!env.isEmpty()) return env;
    return QString("https://api.github.com/repos/%1/releases/latest").arg(QString::fromLatin1(FORMWERK_REPO));
}

void Updater::checkOnStartup()
{
    QSettings s;
    if (!s.value("update/automatisch", true).toBool()) return;
    if (qEnvironmentVariableIsSet("FORMWERK_DEMO") && !qEnvironmentVariableIsSet("FORMWERK_UPDATE_URL")) return;
    const QDateTime last = s.value("update/letztePruefung").toDateTime();
    if (last.isValid() && last.secsTo(QDateTime::currentDateTime()) < 24 * 3600) return;
    QTimer::singleShot(3000, this, [this] { check(false); });
}

void Updater::checkNow()
{
    check(true);
}

void Updater::check(bool manual)
{
    if (m_busy) return;
    m_busy = true;
    QNetworkReply* reply = m_net->get(makeRequest(QUrl(apiUrl())));
    reply->setParent(this);
    connect(reply, &QNetworkReply::finished, this, [this, reply, manual] {
        reply->deleteLater();
        m_busy = false;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 404) {
            QSettings().setValue("update/letztePruefung", QDateTime::currentDateTime());
            if (manual)
                QMessageBox::information(m_window, kTitle,
                    QString::fromUtf8("Es ist noch keine Version zum Herunterladen veröffentlicht.\nInstalliert: %1").arg(currentVersion()));
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            if (manual)
                QMessageBox::warning(m_window, kTitle,
                    QString::fromUtf8("Die Update-Prüfung ist fehlgeschlagen:\n%1").arg(reply->errorString()));
            return;
        }
        const QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();
        Release r;
        r.version = o.value("tag_name").toString();
        if (r.version.startsWith('v') || r.version.startsWith('V')) r.version.remove(0, 1);
        r.notes = o.value("body").toString();
        r.page = o.value("html_url").toString();
        for (const auto& a : o.value("assets").toArray()) {
            const QJsonObject asset = a.toObject();
            const QString name = asset.value("name").toString();
            if (!name.startsWith("FormWerk-Setup", Qt::CaseInsensitive) || !name.endsWith(".exe", Qt::CaseInsensitive)) continue;
            r.setupName = name;
            r.setupUrl = asset.value("browser_download_url").toString();
            r.setupSize = static_cast<qint64>(asset.value("size").toDouble());
            const QString digest = asset.value("digest").toString();
            if (digest.startsWith("sha256:")) r.sha256 = digest.mid(7).toLower();
        }
        QSettings().setValue("update/letztePruefung", QDateTime::currentDateTime());
        if (r.version.isEmpty()) {
            if (manual) QMessageBox::warning(m_window, kTitle, QString::fromUtf8("Die Antwort des Servers war unverständlich."));
            return;
        }
        const bool newer = fw::compareVersions(r.version.toStdString(), currentVersion().toStdString()) > 0;
        if (!newer) {
            if (manual)
                QMessageBox::information(m_window, kTitle,
                    QString::fromUtf8("FormWerk %1 ist aktuell.").arg(currentVersion()));
            return;
        }
        if (!manual && QSettings().value("update/uebersprungen").toString() == r.version) return;
        offer(r);
    });
}

void Updater::offer(const Release& r)
{
    QDialog dlg(m_window);
    dlg.setWindowTitle(kTitle);
    dlg.resize(560, 440);
    auto* lay = new QVBoxLayout(&dlg);
    auto* head = new QLabel(QString::fromUtf8("<b>FormWerk %1 ist verfügbar.</b> Installiert ist %2.").arg(r.version, currentVersion()));
    lay->addWidget(head);
    auto* notes = new QTextBrowser;
    notes->setOpenExternalLinks(true);
    if (r.notes.trimmed().isEmpty()) notes->setPlainText(QString::fromUtf8("Keine Beschreibung vorhanden."));
    else notes->setMarkdown(r.notes);
    lay->addWidget(new QLabel(QString::fromUtf8("Neuerungen:")));
    lay->addWidget(notes, 1);
    auto* autoCheck = new QCheckBox(QString::fromUtf8("Beim Start täglich nach Updates suchen"));
    autoCheck->setChecked(QSettings().value("update/automatisch", true).toBool());
    lay->addWidget(autoCheck);

    auto* box = new QDialogButtonBox;
#ifdef _WIN32
    const bool canInstall = !r.setupUrl.isEmpty();
#else
    const bool canInstall = false; // Setup gibt es nur fuer Windows
#endif
    QPushButton* installBtn = canInstall ? box->addButton("Jetzt installieren", QDialogButtonBox::AcceptRole)
                                      : box->addButton("Download-Seite öffnen", QDialogButtonBox::AcceptRole);
    installBtn->setDefault(true);
    QPushButton* skip = box->addButton(QString::fromUtf8("Diese Version überspringen"), QDialogButtonBox::DestructiveRole);
    box->addButton(QString::fromUtf8("Später"), QDialogButtonBox::RejectRole);
    lay->addWidget(box);
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(skip, &QPushButton::clicked, &dlg, [&dlg, r] {
        QSettings().setValue("update/uebersprungen", r.version);
        dlg.reject();
    });
    const int res = dlg.exec();
    QSettings().setValue("update/automatisch", autoCheck->isChecked());
    if (res != QDialog::Accepted) return;
    // Erst nach dem Schliessen dieses Dialogs laden, damit das Fenster sauber neu gezeichnet ist
    if (canInstall) QTimer::singleShot(0, this, [this, r] { install(r); });
    else QDesktopServices::openUrl(QUrl(r.page));
}

void Updater::install(const Release& r)
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    QString fileName = r.setupName;
    fileName.replace(QRegularExpression("[^A-Za-z0-9._-]"), "_");
    const QString path = QDir(dir).filePath(fileName);
    auto file = std::make_shared<QFile>(path);
    if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QMessageBox::warning(m_window, kTitle, QString::fromUtf8("%1 konnte nicht angelegt werden.").arg(path));
        return;
    }
    auto hash = std::make_shared<QCryptographicHash>(QCryptographicHash::Sha256);

    auto* progress = new QProgressDialog(QString::fromUtf8("Lade FormWerk %1 …").arg(r.version), "Abbrechen", 0, 100, m_window);
    progress->setWindowTitle(kTitle);
    progress->setWindowModality(Qt::WindowModal);
    progress->setMinimumDuration(0);
    progress->setValue(0);

    QNetworkReply* reply = m_net->get(makeRequest(QUrl(r.setupUrl)));
    connect(progress, &QProgressDialog::canceled, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::readyRead, this, [reply, file, hash] {
        const QByteArray chunk = reply->readAll();
        hash->addData(chunk);
        file->write(chunk);
    });
    connect(reply, &QNetworkReply::downloadProgress, progress, [progress](qint64 got, qint64 total) {
        if (total > 0) progress->setValue(static_cast<int>(got * 100 / total));
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, file, hash, progress, r, path] {
        reply->deleteLater();
        progress->deleteLater();
        const QByteArray rest = reply->readAll();
        hash->addData(rest);
        file->write(rest);
        file->close();
        const bool aborted = reply->error() == QNetworkReply::OperationCanceledError;
        QString problem;
        if (reply->error() != QNetworkReply::NoError) problem = reply->errorString();
        else if (r.setupSize > 0 && file->size() != r.setupSize) problem = QString::fromUtf8("Die Datei ist unvollständig.");
        else if (!r.sha256.isEmpty() && QString::fromLatin1(hash->result().toHex()) != r.sha256)
            problem = QString::fromUtf8("Die Prüfsumme stimmt nicht – die Datei wurde nicht installiert.");
        if (aborted || !problem.isEmpty()) {
            QFile::remove(path);
            if (!aborted) QMessageBox::warning(m_window, kTitle, QString::fromUtf8("Download fehlgeschlagen:\n%1").arg(problem));
            return;
        }
        const auto answer = QMessageBox::question(m_window, kTitle,
            QString::fromUtf8("FormWerk %1 ist geladen. FormWerk wird jetzt geschlossen, aktualisiert und neu gestartet.").arg(r.version),
            QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Ok);
        if (answer != QMessageBox::Ok) return;
        if (closeWindow && !closeWindow()) return; // ungespeicherte Aenderungen: Benutzer hat abgebrochen
        // Inno Setup: still, ohne Rueckfrage; das Setup startet FormWerk am Ende wieder
        if (!QProcess::startDetached(path, {"/SILENT", "/SP-", "/NOCANCEL", "/NORESTART"})) {
            QMessageBox::warning(nullptr, kTitle, QString::fromUtf8("Das Setup konnte nicht gestartet werden:\n%1").arg(path));
            return;
        }
        qApp->quit();
    });
}
