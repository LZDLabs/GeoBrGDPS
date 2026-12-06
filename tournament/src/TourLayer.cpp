#include "TourLayer.hpp"
#include "Ui.hpp"
#include <Geode/binding/GJSearchObject.hpp>
#include <Geode/binding/LevelBrowserLayer.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/Popup.hpp>
#include <algorithm>
#include <cmath>
#include <map>

using namespace geode::prelude;
using tour::ui::Style;

namespace tour {
namespace {
char const* const Tabs[] = {"Torneios", "Ao vivo", "Ranking", "Conta", "Staff"};
char const* const Gamemodes[] = {"Cubo", "Nave", "Bola", "UFO", "Wave", "Robo", "Aranha", "Swing"};
char const* const Categories[] = {"geral", "gamemode", "creator"};
char const* const CategoryNames[] = {"Melhor Jogador", "Melhor de um modo", "Melhor Creator"};
char const* const CategoryHints[] = {"Todos os gamemodes", "Escolha o gamemode", "Fases julgadas pela Staff"};

std::string str(matjson::Value const& v, char const* k, std::string def = "") {
    auto x = v.get(k);
    if (!x) return def;
    if (x.unwrap().isString()) return x.unwrap().asString().unwrap();
    if (x.unwrap().isNumber()) return std::to_string(x.unwrap().asInt().unwrapOr(0));
    return def;
}
long long num(matjson::Value const& v, char const* k) { auto x = v.get(k); return x && x.unwrap().isNumber() ? x.unwrap().asInt().unwrapOr(0) : 0; }
bool flag(matjson::Value const& v, char const* k) { auto x = v.get(k); return x && x.unwrap().isBool() && x.unwrap().asBool().unwrap(); }
std::vector<matjson::Value> arr(matjson::Value const& v, char const* k) {
    auto x = v.get(k);
    if (!x || !x.unwrap().isArray()) return {};
    return x.unwrap().asArray().unwrap();
}
std::string statusName(std::string const& s) {
    if (s == "inscricoes") return "INSCRICOES";
    if (s == "andamento") return "EM ANDAMENTO";
    if (s == "encerrado") return "ENCERRADO";
    if (s == "ao_vivo") return "AO VIVO";
    if (s == "encerrada") return "ENCERRADA";
    return "AGUARDANDO";
}
ccColor3B statusColor(std::string const& s) {
    if (s == "inscricoes") return ui::Good;
    if (s == "andamento") return ui::Accent;
    if (s == "ao_vivo") return ui::Bad;
    return ui::Muted;
}
void openLevel(long long id) {
    auto search = GJSearchObject::create(SearchType::Search, std::to_string(id));
    CCDirector::sharedDirector()->pushScene(CCTransitionFade::create(.3f, LevelBrowserLayer::scene(search)));
}
CCMenu* menuOf(CCNode* parent, int z = 5) {
    auto m = CCMenu::create();
    m->setPosition({0, 0});
    parent->addChild(m, z);
    return m;
}

// Actions on one match: play its level, watch it, and the staff tools.
class MatchPopup final : public geode::Popup {
public:
    using Act = std::function<void(std::string, matjson::Value, std::string)>;
    using Open = std::function<void(long long)>;
    static MatchPopup* create(matjson::Value m, Act act, Open watch) {
        auto p = new MatchPopup;
        if (p->init(std::move(m), std::move(act), std::move(watch))) { p->autorelease(); return p; }
        delete p;
        return nullptr;
    }
private:
    matjson::Value m_m;
    Act m_act;
    Open m_watch;
    TextInput* m_level = nullptr;
    bool init(matjson::Value m, Act act, Open watch) {
        bool staff = isStaff() && str(m, "status") != "encerrada";
        float h = staff ? 250.f : 150.f;
        if (!Popup::init(360.f, h)) return false;
        m_m = std::move(m); m_act = std::move(act); m_watch = std::move(watch);
        m_bgSprite->setVisible(false);
        auto bg = ui::panel({360.f, h}, ui::Bg, ui::Purple, 16.f, 1.5f);
        bg->setPosition({180.f, h / 2.f});
        m_mainLayer->addChild(bg, -1);
        if (m_closeBtn) m_closeBtn->setVisible(false);
        auto p1 = str(m_m["p1"], "name", "A definir"), p2 = str(m_m["p2"], "name", "A definir");
        auto vs = ui::label(fmt::format("{}   VS   {}", p1, p2), .42f, ui::Text, true);
        ui::fitLabel(vs, 320.f);
        vs->setPosition({180.f, h - 26.f});
        m_mainLayer->addChild(vs);
        auto st = ui::chip(statusName(str(m_m, "status")), statusColor(str(m_m, "status")));
        st->setPosition({180.f, h - 48.f});
        m_mainLayer->addChild(st);
        auto info = ui::label(fmt::format("Rodada {}   |   Level {}", num(m_m, "round"), num(m_m, "level_id") ? std::to_string(num(m_m, "level_id")) : std::string("a definir")), .6f, ui::Muted);
        info->setPosition({180.f, h - 68.f});
        m_mainLayer->addChild(info);
        auto menu = menuOf(m_mainLayer);
        auto add = [&](std::string const& text, float x, float y, float w, SEL_MenuHandler sel, Style s) {
            auto b = ui::button(text, w, 28.f, this, sel, s);
            b->setPosition({x, y});
            menu->addChild(b);
        };
        float y = h - 100.f;
        if (num(m_m, "level_id")) add("Jogar o level", 100.f, y, 140.f, menu_selector(MatchPopup::onPlay), Style::Primary);
        add("Assistir", num(m_m, "level_id") ? 260.f : 180.f, y, 140.f, menu_selector(MatchPopup::onWatch), Style::Secondary);
        if (staff) {
            auto sep = ui::label("STAFF", .28f, ui::Muted, true);
            sep->setPosition({180.f, y - 30.f});
            m_mainLayer->addChild(sep);
            m_level = ui::input(m_mainLayer, {110.f, y - 58.f}, 160.f, "ID do level");
            m_level->setCommonFilter(CommonFilter::Uint);
            add("Definir level", 270.f, y - 58.f, 130.f, menu_selector(MatchPopup::onSetLevel), Style::Secondary);
            add(str(m_m, "status") == "ao_vivo" ? "Encerrar ao vivo" : "Comecar ao vivo", 180.f, y - 92.f, 200.f, menu_selector(MatchPopup::onLive),
                str(m_m, "status") == "ao_vivo" ? Style::Danger : Style::Secondary);
            if (m_m["p1"].isObject() && m_m["p2"].isObject()) {
                add("Venceu " + p1, 95.f, y - 128.f, 150.f, menu_selector(MatchPopup::onWin1), Style::Primary);
                add("Venceu " + p2, 265.f, y - 128.f, 150.f, menu_selector(MatchPopup::onWin2), Style::Primary);
            }
        }
        add("Fechar", 180.f, 18.f, 90.f, menu_selector(MatchPopup::onClose), Style::Ghost);
        return true;
    }
    void onPlay(CCObject*) { openLevel(num(m_m, "level_id")); onClose(nullptr); }
    void onWatch(CCObject*) { if (m_watch) m_watch(num(m_m, "id")); onClose(nullptr); }
    void onSetLevel(CCObject*) {
        auto id = std::atoll(m_level->getString().c_str());
        if (id <= 0) return;
        m_act("set_level", matjson::makeObject({{"match", num(m_m, "id")}, {"level_id", id}}), "Level da partida definido");
        onClose(nullptr);
    }
    void onLive(CCObject*) {
        m_act("live", matjson::makeObject({{"match", num(m_m, "id")}, {"on", str(m_m, "status") != "ao_vivo"}}), "Partida atualizada");
        onClose(nullptr);
    }
    void win(int who) { m_act("result", matjson::makeObject({{"match", num(m_m, "id")}, {"winner", who}}), "Resultado salvo: o vencedor avancou"); onClose(nullptr); }
    void onWin1(CCObject*) { win(1); }
    void onWin2(CCObject*) { win(2); }
};
} // namespace

CCScene* TourLayer::scene() {
    auto s = CCScene::create();
    if (auto l = create()) s->addChild(l);
    return s;
}

TourLayer* TourLayer::create() {
    auto p = new TourLayer;
    if (p->init()) { p->autorelease(); return p; }
    delete p;
    return nullptr;
}

bool TourLayer::init() {
    if (!CCLayer::init()) return false;
    setKeypadEnabled(true);
    auto win = CCDirector::sharedDirector()->getWinSize();
    addChild(ui::background(win), -5);
    m_status = ui::label("", .55f, ui::Muted);
    m_status->setPosition({win.width / 2.f, 9.f});
    addChild(m_status, 10);
    autoLogin();
    refreshHome();
    render();
    schedule(schedule_selector(TourLayer::poll), 2.f);
    return true;
}

// Registered players (and the GDPS owner, created as Owner) enter with the GDPS account itself.
void TourLayer::autoLogin() {
    if (m_triedAuto || !token().empty()) return;
    m_triedAuto = true;
    auto [account, gjp2] = gdAccount();
    if (account <= 0 || !gdpsActive()) return;
    WeakRef<TourLayer> weak = this;
    m_loginCall.rpc("geobr_tour_login_gdps", matjson::makeObject({{"p_account", account}, {"p_gjp2", gjp2}}), [weak](Reply r) {
        auto self = weak.lock();
        if (!self || !r.ok || !flag(r.value, "registered")) return;
        setToken(r.value["token"].asString().unwrapOr(""));
        setMe(r.value["me"]);
        if (str(r.value["me"], "role") == "owner") Notification::create("Copa GeoBR: voce entrou como Dono. A aba Staff esta liberada.", NotificationIcon::Success, 3.f)->show();
        self->refreshHome();
    });
}

void TourLayer::status(std::string const& text, bool error) {
    m_status->setString(text.c_str());
    m_status->setColor(error ? ui::Bad : ui::Muted);
    ui::fitLabel(m_status, CCDirector::sharedDirector()->getWinSize().width - 40.f);
}

void TourLayer::refreshHome() {
    WeakRef<TourLayer> weak = this;
    m_homeCall.rpc("geobr_tour_home", matjson::makeObject({{"p_token", token()}}), [weak](Reply r) {
        auto self = weak.lock();
        if (!self) return;
        if (!r.ok) { self->status(r.error, true); return; }
        self->m_home = r.value;
        auto me = r.value.get("me");
        setMe(me && me.unwrap().isObject() ? me.unwrap() : matjson::Value());
        if ((!me || !me.unwrap().isObject()) && !token().empty()) setToken("");
        self->render();
    });
    auto [account, gjp2] = gdAccount();
    if (account > 0 && token().empty())
        m_mineCall.rpc("geobr_tour_mine", matjson::makeObject({{"p_account", account}, {"p_gjp2", gjp2}}), [weak](Reply r) {
            if (auto self = weak.lock(); self && r.ok) { self->m_mine = r.value; if (self->m_tab == 3) self->render(); }
        });
}

ScrollLayer* TourLayer::list(CCSize size, CCPoint at) {
    auto s = ScrollLayer::create(size, true, true);
    s->setAnchorPoint({0, 0});
    s->setPosition(at);
    s->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(8));
    m_view->addChild(s, 2);
    return s;
}

