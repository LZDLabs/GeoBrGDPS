#pragma once
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <matjson.hpp>
#include <functional>
#include <string>
#include <vector>

namespace geobr {
class GdpsPackEditor final : public geode::Popup {
public:
    using Save = std::function<void(matjson::Value)>;
    static GdpsPackEditor* create(matjson::Value item, bool gauntlet, Save save);
private:
    bool m_gauntlet = false;
    Save m_save;
    int m_id = 0, m_stars = 0, m_coins = 0, m_difficulty = 0, m_type = 1;
    std::string m_color = "#ffffff";
    std::vector<std::string> m_levels;
    geode::TextInput* m_name = nullptr;
    geode::TextInput* m_levelInput = nullptr;
    cocos2d::CCNode* m_view = nullptr;
    bool init(matjson::Value item, bool gauntlet, Save save);
    void render();
    void onAddLevel(cocos2d::CCObject*);
    void onRemoveLevel(cocos2d::CCObject*);
    void onDifficulty(cocos2d::CCObject*);
    void onStep(cocos2d::CCObject*);
    void onColor(cocos2d::CCObject*);
    void onType(cocos2d::CCObject*);
    void onSave(cocos2d::CCObject*);
};
}
