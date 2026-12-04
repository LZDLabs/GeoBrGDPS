#pragma once
// GD 2.2091 / Geode 6 build of GeoBR 1.15.3 (no Natal content).
// GD 2.2091 uses std::string everywhere (gd::string is gone) and Geode 6
// paths are asp::fs::Path; these two helpers keep the 1.15.3 code as it was.
#include <string>
#include <filesystem>
#include <asp/fs/std.hpp>

namespace gd { using string = std::string; }

namespace geobr6 {
inline std::filesystem::path stdp(asp::fs::PathView p) { return std::filesystem::path(p.native()); }
inline asp::fs::Path aspp(std::filesystem::path const& p) { return asp::fs::Path::fromStdPath(p); }
} // namespace geobr6

namespace geobr6 {
inline std::string pathStr(std::filesystem::path const& p) { return p.string(); }
inline std::string pathStr(asp::fs::PathView p) { return std::string(p.string()); }
} // namespace geobr6
