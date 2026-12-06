// GeoBR Tournament: the COPA button on the main menu (only on the GeoBR GDPS),
// the "approved" notice, and live progress while playing a match level.
#include "Net.hpp"
#include "TourLayer.hpp"
#include "Ui.hpp"
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/Notification.hpp>
using namespace geode::prelude;

namespace {
tour::Call s_menuCall, s_pushCall;
bool s_noticeShown = false;
}

class $modify(TourMenu, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        if (!tour::gdpsActive()) return true;
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto node = CCNode::create();
        node->setContentSize({74.f, 30.f});
        auto bg = tour::ui::panel({74.f, 30.f}, {112, 64, 236}, {190, 160, 255}, 15.f, 1.5f);
        bg->setPosition({37.f, 15.f});
        node->addChild(bg);
        auto l = tour::ui::label("COPA", .45f, tour::ui::Text, true);
        l->setPosition({37.f, 16.f});
        node->addChild(l);
        auto b = CCMenuItemSpriteExtra::create(node, this, menu_selector(TourMenu::onCopa));
        b->setID("geobr-copa-button");
        auto menu = CCMenu::create();
        menu->setID("geobr-copa-menu");
        menu->setPosition({win.width - 50.f, win.height / 2.f + 70.f});
        menu->addChild(b);
        addChild(menu, 20);
        b->runAction(CCRepeatForever::create(CCSequence::create(CCEaseSineInOut::create(CCScaleTo::create(1.2f, 1.06f)), CCEaseSineInOut::create(CCScaleTo::create(1.2f, 1.f)), nullptr)));
        // Approved request and no Copa account yet: tell the player once per session.
        auto [account, gjp2] = tour::gdAccount();
        if (!s_noticeShown && account > 0 && tour::token().empty())
            s_menuCall.rpc("geobr_tour_mine", matjson::makeObject({{"p_account", account}, {"p_gjp2", gjp2}}), [](tour::Reply r) {
                if (!r.ok || s_noticeShown || r.value["registered"].asBool().unwrapOr(true)) return;
                if (auto reqs = r.value.get("requests"); reqs && reqs.unwrap().isArray())
                    for (auto const& q : reqs.unwrap().asArray().unwrap())
                        if (q["status"].asString().unwrapOr("") == "aprovado") {
                            s_noticeShown = true;
                            Notification::create("Copa GeoBR: seu pedido foi aprovado! Abra COPA > Conta e crie sua conta.", NotificationIcon::Success, 5.f)->show();
                            return;
                        }
            });
        return true;
    }
    void onCopa(CCObject*) {
        if (!tour::gdpsActive()) { Notification::create("A Copa GeoBR so funciona no GDPS GeoBR.", NotificationIcon::Warning, 3.f)->show(); return; }
        CCDirector::sharedDirector()->pushScene(CCTransitionFade::create(.3f, tour::TourLayer::scene()));
    }
};

// While a logged-in player plays a level that is one of their matches, the
// server gets the % every 1.5 s and each death; it ignores any other level.
class $modify(TourPlay, PlayLayer) {
    struct Fields { int levelID = 0; float timer = 0; bool tracked = true; int lastSent = -1; };
    bool init(GJGameLevel* level, bool empty) {
        if (!PlayLayer::init(level, empty)) return false;
        m_fields->levelID = level ? level->m_levelID.value() : 0;
        m_fields->tracked = tour::gdpsActive() && !tour::token().empty() && m_fields->levelID > 0;
        return true;
    }
    void send(int percent, bool died) {
        if (!m_fields->tracked) return;
        int id = m_fields->levelID;
        s_pushCall.rpc("geobr_tour_push", matjson::makeObject({{"p_token", tour::token()}, {"p_level", id}, {"p_percent", percent}, {"p_died", died}}),
            [self = WeakRef<PlayLayer>(this)](tour::Reply r) {
                if (auto layer = self.lock(); layer && r.ok && !r.value["tracked"].asBool().unwrapOr(false))
                    static_cast<TourPlay*>(layer.data())->m_fields->tracked = false;
            });
    }
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (!m_fields->tracked || (m_fields->timer += dt) < 1.5f) return;
        m_fields->timer = 0;
        int pct = getCurrentPercentInt();
        if (pct != m_fields->lastSent) { m_fields->lastSent = pct; send(pct, false); }
    }
    void resetLevel() {
        if (m_fields->tracked && m_fields->lastSent > 0) send(getCurrentPercentInt(), true);
        PlayLayer::resetLevel();
        m_fields->lastSent = -1;
    }
    void levelComplete() {
        send(100, false);
        PlayLayer::levelComplete();
    }
};
