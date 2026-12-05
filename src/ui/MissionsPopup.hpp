#pragma once
// 1.18: daily (3) and weekly (2) missions plus the 7-day login bonus.
#include "../services/CloudService.hpp"
#include <Geode/ui/Popup.hpp>

namespace geobr {
class MissionsPopup final : public geode::Popup {
public:
    static MissionsPopup* create();
    // Main menu: one notice per session when something can be claimed.
    static void remindOnce();
private:
    CloudRequest m_request;
    matjson::Value m_state;
    cocos2d::CCNode* m_view = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    bool m_busy = false;
    bool init();
    void load();
    void render();
    void apply(ApiJsonResult r, std::string const& success);
    void onClaim(cocos2d::CCObject*);
    void onStreak(cocos2d::CCObject*);
};
}
