#pragma once
// Automatisches Sichern: Wiederherstellungsdateien fuer nicht gespeicherte Bauteile.
// Je Sitzung liegen im Wiederherstellungsordner <id>.fwpart (Inhalt) und <id>.info
// (Originalpfad, Name, Zeitpunkt). Pfade sind UTF-8.
#include <cstdint>
#include <string>
#include <vector>

namespace fw {

struct RecoveryEntry {
    std::string id;           // Sitzungskennung (Dateiname ohne Endung)
    std::string partFile;     // vollstaendiger Pfad der gesicherten .fwpart
    std::string originalPath; // leer, wenn das Bauteil noch nie gespeichert wurde
    std::string name;         // Bauteilname
    std::int64_t time = 0;    // Sekunden seit 1970 (UTC)
};

// Schreibt die Sicherung atomar (erst .tmp, dann umbenennen). false bei Fehler.
bool writeRecovery(const std::string& dir, const std::string& id, const std::string& text,
                   const std::string& originalPath, const std::string& name, std::int64_t time);

// Alle vorhandenen Sicherungen, neueste zuerst. Unvollstaendige Paare werden ignoriert.
std::vector<RecoveryEntry> listRecovery(const std::string& dir);

// Entfernt die Sicherung dieser Sitzung (beide Dateien).
void removeRecovery(const std::string& dir, const std::string& id);

// Liest den gesicherten Bauteilinhalt; leer bei Fehler.
std::string readRecoveryText(const RecoveryEntry& e);

} // namespace fw
