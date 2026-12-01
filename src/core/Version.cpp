#include "core/Version.h"

#include <cctype>
#include <vector>

namespace fw {

namespace {
std::vector<long> parts(const std::string& s)
{
    std::vector<long> out;
    size_t i = 0;
    while (i < s.size() && !std::isdigit(static_cast<unsigned char>(s[i]))) ++i; // "v" usw.
    long cur = 0;
    bool any = false;
    for (; i < s.size(); ++i) {
        const char c = s[i];
        if (std::isdigit(static_cast<unsigned char>(c))) {
            cur = cur * 10 + (c - '0');
            any = true;
        } else if (c == '.') {
            out.push_back(cur);
            cur = 0;
            any = false;
        } else {
            break;
        }
    }
    if (any) out.push_back(cur);
    return out;
}
} // namespace

int compareVersions(const std::string& a, const std::string& b)
{
    const auto pa = parts(a), pb = parts(b);
    for (size_t i = 0; i < pa.size() || i < pb.size(); ++i) {
        const long x = i < pa.size() ? pa[i] : 0, y = i < pb.size() ? pb[i] : 0;
        if (x != y) return x < y ? -1 : 1;
    }
    return 0;
}

} // namespace fw
