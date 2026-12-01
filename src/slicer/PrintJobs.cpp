#include "slicer/PrintJobs.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <iomanip>
#include <locale>
#include <map>
#include <sstream>

namespace fw {

namespace {

// Werte duerfen ; = % und Zeilenumbrueche enthalten: als %xx kodieren
std::string enc(const std::string& s)
{
    std::string out;
    for (unsigned char c : s) {
        if (c == ';' || c == '=' || c == '%' || c == '\n' || c == '\r') {
            char buf[4];
            std::snprintf(buf, sizeof buf, "%%%02X", c);
            out += buf;
        } else {
            out += static_cast<char>(c);
        }
    }
    return out;
}

std::string dec(const std::string& s)
{
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            out += static_cast<char>(std::stoi(s.substr(i + 1, 2), nullptr, 16));
            i += 2;
        } else {
            out += s[i];
        }
    }
    return out;
}

std::string num(double v)
{
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << std::setprecision(10) << v;
    return o.str();
}

double toNum(const std::string& s)
{
    std::istringstream is(s);
    is.imbue(std::locale::classic());
    double v = 0;
    is >> v;
    return v;
}

std::int64_t toInt(const std::string& s)
{
    std::istringstream is(s);
    is.imbue(std::locale::classic());
    std::int64_t v = 0;
    is >> v;
    return v;
}

// "key = a=1;b=2" zeilenweise lesen
std::vector<std::map<std::string, std::string>> records(const std::string& text, const std::string& key)
{
    std::vector<std::map<std::string, std::string>> out;
    std::istringstream in(text);
    std::string line;
    const std::string head = key + " = ";
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind(head, 0) != 0) continue;
        std::map<std::string, std::string> m;
        std::istringstream parts(line.substr(head.size()));
        std::string kv;
        while (std::getline(parts, kv, ';')) {
            const auto eq = kv.find('=');
            if (eq != std::string::npos) m[kv.substr(0, eq)] = dec(kv.substr(eq + 1));
        }
        out.push_back(std::move(m));
    }
    return out;
}

std::string get(const std::map<std::string, std::string>& m, const char* k)
{
    auto it = m.find(k);
    return it == m.end() ? std::string() : it->second;
}

std::tm localTime(std::int64_t t)
{
    const std::time_t tt = static_cast<std::time_t>(t);
    std::tm out{};
#ifdef _WIN32
    localtime_s(&out, &tt);
#else
    localtime_r(&tt, &out);
#endif
    return out;
}

std::string germanNum(double v, int decimals)
{
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << std::fixed << std::setprecision(decimals) << v;
    std::string s = o.str();
    for (char& c : s)
        if (c == '.') c = ',';
    return s;
}

std::string csvField(const std::string& s)
{
    if (s.find_first_of(";\"\n") == std::string::npos) return s;
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += '"';
        out += c;
    }
    return out + "\"";
}

} // namespace

const char* printResultName(PrintRecord::Result r)
{
    switch (r) {
    case PrintRecord::Result::Running: return "läuft";
    case PrintRecord::Result::Done: return "fertig";
    case PrintRecord::Result::Cancelled: return "abgebrochen";
    case PrintRecord::Result::Failed: return "fehlgeschlagen";
    }
    return "";
}

std::string queueToText(const std::vector<QueueJob>& jobs)
{
    std::ostringstream o;
    o << "# FormWerk-Druckwarteschlange\n";
    for (const auto& j : jobs)
        o << "job = id=" << enc(j.id) << ";name=" << enc(j.name) << ";file=" << enc(j.gcodeFile) << ";profil=" << enc(j.profile)
          << ";s=" << num(j.seconds) << ";g=" << num(j.grams) << ";eur=" << num(j.cost) << ";added=" << j.added << "\n";
    return o.str();
}

std::vector<QueueJob> queueFromText(const std::string& text)
{
    std::vector<QueueJob> out;
    for (const auto& m : records(text, "job")) {
        QueueJob j;
        j.id = get(m, "id");
        j.name = get(m, "name");
        j.gcodeFile = get(m, "file");
        j.profile = get(m, "profil");
        j.seconds = toNum(get(m, "s"));
        j.grams = toNum(get(m, "g"));
        j.cost = toNum(get(m, "eur"));
        j.added = toInt(get(m, "added"));
        if (!j.id.empty()) out.push_back(j);
    }
    return out;
}

