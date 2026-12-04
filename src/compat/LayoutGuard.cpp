#include "LayoutGuard.hpp"
#include <Geode/Geode.hpp>
#include <Geode/ui/Notification.hpp>
#include <array>
#include <string_view>
#if defined(GEODE_IS_ANDROID)
#include <dlfcn.h>
#endif
using namespace geode::prelude;

namespace geobr::compat {

bool layoutMatches() {
#if defined(GEODE_IS_ANDROID)
    static int cached = -1;
    if (cached < 0) {
        // GD exports PlayLayer's this-adjusting thunk at the offset of its
        // CCCircleWaveDelegate base; Geode 6.0.0's bindings put it at 13992.
        auto handle = dlopen("libcocos2dcpp.so", RTLD_NOW | RTLD_NOLOAD);
        cached = handle && dlsym(handle, "_ZThn13992_N9PlayLayer23circleWaveWillBeRemovedEP12CCCircleWave") ? 1 : 0;
        if (!cached) log::warn("GeoBR: libcocos2dcpp.so is not the GD build Geode 6.0.0 describes; member-reading hooks disabled");
    }
    return cached == 1;
#else
    return true;
#endif
}

void protectMismatchedLayout() {
    if (layoutMatches()) return;
    static constexpr std::array<std::string_view, 21> Risky {
        "PlayLayer::", "GJBaseGameLayer::", "PlayerObject::", "GameObject::", "EffectGameObject::",
        "LevelInfoLayer::", "LevelCell::", "ProfilePage::", "EditorUI::", "LevelEditorLayer::",
        "EditorPauseLayer::", "PauseLayer::", "EndLevelLayer::", "GJGarageLayer::", "LevelSettingsLayer::",
        "EditLevelLayer::", "LevelBrowserLayer::", "UploadPopup::", "LevelPage::", "LevelSelectLayer::", "CommentCell::",
    };
    for (auto hook : Mod::get()->getHooks()) {
        auto name = hook->getDisplayName();
        for (auto prefix : Risky) if (name.find(prefix) != std::string_view::npos) { (void)hook->disable(); break; }
    }
}

void noticeIfMismatched() {
    static bool shown = false;
    if (shown || layoutMatches()) return;
    shown = true;
    Notification::create("GeoBR: GD diferente do 2.2091 oficial; partes do mod desligadas para nao travar.", NotificationIcon::Warning, 6.f)->show();
}

} // namespace geobr::compat
