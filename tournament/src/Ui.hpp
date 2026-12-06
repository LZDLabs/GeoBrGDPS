#pragma once
// Copa GeoBR look: near-black background, purple accents, rounded flat cards,
// pill buttons and segmented tabs. Everything is drawn (no GD textures), so it
// stays crisp on PC and phones.
#include <Geode/Geode.hpp>
#include <Geode/ui/TextInput.hpp>

namespace tour::ui {
inline constexpr cocos2d::ccColor3B Bg {8, 7, 13}, Card {20, 17, 31}, Card2 {30, 25, 46}, Edge {48, 40, 72}, Purple {124, 77, 255},
    Accent {181, 156, 255}, Text {240, 237, 255}, Muted {139, 132, 168}, Good {94, 224, 160}, Bad {255, 99, 120}, Gold {255, 207, 92};
cocos2d::CCNode* panel(cocos2d::CCSize size, cocos2d::ccColor3B fill = Card, cocos2d::ccColor3B border = Edge, float radius = 12.f, float borderWidth = 1.f, float alpha = 1.f);
// A card with an optional coloured accent bar on the left.
cocos2d::CCNode* card(cocos2d::CCSize size, cocos2d::ccColor3B accent, bool showAccent = true);
cocos2d::CCLabelBMFont* label(std::string const& text, float scale, cocos2d::ccColor3B color = Text, bool big = false);
void fitLabel(cocos2d::CCLabelBMFont* label, float width);
enum class Style { Primary, Secondary, Ghost, Danger };
CCMenuItemSpriteExtra* button(std::string const& text, float w, float h, cocos2d::CCObject* target, cocos2d::SEL_MenuHandler sel, Style style = Style::Primary);
// Small rounded tag (status, role...).
cocos2d::CCNode* chip(std::string const& text, cocos2d::ccColor3B color);
// Text field on a rounded dark panel (Geode's own background hidden).
geode::TextInput* input(cocos2d::CCNode* parent, cocos2d::CCPoint at, float width, std::string const& placeholder);
// Background: gradient and soft purple glows.
cocos2d::CCNode* background(cocos2d::CCSize win);
}
