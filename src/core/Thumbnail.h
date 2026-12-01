#pragma once

#include <string>
#include <vector>

namespace fw {

// Vorschaubild in .fwpart/.fwasm: eine Kommentarzeile "# vorschau = <Base64-PNG>"
// direkt nach der ersten Zeile. Aeltere Versionen ueberlesen sie als Kommentar.
// Diese Datei ist bewusst ohne Qt/OpenCascade, damit sie auch die Explorer-Erweiterung nutzen kann.

std::string base64Encode(const std::vector<unsigned char>& data);
std::vector<unsigned char> base64Decode(const std::string& text);

// Setzt (oder ersetzt) die Vorschauzeile; leeres png entfernt sie
std::string withThumbnail(const std::string& fileText, const std::vector<unsigned char>& png);

// Liest das PNG aus dem Dateianfang (es genuegt, die ersten Zeilen zu uebergeben)
std::vector<unsigned char> thumbnailOf(const std::string& fileText);

} // namespace fw
