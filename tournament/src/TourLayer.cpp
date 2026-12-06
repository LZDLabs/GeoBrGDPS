#include "TourLayer.hpp"
#include "Ui.hpp"
#include <Geode/binding/GJSearchObject.hpp>
#include <Geode/binding/LevelBrowserLayer.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/Popup.hpp>
#include <algorithm>
#include <cmath>

using namespace geode::prelude;

namespace tour {
namespace {
char const* const Tabs[] = {"Torneios", "Ao vivo", "Ranking", "Conta", "Staff"};
char const* const Gamemodes[] = {"Cubo", "Nave", "Bola", "UFO", "Wave", "Robo", "Aranha", "Swing"};
char const* const Categories[] = {"geral", "gamemode", "creator"};
char const* const CategoryNames[] = {"Jogador", "Gamemode", "Creator"};

std::string str(matjson::Value const& v, char const* k, std::string def = "") {
    auto x = v.get(k);
    if (!x) return def;
    if (x.unwrap().isString()) return x.unwrap().asString().unwrap();
    if (x.unwrap().isNumber()) return std::to_string(x.unwrap().asInt().unwrapOr(0));
    return def;
}
long long num(matjson::Value const& v, char const* k) {
    auto x = v.get(k);
    return x && x.unwrap().isNumber() ? x.unwrap().asInt().unwrapOr(0) : 0;
}
bool flag(matjson::Value const& v, char const* k) { auto x = v.get(k); return x && x.unwrap().isBool() && x.unwrap().asBool().unwrap(); }
std::vector<matjson::Value> arr(matjson::Value const& v, char const* k) {
    auto x = v.get(k);
    if (!x || !x.unwrap().isArray()) return {};
    return x.unwrap().asArray().unwrap();
}
std::string statusName(std::string const& s) {
    if (s == "inscricoes") return "Inscricoes";
    if (s == "andamento") return "Em andamento";
    if (s == "encerrado") return "Encerrado";
    if (s == "ao_vivo") return "AO VIVO";
    if (s == "encerrada") return "Encerrada";
    return "Aguardando";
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
        if (!Popup::init(340.f, 230.f)) return false;
        m_m = std::move(m); m_act = std::move(act); m_watch = std::move(watch);
        m_bgSprite->setVisible(false);
        auto bg = ui::panel({340.f, 230.f}, ui::Bg, ui::Line, 12.f, 1.5f);
        bg->setPosition({170.f, 115.f});
        m_mainLayer->addChild(bg, -1);
        auto p1 = str(m_m["p1"], "name", "?"), p2 = str(m_m["p2"], "name", "?");
        auto title = ui::label(fmt::format("{}  x  {}", p1, p2), .5f, ui::Text, true);
        ui::fitLabel(title, 300.f);
        title->setPosition({170.f, 200.f});
        m_mainLayer->addChild(title);
        auto info = ui::label(fmt::format("Rodada {}  |  {}  |  Level {}", num(m_m, "round"), statusName(str(m_m, "status")),
            num(m_m, "level_id") ? std::to_string(num(m_m, "level_id")) : std::string("a definir")), .55f, ui::Muted);
        info->setPosition({170.f, 178.f});
        m_mainLayer->addChild(info);
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_mainLayer->addChild(menu);
        auto add = [&](std::string const& text, float x, float y, float w, SEL_MenuHandler sel, bool primary = true) {
            auto b = ui::button(text, w, 26.f, this, sel, primary);
            b->setPosition({x, y});
            menu->addChild(b);
        };
        if (num(m_m, "level_id")) add("Jogar level", 95.f, 146.f, 120.f, menu_selector(MatchPopup::onPlay));
        add("Assistir", 245.f, 146.f, 120.f, menu_selector(MatchPopup::onWatch), false);
        if (isStaff() && str(m_m, "status") != "encerrada") {
            m_level = TextInput::create(110.f, "ID do level", "chatFont.fnt");
            m_level->setCommonFilter(CommonFilter::Uint);
            m_level->setPosition({85.f, 108.f});
            m_mainLayer->addChild(m_level);
            add("Definir level", 215.f, 108.f, 120.f, menu_selector(MatchPopup::onSetLevel), false);
            add(str(m_m, "status") == "ao_vivo" ? "Parar ao vivo" : "Comecar ao vivo", 170.f, 74.f, 160.f, menu_selector(MatchPopup::onLive), false);
            add("Venceu " + p1, 90.f, 38.f, 140.f, menu_selector(MatchPopup::onWin1));
            add("Venceu " + p2, 250.f, 38.f, 140.f, menu_selector(MatchPopup::onWin2));
        }
        return true;
    }
    void onPlay(CCObject*) {
        auto search = GJSearchObject::create(SearchType::Search, std::to_string(num(m_m, "level_id")));
        CCDirector::sharedDirector()->pushScene(CCTransitionFade::create(.3f, LevelBrowserLayer::scene(search)));
        onClose(nullptr);
    }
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
    void win(int who) {
        m_act("result", matjson::makeObject({{"match", num(m_m, "id")}, {"winner", who}}), "Resultado salvo: o vencedor avancou");
        onClose(nullptr);
    }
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
    auto bg = CCLayerGradient::create({10, 9, 16, 255}, {26, 14, 48, 255});
    bg->setContentSize(win);
    addChild(bg, -5);
    m_status = ui::label("", .5f, ui::Muted);
    m_status->setPosition({win.width / 2.f, 10.f});
    addChild(m_status, 10);
    refreshHome();
    render();
    schedule(schedule_selector(TourLayer::poll), 2.f);
    return true;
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
        if (!me || !me.unwrap().isObject()) { if (!token().empty()) setToken(""); }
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
    s->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(6));
    m_view->addChild(s, 2);
    return s;
}