void TourLayer::render() {
    if (m_view) m_view->removeFromParent();
    m_view = CCNode::create();
    addChild(m_view, 2);
    auto menu = menuOf(m_view, 6);
    m_in1 = m_in2 = m_in3 = nullptr;
    renderHeader(menu);
    if (m_screen == Screen::Bracket) renderBracket(menu);
    else if (m_screen == Screen::Live) renderLive(menu);
    else if (m_tab == 0) renderTournaments(menu);
    else if (m_tab == 1) renderLiveList(menu);
    else if (m_tab == 2) renderRanking();
    else if (m_tab == 3) renderAccount(menu);
    else renderStaff(menu);
}

void TourLayer::renderHeader(CCMenu* menu) {
    auto win = CCDirector::sharedDirector()->getWinSize();
    // Round back button.
    auto backNode = CCNode::create();
    backNode->setContentSize({30.f, 30.f});
    auto bb = ui::panel({30.f, 30.f}, ui::Card2, ui::Edge, 15.f, 1.f);
    bb->setPosition({15.f, 15.f});
    backNode->addChild(bb);
    auto arrow = ui::label("<", .42f, ui::Text, true);
    arrow->setPosition({14.f, 15.5f});
    backNode->addChild(arrow);
    auto back = CCMenuItemSpriteExtra::create(backNode, this, menu_selector(TourLayer::onBack));
    back->setPosition({26.f, win.height - 24.f});
    menu->addChild(back);
    auto t1 = ui::label("COPA", .55f, ui::Text, true);
    t1->setAnchorPoint({0, .5f});
    t1->setPosition({50.f, win.height - 20.f});
    m_view->addChild(t1);
    auto t2 = ui::label("GEOBR", .55f, ui::Accent, true);
    t2->setAnchorPoint({0, .5f});
    t2->setPosition({50.f + t1->getScaledContentWidth() + 6.f, win.height - 20.f});
    m_view->addChild(t2);
    auto sub = ui::label(m_screen == Screen::Bracket ? "Arvore do torneio" : m_screen == Screen::Live ? "Partida ao vivo" : "Torneios da comunidade", .5f, ui::Muted);
    sub->setAnchorPoint({0, .5f});
    sub->setPosition({51.f, win.height - 36.f});
    m_view->addChild(sub);
    // Account pill.
    std::string who = me().isObject() ? fmt::format("{}  -  {}", str(me(), "name"), num(me(), "rating")) : std::string("Entrar");
    auto pill = ui::button(who, std::min(170.f, 60.f + who.size() * 5.f), 26.f, this, menu_selector(TourLayer::onGoAccount), me().isObject() ? Style::Secondary : Style::Primary);
    pill->setPosition({win.width - 16.f - pill->getContentWidth() / 2.f, win.height - 24.f});
    menu->addChild(pill);
    if (m_screen != Screen::Tab) return;
    // Segmented tabs.
    int count = isStaff() ? 5 : 4;
    float w = std::min(96.f, (win.width - 60.f) / count);
    float total = w * count + 8.f;
    auto track = ui::panel({total, 30.f}, ui::Card, ui::Edge, 15.f, 1.f);
    track->setPosition({win.width / 2.f, win.height - 64.f});
    m_view->addChild(track);
    for (int i = 0; i < count; ++i) {
        float x = win.width / 2.f - total / 2.f + 4.f + w * i + w / 2.f;
        if (i == m_tab) {
            auto sel = ui::panel({w - 2.f, 24.f}, ui::Purple, ui::Purple, 12.f, 0.f);
            sel->setPosition({x, win.height - 64.f});
            m_view->addChild(sel, 1);
        }
        auto node = CCNode::create();
        node->setContentSize({w, 24.f});
        auto l = ui::label(Tabs[i], .3f, i == m_tab ? ui::Text : ui::Muted, true);
        ui::fitLabel(l, w - 10.f);
        l->setPosition({w / 2.f, 12.5f});
        node->addChild(l);
        auto b = CCMenuItemSpriteExtra::create(node, this, menu_selector(TourLayer::onTab));
        b->setTag(i);
        b->setPosition({x, win.height - 64.f});
        menu->addChild(b);
    }
}

