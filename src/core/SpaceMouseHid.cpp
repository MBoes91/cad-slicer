#include "core/SpaceMouseHid.h"

#include <algorithm>
#include <cmath>

namespace fw {

namespace {

int16_t le16(const unsigned char* p) { return static_cast<int16_t>(static_cast<uint16_t>(p[0] | (p[1] << 8))); }

void readVec(const unsigned char* p, std::array<double, 3>& out, SpaceMouseState& st)
{
    int raw[3];
    for (int i = 0; i < 3; ++i) {
        raw[i] = le16(p + 2 * i);
        st.range = std::max(st.range, std::abs(raw[i]));
    }
    for (int i = 0; i < 3; ++i) out[static_cast<size_t>(i)] = std::clamp(static_cast<double>(raw[i]) / st.range, -1.0, 1.0);
}

} // namespace

bool isSpaceMouseVendor(unsigned vendorId) { return vendorId == 0x046d || vendorId == 0x256f; }

std::string spaceMouseName(unsigned vendorId, unsigned productId)
{
    if (!isSpaceMouseVendor(vendorId)) return {};
    switch (productId) {
    case 0xc603: return "SpaceMouse Plus XT";
    case 0xc605: return "CadMan";
    case 0xc606: return "SpaceMouse Classic";
    case 0xc621: return "SpaceBall 5000";
    case 0xc623: return "SpaceTraveler";
    case 0xc625: return "SpacePilot";
    case 0xc626: return "SpaceNavigator";
    case 0xc627: return "SpaceExplorer";
    case 0xc628: return "SpaceNavigator for Notebooks";
    case 0xc629: return "SpacePilot Pro";
    case 0xc62b: return "SpaceMouse Pro";
    case 0xc62e: return "SpaceMouse Wireless (Kabel)";
    case 0xc62f: return "SpaceMouse Wireless";
    case 0xc631: return "SpaceMouse Pro Wireless (Kabel)";
    case 0xc632: return "SpaceMouse Pro Wireless";
    case 0xc633: return "SpaceMouse Enterprise";
    case 0xc635: return "SpaceMouse Compact";
    case 0xc636: return "SpaceMouse Module";
    case 0xc638: return "SpaceMouse Wireless (BT)";
    case 0xc652: return "3Dconnexion Universal Receiver";
    default: break;
    }
    return {};
}

bool parseSpaceMouseReport(const unsigned char* d, size_t n, SpaceMouseState& st, uint32_t* buttonsChanged)
{
    if (buttonsChanged) *buttonsChanged = 0;
    if (!d || n < 2) return false;
    switch (d[0]) {
    case 1:
        if (n < 7) return false;
        readVec(d + 1, st.t, st);
        if (n >= 13) readVec(d + 7, st.r, st); // neuere Geraete schicken beides in einem Bericht
        return true;
    case 2:
        if (n < 7) return false;
        readVec(d + 1, st.r, st);
        return true;
    case 3: {
        uint32_t b = 0;
        for (size_t i = 1; i < n && i <= 4; ++i) b |= static_cast<uint32_t>(d[i]) << (8 * (i - 1));
        if (buttonsChanged) *buttonsChanged = b ^ st.buttons;
        st.buttons = b;
        return true;
    }
    default:
        return false;
    }
}

SpaceMouseMotion spaceMouseMotion(const SpaceMouseState& st, const SpaceMouseOptions& opt)
{
    // Geraeteachsen -> Ansicht (Objekt folgt der Kappe, wie in Inventor):
    // Kappe nach rechts = Modell nach rechts, Kappe anheben = Modell nach oben, Kappe nach vorne druecken = heranzoomen,
    // Kappe nach vorne kippen = Modell kippt nach vorne, Kappe drehen = Modell dreht sich mit, seitlich kippen = rollen.
    std::array<double, 6> v = {st.t[0], -st.t[2], -st.t[1], -st.r[0], -st.r[2], -st.r[1]};
    for (size_t i = 0; i < 6; ++i) {
        double x = v[i];
        // Totzone und weicher Anstieg fuer feines Arbeiten
        const double a = std::abs(x);
        x = a <= opt.deadzone ? 0.0 : std::copysign((a - opt.deadzone) / (1.0 - opt.deadzone), x);
        x = std::copysign(x * x, x) * 0.5 + x * 0.5;
        if (opt.invert[i]) x = -x;
        v[i] = x;
    }
    if (!opt.pan) v[0] = v[1] = 0;
    if (!opt.zoom) v[2] = 0;
    if (!opt.rotate) v[3] = v[4] = v[5] = 0;
    if (opt.dominant) {
        size_t best = 0;
        for (size_t i = 1; i < 6; ++i)
            if (std::abs(v[i]) > std::abs(v[best])) best = i;
        for (size_t i = 0; i < 6; ++i)
            if (i != best) v[i] = 0;
    }
    SpaceMouseMotion m;
    m.tx = v[0] * opt.speed;
    m.ty = v[1] * opt.speed;
    m.tz = v[2] * opt.speed;
    m.rx = v[3] * opt.speed;
    m.ry = v[4] * opt.speed;
    m.rz = v[5] * opt.speed;
    return m;
}

} // namespace fw
