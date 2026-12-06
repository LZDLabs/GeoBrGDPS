#pragma once
#include "Net.hpp"
#include <Geode/Geode.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/ui/ScrollLayer.hpp>

namespace tour {
// The whole Copa GeoBR in one scene: tabs (Torneios, Ao vivo, Ranking, Conta,
// Staff), the bracket of a tournament and the live view of a match with chat.
class TourLayer final : public cocos2d::CCLayer {
public:
    static cocos2d::CCScene* scene();
    static TourLayer* create();
private:
    enum class Screen { Tab, Bracket, Live };
    Screen m_screen = Screen::Tab;
    int m_tab = 0, m_staffTab = 0;
    long long m_tournament = 0, m_match = 0, m_lastChat = 0;
    matjson::Value m_home, m_data, m_mine, m_ranking, m_staff;
    std::vector<matjson::Value> m_chat;
    std::string m_pickCategory = "geral", m_pickGamemode = "Cubo", m_newCategory = "geral", m_newGamemode = "Cubo";
    int m_newSize = 8;
    bool m_busy = false;
    Call m_homeCall, m_dataCall, m_actCall, m_pollCall, m_mineCall, m_loginCall;
    bool m_triedAuto = false;
    cocos2d::CCNode* m_view = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    geode::TextInput *m_in1 = nullptr, *m_in2 = nullptr, *m_in3 = nullptr;
    bool init() override;
    void keyBackClicked() override;
    void status(std::string const& text, bool error = false);
    void refreshHome();
    void autoLogin();
    void onGoAccount(cocos2d::CCObject*);
    void render();
    void renderHeader(cocos2d::CCMenu* menu);
    void renderTournaments(cocos2d::CCMenu* menu);
    void renderLiveList(cocos2d::CCMenu* menu);
    void renderRanking();
    void renderAccount(cocos2d::CCMenu* menu);
    void renderStaff(cocos2d::CCMenu* menu);
    void renderBracket(cocos2d::CCMenu* menu);
    void renderLive(cocos2d::CCMenu* menu);
    geode::ScrollLayer* list(cocos2d::CCSize size, cocos2d::CCPoint at);
    void poll(float);
    void act(std::string action, matjson::Value payload, std::string done);
    void onBack(cocos2d::CCObject*);
    void onTab(cocos2d::CCObject*);
    void onStaffTab(cocos2d::CCObject*);
    void onOpenTournament(cocos2d::CCObject*);
    void onOpenLive(cocos2d::CCObject*);
    void onMatch(cocos2d::CCObject*);
    void onPickCategory(cocos2d::CCObject*);
    void onPickGamemode(cocos2d::CCObject*);
    void onRequest(cocos2d::CCObject*);
    void onRegister(cocos2d::CCObject*);
    void onLogin(cocos2d::CCObject*);
    void onLogout(cocos2d::CCObject*);
    void onNewCategory(cocos2d::CCObject*);
    void onNewGamemode(cocos2d::CCObject*);
    void onNewSize(cocos2d::CCObject*);
    void onCreate(cocos2d::CCObject*);
    void onDecide(cocos2d::CCObject*);
    void onRole(cocos2d::CCObject*);
    void onSend(cocos2d::CCObject*);
    void onPlayLevel(cocos2d::CCObject*);
};
}