void TourLayer::renderTournaments(CCMenu*) {
    auto win = CCDirector::sharedDirector()->getWinSize();
    auto items = arr(m_home, "tournaments");
    CCSize size {std::min(540.f, win.width - 32.f), win.height - 104.f};
    auto s = list(size, {(win.width - size.width) / 2.f, 20.f});
    if (items.empty()) {
        auto l = ui::label(m_home.isObject() ? "Nenhuma copa ainda" : "Carregando...", .38f, ui::Text, true);
        l->setPosition({win.width / 2.f, win.height / 2.f + 8.f});
        m_view->addChild(l, 3);
        if (m_home.isObject()) {
            auto h = ui::label(isStaff() ? "Crie a primeira na aba Staff." : "Quando a Staff criar uma copa, ela aparece aqui.", .6f, ui::Muted);
            h->setPosition({win.width / 2.f, win.height / 2.f - 14.f});
            m_view->addChild(h, 3);
        }
    }
    for (auto const& t : items) {
        bool live = flag(t, "live"), mine = flag(t, "mine");
        auto st = str(t, "status");
        auto c = ui::card({size.width, 60.f}, live ? ui::Bad : statusColor(st));
        auto name = ui::label(str(t, "name"), .4f, ui::Text, true);
        name->setAnchorPoint({0, .5f});
        ui::fitLabel(name, size.width - 230.f);
        name->setPosition({22.f, 40.f});
        c->addChild(name);
        auto champion = str(t, "champion");
        auto sub = ui::label(fmt::format("{}   |   {}/{} jogadores{}", categoryName(str(t, "category"), str(t, "gamemode")), num(t, "players"), num(t, "size"),
            champion.empty() ? "" : "   |   Campeao: " + champion), .55f, ui::Muted);
        sub->setAnchorPoint({0, .5f});
        ui::fitLabel(sub, size.width - 160.f);
        sub->setPosition({22.f, 19.f});
        c->addChild(sub);
        auto chip = ui::chip(live ? "AO VIVO" : statusName(st), live ? ui::Bad : statusColor(st));
        chip->setPosition({size.width - 150.f, 40.f});
        c->addChild(chip);
        if (mine) { auto m = ui::chip("VOCE ESTA AQUI", ui::Accent); m->setPosition({size.width - 150.f, 20.f}); c->addChild(m); }
        auto menu = menuOf(c);
        auto b = ui::button("Ver arvore", 92.f, 28.f, this, menu_selector(TourLayer::onOpenTournament), Style::Primary);
        b->setTag(static_cast<int>(num(t, "id")));
        b->setPosition({size.width - 58.f, 30.f});
        menu->addChild(b);
        s->m_contentLayer->addChild(c);
    }
    s->m_contentLayer->updateLayout();
    s->scrollToTop();
}

void TourLayer::renderLiveList(CCMenu*) {
    auto win = CCDirector::sharedDirector()->getWinSize();
    auto items = arr(m_home, "live");
    CCSize size {std::min(500.f, win.width - 32.f), win.height - 104.f};
    auto s = list(size, {(win.width - size.width) / 2.f, 20.f});
    if (items.empty()) {
        auto l = ui::label("Nada ao vivo agora", .38f, ui::Text, true);
        l->setPosition({win.width / 2.f, win.height / 2.f + 8.f});
        m_view->addChild(l, 3);
        auto h = ui::label("As partidas aparecem aqui quando a Staff liga o ao vivo.", .6f, ui::Muted);
        h->setPosition({win.width / 2.f, win.height / 2.f - 14.f});
        m_view->addChild(h, 3);
    }
    for (auto const& x : items) {
        auto c = ui::card({size.width, 56.f}, ui::Bad);
        auto l = ui::label(fmt::format("{}   VS   {}", str(x, "p1", "?"), str(x, "p2", "?")), .38f, ui::Text, true);
        l->setAnchorPoint({0, .5f});
        ui::fitLabel(l, size.width - 150.f);
        l->setPosition({22.f, 36.f});
        c->addChild(l);
        auto sub = ui::label(fmt::format("{}   |   rodada {}", str(x, "tournament"), num(x, "round")), .55f, ui::Muted);
        sub->setAnchorPoint({0, .5f});
        sub->setPosition({22.f, 17.f});
        c->addChild(sub);
        auto menu = menuOf(c);
        auto b = ui::button("Assistir", 96.f, 28.f, this, menu_selector(TourLayer::onOpenLive), Style::Danger);
        b->setTag(static_cast<int>(num(x, "match")));
        b->setPosition({size.width - 60.f, 28.f});
        menu->addChild(b);
        s->m_contentLayer->addChild(c);
    }
    s->m_contentLayer->updateLayout();
    s->scrollToTop();
}

void TourLayer::renderRanking() {
    auto win = CCDirector::sharedDirector()->getWinSize();
    if (!m_ranking.isObject()) {
        WeakRef<TourLayer> weak = this;
        m_dataCall.rpc("geobr_tour_ranking", matjson::Value::object(), [weak](Reply r) {
            if (auto self = weak.lock(); self && r.ok) { self->m_ranking = r.value; self->render(); }
        });
    }
    float colW = std::min(260.f, (win.width - 44.f) / 2.f);
    char const* heads[] = {"RANKING", "TROFEUS"};
    for (int c = 0; c < 2; ++c) {
        float x0 = win.width / 2.f + (c ? 6.f : -6.f - colW);
        auto h = ui::label(heads[c], .32f, ui::Accent, true);
        h->setAnchorPoint({0, .5f});
        h->setPosition({x0 + 6.f, win.height - 94.f});
        m_view->addChild(h);
        auto s = list({colW, win.height - 126.f}, {x0, 20.f});
        auto rows = arr(m_ranking, c ? "trophies" : "players");
        int i = 0;
        for (auto const& r : rows) {
            auto row = ui::card({colW, 32.f}, c ? (num(r, "place") == 1 ? ui::Gold : ui::Accent) : i == 0 ? ui::Gold : i < 3 ? ui::Accent : ui::Edge, c || i < 3);
            if (!c) {
                auto pos = ui::label(std::to_string(i + 1), .34f, i == 0 ? ui::Gold : ui::Muted, true);
                pos->setPosition({26.f, 16.5f});
                row->addChild(pos);
            }
            auto name = ui::label(c ? fmt::format("{}   {}", num(r, "place") == 1 ? "Campeao" : "Vice", str(r, "name")) : str(r, "name"), .58f, ui::Text);
            name->setAnchorPoint({0, .5f});
            ui::fitLabel(name, colW * .55f);
            name->setPosition({c ? 20.f : 44.f, 16.f});
            row->addChild(name);
            auto right = ui::label(c ? str(r, "tournament") : fmt::format("{} trof.   {} rate", num(r, "trophies"), num(r, "rating")), .5f, ui::Muted);
            right->setAnchorPoint({1, .5f});
            ui::fitLabel(right, colW * .4f);
            right->setPosition({colW - 10.f, 16.f});
            row->addChild(right);
            s->m_contentLayer->addChild(row);
            ++i;
        }
        if (rows.empty() && m_ranking.isObject()) {
            auto e = ui::label(c ? "Nenhum trofeu ainda" : "Ninguem no ranking ainda", .55f, ui::Muted);
            e->setPosition({x0 + colW / 2.f, win.height / 2.f});
            m_view->addChild(e, 3);
        }
        s->m_contentLayer->updateLayout();
        s->scrollToTop();
    }
}

