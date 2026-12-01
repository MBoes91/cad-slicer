#pragma once
// Druck-Warteschlange und Druckstatistik: Auftraege und Protokoll als Textdateien,
// Auswertung nach Monaten und CSV-Export.
#include <cstdint>
#include <string>
#include <vector>

namespace fw {

struct QueueJob {
    std::string id;           // eindeutige Kennung (Dateiname des G-Codes ohne Endung)
    std::string name;         // Anzeige, z. B. "Halter"
    std::string gcodeFile;    // vollstaendiger Pfad des gespeicherten G-Codes
    std::string profile;      // Druckprofil beim Slicen
    double seconds = 0;       // geschaetzte Druckzeit
    double grams = 0;         // Filament
    double cost = 0;          // EUR
    std::int64_t added = 0;   // Sekunden seit 1970
};

struct PrintRecord {
    enum class Result { Running, Done, Cancelled, Failed };
    std::string name;
    std::string printer;      // z. B. "OctoPrint 192.168.1.20"
    std::int64_t start = 0, end = 0;
    double seconds = 0;       // geschaetzt (falls end fehlt, fuer die Statistik)
    double grams = 0;
    double cost = 0;
    Result result = Result::Running;
    double actualSeconds() const { return end > start ? static_cast<double>(end - start) : seconds; }
};
const char* printResultName(PrintRecord::Result r); // "läuft", "fertig", "abgebrochen", "fehlgeschlagen"

std::string queueToText(const std::vector<QueueJob>& jobs);
std::vector<QueueJob> queueFromText(const std::string& text);
std::string printLogToText(const std::vector<PrintRecord>& log);
std::vector<PrintRecord> printLogFromText(const std::string& text);

// Den zuletzt gestarteten, noch laufenden Druck abschliessen. false, wenn keiner laeuft.
bool finishRunning(std::vector<PrintRecord>& log, PrintRecord::Result result, std::int64_t end);

struct PrintStats {
    int prints = 0, done = 0, cancelled = 0, failed = 0;
    double hours = 0, grams = 0, cost = 0;   // nur abgeschlossene Drucke (fertig, abgebrochen, fehlgeschlagen)
    double successRate() const { const int n = done + cancelled + failed; return n > 0 ? static_cast<double>(done) / n : 0; }
    struct Month { int year = 0, month = 0; int prints = 0; double hours = 0, grams = 0, cost = 0; };
    std::vector<Month> months; // die letzten 'monthCount' Monate bis 'now', aelteste zuerst (auch leere)
};
// Monate nach Ortszeit des Rechners
PrintStats printStats(const std::vector<PrintRecord>& log, std::int64_t now, int monthCount = 12);

// CSV mit Semikolon und deutschem Dezimalkomma (oeffnet sich direkt in Excel)
std::string printLogCsv(const std::vector<PrintRecord>& log);

} // namespace fw
