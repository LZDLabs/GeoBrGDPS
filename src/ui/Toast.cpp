#include "Toast.hpp"
#include "UIHelpers.hpp"
#include <vector>
using namespace geode::prelude;

namespace geobr {
namespace {
std::vector<Ref<CCNode>> s_cards;

ccColor3B accent(NotificationIcon icon) {
    switch (icon) {
        case NotificationIcon::Success: return {90, 230, 120};
        case NotificationIcon::Error: return {255, 90, 90};
        case NotificationIcon::Warning: return {255, 200, 70};
        default: return {90, 180, 255};
    }
}
char const* iconFrame(NotificationIcon icon) {
    switch (icon) {
        case NotificationIcon::Success: return "GJ_completesIcon_001.png";
        case NotificationIcon::Error: return "GJ_deleteIcon_001.png";
        case NotificationIcon::Warning: return "exMark_001.png";
        default: return "GJ_infoIcon_001.png";
    }
}
void relayout() {
    auto win = CCDirector::sharedDirector()->getWinSize();
    float y = win.height - 8.f;
    for (auto& card : s_cards) {
        y -= card->getContentHeight() / 2.f;
        card->stopActionByTag(7);
        auto move = CCEaseSineOut::create(CCMoveTo::create(.18f, {win.width / 2.f, y}));
        move->setTag(7);
        card->runAction(move);
        y -= card->getContentHeight() / 2.f + 5.f;
    }
}
} // namespace

void toast(std::string const& title, std::string const& text, NotificationIcon icon, float seconds) {
    auto overlay = OverlayManager::get();
    if (!overlay) return;
    auto win = CCDirector::sharedDirector()->getWinSize();
    float w = std::min(300.f, win.width - 40.f);
    auto body = ui::makeLabel(text, "chatFont.fnt", .5f, {225, 232, 245});
    body->setAlignment(kCCTextAlignmentLeft);
    float textW = w - 46.f;
    if (body->getScaledContentWidth() > textW) body->limitLabelWidth(textW, .5f, .32f);
    float h = std::max(30.f, body->getScaledContentHeight() + (title.empty() ? 12.f : 26.f));
    auto card = CCNodeRGBA::create();
    card->setCascadeOpacityEnabled(true);
    card->setContentSize({w, h});
    card->setAnchorPoint({.5f, .5f});
    card->ignoreAnchorPointForPosition(false);
    auto bg = ui::makePanel({w, h}, {18, 22, 36}, 245);
    bg->setBorderColor(accent(icon));
    bg->setPosition({w / 2.f, h / 2.f});
    card->addChild(bg);
    auto stripe = CCLayerColor::create({accent(icon).r, accent(icon).g, accent(icon).b, 255}, 4.f, h - 10.f);
    stripe->setPosition({7.f, 5.f});
    card->addChild(stripe, 2);
    if (auto spr = CCSprite::createWithSpriteFrameName(iconFrame(icon))) {
        spr->setScale(18.f / std::max(spr->getContentWidth(), spr->getContentHeight()));
        spr->setPosition({24.f, h / 2.f});
        card->addChild(spr, 2);
    }
    float x = 38.f;
    if (!title.empty()) {
        auto t = ui::makeLabel(title, "bigFont.fnt", .32f, accent(icon));
        t->limitLabelWidth(textW, .32f, .18f);
        t->setAnchorPoint({0, .5f});
        t->setPosition({x, h - 11.f});
        card->addChild(t, 2);
        body->setAnchorPoint({0, .5f});
        body->setPosition({x, (h - 20.f) / 2.f + 3.f});
    }
    else {
        body->setAnchorPoint({0, .5f});
        body->setPosition({x, h / 2.f});
    }
    card->addChild(body, 2);
    card->setPosition({win.width / 2.f, win.height + h});
    overlay->addChild(card, 1000);
    s_cards.insert(s_cards.begin(), card);
    while (s_cards.size() > 3) { s_cards.back()->removeFromParent(); s_cards.pop_back(); }
    relayout();
    Ref<CCNode> keep = card;
    card->runAction(CCSequence::create(CCDelayTime::create(std::max(1.f, seconds)), CCFadeOut::create(.25f), CallFuncExt::create([keep] {
        std::erase_if(s_cards, [&](auto const& c) { return c == keep; });
        keep->removeFromParent();
        relayout();
    }), nullptr));
}

void toast(std::string const& text, NotificationIcon icon, float seconds) { toast("", text, icon, seconds); }

} // namespace geobr
