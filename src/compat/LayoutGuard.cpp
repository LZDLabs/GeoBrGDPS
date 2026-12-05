#include "LayoutGuard.hpp"
#include "../ui/Toast.hpp"
#include <Geode/Geode.hpp>
#include <array>
#include <memory>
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
        auto handle = dlopen("libcocos2dcpp.so", RTLD_NOW | RTLD_NOLOAD);
        cached = handle && dlsym(handle, "_ZThn13992_N9PlayLayer23circleWaveWillBeRemovedEP12CCCircleWave") ? 1 : 0;
        if (!cached) log::warn("GeoBR: libcocos2dcpp.so is not the GD build Geode 6.0.0 describes; member-reading hooks disabled");
    }
    return cached == 1;
#else
    return true;
#endif
}

bool levelLayoutMatches() {
    static int cached = -1;
    if (cached >= 0) return cached == 1;
    if (layoutMatches()) { cached = 1; return true; }
    auto dict = std::make_unique<DS_Dictionary>();
    std::string xml = "<?xml version=\"1.0\"?><plist version=\"1.0\" gjver=\"2.0\"><dict><k>root</k><d><k>kCEK</k><i>4</i>"
                      "<k>k1</k><i>424242</i><k>k2</k><s>GeoBR</s></d></dict></plist>";
    bool ok = false;
    if (dict->loadRootSubDictFromString(xml) && dict->stepIntoSubDictWithKey("root")) {
        auto level = GJGameLevel::create();
        level->dataLoaded(dict.get());
        ok = level->m_levelID.value() == 424242;
    }
    cached = ok ? 1 : 0;
    return ok;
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
        if (hook->getPriority() == SafeHookPriority) continue;
        auto name = hook->getDisplayName();
        for (auto prefix : Risky) if (name.find(prefix) != std::string_view::npos) { (void)hook->disable(); break; }
    }
}

void noticeIfMismatched() {
    static bool shown = false;
    if (shown || layoutMatches()) return;
    shown = true;
    geobr::toast("GD diferente do Geode 6", "Seu GD nao e o 2.2091 oficial. Arrow, TOP e collab ao vivo ficaram desligados para nao travar.",
        NotificationIcon::Warning, 9.f);
}

void* gdSymbol(char const* mangled) {
#if defined(GEODE_IS_ANDROID)
    static void* handle = dlopen("libcocos2dcpp.so", RTLD_NOW | RTLD_NOLOAD);
    return handle ? dlsym(handle, mangled) : nullptr;
#else
    (void)mangled;
    return nullptr;
#endif
}

int levelID(GJGameLevel* level) {
    if (!level) return 0;
    if (layoutMatches()) return level->m_levelID.value();
    using CoinKey = char const* (*)(GJGameLevel*, int);
    static auto coinKey = reinterpret_cast<CoinKey>(gdSymbol("_ZN11GJGameLevel10getCoinKeyEi"));
    if (!coinKey) return 0;
    auto key = coinKey(level, 1);
    return key ? std::atoi(key) : 0;
}

CCLayer* alertMainLayer(CCNode* alert) {
    if (!alert) return nullptr;
    CCLayer* best = nullptr;
    for (auto child : CCArrayExt<CCNode*>(alert->getChildren())) {
        auto layer = typeinfo_cast<CCLayer*>(child);
        if (!layer || layer->getChildrenCount() == 0) continue;
        if (!best || layer->getChildrenCount() > best->getChildrenCount()) best = layer;
    }
    return best;
}

namespace {
void collectLabels(CCNode* root, CCNode* space, float centerX, float maxDistance, CCLabelBMFont*& best, float& bestY, int depth) {
    if (!root || depth > 6) return;
    for (auto child : CCArrayExt<CCNode*>(root->getChildren())) {
        if (!child->isVisible() || child->getID().starts_with("geobr-")) continue;
        if (auto label = typeinfo_cast<CCLabelBMFont*>(child)) {
            auto at = space->convertToNodeSpace(label->convertToWorldSpace(label->getContentSize() / 2));
            if (std::abs(at.x - centerX) > maxDistance || label->getScaledContentHeight() < 8.f) continue;
            if (std::string(label->getString()).empty()) continue;
            if (!best || at.y > bestY) { best = label; bestY = at.y; }
            continue;
        }
        collectLabels(child, space, centerX, maxDistance, best, bestY, depth + 1);
    }
}
} // namespace

CCLabelBMFont* topLabel(CCNode* root, float centerX, float maxDistance) {
    CCLabelBMFont* best = nullptr;
    float bestY = 0;
    collectLabels(root, root, centerX, maxDistance, best, bestY, 0);
    return best;
}

} // namespace geobr::compat