void TourLayer::render() {
    if (m_view) m_view->removeFromParent();
    m_view = CCNode::create();
    addChild(m_view, 2);
    auto menu = CCMenu::create();
    menu->setPosition({0, 0});
    m_view->addChild(menu, 6);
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
    auto back = CCMenuItemSpriteExtra::create(CCSprite::createWithSpriteFrameName("GJ_arrow_03_001.png"), this, menu_selector(TourLayer::onBack));
    back->setScale(.8f);
    back->setPosition({26.f, win.height - 22.f});
    menu->addChild(back);
    auto title = ui::label("COPA GEOBR", .55f, ui::Accent, true);
    title->setAnchorPoint({0, .5f});
    title->setPosition({50.f, win.height - 22.f});
    m_view->addChild(title);
    auto meName = me().isObject() ? fmt::format("{}  |  {} rate  |  {} trofeus", str(me(), "name"), num(me(), "rating"), num(me(), "trophies")) : std::string("Sem conta na Copa");
    auto who = ui::label(meName, .5f, ui::Muted);
    who->setAnchorPoint({1, .5f});
    who->setPosition({win.width - 16.f, win.height - 22.f});
    m_view->addChild(who);
    if (m_screen != Screen::Tab) return;
    int count = isStaff() ? 5 : 4;
    float w = std::min(104.f, (win.width - 40.f) / count - 6.f);
    for (int i = 0; i < count; ++i) {
        auto b = ui::button(Tabs[i], w, 24.f, this, menu_selector(TourLayer::onTab), i == m_tab);
        b->setTag(i);
        b->setPosition({win.width / 2.f + (i - (count - 1) / 2.f) * (w + 6.f), win.height - 52.f});
        menu->addChild(b);
    }
}

void TourLayer::renderTournaments(CCMenu*) {
    auto win = CCDirector::sharedDirector()->getWinSize();
    auto items = arr(m_home, "tournaments");
    CCSize size {std::min(520.f, win.width - 40.f), win.height - 96.f};
    auto s = list(size, {(win.width - size.width) / 2.f, 22.f});
    if (items.empty()) {
        auto l = ui::label(m_home.isObject() ? "Nenhuma copa ainda. A Staff cria pelo painel Staff." : "Carregando...", .6f, ui::Muted);
        l->setPosition({win.width / 2.f, win.height / 2.f});
        m_view->addChild(l, 3);
    }
    for (auto const& t : items) {
        auto card = CCNode::create();
        card->setContentSize({size.width, 52.f});
        card->setAnchorPoint({.5f, .5f});
        bool live = flag(t, "live"), mine = flag(t, "mine");
        auto bg = ui::panel({size.width - 4.f, 50.f}, ui::Panel, live ? ui::Bad : mine ? ui::Accent : ui::Line, 10.f, live || mine ? 1.5f : 1.f);
        bg->setPosition({size.width / 2.f, 26.f});
        card->addChild(bg);
        auto name = ui::label(str(t, "name"), .42f, ui::Text, true);
        name->setAnchorPoint({0, .5f});
        ui::fitLabel(name, size.width * .5f);
        name->setPosition({14.f, 34.f});
        card->addChild(name);
        auto champion = str(t, "champion");
        auto sub = ui::label(fmt::format("{}  |  {}/{} jogadores{}", categoryName(str(t, "category"), str(t, "gamemode")), num(t, "players"), num(t, "size"),
            champion.empty() ? "" : "  |  Campeao: " + champion), .5f, ui::Muted);
        sub->setAnchorPoint({0, .5f});
        ui::fitLabel(sub, size.width * .62f);
        sub->setPosition({14.f, 15.f});
        card->addChild(sub);
        auto st = ui::label(live ? "AO VIVO" : statusName(str(t, "status")), .55f, live ? ui::Bad : ui::Accent);
        st->setAnchorPoint({1, .5f});
        st->setPosition({size.width - 110.f, 26.f});
        card->addChild(st);
        auto m = CCMenu::create();
        m->setPosition({0, 0});
        auto b = ui::button("Ver arvore", 86.f, 26.f, this, menu_selector(TourLayer::onOpenTournament));
        b->setTag(static_cast<int>(num(t, "id")));
        b->setPosition({size.width - 54.f, 26.f});
        m->addChild(b);
        card->addChild(m);
        s->m_contentLayer->addChild(card);
    }
    s->m_contentLayer->updateLayout();
    s->scrollToTop();
}

