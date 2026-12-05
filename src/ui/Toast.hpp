#pragma once
// GeoBR notices: a small dark card with a coloured stripe and icon, stacked at
// the top of the screen (max 3), over every scene. Replaces GD notifications.
#include <Geode/Geode.hpp>
#include <Geode/ui/Notification.hpp>
#include <string>

namespace geobr {
void toast(std::string const& text, geode::NotificationIcon icon = geode::NotificationIcon::Info, float seconds = 2.5f);
void toast(std::string const& title, std::string const& text, geode::NotificationIcon icon, float seconds = 3.5f);
}