void TourLayer::renderAccount(CCMenu* menu) {
    auto win = CCDirector::sharedDirector()->getWinSize();
    float cx = win.width / 2.f, top = win.height - 92.f;
    auto text = [&](CCNode* parent, std::string const& s, CCPoint at, float scale, ccColor3B c, bool big = false, float width = 0.f) {
        auto l = ui::label(s, scale, c, big);
        if (width > 0) ui::fitLabel(l, width);
        l->setPosition(at);
        parent->addChild(l, 3);
        return l;
    };
    if (me().isObject()) {
        float w = std::min(420.f, win.width - 40.f), h = std::min(220.f, win.height - 120.f);
        auto c = ui::card({w, h}, ui::Purple, false);
        c->setPosition({cx, top - h / 2.f + 6.f});
        m_view->addChild(c);
        text(c, str(me(), "name"), {w / 2.f, h - 28.f}, .55f, ui::Text, true, w - 40.f);
        auto role = str(me(), "role");
        auto chip = ui::chip(role == "owner" ? "DONO" : role == "staff" ? "STAFF" : "JOGADOR", role == "player" ? ui::Accent : ui::Gold);
        chip->setPosition({w / 2.f, h - 52.f});
        c->addChild(chip);
        char const* labels[] = {"RATE", "TROFEUS", "COPAS"};
        int mine = 0;
        for (auto const& t : arr(m_home, "tournaments")) if (flag(t, "mine")) ++mine;
        long long values[] = {num(me(), "rating"), num(me(), "trophies"), mine};
        float bw = (w - 60.f) / 3.f;
        for (int i = 0; i < 3; ++i) {
            auto box = ui::panel({bw, 54.f}, ui::Card2, ui::Edge, 10.f, 1.f);
            box->setPosition({30.f + bw / 2.f + i * (bw + 0.f), h - 100.f});
            c->addChild(box);
            text(c, std::to_string(values[i]), {30.f + bw / 2.f + i * bw, h - 92.f}, .5f, i == 1 ? ui::Gold : ui::Text, true);
            text(c, labels[i], {30.f + bw / 2.f + i * bw, h - 114.f}, .24f, ui::Muted, true);
        }
        text(c, fmt::format("Conta do GDPS: {}", str(me(), "gdps_name")), {w / 2.f, 44.f}, .55f, ui::Muted);
        auto out = ui::button("Sair da conta", 120.f, 26.f, this, menu_selector(TourLayer::onLogout), Style::Ghost);
        out->setPosition({cx, top - h + 26.f});
        menu->addChild(out);
        return;
    }
    // Left: ask to participate. Right: create the account / log in.
    float colW = std::min(270.f, (win.width - 48.f) / 2.f), h = win.height - 110.f;
    float lx = cx - colW / 2.f - 8.f, rx = cx + colW / 2.f + 8.f;
    auto left = ui::card({colW, h}, ui::Purple, false);
    left->setPosition({lx, 20.f + h / 2.f});
    m_view->addChild(left);
    auto right = ui::card({colW, h}, ui::Purple, false);
    right->setPosition({rx, 20.f + h / 2.f});
    m_view->addChild(right);
    text(left, "1. PARTICIPAR", {colW / 2.f, h - 20.f}, .32f, ui::Accent, true);
    text(right, "2. SUA CONTA", {colW / 2.f, h - 20.f}, .32f, ui::Accent, true);
    bool gdps = gdpsActive() && gdAccount().first > 0;
    if (!gdps) text(left, "Entre na sua conta do GDPS GeoBR primeiro", {colW / 2.f, h - 40.f}, .5f, ui::Bad, false, colW - 20.f);
    float y = h - 64.f;
    auto lm = menuOf(left);
    for (int i = 0; i < 3; ++i) {
        bool on = m_pickCategory == Categories[i];
        auto node = CCNode::create();
        node->setContentSize({colW - 30.f, 34.f});
        auto bg = ui::panel({colW - 30.f, 34.f}, on ? ui::Card2 : ui::Card, on ? ui::Purple : ui::Edge, 10.f, on ? 1.5f : 1.f);
        bg->setPosition({(colW - 30.f) / 2.f, 17.f});
        node->addChild(bg);
        auto t = ui::label(CategoryNames[i], .3f, on ? ui::Text : ui::Muted, true);
        t->setAnchorPoint({0, .5f});
        t->setPosition({12.f, 22.f});
        node->addChild(t);
        auto hint = ui::label(CategoryHints[i], .45f, ui::Muted);
        hint->setAnchorPoint({0, .5f});
        hint->setPosition({12.f, 9.f});
        node->addChild(hint);
        auto b = CCMenuItemSpriteExtra::create(node, this, menu_selector(TourLayer::onPickCategory));
        b->setTag(i);
        b->setPosition({colW / 2.f, y});
        lm->addChild(b);
        y -= 40.f;
    }
    if (m_pickCategory == "gamemode") {
        for (int i = 0; i < 8; ++i) {
            auto b = ui::button(Gamemodes[i], (colW - 40.f) / 4.f, 20.f, this, menu_selector(TourLayer::onPickGamemode), m_pickGamemode == Gamemodes[i] ? Style::Primary : Style::Secondary);
            b->setTag(i);
            b->setPosition({20.f + (colW - 40.f) / 8.f + (i % 4) * (colW - 40.f) / 4.f, y + 6.f - (i / 4) * 24.f});
            lm->addChild(b);
        }
        y -= 46.f;
    }
    auto req = ui::button("Pedir para participar", colW - 30.f, 28.f, this, menu_selector(TourLayer::onRequest), Style::Primary);
    req->setPosition({colW / 2.f, y});
    lm->addChild(req);
    y -= 26.f;
    bool approved = false;
    for (auto const& r : arr(m_mine, "requests")) {
        auto st = str(r, "status");
        if (st == "aprovado") approved = true;
        if (y < 20.f) continue;
        text(left, fmt::format("{}: {}", categoryName(str(r, "category"), str(r, "gamemode")), st == "pendente" ? "esperando a Staff" : st == "aprovado" ? "aprovado!" : "recusado"),
            {colW / 2.f, y}, .5f, st == "aprovado" ? ui::Good : st == "recusado" ? ui::Bad : ui::Muted, false, colW - 20.f);
        y -= 15.f;
    }
    text(right, approved ? "Aprovado! Escolha nome e senha." : "Depois da aprovacao, crie sua conta.", {colW / 2.f, h - 44.f}, .5f, approved ? ui::Good : ui::Muted, false, colW - 20.f);
    m_in1 = ui::input(right, {colW / 2.f, h - 78.f}, colW - 30.f, "Nome na Copa");
    m_in1->setMaxCharCount(20);
    if (approved && !str(m_mine, "gdps_name").empty()) m_in1->setString(str(m_mine, "gdps_name"));
    m_in2 = ui::input(right, {colW / 2.f, h - 114.f}, colW - 30.f, "Senha (6+)");
    m_in2->setPasswordMode(true);
    m_in2->setMaxCharCount(40);
    auto rm = menuOf(right);
    auto reg = ui::button("Criar conta", colW - 30.f, 28.f, this, menu_selector(TourLayer::onRegister), approved ? Style::Primary : Style::Secondary);
    reg->setPosition({colW / 2.f, h - 150.f});
    rm->addChild(reg);
    auto login = ui::button("Ja tenho conta: Entrar", colW - 30.f, 28.f, this, menu_selector(TourLayer::onLogin), Style::Secondary);
    login->setPosition({colW / 2.f, h - 184.f});
    rm->addChild(login);
    (void)menu;
}