void TourLayer::renderLiveList(CCMenu*) {
    auto win = CCDirector::sharedDirector()->getWinSize();
    auto items = arr(m_home, "live");
    CCSize size {std::min(480.f, win.width - 40.f), win.height - 96.f};
    auto s = list(size, {(win.width - size.width) / 2.f, 22.f});
    if (items.empty()) {
        auto l = ui::label("Nenhuma partida ao vivo agora.", .6f, ui::Muted);
        l->setPosition({win.width / 2.f, win.height / 2.f});
        m_view->addChild(l, 3);
    }
    for (auto const& x : items) {
        auto card = CCNode::create();
        card->setContentSize({size.width, 46.f});
        card->setAnchorPoint({.5f, .5f});
        auto bg = ui::panel({size.width - 4.f, 44.f}, ui::Panel, ui::Bad, 10.f, 1.5f);
        bg->setPosition({size.width / 2.f, 23.f});
        card->addChild(bg);
        auto l = ui::label(fmt::format("{}  x  {}", str(x, "p1", "?"), str(x, "p2", "?")), .4f, ui::Text, true);
        l->setAnchorPoint({0, .5f});
        ui::fitLabel(l, size.width * .55f);
        l->setPosition({14.f, 29.f});
        card->addChild(l);
        auto sub = ui::label(fmt::format("{}  |  rodada {}", str(x, "tournament"), num(x, "round")), .5f, ui::Muted);
        sub->setAnchorPoint({0, .5f});
        sub->setPosition({14.f, 12.f});
        card->addChild(sub);
        auto m = CCMenu::create();
        m->setPosition({0, 0});
        auto b = ui::button("Assistir", 90.f, 26.f, this, menu_selector(TourLayer::onOpenLive));
        b->setTag(static_cast<int>(num(x, "match")));
        b->setPosition({size.width - 56.f, 23.f});
        m->addChild(b);
        card->addChild(m);
        s->m_contentLayer->addChild(card);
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
    float colW = std::min(250.f, (win.width - 50.f) / 2.f);
    char const* heads[] = {"Ranking da Copa", "Trofeus recentes"};
    for (int c = 0; c < 2; ++c) {
        float x0 = win.width / 2.f + (c ? 5.f : -5.f - colW);
        auto h = ui::label(heads[c], .4f, ui::Accent, true);
        h->setAnchorPoint({0, .5f});
        h->setPosition({x0 + 4.f, win.height - 82.f});
        m_view->addChild(h);
        auto s = list({colW, win.height - 116.f}, {x0, 22.f});
        auto rows = arr(m_ranking, c ? "trophies" : "players");
        int i = 0;
        for (auto const& r : rows) {
            auto row = CCNode::create();
            row->setContentSize({colW, 26.f});
            row->setAnchorPoint({.5f, .5f});
            auto bg = ui::panel({colW - 4.f, 24.f}, i < 3 && !c ? ui::Panel2 : ui::Panel, ui::Line, 6.f, i < 3 && !c ? 1.f : 0.f);
            bg->setPosition({colW / 2.f, 13.f});
            row->addChild(bg);
            std::string text = c ? fmt::format("{} {}  -  {}", num(r, "place") == 1 ? "1o" : "2o", str(r, "name"), str(r, "tournament"))
                                 : fmt::format("{}. {}   {} trofeus   {} rate", i + 1, str(r, "name"), num(r, "trophies"), num(r, "rating"));
            auto l = ui::label(text, .5f, c && num(r, "place") == 1 ? ui::Gold : ui::Text);
            l->setAnchorPoint({0, .5f});
            ui::fitLabel(l, colW - 20.f);
            l->setPosition({10.f, 13.f});
            row->addChild(l);
            s->m_contentLayer->addChild(row);
            ++i;
        }
        s->m_contentLayer->updateLayout();
        s->scrollToTop();
    }
}

void TourLayer::renderAccount(CCMenu* menu) {
    auto win = CCDirector::sharedDirector()->getWinSize();
    float cx = win.width / 2.f, top = win.height - 90.f;
    auto text = [&](std::string const& s, float y, float scale = .6f, ccColor3B c = ui::Text, bool big = false) {
        auto l = ui::label(s, scale, c, big);
        ui::fitLabel(l, win.width - 60.f);
        l->setPosition({cx, y});
        m_view->addChild(l, 3);
    };
    if (me().isObject()) {
        text(str(me(), "name"), top, .6f, ui::Text, true);
        text(fmt::format("{}  |  Rate {}  |  {} trofeus  |  GDPS: {}", str(me(), "role") == "owner" ? "Dono" : str(me(), "role") == "staff" ? "Staff" : "Jogador",
            num(me(), "rating"), num(me(), "trophies"), str(me(), "gdps_name")), top - 26.f, .6f, ui::Muted);
        int mine = 0;
        for (auto const& t : arr(m_home, "tournaments")) if (flag(t, "mine")) ++mine;
        text(mine ? fmt::format("Voce esta em {} copa(s): veja em Torneios.", mine) : std::string("Voce ainda nao esta em nenhuma copa aberta."), top - 52.f, .55f, ui::Accent);
        auto b = ui::button("Sair da conta", 130.f, 26.f, this, menu_selector(TourLayer::onLogout), false);
        b->setPosition({cx, 50.f});
        menu->addChild(b);
        return;
    }
    if (!gdpsActive() || gdAccount().first <= 0) {
        text("Entre na sua conta do GDPS GeoBR (Conta do GD) para participar.", top - 20.f, .6f, ui::Muted);
    }
    // 1. Pick the game and ask the Staff.
    text("1. Escolha o jogo e peca para participar", top, .35f, ui::Accent, true);
    for (int i = 0; i < 3; ++i) {
        auto b = ui::button(CategoryNames[i], 110.f, 26.f, this, menu_selector(TourLayer::onPickCategory), m_pickCategory == Categories[i]);
        b->setTag(i);
        b->setPosition({cx + (i - 1) * 118.f, top - 30.f});
        menu->addChild(b);
    }
    float y = top - 60.f;
    if (m_pickCategory == "gamemode") {
        for (int i = 0; i < 8; ++i) {
            auto b = ui::button(Gamemodes[i], 58.f, 22.f, this, menu_selector(TourLayer::onPickGamemode), m_pickGamemode == Gamemodes[i]);
            b->setTag(i);
            b->setPosition({cx + (i - 3.5f) * 62.f, y});
            menu->addChild(b);
        }
        y -= 30.f;
    }
    auto req = ui::button("Pedir para participar", 190.f, 26.f, this, menu_selector(TourLayer::onRequest));
    req->setPosition({cx, y});
    menu->addChild(req);
    y -= 26.f;
    bool approved = false;
    for (auto const& r : arr(m_mine, "requests")) {
        auto st = str(r, "status");
        if (st == "aprovado") approved = true;
        text(fmt::format("Pedido {}: {}", categoryName(str(r, "category"), str(r, "gamemode")), st == "pendente" ? "esperando a Staff" : st == "aprovado" ? "APROVADO" : "recusado"),
            y, .5f, st == "aprovado" ? ui::Good : st == "recusado" ? ui::Bad : ui::Muted);
        y -= 16.f;
        if (y < 120.f) break;
    }
    // 2. Create the account (after approval) or 3. log in.
    m_in1 = TextInput::create(150.f, "Nome na Copa", "chatFont.fnt");
    m_in1->setMaxCharCount(20);
    m_in1->setPosition({cx - 160.f, 84.f});
    m_view->addChild(m_in1, 4);
    m_in2 = TextInput::create(150.f, "Senha", "chatFont.fnt");
    m_in2->setPasswordMode(true);
    m_in2->setMaxCharCount(40);
    m_in2->setPosition({cx, 84.f});
    m_view->addChild(m_in2, 4);
    auto reg = ui::button(approved ? "Criar conta" : "Criar conta (apos aprovar)", 150.f, 26.f, this, menu_selector(TourLayer::onRegister), approved);
    reg->setPosition({cx + 160.f, 96.f});
    menu->addChild(reg);
    auto login = ui::button("Entrar", 150.f, 26.f, this, menu_selector(TourLayer::onLogin), false);
    login->setPosition({cx + 160.f, 66.f});
    menu->addChild(login);
    text("2. Aprovado? Escolha nome e senha e crie a conta. Ja tem conta? Entrar.", 46.f, .5f, ui::Muted);
}

void TourLayer::renderStaff(CCMenu* menu) {
    auto win = CCDirector::sharedDirector()->getWinSize();
    float cx = win.width / 2.f, top = win.height - 86.f;
    char const* subs[] = {"Criar copa", "Pedidos", "Staff"};
    for (int i = 0; i < 3; ++i) {
        auto b = ui::button(subs[i], 110.f, 22.f, this, menu_selector(TourLayer::onStaffTab), i == m_staffTab);
        b->setTag(i);
        b->setPosition({cx + (i - 1) * 118.f, top});
        menu->addChild(b);
    }
    auto text = [&](std::string const& s, CCPoint at, float scale = .55f, ccColor3B c = ui::Muted) {
        auto l = ui::label(s, scale, c);
        ui::fitLabel(l, win.width - 60.f);
        l->setPosition(at);
        m_view->addChild(l, 3);
    };
    if (m_staffTab == 0) {
        m_in1 = TextInput::create(220.f, "Nome da copa", "chatFont.fnt");
        m_in1->setMaxCharCount(40);
        m_in1->setPosition({cx, top - 32.f});
        m_view->addChild(m_in1, 4);
        for (int i = 0; i < 3; ++i) {
            auto b = ui::button(CategoryNames[i], 100.f, 22.f, this, menu_selector(TourLayer::onNewCategory), m_newCategory == Categories[i]);
            b->setTag(i);
            b->setPosition({cx + (i - 1) * 106.f, top - 62.f});
            menu->addChild(b);
        }
        float y = top - 88.f;
        if (m_newCategory == "gamemode") {
            for (int i = 0; i < 8; ++i) {
                auto b = ui::button(Gamemodes[i], 56.f, 20.f, this, menu_selector(TourLayer::onNewGamemode), m_newGamemode == Gamemodes[i]);
                b->setTag(i);
                b->setPosition({cx + (i - 3.5f) * 60.f, y});
                menu->addChild(b);
            }
            y -= 26.f;
        }
        int sizes[] = {4, 8, 16, 32};
        for (int i = 0; i < 4; ++i) {
            auto b = ui::button(fmt::format("{} jogadores", sizes[i]), 100.f, 22.f, this, menu_selector(TourLayer::onNewSize), m_newSize == sizes[i]);
            b->setTag(sizes[i]);
            b->setPosition({cx + (i - 1.5f) * 106.f, y});
            menu->addChild(b);
        }
        m_in3 = TextInput::create(300.f, "IDs dos levels (GDPS), separados por virgula", "chatFont.fnt");
        m_in3->setFilter("0123456789,");
        m_in3->setPosition({cx, y - 32.f});
        m_view->addChild(m_in3, 4);
        auto b = ui::button("Criar copa", 160.f, 28.f, this, menu_selector(TourLayer::onCreate));
        b->setPosition({cx, y - 66.f});
        menu->addChild(b);
        text("Os aprovados entram sozinhos na arvore da copa do jogo deles.", {cx, y - 92.f});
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
    CCSize size {std::min(480.f, win.width - 40.f), m_staffTab == 2 ? win.height - 170.f : win.height - 130.f};
    auto s = list(size, {(win.width - size.width) / 2.f, m_staffTab == 2 ? 60.f : 22.f});
    auto rows = arr(m_staff, m_staffTab == 1 ? "requests" : "staff");
    for (auto const& r : rows) {
        auto row = CCNode::create();
        row->setContentSize({size.width, 34.f});
        row->setAnchorPoint({.5f, .5f});
        auto bg = ui::panel({size.width - 4.f, 32.f}, ui::Panel, ui::Line, 8.f, 1.f);
        bg->setPosition({size.width / 2.f, 17.f});
        row->addChild(bg);
        auto l = ui::label(m_staffTab == 1 ? fmt::format("{}  -  {}", str(r, "gdps_name"), categoryName(str(r, "category"), str(r, "gamemode")))
                                           : fmt::format("{}  ({})", str(r, "name"), str(r, "role") == "owner" ? "Dono" : "Staff"), .55f);
        l->setAnchorPoint({0, .5f});
        ui::fitLabel(l, size.width - 200.f);
        l->setPosition({12.f, 17.f});
        row->addChild(l);
        if (m_staffTab == 1) {
            auto m = CCMenu::create();
            m->setPosition({0, 0});
            for (int k = 0; k < 2; ++k) {
                auto b = ui::button(k ? "Aprovar" : "Recusar", 80.f, 22.f, this, menu_selector(TourLayer::onDecide), k == 1);
                b->setTag(static_cast<int>(num(r, "id")) * (k ? 1 : -1));
                b->setPosition({size.width - (k ? 50.f : 136.f), 17.f});
                m->addChild(b);
            }
            row->addChild(m);
        }
        s->m_contentLayer->addChild(row);
    }
    if (rows.empty() && m_staff.isObject()) text(m_staffTab == 1 ? "Nenhum pedido esperando." : "Sem Staff ainda.", {cx, win.height / 2.f});
    s->m_contentLayer->updateLayout();
    s->scrollToTop();
    if (m_staffTab == 2 && str(me(), "role") == "owner") {
        m_in1 = TextInput::create(170.f, "Nome na Copa", "chatFont.fnt");
        m_in1->setPosition({cx - 150.f, 34.f});
        m_view->addChild(m_in1, 4);
        for (int k = 0; k < 2; ++k) {
            auto b = ui::button(k ? "Tirar da Staff" : "Tornar Staff", 120.f, 24.f, this, menu_selector(TourLayer::onRole), k == 0);
            b->setTag(k);
            b->setPosition({cx + 10.f + k * 128.f, 34.f});
            menu->addChild(b);
        }
    }
}

void TourLayer::renderBracket(CCMenu* menu) {
    auto win = CCDirector::sharedDirector()->getWinSize();
    auto t = m_data.get("tournament") ? m_data["tournament"] : matjson::Value();
    auto title = ui::label(t.isObject() ? fmt::format("{}  -  {}", str(t, "name"), categoryName(str(t, "category"), str(t, "gamemode"))) : std::string("Carregando..."), .38f, ui::Text, true);
    ui::fitLabel(title, win.width - 80.f);
    title->setPosition({win.width / 2.f, win.height - 52.f});
    m_view->addChild(title);
    auto matches = arr(m_data, "matches");
    if (matches.empty()) return;
    int rounds = 0;
    for (auto const& m : matches) rounds = std::max<int>(rounds, static_cast<int>(num(m, "round")));
    int first = 0;
    for (auto const& m : matches) if (num(m, "round") == 1) ++first;
    float viewH = win.height - 86.f, gap = 46.f;
    float contentH = std::max(viewH, first * gap + 10.f);
    float colW = std::min(170.f, (win.width - 30.f) / rounds), bw = colW - 18.f, bh = 34.f;
    auto scroll = ScrollLayer::create({win.width - 20.f, viewH}, true, true);
    scroll->setAnchorPoint({0, 0});
    scroll->setPosition({10.f, 20.f});
    m_view->addChild(scroll, 2);
    auto content = scroll->m_contentLayer;
    content->setContentSize({win.width - 20.f, contentH});
    auto lines = CCDrawNode::create();
    content->addChild(lines, 0);
    auto bmenu = CCMenu::create();
    bmenu->setPosition({0, 0});
    content->addChild(bmenu, 2);
    std::map<std::pair<int, int>, CCPoint> at;
    for (int r = 1; r <= rounds; ++r) {
        for (auto const& m : matches) {
            if (num(m, "round") != r) continue;
            int slot = static_cast<int>(num(m, "slot"));
            float x = 6.f + (r - 1) * colW + bw / 2.f, y;
            if (r == 1) y = contentH - 8.f - (slot + .5f) * gap;
            else y = (at[{r - 1, slot * 2}].y + at[{r - 1, slot * 2 + 1}].y) / 2.f;
            at[{r, slot}] = CCPoint{x, y};
            if (r > 1) for (int k = 0; k < 2; ++k) {
                auto c = at[{r - 1, slot * 2 + k}];
                float mx = c.x + bw / 2.f + 9.f;
                ccColor4F lc {ui::Line.r / 255.f, ui::Line.g / 255.f, ui::Line.b / 255.f, .7f};
                lines->drawSegment({c.x + bw / 2.f, c.y}, {mx, c.y}, .8f, lc);
                lines->drawSegment({mx, c.y}, {mx, y}, .8f, lc);
                lines->drawSegment({mx, y}, {x - bw / 2.f, y}, .8f, lc);
            }
            auto box = CCNode::create();
            box->setContentSize({bw, bh});
            bool live = str(m, "status") == "ao_vivo";
            auto bg = ui::panel({bw, bh}, ui::Panel, live ? ui::Bad : ui::Line, 6.f, live ? 1.5f : 1.f);
            bg->setPosition({bw / 2.f, bh / 2.f});
            box->addChild(bg);
            for (int k = 0; k < 2; ++k) {
                auto p = m[k ? "p2" : "p1"];
                bool has = p.isObject();
                bool won = has && num(m, "winner") == num(p, "id");
                auto l = ui::label(has ? str(p, "name") : std::string("--"), .45f, won ? ui::Gold : has ? ui::Text : ui::Muted);
                l->setAnchorPoint({0, .5f});
                ui::fitLabel(l, bw - 34.f);
                l->setPosition({6.f, k ? 9.f : 25.f});
                box->addChild(l);
                if (has) {
                    auto rt = ui::label(std::to_string(num(p, "rating")), .4f, ui::Accent);
                    rt->setAnchorPoint({1, .5f});
                    rt->setPosition({bw - 5.f, k ? 9.f : 25.f});
                    box->addChild(rt);
                }
            }
            auto b = CCMenuItemSpriteExtra::create(box, this, menu_selector(TourLayer::onMatch));
            b->setTag(static_cast<int>(num(m, "id")));
            b->setPosition({x, y});
            bmenu->addChild(b);
        }
        auto head = ui::label(r == rounds ? std::string("Final") : r == rounds - 1 ? std::string("Semifinal") : fmt::format("Rodada {}", r), .45f, ui::Muted);
        head->setPosition({6.f + (r - 1) * colW + bw / 2.f, contentH - 2.f});
        content->addChild(head, 3);
    }
    scroll->scrollToTop();
    if (isStaff() && t.isObject() && str(t, "status") == "inscricoes") status("Staff: toque numa partida para definir o level, ao vivo e o vencedor.");
    (void)menu;
}

void TourLayer::renderLive(CCMenu* menu) {
    auto win = CCDirector::sharedDirector()->getWinSize();
    auto m = m_data.get("match") ? m_data["match"] : matjson::Value();
    if (!m.isObject()) { auto l = ui::label("Carregando partida...", .6f, ui::Muted); l->setPosition(win / 2); m_view->addChild(l); return; }
    auto title = ui::label(fmt::format("{}  |  rodada {}  |  {}", str(m, "tournament"), num(m, "round"), statusName(str(m, "status"))), .55f, str(m, "status") == "ao_vivo" ? ui::Bad : ui::Muted);
    title->setPosition({win.width / 2.f, win.height - 52.f});
    m_view->addChild(title);
    float half = std::min(260.f, win.width / 2.f - 20.f);
    for (int k = 0; k < 2; ++k) {
        auto id = num(m, k ? "p2_id" : "p1_id");
        matjson::Value live;
        for (auto const& l : arr(m_data, "live")) if (num(l, "player") == id) live = l;
        float cx = win.width / 2.f + (k ? 1 : -1) * (half / 2.f + 6.f), y = win.height - 104.f;
        auto bg = ui::panel({half, 70.f}, ui::Panel, num(m, "winner") && num(m, "winner") == id ? ui::Gold : ui::Line, 10.f, 1.f);
        bg->setPosition({cx, y});
        m_view->addChild(bg);
        auto name = ui::label(str(m, k ? "p2" : "p1", "?"), .42f, ui::Text, true);
        ui::fitLabel(name, half - 20.f);
        name->setPosition({cx, y + 20.f});
        m_view->addChild(name);
        float best = live.isObject() ? static_cast<float>(num(live, "best")) : 0.f;
        auto track = ui::panel({half - 30.f, 10.f}, ui::Bg, ui::Line, 5.f, .8f);
        track->setPosition({cx, y - 2.f});
        m_view->addChild(track);
        if (best > 0) {
            float w = std::max(10.f, (half - 30.f) * best / 100.f);
            auto fill = ui::panel({w, 10.f}, ui::Line, ui::Accent, 5.f, 0.f);
            fill->setPosition({cx - (half - 30.f) / 2.f + w / 2.f, y - 2.f});
            m_view->addChild(fill);
        }
        auto info = ui::label(live.isObject() ? fmt::format("Melhor {}%  |  agora {}%{}  |  {} tentativas", num(live, "best"), num(live, "percent"),
            flag(live, "fresh") ? " (jogando)" : "", num(live, "attempts")) : std::string("Ainda nao jogou"), .48f, ui::Muted);
        ui::fitLabel(info, half - 16.f);
        info->setPosition({cx, y - 22.f});
        m_view->addChild(info);
    }
    // Chat.
    CCSize chatSize {std::min(520.f, win.width - 40.f), win.height - 210.f};
    auto chatBg = ui::panel({chatSize.width + 6.f, chatSize.height + 6.f}, ui::Panel, ui::Line, 10.f, 1.f);
    chatBg->setPosition({win.width / 2.f, 52.f + chatSize.height / 2.f});
    m_view->addChild(chatBg);
    float y = 52.f + chatSize.height - 12.f;
    int start = std::max(0, static_cast<int>(m_chat.size()) - static_cast<int>(chatSize.height / 15.f));
    for (int i = start; i < static_cast<int>(m_chat.size()); ++i) {
        auto l = ui::label(fmt::format("{}: {}", str(m_chat[i], "name"), str(m_chat[i], "body")), .5f, ui::Text);
        l->setAnchorPoint({0, .5f});
        ui::fitLabel(l, chatSize.width - 16.f);
        l->setPosition({(win.width - chatSize.width) / 2.f + 6.f, y});
        m_view->addChild(l, 3);
        y -= 15.f;
    }
    if (m_chat.empty()) { auto l = ui::label("Sem mensagens ainda. Mande a primeira!", .5f, ui::Muted); l->setPosition({win.width / 2.f, 52.f + chatSize.height / 2.f}); m_view->addChild(l, 3); }
    m_in1 = TextInput::create(std::min(380.f, win.width - 150.f), me().isObject() ? "Mensagem" : "Entre na sua conta da Copa para falar", "chatFont.fnt");
    m_in1->setMaxCharCount(160);
    m_in1->setPosition({win.width / 2.f - 50.f, 30.f});
    m_view->addChild(m_in1, 4);
    auto send = ui::button("Enviar", 80.f, 24.f, this, menu_selector(TourLayer::onSend));
    send->setPosition({win.width / 2.f + std::min(380.f, win.width - 150.f) / 2.f, 30.f});
    menu->addChild(send);
    if (num(m, "level_id")) {
        auto play = ui::button(fmt::format("Level {}", num(m, "level_id")), 110.f, 22.f, this, menu_selector(TourLayer::onPlayLevel), false);
        play->setPosition({win.width - 70.f, win.height - 52.f});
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
    if (m_screen != Screen::Tab) { m_screen = Screen::Tab; m_chat.clear(); m_lastChat = 0; refreshHome(); render(); return; }
    CCDirector::sharedDirector()->popSceneWithTransition(.3f, PopTransition::kPopTransitionFade);
}
void TourLayer::onTab(CCObject* s) { m_tab = s->getTag(); m_staff = matjson::Value(); if (m_tab == 2) m_ranking = matjson::Value(); status(""); render(); }
void TourLayer::onStaffTab(CCObject* s) { m_staffTab = s->getTag(); m_staff = matjson::Value(); render(); }

void TourLayer::onOpenTournament(CCObject* s) {
    m_tournament = s->getTag();
    m_screen = Screen::Bracket;
    m_data = matjson::Value();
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
void TourLayer::onNewCategory(CCObject* s) { std::string keep = m_in1 ? m_in1->getString() : ""; m_newCategory = Categories[std::clamp(s->getTag(), 0, 2)]; render(); if (m_in1) m_in1->setString(keep); }
void TourLayer::onNewGamemode(CCObject* s) { std::string keep = m_in1 ? m_in1->getString() : ""; m_newGamemode = Gamemodes[std::clamp(s->getTag(), 0, 7)]; render(); if (m_in1) m_in1->setString(keep); }
void TourLayer::onNewSize(CCObject* s) { std::string keep = m_in1 ? m_in1->getString() : ""; m_newSize = s->getTag(); render(); if (m_in1) m_in1->setString(keep); }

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

void TourLayer::onLogout(CCObject*) { setToken(""); m_tab = 3; refreshHome(); render(); }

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
    if (!m.isObject() || !num(m, "level_id")) return;
    auto search = GJSearchObject::create(SearchType::Search, std::to_string(num(m, "level_id")));
    CCDirector::sharedDirector()->pushScene(CCTransitionFade::create(.3f, LevelBrowserLayer::scene(search)));
}

} // namespace tour
