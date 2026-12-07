#include "app/CrashGuard.h"

#include <QDateTime>
#include <QDir>
#include <QMessageBox>
#include <QStandardPaths>
#include <QTimer>

#include <Standard_Failure.hxx>
#include <Standard_Type.hxx>

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>
#include <typeinfo>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#ifndef FORMWERK_VERSION
#define FORMWERK_VERSION "?"
#endif

namespace crashguard {

namespace {

QString g_logPath;
#ifdef _WIN32
std::wstring g_logPathW; // fuer den Notfall ohne Qt (Systemausnahme)
#else
std::string g_logPathN;
#endif
QtMessageHandler g_prevHandler = nullptr;

void appendRaw(const std::string& line)
{
#ifdef _WIN32
    if (g_logPathW.empty()) return;
    FILE* f = _wfopen(g_logPathW.c_str(), L"ab");
#else
    if (g_logPathN.empty()) return;
    FILE* f = std::fopen(g_logPathN.c_str(), "ab");
#endif
    if (!f) return;
    std::fwrite(line.data(), 1, line.size(), f);
    std::fclose(f);
}

std::string timestamp()
{
    return QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss").toStdString();
}

[[noreturn]] void onTerminate()
{
    std::string what = "std::terminate ohne aktive Ausnahme";
    if (std::current_exception()) what = "Nicht abgefangene Ausnahme: " + describeCurrentException();
    writeLog(what + " -> Programm beendet");
    std::fprintf(stderr, "FormWerk: %s\n", what.c_str());
    std::abort();
}

void onQtMessage(QtMsgType type, const QMessageLogContext& ctx, const QString& msg)
{
    if (type == QtFatalMsg) writeLog("Qt-Fehler (fatal): " + msg.toStdString());
    if (g_prevHandler) g_prevHandler(type, ctx, msg);
}

#ifdef _WIN32
LONG WINAPI onSystemException(EXCEPTION_POINTERS* info)
{
    // Nur einfache Mittel: der Prozess ist hier eventuell schon beschaedigt
    char buf[256];
    const auto* rec = info ? info->ExceptionRecord : nullptr;
    HMODULE mod = nullptr;
    char modName[MAX_PATH] = "?";
    if (rec && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                  static_cast<LPCSTR>(rec->ExceptionAddress), &mod) && mod)
        GetModuleFileNameA(mod, modName, MAX_PATH);
    std::snprintf(buf, sizeof buf, "%s [%s] Systemausnahme 0x%08lX an %p (Modul %s) -> Programm beendet\r\n",
                  timestamp().c_str(), FORMWERK_VERSION, rec ? static_cast<unsigned long>(rec->ExceptionCode) : 0ul,
                  rec ? rec->ExceptionAddress : nullptr, modName);
    appendRaw(buf);
    return EXCEPTION_CONTINUE_SEARCH; // Windows-Fehlerberichterstattung wie bisher
}
#endif

} // namespace

QString logPath() { return g_logPath; }

void install()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(dir);
    g_logPath = dir + "/absturz.log";
#ifdef _WIN32
    g_logPathW = QDir::toNativeSeparators(g_logPath).toStdWString();
    SetUnhandledExceptionFilter(onSystemException);
#else
    g_logPathN = g_logPath.toLocal8Bit().toStdString();
#endif
    std::set_terminate(onTerminate);
    g_prevHandler = qInstallMessageHandler(onQtMessage);
}

std::string describeCurrentException()
{
    try {
        throw;
    } catch (const Standard_Failure& e) {
        std::string s = "OpenCascade ";
        s += e.DynamicType().IsNull() ? "Standard_Failure" : e.DynamicType()->Name();
        if (e.GetMessageString() && *e.GetMessageString()) s += std::string(": ") + e.GetMessageString();
        return s;
    } catch (const std::exception& e) {
        return std::string(typeid(e).name()) + ": " + e.what();
    } catch (...) {
        return "unbekannte Ausnahme";
    }
}

void writeLog(const std::string& text)
{
    appendRaw(timestamp() + " [" FORMWERK_VERSION "] " + text +
#ifdef _WIN32
              "\r\n"
#else
              "\n"
#endif
    );
}

} // namespace crashguard

GuardedApplication::GuardedApplication(int& argc, char** argv) : QApplication(argc, argv) {}

bool GuardedApplication::notify(QObject* receiver, QEvent* event)
{
    try {
        return QApplication::notify(receiver, event);
    } catch (...) {
        const std::string what = crashguard::describeCurrentException();
        const char* cls = receiver && receiver->metaObject() ? receiver->metaObject()->className() : "?";
        crashguard::writeLog("Abgefangen bei " + std::string(cls) + " (Ereignis " +
                             std::to_string(event ? static_cast<int>(event->type()) : -1) + "): " + what);
        std::fprintf(stderr, "FormWerk: abgefangene Ausnahme: %s\n", what.c_str());
        // Meldung erst nach dem aktuellen Ereignis zeigen und nicht stapeln
        static bool showing = false;
        if (!showing) {
            showing = true;
            const QString text = QString::fromUtf8(
                "Bei dieser Aktion ist ein interner Fehler aufgetreten. FormWerk läuft weiter; "
                "bitte das Modell sicherheitshalber speichern.\n\n%1\n\nDetails stehen in:\n%2")
                .arg(QString::fromStdString(what), QDir::toNativeSeparators(crashguard::logPath()));
            QTimer::singleShot(0, [text] {
                QMessageBox::warning(QApplication::activeWindow(), "FormWerk", text);
                showing = false;
            });
        }
        return false;
    }
}
