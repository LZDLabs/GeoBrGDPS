#pragma once
// Some phones run a libcocos2dcpp.so other than the build Geode 6.0.0 was made
// for: functions are found by name, but class members sit at other offsets.
// On such a build the hooks on screens whose GD members GeoBR reads are off.
namespace geobr::compat {
bool layoutMatches();
void protectMismatchedLayout();
void noticeIfMismatched();
}