void TourLayer::renderStaff(CCMenu* menu) {
    auto win = CCDirector::sharedDirector()->getWinSize();
    float cx = win.width / 2.f, top = win.height - 98.f;
    char const* subs[] = {"Criar copa", "Pedidos", "Equipe"};
    for (int i = 0; i < 3; ++i) {
        auto b = ui::button(subs[i], 104.f, 24.f, this, menu_selector(TourLayer::onStaffTab), i == m_staffTab ? Style::Primary : Style::Secondary);
        b->setTag(i);
        b->setPosition({cx + (i - 1) * 110.f, top});
        menu->addChild(b);
    }
    if (m_staffTab == 0) {
        float w = std::min(460.f, win.width - 40.f), h = top - 34.f;
        auto c = ui::card({w, h}, ui::Purple, false);
        c->setPosition({cx, 18.f + h / 2.f});
        m_view->addChild(c);
        auto cm = menuOf(c);
        auto lbl = [&](std::string const& s, float y) { auto l = ui::label(s, .26f, ui::Muted, true); l->setAnchorPoint({0, .5f}); l->setPosition({18.f, y}); c->addChild(l, 3); };
        float y = h - 18.f;
        lbl("NOME", y);
        m_in1 = ui::input(c, {w / 2.f, y - 22.f}, w - 36.f, "Ex: Copa GeoBR de Dezembro");
        m_in1->setMaxCharCount(40);
        y -= 52.f;
        lbl("JOGO", y);
        for (int i = 0; i < 3; ++i) {
            auto b = ui::button(CategoryNames[i], (w - 48.f) / 3.f, 24.f, this, menu_selector(TourLayer::onNewCategory), m_newCategory == Categories[i] ? Style::Primary : Style::Secondary);
            b->setTag(i);
            b->setPosition({18.f + (w - 48.f) / 6.f + i * ((w - 48.f) / 3.f + 6.f), y - 20.f});
            cm->addChild(b);
        }
        y -= 46.f;
        if (m_newCategory == "gamemode") {
            for (int i = 0; i < 8; ++i) {
                float bw = (w - 36.f) / 8.f;
                auto b = ui::button(Gamemodes[i], bw - 4.f, 20.f, this, menu_selector(TourLayer::onNewGamemode), m_newGamemode == Gamemodes[i] ? Style::Primary : Style::Secondary);
                b->setTag(i);
                b->setPosition({18.f + bw / 2.f + i * bw, y - 4.f});
                cm->addChild(b);
            }
            y -= 28.f;
        }
        lbl("JOGADORES", y);
        int sizes[] = {4, 8, 16, 32};
        for (int i = 0; i < 4; ++i) {
            auto b = ui::button(std::to_string(sizes[i]), 56.f, 24.f, this, menu_selector(TourLayer::onNewSize), m_newSize == sizes[i] ? Style::Primary : Style::Secondary);
            b->setTag(sizes[i]);
            b->setPosition({140.f + i * 62.f, y});
            cm->addChild(b);
        }
        y -= 30.f;
        lbl("LEVELS (IDs DO GDPS)", y);
        m_in3 = ui::input(c, {w / 2.f, y - 22.f}, w - 36.f, "Ex: 128, 129, 140");
        m_in3->setFilter("0123456789, ");
        auto b = ui::button("Criar copa", 160.f, 30.f, this, menu_selector(TourLayer::onCreate), Style::Primary);
        b->setPosition({w / 2.f, std::max(22.f, y - 60.f)});
        cm->addChild(b);
        return;
    }
    if (!m_staff.isObject()) {
        WeakRef<TourLayer> weak = this;
        m_dataCall.rpc("geobr_tour_staff", matjson::makeObject({{"p_token", token()}, {"p_action", m_staffTab == 1 ? "requests" : "staff_list"}, {"p_payload", matjson::Value::object()}}),
            [weak](Reply r) {
                auto self = weak.lock();
                if (!self) return;
                if (!r.ok) { self->status(r.error, true); return; }
                self->m_staff = r.value;
                self->render();
            });
    }
    bool owner = str(me(), "role") == "owner";
    float bottom = m_staffTab == 2 && owner ? 64.f : 18.f;
    CCSize size {std::min(500.f, win.width - 32.f), top - 20.f - bottom};
    auto s = list(size, {(win.width - size.width) / 2.f, bottom});
    auto rows = arr(m_staff, m_staffTab == 1 ? "requests" : "staff");
    for (auto const& r : rows) {
        auto c = ui::card({size.width, 46.f}, m_staffTab == 1 ? ui::Good : (str(r, "role") == "owner" ? ui::Gold : ui::Accent));
        auto l = ui::label(m_staffTab == 1 ? str(r, "gdps_name") : str(r, "name"), .36f, ui::Text, true);
        l->setAnchorPoint({0, .5f});
        ui::fitLabel(l, size.width - 220.f);
        l->setPosition({22.f, 29.f});
        c->addChild(l);
        auto sub = ui::label(m_staffTab == 1 ? categoryName(str(r, "category"), str(r, "gamemode")) : (str(r, "role") == "owner" ? std::string("Dono") : std::string("Staff")), .5f, ui::Muted);
        sub->setAnchorPoint({0, .5f});
        sub->setPosition({22.f, 13.f});
        c->addChild(sub);
        if (m_staffTab == 1) {
            auto m = menuOf(c);
            for (int k = 0; k < 2; ++k) {
                auto b = ui::button(k ? "Aprovar" : "Recusar", 84.f, 26.f, this, menu_selector(TourLayer::onDecide), k ? Style::Primary : Style::Danger);
                b->setTag(static_cast<int>(num(r, "id")) * (k ? 1 : -1));
                b->setPosition({size.width - (k ? 54.f : 146.f), 23.f});
                m->addChild(b);
            }
        }
        s->m_contentLayer->addChild(c);
    }
    if (rows.empty() && m_staff.isObject()) {
        auto e = ui::label(m_staffTab == 1 ? "Nenhum pedido esperando" : "So voce na equipe por enquanto", .6f, ui::Muted);
        e->setPosition({cx, (top + bottom) / 2.f});
        m_view->addChild(e, 3);
    }
    s->m_contentLayer->updateLayout();
    s->scrollToTop();
    if (m_staffTab == 2 && owner) {
        m_in1 = ui::input(m_view, {cx - 130.f, 34.f}, 190.f, "Nome da pessoa na Copa");
        for (int k = 0; k < 2; ++k) {
            auto b = ui::button(k ? "Tirar" : "Tornar Staff", k ? 70.f : 110.f, 26.f, this, menu_selector(TourLayer::onRole), k ? Style::Danger : Style::Primary);
            b->setTag(k);
            b->setPosition({cx + (k ? 150.f : 50.f), 34.f});
            menu->addChild(b);
        }
    }
}

