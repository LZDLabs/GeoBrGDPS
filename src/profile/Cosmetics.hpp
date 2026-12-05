#pragma once
// GeoBR 1.18 profile style: name (font, colour / gradient / rainbow, text
// animation, accessory, decorations), badges, frame (corner art or blinking
// lights with ornaments) and the profile-open animation, from the profile JSON
// (font_slug, name_color, name_anim, name_acc, name_deco, badges, frame_slug, anim_slug).
#include <Geode/Geode.hpp>
#include <matjson.hpp>
#include <string>

namespace geobr::style {
cocos2d::CCNode* name(matjson::Value const& profile, std::string const& text, float scale, float maxWidth);
bool colorLabel(cocos2d::CCLabelBMFont* label, std::string const& style);
cocos2d::CCNode* badges(matjson::Value const& profile, float size);
cocos2d::CCSprite* badgeSprite(std::string const& badge, float size);
cocos2d::CCNode* frame(std::string const& frame, cocos2d::CCSize size, float corner = 26.f);
cocos2d::ccColor3B frameColor(std::string const& frame);
void playOpen(cocos2d::CCNode* target, std::string const& anim);
cocos2d::CCNode* preview(matjson::Value const& item, float size);
cocos2d::CCSprite* nameAccessory(std::string const& acc);
cocos2d::CCSprite* nameDecoration(std::string const& deco, bool right);
}
