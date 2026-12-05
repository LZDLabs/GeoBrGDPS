#pragma once
// GeoBR 1.18 "Estilo": frames, name colours, accessories, decorations, fonts,
// themes, titles, badges, open and text animations, Arrows and crates, with a
// live preview of the player's profile and the staff tools.
#include <Geode/ui/Popup.hpp>
#include <matjson.hpp>
#include <vector>

namespace geobr {
class StylePopup final : public geode::Popup {
public:
    static StylePopup* create(int tab = 0);
private:
    int m_tab = 0, m_page = 0, m_selected = -1;
    bool m_busy = false;
    std::vector<matjson::Value> m_items;
    cocos2d::CCNode* m_view = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    bool init(int tab);
    void setStatus(std::string const&);
    matjson::Value previewProfile() const;
    void renderPreview(cocos2d::CCNode*, cocos2d::CCMenu*);
    void render();
    void done(bool ok, std::string const& error, std::string const& success);
    void onTab(cocos2d::CCObject*);
    void onPage(cocos2d::CCObject*);
    void onItem(cocos2d::CCObject*);
    void onCrates(cocos2d::CCObject*);
    void onAdmin(cocos2d::CCObject*);
    void onPlayAnim(cocos2d::CCObject*);
    void onAction(cocos2d::CCObject*);
    void onRemove(cocos2d::CCObject*);
};
}