void TourLayer::renderBracket(CCMenu*) {
    auto win = CCDirector::sharedDirector()->getWinSize();
    auto t = m_data.get("tournament") ? m_data["tournament"] : matjson::Value();
    if (t.isObject()) {
        auto title = ui::label(str(t, "name"), .42f, ui::Text, true);
        ui::fitLabel(title, win.width - 260.f);
        title->setPosition({win.width / 2.f, win.height - 62.f});
        m_view->addChild(title);
        auto chip = ui::chip(fmt::format("{}  |  {}", categoryName(str(t, "category"), str(t, "gamemode")), statusName(str(t, "status"))), statusColor(str(t, "status")));
        chip->setPosition({win.width / 2.f, win.height - 80.f});
        m_view->addChild(chip);
    }
    auto matches = arr(m_data, "matches");
    if (matches.empty()) {
        auto l = ui::label("Carregando...", .6f, ui::Muted);
        l->setPosition(win / 2);
        m_view->addChild(l);
        return;
    }
    int rounds = 0, first = 0;
    for (auto const& m : matches) { rounds = std::max<int>(rounds, static_cast<int>(num(m, "round"))); if (num(m, "round") == 1) ++first; }
    float viewH = win.height - 110.f, gap = 50.f;
    float contentH = std::max(viewH, first * gap + 24.f);
    float colW = std::min(180.f, (win.width - 30.f) / rounds), bw = colW - 22.f, bh = 38.f;
    float offsetX = std::max(0.f, (win.width - 20.f - colW * rounds) / 2.f);
    auto scroll = ScrollLayer::create({win.width - 20.f, viewH}, true, true);
    scroll->setAnchorPoint({0, 0});
    scroll->setPosition({10.f, 18.f});
    m_view->addChild(scroll, 2);
    auto content = scroll->m_contentLayer;
    content->setContentSize({win.width - 20.f, contentH});
    auto lines = CCDrawNode::create();
    content->addChild(lines, 0);
    auto bmenu = menuOf(content, 2);
    std::map<std::pair<int, int>, CCPoint> at;
    ccColor4F lc {ui::Purple.r / 255.f, ui::Purple.g / 255.f, ui::Purple.b / 255.f, .55f};
    for (int r = 1; r <= rounds; ++r) {
        float x = offsetX + 10.f + (r - 1) * colW + bw / 2.f;
        auto head = ui::chip(r == rounds ? std::string("FINAL") : r == rounds - 1 ? std::string("SEMIFINAL") : fmt::format("RODADA {}", r), r == rounds ? ui::Gold : ui::Accent);
        head->setPosition({x, contentH - 10.f});
        content->addChild(head, 3);
        for (auto const& m : matches) {
            if (num(m, "round") != r) continue;
            int slot = static_cast<int>(num(m, "slot"));
            float y = r == 1 ? contentH - 30.f - (slot + .5f) * gap : (at[{r - 1, slot * 2}].y + at[{r - 1, slot * 2 + 1}].y) / 2.f;
            at[{r, slot}] = CCPoint{x, y};
            if (r > 1) for (int k = 0; k < 2; ++k) {
                auto c = at[{r - 1, slot * 2 + k}];
                float mx = c.x + bw / 2.f + 11.f;
                lines->drawSegment({c.x + bw / 2.f, c.y}, {mx, c.y}, .9f, lc);
                lines->drawSegment({mx, c.y}, {mx, y}, .9f, lc);
                lines->drawSegment({mx, y}, {x - bw / 2.f, y}, .9f, lc);
            }
            bool live = str(m, "status") == "ao_vivo";
            auto box = CCNode::create();
            box->setContentSize({bw, bh});
            auto bg = ui::panel({bw, bh}, ui::Card, live ? ui::Bad : ui::Edge, 8.f, live ? 1.5f : 1.f);
            bg->setPosition({bw / 2.f, bh / 2.f});
            box->addChild(bg);
            auto sep = ui::panel({bw - 12.f, 1.f}, ui::Edge, ui::Edge, 0.f, 0.f);
            sep->setPosition({bw / 2.f, bh / 2.f});
            box->addChild(sep);
            for (int k = 0; k < 2; ++k) {
                auto p = m[k ? "p2" : "p1"];
                bool has = p.isObject();
                bool won = has && num(m, "winner") == num(p, "id");
                float ry = k ? bh * .26f : bh * .74f;
                if (won) {
                    auto hl = ui::panel({bw - 4.f, bh / 2.f - 3.f}, ui::Purple, ui::Purple, 6.f, 0.f, .28f);
                    hl->setPosition({bw / 2.f, ry});
                    box->addChild(hl);
                }
                auto l = ui::label(has ? str(p, "name") : std::string("a definir"), .5f, won ? ui::Gold : has ? ui::Text : ui::Muted);
                l->setAnchorPoint({0, .5f});
                ui::fitLabel(l, bw - 38.f);
                l->setPosition({8.f, ry});
                box->addChild(l);
                if (has) {
                    auto rt = ui::label(std::to_string(num(p, "rating")), .45f, ui::Accent);
                    rt->setAnchorPoint({1, .5f});
                    rt->setPosition({bw - 7.f, ry});
                    box->addChild(rt);
                }
            }
            auto b = CCMenuItemSpriteExtra::create(box, this, menu_selector(TourLayer::onMatch));
            b->setTag(static_cast<int>(num(m, "id")));
            b->setPosition({x, y});
            bmenu->addChild(b);
        }
    }
    scroll->scrollToTop();
    if (isStaff()) status("Toque numa partida para definir o level, ligar o ao vivo e marcar o vencedor.");
}

