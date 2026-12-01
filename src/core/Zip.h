#pragma once

#include <string>
#include <utility>
#include <vector>

namespace fw {

// Kleines ZIP-Modul ohne Fremdbibliothek (fuer 3MF): lesen mit "stored" und "deflate",
// schreiben mit deflate (feste Huffman-Codes). Kein ZIP64.
struct ZipEntry {
    std::string name;
    std::string data;
};

// Liest alle Dateien eines ZIP-Archivs. Wirft std::runtime_error bei defekten oder nicht unterstuetzten Archiven.
std::vector<ZipEntry> zipReadFile(const std::string& path);
std::vector<ZipEntry> zipReadMemory(const std::string& bytes);

// Schreibt ein ZIP-Archiv; false bei Schreibfehler.
bool zipWriteFile(const std::string& path, const std::vector<ZipEntry>& entries);
std::string zipWriteMemory(const std::vector<ZipEntry>& entries);

// Rohes Deflate (RFC 1951) ein- und auspacken
std::string deflateRaw(const std::string& in);
std::string inflateRaw(const std::string& in, size_t expectedSize = 0);
unsigned long crc32(const std::string& data);

} // namespace fw
