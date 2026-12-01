#include "core/Thumbnail.h"

namespace fw {

namespace {
const char* kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
const char* kKey = "# vorschau = ";

int b64Value(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

// Liefert [Anfang, Ende) der Vorschauzeile inklusive Zeilenumbruch, oder npos
std::pair<size_t, size_t> findLine(const std::string& t)
{
    size_t pos = 0;
    for (int line = 0; line < 4 && pos < t.size(); ++line) {
        size_t end = t.find('\n', pos);
        if (end == std::string::npos) end = t.size();
        if (t.compare(pos, std::char_traits<char>::length(kKey), kKey) == 0)
            return {pos, end < t.size() ? end + 1 : end};
        pos = end + 1;
    }
    return {std::string::npos, std::string::npos};
}
} // namespace

std::string base64Encode(const std::vector<unsigned char>& d)
{
    std::string out;
    out.reserve((d.size() + 2) / 3 * 4);
    for (size_t i = 0; i < d.size(); i += 3) {
        const unsigned v = (unsigned(d[i]) << 16) | (i + 1 < d.size() ? unsigned(d[i + 1]) << 8 : 0u)
                         | (i + 2 < d.size() ? unsigned(d[i + 2]) : 0u);
        out += kAlphabet[(v >> 18) & 63];
        out += kAlphabet[(v >> 12) & 63];
        out += i + 1 < d.size() ? kAlphabet[(v >> 6) & 63] : '=';
        out += i + 2 < d.size() ? kAlphabet[v & 63] : '=';
    }
    return out;
}

std::vector<unsigned char> base64Decode(const std::string& t)
{
    std::vector<unsigned char> out;
    out.reserve(t.size() / 4 * 3);
    unsigned acc = 0;
    int bits = 0;
    for (char c : t) {
        const int v = b64Value(c);
        if (v < 0) {
            if (c == '=') break;
            continue;
        }
        acc = (acc << 6) | unsigned(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<unsigned char>((acc >> bits) & 0xFF));
        }
    }
    return out;
}

std::string withThumbnail(const std::string& text, const std::vector<unsigned char>& png)
{
    std::string t = text;
    const auto [a, b] = findLine(t);
    if (a != std::string::npos) t.erase(a, b - a);
    if (png.empty()) return t;
    size_t at = t.find('\n');
    at = at == std::string::npos ? t.size() : at + 1;
    if (at == t.size() && !t.empty() && t.back() != '\n') {
        t += '\n';
        at = t.size();
    }
    t.insert(at, std::string(kKey) + base64Encode(png) + '\n');
    return t;
}

std::vector<unsigned char> thumbnailOf(const std::string& text)
{
    const auto [a, b] = findLine(text);
    if (a == std::string::npos) return {};
    const size_t start = a + std::char_traits<char>::length(kKey);
    std::string data = text.substr(start, b - start);
    while (!data.empty() && (data.back() == '\n' || data.back() == '\r')) data.pop_back();
    return base64Decode(data);
}

} // namespace fw
