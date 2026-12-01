#pragma once

#include "PrinterProfile.h"
#include "Slicer.h"

#include <string>

namespace fw {

// Kostenrechnung fuer einen geslicten Druck: Filament, Strom, Verschleiss und Aufschlag.
struct PrintCost {
    double hours = 0;
    double grams = 0;
    double kWh = 0;
    double filament = 0;   // EUR
    double energy = 0;     // EUR
    double machine = 0;    // EUR
    double surcharge = 0;  // EUR
    double total = 0;      // EUR fuer den ganzen Druck
    int parts = 1;
    double perPart() const { return parts > 0 ? total / parts : total; }
};

PrintCost printCost(double grams, double seconds, const PrinterProfile& p, int parts = 1);
PrintCost printCost(const SliceResult& r, const PrinterProfile& p, int parts = 1);

// Aufstellung als Text (eine Zeile je Posten), z. B. fuer die Zwischenablage oder den G-Code-Kopf
std::string costReport(const PrintCost& c, const PrinterProfile& p);

} // namespace fw
