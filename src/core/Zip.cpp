#include "Zip.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <stdexcept>

namespace fw {

namespace {

const unsigned short kLenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                     35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const unsigned char kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const unsigned short kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769,
                                      1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const unsigned char kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

// --- Auspacken (nach dem Aufbau von zlibs "puff") ---------------------------------------------

struct BitIn {
    const unsigned char* p;
    size_t n;
    size_t pos = 0;
    uint32_t buf = 0;
    int cnt = 0;
    int bits(int need)
    {
        while (cnt < need) {
            if (pos >= n) throw std::runtime_error("ZIP: Daten sind abgeschnitten");
            buf |= static_cast<uint32_t>(p[pos++]) << cnt;
            cnt += 8;
        }
        const int v = static_cast<int>(buf & ((1u << need) - 1));
        buf >>= need;
        cnt -= need;
        return v;
    }
};

struct Huffman {
    short count[16] = {};
    std::vector<short> symbol;
    void build(const short* lengths, int n)
    {
        std::memset(count, 0, sizeof(count));
        for (int s = 0; s < n; ++s) ++count[lengths[s]];
        short offs[16] = {};
        for (int len = 1; len < 15; ++len) offs[len + 1] = static_cast<short>(offs[len] + count[len]);
        symbol.assign(static_cast<size_t>(n), 0);
        for (int s = 0; s < n; ++s)
            if (lengths[s] != 0) symbol[static_cast<size_t>(offs[lengths[s]]++)] = static_cast<short>(s);
    }
    int decode(BitIn& in) const
    {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len <= 15; ++len) {
            code |= in.bits(1);
            const int c = count[len];
            if (code - c < first) return symbol[static_cast<size_t>(index + (code - first))];
            index += c;
            first += c;
            first <<= 1;
            code <<= 1;
        }
        throw std::runtime_error("ZIP: ungueltiger Huffman-Code");
    }
};

void inflateCodes(BitIn& in, std::string& out, const Huffman& lit, const Huffman& dist)
{
    for (;;) {
        int sym = lit.decode(in);
        if (sym < 256) {
            out.push_back(static_cast<char>(sym));
        } else if (sym == 256) {
            return;
        } else {
            sym -= 257;
            if (sym >= 29) throw std::runtime_error("ZIP: ungueltige Laenge");
            const size_t len = kLenBase[sym] + static_cast<size_t>(in.bits(kLenExtra[sym]));
            const int ds = dist.decode(in);
            if (ds >= 30) throw std::runtime_error("ZIP: ungueltiger Abstand");
            const size_t d = kDistBase[ds] + static_cast<size_t>(in.bits(kDistExtra[ds]));
            if (d > out.size()) throw std::runtime_error("ZIP: Abstand zu gross");
            const size_t from = out.size() - d;
            for (size_t k = 0; k < len; ++k) out.push_back(out[from + k]);
        }
    }
}

// --- Einpacken ----------------------------------------------------------------------------------

struct BitOut {
    std::string out;
    uint32_t buf = 0;
    int cnt = 0;
    void put(uint32_t v, int n)
    {
        buf |= v << cnt;
        cnt += n;
        while (cnt >= 8) {
            out.push_back(static_cast<char>(buf & 0xFF));
            buf >>= 8;
            cnt -= 8;
        }
    }
    // Huffman-Codes werden mit dem hoechstwertigen Bit zuerst geschrieben
    void code(uint32_t c, int n)
    {
        uint32_t r = 0;
        for (int i = 0; i < n; ++i) r |= ((c >> i) & 1u) << (n - 1 - i);
        put(r, n);
    }
    void flush()
    {
        if (cnt > 0) out.push_back(static_cast<char>(buf & 0xFF));
        buf = 0;
        cnt = 0;
    }
};

void fixedLiteral(BitOut& o, int sym)
{
    if (sym < 144) o.code(0x30 + static_cast<uint32_t>(sym), 8);
    else if (sym < 256) o.code(0x190 + static_cast<uint32_t>(sym - 144), 9);
    else if (sym < 280) o.code(static_cast<uint32_t>(sym - 256), 7);
    else o.code(0xC0 + static_cast<uint32_t>(sym - 280), 8);
}

uint16_t rd16(const unsigned char* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t rd32(const unsigned char* p) { return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24); }
void wr16(std::string& s, unsigned v) { s.push_back(static_cast<char>(v & 0xFF)); s.push_back(static_cast<char>((v >> 8) & 0xFF)); }
void wr32(std::string& s, unsigned long v) { wr16(s, static_cast<unsigned>(v & 0xFFFF)); wr16(s, static_cast<unsigned>((v >> 16) & 0xFFFF)); }

} // namespace

