#pragma once
// Minimal black / purple look: flat rounded panels, thin purple lines.
#include <Geode/Geode.hpp>

namespace tour::ui {
inline constexpr cocos2d::ccColor3B Bg {10, 9, 16}, Panel {22, 19, 34}, Panel2 {32, 27, 50}, Line {124, 77, 255}, Accent {176, 148, 255},
    Text {238, 235, 255}, Muted {146, 140, 176}, Good {110, 231, 183}, Bad {248, 113, 113}, Gold {255, 214, 110};
cocos2d::CCNode* panel(cocos2d::CCSize size, cocos2d::ccColor3B fill = Panel, cocos2d::ccColor3B border = Line, float radius = 8.f, float borderWidth = 1.f);
cocos2d::CCLabelBMFont* label(std::string const& text, float scale, cocos2d::ccColor3B color = Text, bool big = false);
// Flat button: filled purple (primary) or outlined (secondary).
CCMenuItemSpriteExtra* button(std::string const& text, float w, float h, cocos2d::CCObject* target, cocos2d::SEL_MenuHandler sel, bool primary = true);
void fitLabel(cocos2d::CCLabelBMFont* label, float width);
}
