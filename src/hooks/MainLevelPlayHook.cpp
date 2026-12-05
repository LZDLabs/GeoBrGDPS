#include "../compat/LayoutGuard.hpp"
#include "../services/GeoPassService.hpp"
#include "../services/MainLevelPlay.hpp"
#include "../services/MainLevelProgress.hpp"
#include "../ui/UIHelpers.hpp"
#include <Geode/modify/EnhancedGameObject.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <algorithm>
using namespace geode::prelude;

namespace geobr::mainplay {
namespace {
GJGameLevel* s_armedLevel = nullptr;  // compared only, never dereferenced
int s_armedID = 0, s_armedCoins = 0;
struct Session { bool level = false, main = false, practice = false; int id = 0, coins = 0, best = -1; };
Session s_session;
constexpr ccColor3B Blue {80, 165, 255};

void tint(CCNode* node, int depth = 0) {
    if (!node || depth > 2) return;
    if (auto rgba = typeinfo_cast<CCRGBAProtocol*>(node)) rgba->setColor(Blue);
    for (auto child : CCArrayExt<CCNode*>(node->getChildren())) tint(child, depth + 1);
}

int collectedCoins(GJBaseGameLayer* layer) {
#if defined(GEODE_IS_ANDROID)
    using Count = int (*)(GJBaseGameLayer*);
    static auto count = reinterpret_cast<Count>(compat::gdSymbol("_ZN15GJBaseGameLayer23countCollectedUserCoinsEv"));
    return count ? count(layer) : -1;
#else
    return layer->countCollectedUserCoins();
#endif
}

// End of one attempt: the best % it reached counts as the death % (or 100).
void flush() {
    if (!s_session.level || s_session.best <= 0) { s_session.best = 0; return; }
    if (s_session.main) MainLevelProgress::report(s_session.id, s_session.best, s_session.practice);
    if (!s_session.practice) GeoPassService::get()->countAttempt(s_session.best);
    s_session.best = 0;
}
} // namespace

void arm(GJGameLevel* level, int localLevelID, int coins) { s_armedLevel = level; s_armedID = localLevelID; s_armedCoins = coins; }
bool active() { return s_session.level && s_session.main; }
} // namespace geobr::mainplay

using namespace geobr;

class $modify(GeoBRMainPlay, PlayLayer) {
    struct Fields { Ref<CCLabelBMFont> coins; int shown = -2; float poll = 0; };
    static void onModify(auto& self) { compat::markSafe(self); }

    bool init(GJGameLevel* level, bool empty) {
        auto& s = mainplay::s_session;
        s = {};
        s.level = true;
        if (level && level == mainplay::s_armedLevel && mainplay::s_armedID) { s.main = true; s.id = mainplay::s_armedID; s.coins = mainplay::s_armedCoins; }
        mainplay::s_armedLevel = nullptr;
        mainplay::s_armedID = 0;
        if (!PlayLayer::init(level, empty)) { s = {}; return false; }
        if (s.main && s.coins > 0) addCoinCounter();
        return true;
    }
    void addCoinCounter() {
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto node = CCNode::create();
        node->setID("geobr-main-coins");
        node->setPosition({14.f, win.height - 16.f});
        if (auto icon = CCSprite::createWithSpriteFrameName("GJ_coinsIcon2_001.png")) {
            icon->setColor(mainplay::Blue);
            icon->setScale(.55f);
            icon->setPosition({8.f, 0});
            node->addChild(icon);
        }
        auto label = ui::makeLabel("0/0", "bigFont.fnt", .42f, {150, 205, 255});
        label->setAnchorPoint({0, .5f});
        label->setPosition({20.f, 0});
        node->addChild(label);
        m_fields->coins = label;
        addChild(node, 1000);
        updateCoins();
    }
    void updateCoins() {
        if (!m_fields->coins) return;
        int got = mainplay::collectedCoins(this);
        if (got < 0) { m_fields->coins->getParent()->setVisible(false); return; }
        got = std::clamp(got, 0, mainplay::s_session.coins);
        if (got == m_fields->shown) return;
        bool more = got > m_fields->shown && m_fields->shown >= 0;
        m_fields->shown = got;
        m_fields->coins->setString(fmt::format("{}/{}", got, mainplay::s_session.coins).c_str());
        if (more) {
            auto parent = m_fields->coins->getParent();
            parent->stopAllActions();
            parent->setScale(1.f);
            parent->runAction(CCSequence::create(CCEaseBackOut::create(CCScaleTo::create(.14f, 1.35f)), CCEaseSineOut::create(CCScaleTo::create(.2f, 1.f)), nullptr));
        }
    }
    void togglePracticeMode(bool practice) {
        mainplay::flush();
        PlayLayer::togglePracticeMode(practice);
        mainplay::s_session.practice = practice;
    }
    void resetLevel() {
        mainplay::flush();
        PlayLayer::resetLevel();
        updateCoins();
    }
    void levelComplete() {
        if (mainplay::s_session.level) mainplay::s_session.best = 100;
        mainplay::flush();
        mainplay::s_session.best = -1;
        PlayLayer::levelComplete();
    }
    void onQuit() {
        if (mainplay::s_session.best > 0) mainplay::flush();
        mainplay::s_session = {};
        PlayLayer::onQuit();
    }
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto& s = mainplay::s_session;
        if (!s.level || s.best < 0) return;
        int pct = getCurrentPercentInt();
        if (pct > s.best && pct <= 100) s.best = pct;
        if (m_fields->coins && (m_fields->poll += dt) >= .2f) { m_fields->poll = 0; updateCoins(); }
    }
};

// Blue coins: GD sets the user-coin look here; GeoBR repaints it blue.
class $modify(GeoBRMainCoin, EnhancedGameObject) {
    static void onModify(auto& self) { compat::markSafe(self); }
    void updateUserCoin() {
        EnhancedGameObject::updateUserCoin();
        if (mainplay::active()) mainplay::tint(this);
    }
};