unsigned long crc32(const std::string& data)
{
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    uint32_t c = 0xFFFFFFFFu;
    for (const char ch : data) c = table[(c ^ static_cast<unsigned char>(ch)) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

std::string inflateRaw(const std::string& data, size_t expectedSize)
{
    BitIn in{reinterpret_cast<const unsigned char*>(data.data()), data.size()};
    std::string out;
    out.reserve(expectedSize);
    int last = 0;
    do {
        last = in.bits(1);
        const int type = in.bits(2);
        if (type == 0) {
            in.buf = 0;
            in.cnt = 0;
            if (in.pos + 4 > in.n) throw std::runtime_error("ZIP: Daten sind abgeschnitten");
            const unsigned len = rd16(in.p + in.pos);
            in.pos += 4;
            if (in.pos + len > in.n) throw std::runtime_error("ZIP: Daten sind abgeschnitten");
            out.append(reinterpret_cast<const char*>(in.p + in.pos), len);
            in.pos += len;
        } else if (type == 1) {
            static const std::pair<Huffman, Huffman> fixed = [] {
                short l[288];
                int s = 0;
                for (; s < 144; ++s) l[s] = 8;
                for (; s < 256; ++s) l[s] = 9;
                for (; s < 280; ++s) l[s] = 7;
                for (; s < 288; ++s) l[s] = 8;
                Huffman lit, dist;
                lit.build(l, 288);
                for (s = 0; s < 30; ++s) l[s] = 5;
                dist.build(l, 30);
                return std::make_pair(lit, dist);
            }();
            inflateCodes(in, out, fixed.first, fixed.second);
        } else if (type == 2) {
            const int nlen = in.bits(5) + 257, ndist = in.bits(5) + 1, ncode = in.bits(4) + 4;
            static const short order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            short lengths[320] = {};
            for (int i = 0; i < ncode; ++i) lengths[order[i]] = static_cast<short>(in.bits(3));
            Huffman lencode;
            lencode.build(lengths, 19);
            int idx = 0;
            while (idx < nlen + ndist) {
                int sym = lencode.decode(in);
                if (sym < 16) {
                    lengths[idx++] = static_cast<short>(sym);
                } else {
                    short len = 0;
                    int rep;
                    if (sym == 16) {
                        if (idx == 0) throw std::runtime_error("ZIP: ungueltige Codelaengen");
                        len = lengths[idx - 1];
                        rep = 3 + in.bits(2);
                    } else if (sym == 17) {
                        rep = 3 + in.bits(3);
                    } else {
                        rep = 11 + in.bits(7);
                    }
                    if (idx + rep > nlen + ndist) throw std::runtime_error("ZIP: ungueltige Codelaengen");
                    while (rep--) lengths[idx++] = len;
                }
            }
            Huffman lit, dist;
            lit.build(lengths, nlen);
            dist.build(lengths + nlen, ndist);
            inflateCodes(in, out, lit, dist);
        } else {
            throw std::runtime_error("ZIP: ungueltiger Blocktyp");
        }
    } while (!last);
    return out;
}

std::string deflateRaw(const std::string& in)
{
    BitOut o;
    o.out.reserve(in.size() / 3 + 16);
    o.put(1, 1); // letzter Block
    o.put(1, 2); // feste Huffman-Codes
    const size_t n = in.size();
    const unsigned char* d = reinterpret_cast<const unsigned char*>(in.data());
    constexpr int kHashBits = 15;
    constexpr size_t kWindow = 32768;
    std::vector<int> head(1u << kHashBits, -1);
    std::vector<int> prev(kWindow, -1);
    auto hash = [&](size_t i) { return ((d[i] << 10) ^ (d[i + 1] << 5) ^ d[i + 2]) & ((1u << kHashBits) - 1); };
    auto insert = [&](size_t i) {
        if (i + 2 >= n) return;
        const unsigned h = hash(i);
        prev[i % kWindow] = head[h];
        head[h] = static_cast<int>(i);
    };
    size_t i = 0;
    while (i < n) {
        size_t bestLen = 0, bestDist = 0;
        if (i + 2 < n) {
            int cand = head[hash(i)];
            int chain = 48;
            const size_t maxLen = std::min<size_t>(258, n - i);
            while (cand >= 0 && chain-- > 0) {
                const size_t c = static_cast<size_t>(cand);
                if (i - c > kWindow - 1) break;
                if (d[c + bestLen] == d[i + bestLen] || bestLen == 0) {
                    size_t l = 0;
                    while (l < maxLen && d[c + l] == d[i + l]) ++l;
                    if (l > bestLen) {
                        bestLen = l;
                        bestDist = i - c;
                        if (l == maxLen) break;
                    }
                }
                const int nx = prev[c % kWindow];
                if (nx >= cand) break;
                cand = nx;
            }
        }
        if (bestLen >= 3) {
            int lc = 28;
            while (kLenBase[lc] > bestLen) --lc;
            fixedLiteral(o, 257 + lc);
            o.put(static_cast<uint32_t>(bestLen - kLenBase[lc]), kLenExtra[lc]);
            int dc = 29;
            while (kDistBase[dc] > bestDist) --dc;
            o.code(static_cast<uint32_t>(dc), 5);
            o.put(static_cast<uint32_t>(bestDist - kDistBase[dc]), kDistExtra[dc]);
            for (size_t k = 0; k < bestLen; ++k) insert(i + k);
            i += bestLen;
        } else {
            fixedLiteral(o, d[i]);
            insert(i);
            ++i;
        }
    }
    fixedLiteral(o, 256);
    o.flush();
    return o.out;
}

std::vector<ZipEntry> zipReadMemory(const std::string& bytes)
{
    const auto* b = reinterpret_cast<const unsigned char*>(bytes.data());
    const size_t n = bytes.size();
    if (n < 22) throw std::runtime_error("Keine gueltige ZIP-Datei");
    // Verzeichnisende von hinten suchen (Kommentar bis 64 KB)
    size_t eocd = std::string::npos;
    for (size_t k = n - 22 + 1; k-- > 0 && n - k <= 22 + 65535;)
        if (rd32(b + k) == 0x06054b50) { eocd = k; break; }
    if (eocd == std::string::npos) throw std::runtime_error("Keine gueltige ZIP-Datei (Verzeichnis fehlt)");
    const unsigned count = rd16(b + eocd + 10);
    size_t cd = rd32(b + eocd + 16);
    if (count == 0xFFFF || cd == 0xFFFFFFFFu) throw std::runtime_error("ZIP64-Archive werden nicht unterstuetzt");
    std::vector<ZipEntry> out;
    for (unsigned e = 0; e < count; ++e) {
        if (cd + 46 > n || rd32(b + cd) != 0x02014b50) throw std::runtime_error("ZIP-Verzeichnis ist beschaedigt");
        const unsigned method = rd16(b + cd + 10);
        const size_t csize = rd32(b + cd + 20), usize = rd32(b + cd + 24);
        const size_t nameLen = rd16(b + cd + 28), extraLen = rd16(b + cd + 30), commentLen = rd16(b + cd + 32);
        const size_t local = rd32(b + cd + 42);
        ZipEntry z;
        z.name.assign(bytes, cd + 46, nameLen);
        cd += 46 + nameLen + extraLen + commentLen;
        if (local + 30 > n || rd32(b + local) != 0x04034b50) throw std::runtime_error("ZIP-Eintrag ist beschaedigt: " + z.name);
        const size_t dataAt = local + 30 + rd16(b + local + 26) + rd16(b + local + 28);
        if (dataAt + csize > n) throw std::runtime_error("ZIP-Eintrag ist abgeschnitten: " + z.name);
        if (!z.name.empty() && z.name.back() == '/') continue; // Ordner
        const std::string raw = bytes.substr(dataAt, csize);
        if (method == 0) z.data = raw;
        else if (method == 8) z.data = inflateRaw(raw, usize);
        else throw std::runtime_error("ZIP: Kompressionsverfahren " + std::to_string(method) + " wird nicht unterstuetzt");
        out.push_back(std::move(z));
    }
    return out;
}

std::vector<ZipEntry> zipReadFile(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("Datei konnte nicht geoeffnet werden");
    const std::string bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return zipReadMemory(bytes);
}

std::string zipWriteMemory(const std::vector<ZipEntry>& entries)
{
    std::string out, dir;
    for (const auto& e : entries) {
        const unsigned long crc = crc32(e.data);
        std::string packed = deflateRaw(e.data);
        unsigned method = 8;
        if (packed.size() >= e.data.size()) { packed = e.data; method = 0; }
        const size_t offset = out.size();
        // Lokaler Kopf
        wr32(out, 0x04034b50);
        wr16(out, 20); wr16(out, 0x0800); wr16(out, method); wr16(out, 0); wr16(out, 0x21);
        wr32(out, crc); wr32(out, packed.size()); wr32(out, e.data.size());
        wr16(out, static_cast<unsigned>(e.name.size())); wr16(out, 0);
        out += e.name;
        out += packed;
        // Verzeichniseintrag
        wr32(dir, 0x02014b50);
        wr16(dir, 20); wr16(dir, 20); wr16(dir, 0x0800); wr16(dir, method); wr16(dir, 0); wr16(dir, 0x21);
        wr32(dir, crc); wr32(dir, packed.size()); wr32(dir, e.data.size());
        wr16(dir, static_cast<unsigned>(e.name.size())); wr16(dir, 0); wr16(dir, 0); wr16(dir, 0); wr16(dir, 0);
        wr32(dir, 0); wr32(dir, offset);
        dir += e.name;
    }
    const size_t cdAt = out.size();
    out += dir;
    wr32(out, 0x06054b50);
    wr16(out, 0); wr16(out, 0);
    wr16(out, static_cast<unsigned>(entries.size())); wr16(out, static_cast<unsigned>(entries.size()));
    wr32(out, dir.size()); wr32(out, cdAt); wr16(out, 0);
    return out;
}

bool zipWriteFile(const std::string& path, const std::vector<ZipEntry>& entries)
{
    const std::string data = zipWriteMemory(entries);
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(data.data(), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(f);
}

} // namespace fw
