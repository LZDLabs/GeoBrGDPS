// Main menu inside the GDPS:
// * GD's News button (2.209+) shows the GeoBR news instead of RobTop's;
// * a small "Chat GeoBR" card with the last message of the general chat
//   (tap to open it), refreshed every 25 s, so the chat is seen.
#include "../gdps/GdpsService.hpp"
#include "../services/AccessService.hpp"
#include "../services/CommunityService.hpp"
#include "../ui/GeoBRHubLayer.hpp"
#include "../ui/GeoBRVisuals.hpp"
#include "../ui/NewsTab.hpp"
#include "../ui/Toast.hpp"
#include "../ui/UIHelpers.hpp"
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/ui/Popup.hpp>
using namespace geode::prelude;

namespace {
class GeoBRNewsPopup final : public geode::Popup {
public:
    static GeoBRNewsPopup* create() {
        auto p = new GeoBRNewsPopup;
        if (p->init()) { p->autorelease(); return p; }
        delete p;
        return nullptr;
    }
private:
    bool init() {
        if (!Popup::init(460.f, 280.f)) return false;
        geobr::visual::fitPopup(m_mainLayer, {460.f, 280.f});
        geobr::visual::stylePopup(m_mainLayer, m_bgSprite, {460.f, 280.f}, {40, 34, 84});
        setTitle("Noticias GeoBR", "goldFont.fnt", .7f, 15);
        if (auto tab = geobr::NewsTab::create({430.f, 236.f})) { tab->setPosition({230.f, 128.f}); m_mainLayer->addChild(tab); }
        return true;
    }
};

class ChatTicker final : public CCNode {
public:
    static ChatTicker* create() {
        auto p = new ChatTicker;
        if (p->init()) { p->autorelease(); return p; }
        delete p;
        return nullptr;
    }
private:
    geode::async::TaskHolder<geode::utils::web::WebResponse> m_request;
    CCLabelBMFont* m_line = nullptr;
    std::string m_lastID;
    bool init() override {
        if (!CCNode::init()) return false;
        setID("geobr-chat-ticker");
        setContentSize({190.f, 36.f});
        setAnchorPoint({.5f, .5f});
        ignoreAnchorPointForPosition(false);
        auto card = CCNode::create();
        card->setContentSize({190.f, 36.f});
        auto bg = geobr::ui::makePanel({190.f, 36.f}, {24, 30, 56}, 245);
        bg->setBorderColor({90, 180, 255});
        bg->setPosition({95.f, 18.f});
        card->addChild(bg);
        auto head = geobr::ui::makeLabel("Chat GeoBR", "goldFont.fnt", .42f);
        head->setAnchorPoint({0, .5f});
        head->setPosition({10.f, 26.f});
        card->addChild(head);
        m_line = geobr::ui::makeLabel("Toque para conversar", "chatFont.fnt", .42f, {210, 225, 245});
        m_line->setAnchorPoint({0, .5f});
        m_line->setPosition({10.f, 11.f});
        card->addChild(m_line);
        auto button = CCMenuItemSpriteExtra::create(card, this, menu_selector(ChatTicker::onOpen));
        button->setPosition({95.f, 18.f});
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        menu->addChild(button);
        addChild(menu);
        poll(0);
        schedule(schedule_selector(ChatTicker::poll), 25.f);
        return true;
    }
    void poll(float) {
        m_request.spawn("GeoBR - chat", geobr::CommunityService::fetchMessages(), [this](auto r) {
            auto parsed = geobr::CommunityService::parseMessages(r);
            if (!parsed.success || parsed.data.empty()) return;
            auto const& list = parsed.data;
            auto const& last = list.back().createdAt >= list.front().createdAt ? list.back() : list.front();
            std::string text = last.username + ": " + last.message;
            if (text.size() > 60) text = text.substr(0, 57) + "...";
            m_line->setString(text.c_str());
            m_line->limitLabelWidth(172.f, .42f, .25f);
            if (!m_lastID.empty() && m_lastID != last.id) {
                stopAllActions();
                setScale(1.f);
                runAction(CCSequence::create(CCEaseBackOut::create(CCScaleTo::create(.15f, 1.1f)), CCEaseSineOut::create(CCScaleTo::create(.2f, 1.f)), nullptr));
            }
            m_lastID = last.id;
        });
    }
    void onOpen(CCObject*) { if (geobr::AccessService::get()->allowed()) geobr::GeoBRHubLayer::openChat(); }
};
} // namespace

class $modify(GeoBRMenuExtras, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        if (!geobr::gdps::enabled()) return true;
        if (auto ticker = ChatTicker::create()) {
            auto win = CCDirector::sharedDirector()->getWinSize();
            addChild(ticker, 30);
            std::vector<CCPoint> spots{{win.width / 2.f, win.height - 112.f}, {110.f, win.height - 30.f}, {win.width - 110.f, win.height - 30.f},
                {110.f, win.height / 2.f + 70.f}, {win.width / 2.f, 105.f}};
            if (!geobr::ui::placeFree(ticker, this, spots)) ticker->setPosition(spots[1]);
        }
        return true;
    }
    void onNews(CCObject* sender) {
        if (geobr::gdps::enabled() && geobr::AccessService::get()->allowed()) {
            if (auto p = GeoBRNewsPopup::create()) p->show();
            return;
        }
        MenuLayer::onNews(sender);
    }
};