void TourLayer::renderLive(CCMenu* menu) {
    auto win = CCDirector::sharedDirector()->getWinSize();
    auto m = m_data.get("match") ? m_data["match"] : matjson::Value();
    if (!m.isObject()) { auto l = ui::label("Carregando partida...", .6f, ui::Muted); l->setPosition(win / 2); m_view->addChild(l); return; }
    bool live = str(m, "status") == "ao_vivo";
    auto chip = ui::chip(fmt::format("{}  |  RODADA {}  |  {}", str(m, "tournament"), num(m, "round"), statusName(str(m, "status"))), live ? ui::Bad : ui::Muted);
    chip->setPosition({win.width / 2.f, win.height - 62.f});
    m_view->addChild(chip);
    if (live) chip->runAction(CCRepeatForever::create(CCSequence::create(CCFadeTo::create(.7f, 140), CCFadeTo::create(.7f, 255), nullptr)));
    float half = std::min(250.f, win.width / 2.f - 30.f);
    for (int k = 0; k < 2; ++k) {
        auto id = num(m, k ? "p2_id" : "p1_id");
        matjson::Value lv;
        for (auto const& l : arr(m_data, "live")) if (num(l, "player") == id) lv = l;
        bool won = num(m, "winner") && num(m, "winner") == id;
        float cx = win.width / 2.f + (k ? 1 : -1) * (half / 2.f + 14.f), y = win.height - 118.f;
        auto c = ui::card({half, 78.f}, won ? ui::Gold : k ? ui::Accent : ui::Purple);
        c->setPosition({cx, y});
        m_view->addChild(c);
        auto name = ui::label(str(m, k ? "p2" : "p1", "?"), .4f, won ? ui::Gold : ui::Text, true);
        ui::fitLabel(name, half - 40.f);
        name->setPosition({half / 2.f, 58.f});
        c->addChild(name);
        float best = lv.isObject() ? static_cast<float>(num(lv, "best")) : 0.f;
        float bw = half - 40.f;
        auto track = ui::panel({bw, 12.f}, ui::Bg, ui::Edge, 6.f, 1.f);
        track->setPosition({half / 2.f, 36.f});
        c->addChild(track);
        if (best > 0) {
            float w = std::max(12.f, bw * best / 100.f);
            auto fill = ui::panel({w, 12.f}, won ? ui::Gold : ui::Purple, ui::Accent, 6.f, 0.f);
            fill->setPosition({half / 2.f - bw / 2.f + w / 2.f, 36.f});
            c->addChild(fill);
        }
        auto info = ui::label(lv.isObject() ? fmt::format("{}%  melhor   |   {}% agora{}   |   {} tent.", num(lv, "best"), num(lv, "percent"), flag(lv, "fresh") ? " (jogando)" : "", num(lv, "attempts"))
                                            : std::string("ainda nao jogou"), .48f, flag(lv, "fresh") ? ui::Good : ui::Muted);
        ui::fitLabel(info, half - 24.f);
        info->setPosition({half / 2.f, 16.f});
        c->addChild(info);
    }
    auto vs = ui::label("VS", .4f, ui::Accent, true);
    vs->setPosition({win.width / 2.f, win.height - 118.f});
    m_view->addChild(vs, 3);
    // Chat.
    float cw = std::min(540.f, win.width - 32.f), ch = win.height - 228.f;
    auto chat = ui::card({cw, ch}, ui::Purple, false);
    chat->setPosition({win.width / 2.f, 56.f + ch / 2.f});
    m_view->addChild(chat);
    auto head = ui::label("CHAT", .26f, ui::Muted, true);
    head->setAnchorPoint({0, .5f});
    head->setPosition({14.f, ch - 12.f});
    chat->addChild(head);
    float y = ch - 30.f;
    int start = std::max(0, static_cast<int>(m_chat.size()) - static_cast<int>((ch - 36.f) / 16.f));
    for (int i = start; i < static_cast<int>(m_chat.size()); ++i) {
        auto n = ui::label(str(m_chat[i], "name") + ":", .55f, ui::Accent);
        n->setAnchorPoint({0, .5f});
        n->setPosition({14.f, y});
        chat->addChild(n);
        auto b = ui::label(str(m_chat[i], "body"), .55f, ui::Text);
        b->setAnchorPoint({0, .5f});
        ui::fitLabel(b, cw - 34.f - n->getScaledContentWidth());
        b->setPosition({20.f + n->getScaledContentWidth(), y});
        chat->addChild(b);
        y -= 16.f;
    }
    if (m_chat.empty()) { auto l = ui::label("Sem mensagens. Mande a primeira!", .55f, ui::Muted); l->setPosition({cw / 2.f, ch / 2.f}); chat->addChild(l); }
    float iw = std::min(400.f, win.width - 150.f);
    m_in1 = ui::input(m_view, {win.width / 2.f - 48.f, 32.f}, iw, me().isObject() ? "Escreva uma mensagem" : "Entre na sua conta da Copa para falar");
    m_in1->setMaxCharCount(160);
    auto send = ui::button("Enviar", 84.f, 28.f, this, menu_selector(TourLayer::onSend), Style::Primary);
    send->setPosition({win.width / 2.f - 48.f + iw / 2.f + 50.f, 32.f});
    menu->addChild(send);
    if (num(m, "level_id")) {
        auto play = ui::button(fmt::format("Jogar level {}", num(m, "level_id")), 130.f, 24.f, this, menu_selector(TourLayer::onPlayLevel), Style::Secondary);
        play->setPosition({win.width - 85.f, win.height - 62.f});
        menu->addChild(play);
    }
}

void TourLayer::poll(float) {
    if (m_screen == Screen::Live && m_match) {
        WeakRef<TourLayer> weak = this;
        m_pollCall.rpc("geobr_tour_live", matjson::makeObject({{"p_match", m_match}, {"p_after", m_lastChat}}), [weak](Reply r) {
            auto self = weak.lock();
            if (!self || !r.ok || self->m_screen != Screen::Live) return;
            self->m_data = r.value;
            for (auto const& c : arr(r.value, "chat")) { self->m_chat.push_back(c); self->m_lastChat = std::max(self->m_lastChat, num(c, "id")); }
            if (self->m_chat.size() > 60) self->m_chat.erase(self->m_chat.begin(), self->m_chat.end() - 60);
            std::string typed = self->m_in1 ? self->m_in1->getString() : "";
            self->render();
            if (self->m_in1) self->m_in1->setString(typed);
        });
    }
    else if (m_screen == Screen::Bracket && m_tournament) {
        static int tick = 0;
        if (++tick % 5) return;
        WeakRef<TourLayer> weak = this;
        m_pollCall.rpc("geobr_tour_tournament", matjson::makeObject({{"p_id", m_tournament}}), [weak](Reply r) {
            if (auto self = weak.lock(); self && r.ok && self->m_screen == Screen::Bracket) { self->m_data = r.value; self->render(); }
        });
    }
}

void TourLayer::act(std::string action, matjson::Value payload, std::string done) {
    if (m_busy) return;
    m_busy = true;
    status("Enviando...");
    WeakRef<TourLayer> weak = this;
    m_actCall.rpc("geobr_tour_staff", matjson::makeObject({{"p_token", token()}, {"p_action", action}, {"p_payload", payload}}), [weak, done](Reply r) {
        auto self = weak.lock();
        if (!self) return;
        self->m_busy = false;
        self->status(r.ok ? done : r.error, !r.ok);
        if (r.ok) Notification::create(done, NotificationIcon::Success, 2.f)->show();
        self->m_staff = matjson::Value();
        if (self->m_screen == Screen::Bracket && self->m_tournament)
            self->m_dataCall.rpc("geobr_tour_tournament", matjson::makeObject({{"p_id", self->m_tournament}}), [weak](Reply r2) {
                if (auto s = weak.lock(); s && r2.ok) { s->m_data = r2.value; s->render(); }
            });
        self->refreshHome();
        self->render();
    });
}

void TourLayer::keyBackClicked() { onBack(nullptr); }
void TourLayer::onBack(CCObject*) {
    if (m_screen != Screen::Tab) { m_screen = Screen::Tab; m_chat.clear(); m_lastChat = 0; status(""); refreshHome(); render(); return; }
    CCDirector::sharedDirector()->popSceneWithTransition(.3f, PopTransition::kPopTransitionFade);
}
void TourLayer::onGoAccount(CCObject*) { m_screen = Screen::Tab; m_tab = 3; status(""); render(); }
void TourLayer::onTab(CCObject* s) { m_tab = s->getTag(); m_staff = matjson::Value(); if (m_tab == 2) m_ranking = matjson::Value(); status(""); render(); }
void TourLayer::onStaffTab(CCObject* s) { m_staffTab = s->getTag(); m_staff = matjson::Value(); render(); }

