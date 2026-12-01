#pragma once

#include <string>

namespace fw {

// Vergleicht Versionsnummern wie "0.2.0" oder "v0.10.1": <0 wenn a aelter, 0 gleich, >0 neuer.
// Fehlende Stellen zaehlen als 0, Zusaetze wie "-beta" werden ignoriert.
int compareVersions(const std::string& a, const std::string& b);

} // namespace fw
