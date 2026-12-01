#include "Cost.h"

#include <iomanip>
#include <sstream>

namespace fw {

PrintCost printCost(double grams, double seconds, const PrinterProfile& p, int parts)
{
    PrintCost c;
    c.parts = parts < 1 ? 1 : parts;
    c.grams = grams;
    c.hours = seconds / 3600.0;
    c.kWh = p.printerWatts * c.hours / 1000.0;
    c.filament = grams / 1000.0 * p.filamentCostPerKg;
    c.energy = c.kWh * p.electricityPrice;
    c.machine = c.hours * p.machineCostPerHour;
    const double sum = c.filament + c.energy + c.machine;
    c.surcharge = sum * p.costSurchargePercent / 100.0;
    c.total = sum + c.surcharge;
    return c;
}

PrintCost printCost(const SliceResult& r, const PrinterProfile& p, int parts)
{
    return printCost(r.filamentGrams, r.estimatedSeconds, p, parts);
}

std::string costReport(const PrintCost& c, const PrinterProfile& p)
{
    // Deutsche Schreibweise mit Dezimalkomma, unabhaengig vom Gebietsschema
    auto num = [](double v, int d) {
        std::ostringstream o;
        o.imbue(std::locale::classic());
        o << std::fixed << std::setprecision(d) << v;
        std::string s = o.str();
        for (char& ch : s) if (ch == '.') ch = ',';
        return s;
    };
    std::string o;
    const int minutes = static_cast<int>(c.hours * 60.0 + 0.5);
    o += "Druckzeit: " + std::to_string(minutes / 60) + " h " + std::to_string(minutes % 60) + " min\n";
    o += "Filament: " + num(c.grams, 1) + " g × " + num(p.filamentCostPerKg, 2) + " €/kg = " + num(c.filament, 2) + " €\n";
    o += "Strom: " + num(c.kWh, 3) + " kWh × " + num(p.electricityPrice, 2) + " €/kWh = " + num(c.energy, 2) + " €\n";
    o += "Verschleiß: " + num(c.hours, 2) + " h × " + num(p.machineCostPerHour, 2) + " €/h = " + num(c.machine, 2) + " €\n";
    if (c.surcharge > 0) o += "Aufschlag " + num(p.costSurchargePercent, 0) + " %: " + num(c.surcharge, 2) + " €\n";
    o += "Summe: " + num(c.total, 2) + " €\n";
    if (c.parts > 1) o += "Je Teil (" + std::to_string(c.parts) + " Stück): " + num(c.perPart(), 2) + " €\n";
    return o;
}

} // namespace fw
