#include "MissionsPopup.hpp"
#include "GeoBRVisuals.hpp"
#include "Toast.hpp"
#include "UIHelpers.hpp"
#include "../models/JsonModelUtils.hpp"
#include "../services/GeoPassService.hpp"

#include <algorithm>

using namespace geode::prelude;

namespace geobr {
namespace {
constexpr float W = 460.f, H = 290.f;
int const StreakTokens[] = {20, 30, 40, 50, 70, 90};

std::string rewardText(matjson::Value const& r) {
    if (r.isNumber()) return fmt::format("+{} Tokens", r.asInt().unwrapOr(0));
    if (!r.isObject()) return "";
    std::string out;
    auto add = [&](char const* key, char const* name) {
        auto v = jsonutil::integerOr(r, key);
        if (v > 0) out += fmt::format("{}+{} {}", out.empty() ? "" : "  ", v, name);
    };
    add("tokens", "Tokens"); add("xp", "XP"); add("orbs", "Orbs");
    if (out.empty()) out = GeoPassService::rewardLabel(r);
    return out;
}
} // namespace

MissionsPopup* MissionsPopup::create() {
    auto p = new MissionsPopup;
    if (p->init()) { p->autorelease(); return p; }
    delete p;
    return nullptr;
}

bool MissionsPopup::init() {
    if (!Popup::init(W, H)) return false;
    visual::fitPopup(m_mainLayer, {W, H});
    visual::stylePopup(m_mainLayer, m_bgSprite, {W, H}, {30, 52, 78});
    setTitle("Missoes", "goldFont.fnt", .75f, 16);
    setID("geobr-missions");
    m_status = ui::makeLabel("Carregando...", "chatFont.fnt", .42f, {190, 214, 240});
    m_status->setPosition({W / 2.f, 12.f});
    m_mainLayer->addChild(m_status, 10);
    load();
    return true;
}

void MissionsPopup::load() {
    WeakRef<MissionsPopup> weak = this;
    m_request.rpc("geobr_missions_state", matjson::Value::object(), [weak](ApiJsonResult r) {
        if (auto self = weak.lock()) self->apply(std::move(r), "");
    });
}

void MissionsPopup::apply(ApiJsonResult r, std::string const& success) {
    m_busy = false;
    if (r.success && r.value.isObject()) {
        if (r.value.contains("daily")) m_state = r.value;
        else if (auto inner = r.value.get("missions"); inner && inner.unwrap().isObject()) m_state = inner.unwrap();
        m_status->setString(success.c_str());
        if (!success.empty()) geobr::toast(success, NotificationIcon::Success, 2.5f);
        if (!m_state.contains("daily")) load();
    }
    else m_status->setString(r.error.empty() ? "Sem conexao" : r.error.c_str());
    m_status->limitLabelWidth(W - 30.f, .42f, .2f);
    render();
}

void MissionsPopup::render() {
    if (m_view) m_view->removeFromParent();
    m_view = CCNode::create();
    m_mainLayer->addChild(m_view, 2);
    auto menu = CCMenu::create();
    menu->setPosition({0, 0});
    m_view->addChild(menu, 5);
    if (!m_state.isObject() || !m_state.contains("daily")) return;

    // 7-day login bonus.
    int streak = static_cast<int>(jsonutil::integerOr(m_state, "streak"));
    bool claimed = jsonutil::boolOr(m_state, "streak_claimed_today");
    int today = claimed ? streak : streak % 7 + 1;
    auto strip = ui::makePanel({W - 30.f, 62.f}, {22, 36, 58}, 250);
    strip->setPosition({W / 2.f, H - 66.f});
    m_view->addChild(strip);
    auto st = ui::makeLabel("Bonus diario", "bigFont.fnt", .3f, ui::palette::TextGold);
    st->setAnchorPoint({0, .5f});
    st->setPosition({26.f, H - 44.f});
    m_view->addChild(st);
    for (int d = 1; d <= 7; ++d) {
        float x = 44.f + (d - 1) * 46.f, y = H - 72.f;
        bool done = d < today || (d == today && claimed), now = d == today && !claimed;
        auto box = ui::makePanel({40.f, 34.f}, done ? ccColor3B{40, 110, 70} : now ? ccColor3B{120, 90, 30} : ccColor3B{34, 42, 66}, 255);
        if (now) box->setBorderColor({255, 220, 110});
        box->setPosition({x, y});
        m_view->addChild(box);
        auto top = ui::makeLabel(fmt::format("Dia {}", d), "bigFont.fnt", .2f);
        top->setPosition({x, y + 9.f});
        m_view->addChild(top, 2);
        auto what = ui::makeLabel(d == 7 ? "Caixa" : fmt::format("{} T", StreakTokens[d - 1]), "bigFont.fnt", .22f, d == 7 ? ccColor3B{150, 200, 255} : ui::palette::TextGold);
        what->setPosition({x, y - 5.f});
        m_view->addChild(what, 2);
    }
    auto sb = ui::makeTextButton(claimed ? "Volte amanha" : "Resgatar", 96, claimed ? "GJ_button_04.png" : "GJ_button_01.png", this, menu_selector(MissionsPopup::onStreak), .28f, 26);
    sb->setPosition({W - 70.f, H - 72.f});
    sb->setEnabled(!claimed && !m_busy);
    menu->addChild(sb);

    // Daily and weekly missions.
    float y = H - 118.f;
    int tag = 0;
    for (auto period : {"daily", "weekly"}) {
        auto head = ui::makeLabel(std::string(period) == "daily" ? "Hoje" : "Semana", "goldFont.fnt", .5f);
        head->setAnchorPoint({0, .5f});
        head->setPosition({22.f, y});
        m_view->addChild(head);
        y -= 20.f;
        auto list = m_state.get(period);
        if (!list || !list.unwrap().isArray()) continue;
        for (auto const& m : list.unwrap().asArray().unwrap()) {
            auto goal = std::max<int64_t>(1, jsonutil::integerOr(m, "goal")), progress = std::min(goal, jsonutil::integerOr(m, "progress"));
            bool got = jsonutil::boolOr(m, "claimed"), ready = progress >= goal && !got;
            auto row = ui::makePanel({W - 30.f, 30.f}, ready ? ccColor3B{40, 84, 60} : ccColor3B{26, 32, 52}, 250);
            row->setPosition({W / 2.f, y});
            m_view->addChild(row);
            auto t = ui::makeLabel(jsonutil::stringOr(m, "title"), "bigFont.fnt", .26f);
            t->setAnchorPoint({0, .5f});
            t->limitLabelWidth(220.f, .26f, .15f);
            t->setPosition({26.f, y + 6.f});
            m_view->addChild(t, 2);
            auto bar = visual::bar({150.f, 5.f}, float(progress) / float(goal), ready || got ? ccColor3B{110, 230, 140} : ccColor3B{90, 170, 255});
            bar->setPosition({26.f, y - 9.f});
            m_view->addChild(bar, 2);
            auto pr = ui::makeLabel(fmt::format("{}/{}   {}", progress, goal, rewardText(m.get("reward").unwrapOr(matjson::Value()))), "chatFont.fnt", .36f, {190, 214, 240});
            pr->setAnchorPoint({0, .5f});
            pr->setPosition({184.f, y - 8.f});
            m_view->addChild(pr, 2);
            auto b = ui::makeTextButton(got ? "Feito" : ready ? "Resgatar" : "...", 72, ready ? "GJ_button_01.png" : "GJ_button_04.png", this, menu_selector(MissionsPopup::onClaim), .26f, 22);
            b->setPosition({W - 58.f, y});
            b->setEnabled(ready && !m_busy);
            b->setTag(tag);
            b->setID(fmt::format("{}:{}", period, jsonutil::integerOr(m, "slot")));
            menu->addChild(b);
            ++tag;
            y -= 34.f;
        }
        y -= 4.f;
    }
}

void MissionsPopup::onClaim(CCObject* s) {
    if (m_busy) return;
    auto id = static_cast<CCNode*>(s)->getID();
    auto at = id.find(':');
    if (at == std::string::npos) return;
    auto period = id.substr(0, at);
    int slot = std::atoi(id.c_str() + at + 1);
    std::string key;
    if (auto list = m_state.get(period); list && list.unwrap().isArray())
        for (auto const& m : list.unwrap().asArray().unwrap()) if (jsonutil::integerOr(m, "slot") == slot) key = jsonutil::stringOr(m, "period");
    m_busy = true;
    render();
    WeakRef<MissionsPopup> weak = this;
    m_request.rpc("geobr_mission_claim", matjson::makeObject({{"p_period", key}, {"p_slot", slot}}), [weak](ApiJsonResult r) {
        if (auto self = weak.lock()) self->apply(std::move(r), "Missao resgatada!");
    });
}

void MissionsPopup::onStreak(CCObject*) {
    if (m_busy) return;
    m_busy = true;
    render();
    WeakRef<MissionsPopup> weak = this;
    m_request.rpc("geobr_streak_claim", matjson::Value::object(), [weak](ApiJsonResult r) {
        if (auto self = weak.lock()) self->apply(std::move(r), "Bonus diario resgatado!");
    });
}

void MissionsPopup::remindOnce() {
    static bool done = false;
    static CloudRequest request;
    if (done) return;
    done = true;
    request.rpc("geobr_missions_state", matjson::Value::object(), [](ApiJsonResult r) {
        if (!r.success || !r.value.isObject()) return;
        bool bonus = !jsonutil::boolOr(r.value, "streak_claimed_today", true);
        int ready = 0;
        for (auto period : {"daily", "weekly"})
            if (auto list = r.value.get(period); list && list.unwrap().isArray())
                for (auto const& m : list.unwrap().asArray().unwrap())
                    if (!jsonutil::boolOr(m, "claimed") && jsonutil::integerOr(m, "progress") >= std::max<int64_t>(1, jsonutil::integerOr(m, "goal"))) ++ready;
        if (bonus || ready) geobr::toast("GeoBR", bonus ? "Seu bonus diario esta esperando em Missoes!" : fmt::format("{} missao(oes) pronta(s) para resgatar em Missoes.", ready),
            NotificationIcon::Info, 4.f);
    });
}

} // namespace geobr
