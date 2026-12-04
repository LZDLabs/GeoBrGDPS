#pragma once
// GD 2.2091 build: More Icons has no Geode 6 release yet. Without it the
// profile shows the player's normal GD icon and the GeoBR robots pack is not
// added to the icon kit; nothing else changes.
#include <Geode/Geode.hpp>
#include <filesystem>
#include <string>

struct IconInfo {
    std::string getName() const { return {}; }
};

namespace more_icons {
inline IconInfo* getIcon(std::string const&, IconType) { return nullptr; }
inline IconInfo* activeIcon(IconType) { return nullptr; }
inline void updateSimplePlayer(SimplePlayer*, IconInfo*) {}
inline IconInfo* addIcon(std::string, std::string, IconType, std::filesystem::path, std::filesystem::path,
                         cocos2d::TextureQuality, std::string = {}, std::string = {}, bool = false, bool = false) {
    return nullptr;
}
} // namespace more_icons
