#include "Recovery.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace fw {

namespace {

fs::path u8(const std::string& s) { return fs::u8path(s); }

std::string escape(const std::string& s)
{
    std::string out;
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else out += c;
    }
    return out;
}

std::string unescape(const std::string& s)
{
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            const char n = s[++i];
            out += n == 'n' ? '\n' : n == 'r' ? '\r' : n;
        } else {
            out += s[i];
        }
    }
    return out;
}

bool writeAtomic(const fs::path& target, const std::string& data)
{
    fs::path tmp = target;
    tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(data.data(), static_cast<std::streamsize>(data.size()));
        if (!f) return false;
    }
    std::error_code ec;
    fs::rename(tmp, target, ec);
    if (ec) {
        fs::remove(target, ec);
        ec.clear();
        fs::rename(tmp, target, ec);
    }
    return !ec;
}

} // namespace

bool writeRecovery(const std::string& dir, const std::string& id, const std::string& text,
                   const std::string& originalPath, const std::string& name, std::int64_t time)
{
    std::error_code ec;
    fs::create_directories(u8(dir), ec);
    std::ostringstream info;
    info.imbue(std::locale::classic());
    info << "pfad=" << escape(originalPath) << "\n"
         << "name=" << escape(name) << "\n"
         << "zeit=" << time << "\n";
    // Inhalt zuerst, damit eine .info nie auf eine fehlende Sicherung zeigt
    return writeAtomic(u8(dir) / u8(id + ".fwpart"), text) && writeAtomic(u8(dir) / u8(id + ".info"), info.str());
}

std::vector<RecoveryEntry> listRecovery(const std::string& dir)
{
    std::vector<RecoveryEntry> out;
    std::error_code ec;
    if (!fs::is_directory(u8(dir), ec)) return out;
    for (const auto& de : fs::directory_iterator(u8(dir), ec)) {
        const fs::path p = de.path();
        if (p.extension() != ".info") continue;
        RecoveryEntry e;
        e.id = p.stem().u8string();
        const fs::path part = u8(dir) / u8(e.id + ".fwpart");
        if (!fs::exists(part, ec)) continue;
        e.partFile = part.u8string();
        std::ifstream f(p, std::ios::binary);
        std::string line;
        while (std::getline(f, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            const std::string key = line.substr(0, eq), val = line.substr(eq + 1);
            if (key == "pfad") e.originalPath = unescape(val);
            else if (key == "name") e.name = unescape(val);
            else if (key == "zeit") {
                std::istringstream is(val);
                is.imbue(std::locale::classic());
                is >> e.time;
            }
        }
        out.push_back(e);
    }
    std::sort(out.begin(), out.end(), [](const RecoveryEntry& a, const RecoveryEntry& b) { return a.time > b.time; });
    return out;
}

void removeRecovery(const std::string& dir, const std::string& id)
{
    std::error_code ec;
    for (const char* ext : {".fwpart", ".info", ".fwpart.tmp", ".info.tmp"})
        fs::remove(u8(dir) / u8(id + ext), ec);
}

std::string readRecoveryText(const RecoveryEntry& e)
{
    std::ifstream f(u8(e.partFile), std::ios::binary);
    if (!f) return {};
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

} // namespace fw
