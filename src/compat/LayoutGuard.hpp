#pragma once
// GD 2.2091 / Geode 6 on Android: some phones run a libcocos2dcpp.so other than
// the build Geode 6.0.0 was made for. Functions are found by name, but class
// members sit at other offsets. This detects that build; hooks that read no GD
// member (node tree + GD functions) carry SafeHookPriority and stay on.
#include <Geode/Geode.hpp>
#include <cstdint>

namespace geobr::compat {

inline constexpr int32_t SafeHookPriority = -24683;

bool layoutMatches();
// GJGameLevel alone (levels load even when PlayLayer moved): GD fills a probe level.
bool levelLayoutMatches();
void protectMismatchedLayout();
void noticeIfMismatched();

template <class Self>
void markSafe(Self& self) { for (auto hook : self.getAllHooks()) hook->setPriority(SafeHookPriority); }

void* gdSymbol(char const* mangled);
int levelID(GJGameLevel* level);
cocos2d::CCLayer* alertMainLayer(cocos2d::CCNode* alert);
cocos2d::CCLabelBMFont* topLabel(cocos2d::CCNode* root, float centerX, float maxDistance = 90.f);
template <class T>
T* findDescendant(cocos2d::CCNode* root, int depth = 0) {
    if (!root || depth > 8) return nullptr;
    for (auto child : geode::cocos::CCArrayExt<cocos2d::CCNode*>(root->getChildren())) {
        if (auto hit = geode::cast::typeinfo_cast<T*>(child)) return hit;
        if (auto hit = findDescendant<T>(child, depth + 1)) return hit;
    }
    return nullptr;
}

} // namespace geobr::compat