void TourLayer::onOpenTournament(CCObject* s) {
    m_tournament = s->getTag();
    m_screen = Screen::Bracket;
    m_data = matjson::Value();
    status("");
    render();
    WeakRef<TourLayer> weak = this;
    m_dataCall.rpc("geobr_tour_tournament", matjson::makeObject({{"p_id", m_tournament}}), [weak](Reply r) {
        auto self = weak.lock();
        if (!self) return;
        if (!r.ok) { self->status(r.error, true); return; }
        self->m_data = r.value;
        self->render();
    });
}

void TourLayer::onOpenLive(CCObject* s) {
    m_match = s->getTag();
    m_screen = Screen::Live;
    m_data = matjson::Value();
    m_chat.clear();
    m_lastChat = 0;
    status("");
    render();
    poll(0);
}

void TourLayer::onMatch(CCObject* s) {
    long long id = s->getTag();
    for (auto const& m : arr(m_data, "matches")) {
        if (num(m, "id") != id) continue;
        WeakRef<TourLayer> weak = this;
        if (auto p = MatchPopup::create(m, [weak](std::string a, matjson::Value pl, std::string d) { if (auto self = weak.lock()) self->act(a, pl, d); },
            [weak](long long match) {
                auto self = weak.lock();
                if (!self) return;
                self->m_match = match;
                self->m_screen = Screen::Live;
                self->m_data = matjson::Value();
                self->m_chat.clear();
                self->m_lastChat = 0;
                self->render();
                self->poll(0);
            })) p->show();
        return;
    }
}

void TourLayer::onPickCategory(CCObject* s) { m_pickCategory = Categories[std::clamp(s->getTag(), 0, 2)]; render(); }
void TourLayer::onPickGamemode(CCObject* s) { m_pickGamemode = Gamemodes[std::clamp(s->getTag(), 0, 7)]; render(); }
void TourLayer::onNewCategory(CCObject* s) {
    std::string a = m_in1 ? m_in1->getString() : "", b = m_in3 ? m_in3->getString() : "";
    m_newCategory = Categories[std::clamp(s->getTag(), 0, 2)];
    render();
    if (m_in1) m_in1->setString(a);
    if (m_in3) m_in3->setString(b);
}
void TourLayer::onNewGamemode(CCObject* s) {
    std::string a = m_in1 ? m_in1->getString() : "", b = m_in3 ? m_in3->getString() : "";
    m_newGamemode = Gamemodes[std::clamp(s->getTag(), 0, 7)];
    render();
    if (m_in1) m_in1->setString(a);
    if (m_in3) m_in3->setString(b);
}
void TourLayer::onNewSize(CCObject* s) {
    std::string a = m_in1 ? m_in1->getString() : "", b = m_in3 ? m_in3->getString() : "";
    m_newSize = s->getTag();
    render();
    if (m_in1) m_in1->setString(a);
    if (m_in3) m_in3->setString(b);
}

void TourLayer::onRequest(CCObject*) {
    auto [account, gjp2] = gdAccount();
    if (!gdpsActive() || account <= 0) { status("Entre na sua conta do GDPS GeoBR primeiro (Conta do GD).", true); return; }
    WeakRef<TourLayer> weak = this;
    status("Enviando pedido...");
    m_actCall.rpc("geobr_tour_request", matjson::makeObject({{"p_account", account}, {"p_gjp2", gjp2}, {"p_category", m_pickCategory}, {"p_gamemode", m_pickGamemode}}), [weak](Reply r) {
        auto self = weak.lock();
        if (!self) return;
        self->status(r.ok ? "Pedido enviado! Voce recebe um aviso quando a Staff aprovar." : r.error, !r.ok);
        if (r.ok) { self->m_mine = r.value; self->render(); }
    });
}

void TourLayer::onRegister(CCObject*) {
    auto [account, gjp2] = gdAccount();
    if (account <= 0) { status("Entre na sua conta do GDPS GeoBR primeiro.", true); return; }
    WeakRef<TourLayer> weak = this;
    m_actCall.rpc("geobr_tour_register", matjson::makeObject({{"p_account", account}, {"p_gjp2", gjp2}, {"p_name", m_in1->getString()}, {"p_password", m_in2->getString()}}),
        [weak](Reply r) {
            auto self = weak.lock();
            if (!self) return;
            if (!r.ok) { self->status(r.error, true); return; }
            setToken(r.value["token"].asString().unwrapOr(""));
            setMe(r.value["me"]);
            Notification::create("Conta criada! Voce ja esta na arvore da copa.", NotificationIcon::Success, 3.f)->show();
            self->m_tab = 0;
            self->refreshHome();
        });
}

void TourLayer::onLogin(CCObject*) {
    WeakRef<TourLayer> weak = this;
    m_actCall.rpc("geobr_tour_login", matjson::makeObject({{"p_name", m_in1->getString()}, {"p_password", m_in2->getString()}}), [weak](Reply r) {
        auto self = weak.lock();
        if (!self) return;
        if (!r.ok) { self->status(r.error, true); return; }
        setToken(r.value["token"].asString().unwrapOr(""));
        setMe(r.value["me"]);
        self->status("Bem-vindo de volta!");
        self->refreshHome();
    });
}

void TourLayer::onLogout(CCObject*) { setToken(""); m_tab = 3; m_triedAuto = true; refreshHome(); render(); }

void TourLayer::onCreate(CCObject*) {
    act("create", matjson::makeObject({{"name", m_in1 ? m_in1->getString() : std::string()}, {"category", m_newCategory}, {"gamemode", m_newGamemode},
        {"size", m_newSize}, {"levels", m_in3 ? m_in3->getString() : std::string()}}), "Copa criada!");
}

void TourLayer::onDecide(CCObject* s) {
    int tag = s->getTag();
    act("decide", matjson::makeObject({{"id", std::abs(tag)}, {"approve", tag > 0}}), tag > 0 ? "Pedido aprovado" : "Pedido recusado");
}

void TourLayer::onRole(CCObject* s) {
    if (!m_in1) return;
    act("set_role", matjson::makeObject({{"name", m_in1->getString()}, {"role", s->getTag() == 0 ? "staff" : "player"}}), s->getTag() == 0 ? "Agora e Staff" : "Saiu da Staff");
}

void TourLayer::onSend(CCObject*) {
    if (!m_in1 || std::string(m_in1->getString()).empty()) return;
    if (!me().isObject()) { status("Entre na sua conta da Copa para falar no chat.", true); return; }
    std::string text = m_in1->getString();
    m_in1->setString("");
    WeakRef<TourLayer> weak = this;
    m_actCall.rpc("geobr_tour_chat_send", matjson::makeObject({{"p_token", token()}, {"p_scope", fmt::format("m{}", m_match)}, {"p_text", text}}), [weak](Reply r) {
        if (auto self = weak.lock()) { if (!r.ok) self->status(r.error, true); else self->poll(0); }
    });
}

void TourLayer::onPlayLevel(CCObject*) {
    auto m = m_data.get("match") ? m_data["match"] : matjson::Value();
    if (m.isObject() && num(m, "level_id")) openLevel(num(m, "level_id"));
}

} // namespace tour
