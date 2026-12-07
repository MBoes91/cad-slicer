#pragma once

#include <QApplication>
#include <QString>

// Schutz vor Abstuerzen durch nicht abgefangene Ausnahmen.
// Eine Ausnahme, die aus einem Ereignis (Klick, Zeitgeber, Neuzeichnen) herausfliegt,
// wuerde unter Windows das Programm sofort beenden (std::terminate -> abort).
// GuardedApplication faengt sie ab, schreibt sie in absturz.log und zeigt eine Meldung;
// FormWerk laeuft weiter und das Modell kann gespeichert werden.
class GuardedApplication : public QApplication {
public:
    GuardedApplication(int& argc, char** argv);
    bool notify(QObject* receiver, QEvent* event) override;
};

namespace crashguard {

// Nach dem Setzen von Anwendungs- und Organisationsnamen aufrufen:
// legt den Ort von absturz.log fest und haengt sich an std::terminate,
// Qt-Fehler (qFatal) und unter Windows an unbehandelte Systemausnahmen.
void install();

// Vollstaendiger Pfad von absturz.log
QString logPath();

// Beschreibung der gerade behandelten Ausnahme (in einem catch-Block aufrufen)
std::string describeCurrentException();

// Eine Zeile mit Zeitstempel und Version in absturz.log anhaengen
void writeLog(const std::string& text);

} // namespace crashguard