std::string printLogToText(const std::vector<PrintRecord>& log)
{
    std::ostringstream o;
    o << "# FormWerk-Druckprotokoll\n";
    for (const auto& r : log)
        o << "druck = name=" << enc(r.name) << ";drucker=" << enc(r.printer) << ";start=" << r.start << ";ende=" << r.end
          << ";s=" << num(r.seconds) << ";g=" << num(r.grams) << ";eur=" << num(r.cost) << ";ergebnis=" << static_cast<int>(r.result) << "\n";
    return o.str();
}

std::vector<PrintRecord> printLogFromText(const std::string& text)
{
    std::vector<PrintRecord> out;
    for (const auto& m : records(text, "druck")) {
        PrintRecord r;
        r.name = get(m, "name");
        r.printer = get(m, "drucker");
        r.start = toInt(get(m, "start"));
        r.end = toInt(get(m, "ende"));
        r.seconds = toNum(get(m, "s"));
        r.grams = toNum(get(m, "g"));
        r.cost = toNum(get(m, "eur"));
        const int res = static_cast<int>(toInt(get(m, "ergebnis")));
        r.result = static_cast<PrintRecord::Result>(res < 0 || res > 3 ? 0 : res);
        out.push_back(r);
    }
    return out;
}

bool finishRunning(std::vector<PrintRecord>& log, PrintRecord::Result result, std::int64_t end)
{
    for (auto it = log.rbegin(); it != log.rend(); ++it)
        if (it->result == PrintRecord::Result::Running) {
            it->result = result;
            it->end = end;
            return true;
        }
    return false;
}

PrintStats printStats(const std::vector<PrintRecord>& log, std::int64_t now, int monthCount)
{
    PrintStats s;
    const std::tm nt = localTime(now);
    int y = nt.tm_year + 1900, mo = nt.tm_mon + 1;
    s.months.resize(static_cast<size_t>(std::max(1, monthCount)));
    for (int i = static_cast<int>(s.months.size()) - 1; i >= 0; --i) {
        s.months[static_cast<size_t>(i)].year = y;
        s.months[static_cast<size_t>(i)].month = mo;
        if (--mo == 0) { mo = 12; --y; }
    }
    for (const auto& r : log) {
        if (r.result == PrintRecord::Result::Running) continue;
        ++s.prints;
        if (r.result == PrintRecord::Result::Done) ++s.done;
        else if (r.result == PrintRecord::Result::Cancelled) ++s.cancelled;
        else ++s.failed;
        // Abgebrochene Drucke: Zeit und Material nur anteilig (soweit gedruckt)
        double frac = 1;
        if (r.result != PrintRecord::Result::Done && r.seconds > 0 && r.end > r.start)
            frac = std::min(1.0, static_cast<double>(r.end - r.start) / r.seconds);
        const double h = r.actualSeconds() / 3600.0, g = r.grams * frac, c = r.cost * frac;
        s.hours += h;
        s.grams += g;
        s.cost += c;
        const std::tm t = localTime(r.start);
        for (auto& m : s.months)
            if (m.year == t.tm_year + 1900 && m.month == t.tm_mon + 1) {
                ++m.prints;
                m.hours += h;
                m.grams += g;
                m.cost += c;
            }
    }
    return s;
}

std::string printLogCsv(const std::vector<PrintRecord>& log)
{
    std::ostringstream o;
    o << "Name;Drucker;Start;Ende;Dauer (h);Filament (g);Kosten (EUR);Ergebnis\n";
    auto when = [](std::int64_t t) {
        if (t <= 0) return std::string();
        const std::tm tm = localTime(t);
        char buf[32];
        std::strftime(buf, sizeof buf, "%d.%m.%Y %H:%M", &tm);
        return std::string(buf);
    };
    for (const auto& r : log)
        o << csvField(r.name) << ';' << csvField(r.printer) << ';' << when(r.start) << ';' << when(r.end) << ';'
          << germanNum(r.actualSeconds() / 3600.0, 2) << ';' << germanNum(r.grams, 1) << ';' << germanNum(r.cost, 2) << ';'
          << printResultName(r.result) << "\n";
    return o.str();
}

} // namespace fw
