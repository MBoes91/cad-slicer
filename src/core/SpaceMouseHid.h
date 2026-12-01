#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace fw {

// Auswertung der HID-Berichte einer 3Dconnexion-SpaceMouse (ohne Hersteller-SDK).
// Bericht 1: Verschiebung (x, y, z als int16), bei neueren Geraeten zusaetzlich die Drehung (13 Bytes);
// Bericht 2: Drehung (rx, ry, rz); Bericht 3: Tasten als Bitmaske.
// Geraeteachsen: x nach rechts, y zum Benutzer hin, z nach unten; rx/ry/rz Drehung um diese Achsen.
struct SpaceMouseState {
    std::array<double, 3> t{};   // Verschiebung, normiert auf -1..1
    std::array<double, 3> r{};   // Drehung, normiert auf -1..1
    uint32_t buttons = 0;
    int range = 350;             // groesster bisher gesehener Rohwert (Geraete liefern etwa +-350)
};

// Wertet einen Bericht aus; true, wenn er bekannt war. buttonsChanged meldet geaenderte Tasten.
bool parseSpaceMouseReport(const unsigned char* data, size_t size, SpaceMouseState& st, uint32_t* buttonsChanged = nullptr);

// Name zur Produktkennung (Hersteller 0x046d Logitech/3Dconnexion alt, 0x256f 3Dconnexion), leer wenn unbekannt
std::string spaceMouseName(unsigned vendorId, unsigned productId);
bool isSpaceMouseVendor(unsigned vendorId);

// Einstellungen fuer die Ansichtssteuerung
struct SpaceMouseOptions {
    double speed = 1.0;          // Empfindlichkeit
    bool pan = true, zoom = true, rotate = true;
    bool dominant = false;       // nur die staerkste Achse verwenden
    bool horizon = true;         // Drehen der Kappe dreht um die senkrechte Weltachse (Horizont bleibt gerade)
    std::array<bool, 6> invert{}; // je Bewegung umkehren: rechts, hoch, zoom, kippen, drehen, rollen
    double deadzone = 0.04;
};

// Ansichtsbewegung je Sekunde: tx nach rechts, ty nach oben, tz Zoom (positiv = naeher heran),
// rx Kippen um die Bildschirm-Querachse, ry Drehen um die Bildschirm-Hochachse, rz Rollen um die Blickrichtung.
struct SpaceMouseMotion {
    double tx = 0, ty = 0, tz = 0, rx = 0, ry = 0, rz = 0;
    bool idle() const { return tx == 0 && ty == 0 && tz == 0 && rx == 0 && ry == 0 && rz == 0; }
};
SpaceMouseMotion spaceMouseMotion(const SpaceMouseState& st, const SpaceMouseOptions& opt);

} // namespace fw
