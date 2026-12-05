// GDPS buttons added to GD screens:
// * main menu: the server button (Oficial / GDPS), only with geobr.gdps installed;
// * level page and profile: a "Mod" button, only on the GDPS and only for staff.
// They are appended to GD's own button menus through the node-ids layouts (so
// other mods' buttons are arranged together, not overlapped) or, when a menu
// has no layout, placed in a separate geobr-* menu. Native nodes are untouched.
#include "../services/AccessService.hpp"
#include "../services/PresenceService.hpp"
#include "GdpsService.hpp"
#include "../compat/LayoutGuard.hpp"
#include "../ui/MissionsPopup.hpp"
#include "../services/UpdateService.hpp"
#include "../ui/GdpsPopups.hpp"
#include "../ui/UIHelpers.hpp"

#include <Geode/Geode.hpp>
#include <Geode/binding/ButtonSprite.hpp>
#include <Geode/binding/GJGameLevel.hpp>
#include <Geode/binding/GJUserScore.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/ProfilePage.hpp>

using namespace geode::prelude;
using namespace geobr;

namespace {

CCMenuItemSpriteExtra* smallButton(char const* text, char const* bg, CCObject* target, SEL_MenuHandler handler, char const* id) {
    auto sprite = ButtonSprite::create(text, 50, true, "bigFont.fnt", bg, 26, .5f);
    sprite->setScale(.7f);
    auto button = CCMenuItemSpriteExtra::create(sprite, target, handler);
    button->setID(id);
    return button;
}

/** Appends to the first existing menu that has a layout; otherwise a separate menu at `fallback`. */
void place(CCNode* root, std::initializer_list<char const*> menus, CCMenuItemSpriteExtra* button, CCNode* fallbackParent, CCPoint fallback, char const* fallbackID) {
    for (auto id : menus) {
        if (auto menu = typeinfo_cast<CCMenu*>(root->getChildByIDRecursive(id)); menu && menu->getLayout()) {
            menu->addChild(button);
            menu->updateLayout();
            return;
        }
    }
    auto menu = CCMenu::create();
    menu->setID(fallbackID);
    menu->setPosition(fallback);
    menu->addChild(button);
    fallbackParent->addChild(menu, 50);
}

} // namespace

class $modify(GeoBRServerMenu, MenuLayer) {
    // Marked so main.cpp keeps it when GeoBR is off on the official server.
    static void onModify(auto& self) { (void)self.setHookPriority("MenuLayer::init", gdps::ServerMenuHookPriority); }

    bool init() {
        if (!MenuLayer::init()) return false;
        update::repairStaleBinary(geobr::ClientVersion);
        update::checkOnce();
        geobr::compat::noticeIfMismatched();
        if (gdps::enabled()) MissionsPopup::remindOnce();
        if (!gdps::coreInstalled()) return true;
        bool on = gdps::enabled();
        auto button = smallButton(on ? "GDPS" : "Oficial", on ? "GJ_button_01.png" : "GJ_button_04.png", this,
                                  menu_selector(GeoBRServerMenu::onGeoBRServer), "geobr-server-button");
        auto win = CCDirector::sharedDirector()->getWinSize();
        place(this, {"bottom-menu"}, button, this, {win.width / 2.f, 70.f}, "geobr-server-menu");
        if (gdps::loggedIn()) gdps::refreshMe();
        return true;
    }
    void onGeoBRServer(CCObject*) {
        if (auto p = ServerSwitchPopup::create()) p->show();
    }
};

// Member-free (node tree + GD functions), so they also work on GD builds whose
// member offsets differ from the bindings (see compat/LayoutGuard).
class $modify(GeoBRGdpsLevelInfo, LevelInfoLayer) {
    struct Fields { int levelID = 0; std::string levelName; };
    static void onModify(auto& self) { compat::markSafe(self); }

    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;
        int id = compat::levelID(level);
        if (!gdps::loggedIn() || id <= 0) return true;
        m_fields->levelID = id;
        auto win = CCDirector::sharedDirector()->getWinSize();
        if (auto title = compat::topLabel(this, win.width / 2.f)) m_fields->levelName = title->getString();
        auto add = [self = WeakRef<LevelInfoLayer>(this)] {
            auto layer = self.lock();
            if (!layer || !gdps::can("admin.panel") || layer->getChildByIDRecursive("geobr-gdps-level-mod")) return;
            auto button = smallButton("Mod", "GJ_button_06.png", layer.data(), menu_selector(GeoBRGdpsLevelInfo::onGeoBRMod), "geobr-gdps-level-mod");
            auto win = CCDirector::sharedDirector()->getWinSize();
            place(layer.data(), {"left-side-menu"}, button, layer.data(), {30.f, win.height / 2.f - 80.f}, "geobr-gdps-level-mod-menu");
        };
        if (gdps::me().get("permissions")) add();
        else gdps::refreshMe(add);
        return true;
    }
    void onGeoBRMod(CCObject*) {
        if (m_fields->levelID <= 0) return;
        auto name = m_fields->levelName.empty() ? fmt::format("Level {}", m_fields->levelID) : m_fields->levelName;
        if (auto p = LevelModPopup::create(m_fields->levelID, name)) p->show();
    }
};

class $modify(GeoBRGdpsProfile, ProfilePage) {
    struct Fields { int accountID = 0; std::string userName; };
    static void onModify(auto& self) { compat::markSafe(self); }

    bool init(int accountID, bool ownProfile) {
        m_fields->accountID = accountID;
        return ProfilePage::init(accountID, ownProfile);
    }
    void loadPageFromUserInfo(GJUserScore* score) {
        ProfilePage::loadPageFromUserInfo(score);
        int account = m_fields->accountID;
        auto main = compat::layoutMatches() ? m_mainLayer : compat::alertMainLayer(this);
        if (!main) return;
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto nameLabel = compat::layoutMatches() && m_usernameLabel ? m_usernameLabel : compat::topLabel(main, main->convertToNodeSpace({win.width / 2.f, 0}).x);
        if (nameLabel) m_fields->userName = nameLabel->getString();
        presence::decorate(this, account, nameLabel);
        if (!gdps::loggedIn() || account <= 0 || account == gdps::accountID()) return;
        if (!gdps::can("admin.panel") || main->getChildByIDRecursive("geobr-gdps-user-mod")) return;
        auto button = smallButton("Mod", "GJ_button_06.png", this, menu_selector(GeoBRGdpsProfile::onGeoBRMod), "geobr-gdps-user-mod");
        place(main, {"left-menu"}, button, main, main->convertToNodeSpace({win.width / 2.f - 190.f, win.height / 2.f - 118.f}), "geobr-gdps-user-mod-menu");
    }
    void onGeoBRMod(CCObject*) {
        if (m_fields->accountID <= 0) return;
        if (auto p = UserModPopup::create(m_fields->accountID, m_fields->userName)) p->show();
    }
};
