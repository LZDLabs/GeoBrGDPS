#pragma once
// A GeoBR Main Level started from the GeoBR screen, followed in PlayLayer by
// pointer and GD functions only (no GD members): progress, death %, blue coins, coin counter.
class GJGameLevel;
namespace geobr::mainplay {
void arm(GJGameLevel* level, int localLevelID, int coins);
bool active();
}
