// Owner tool: build the next GeoPass season. "Gerar previa" drafts it on the
// server (balanced XP), each tier's prize can then be changed visually
// (Tokens, Orbs, Caixa 1-6 with an extra crate, Skip or a random skin) and
// "Agendar passe" publishes it after the current season.
#include "SeasonBuilderPopup.hpp"
#include "GeoBRVisuals.hpp"
#include "Toast.hpp"
#include "UIHelpers.hpp"
#include "../models/JsonModelUtils.hpp"
#include "../services/GeoPassService.hpp"

#include <algorithm>
#include <charconv>

using namespace geode::prelude;

namespace geobr {
namespace {
constexpr float W = 520.f, H = 300.f;
char const* const Kinds[] = {"tokens", "orbs", "crate", "quest_skip", "skin"};
char const* const KindNames[] = {"Tokens", "Orbs", "Caixa", "Skip", "Skin"};
char const* const Rarity[] = {"Comum", "Incomum", "Rara", "Epica", "Lendaria", "Mitica"};

class RewardEditPopup final : public geode::Popup {
public:
    using Done = std::function<void(matjson::Value)>;
    static RewardEditPopup* create(matjson::Value reward, Done done) {
        auto p = new RewardEditPopup;
        if (p->init(std::move(reward), std::move(done))) { p->autorelease(); return p; }
        delete p;
        return nullptr;
    }
private:
    matjson::Value m_r;
    Done m_done;
    CCNode* m_view = nullptr;
    bool init(matjson::Value reward, Done done) {
        if (!Popup::init(380.f, 220.f)) return false;
        visual::fitPopup(m_mainLayer, {380.f, 220.f});
        visual::stylePopup(m_mainLayer, m_bgSprite, {380.f, 220.f}, {40, 34, 84});
        m_r = std::move(reward);
        m_done = std::move(done);
        setTitle(fmt::format("Etapa {}", jsonutil::integerOr(m_r, "tier")), "goldFont.fnt", .65f, 14);
        render();
        return true;
    }
    void render() {
        if (m_view) m_view->removeFromParent();
        m_view = CCNode::create();
        m_mainLayer->addChild(m_view, 3);
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_view->addChild(menu);
        auto kind = jsonutil::stringOr(m_r, "kind", "tokens");
        for (int i = 0; i < 5; ++i) {
            auto b = ui::makeTextButton(KindNames[i], 66, kind == Kinds[i] ? "GJ_button_01.png" : "GJ_button_04.png", this, menu_selector(RewardEditPopup::onKind), .26f, 22);
            b->setTag(i);
            b->setPosition({50.f + i * 70.f, 170.f});
            menu->addChild(b);
        }
        auto icon = visual::rewardIcon(m_r, 40);
        icon->setPosition({190.f, 125.f});
        m_view->addChild(icon);
        auto label = ui::makeLabel(GeoPassService::rewardLabel(m_r), "bigFont.fnt", .32f);
        label->limitLabelWidth(340.f, .32f, .18f);
        label->setPosition({190.f, 96.f});
        m_view->addChild(label);
        if (kind == "crate") {
            int rarity = static_cast<int>(jsonutil::integerOr(m_r, "crate_rarity", 1));
            for (int i = 0; i < 6; ++i) {
                auto b = ui::makeTextButton(Rarity[i], 56, rarity == i + 1 ? "GJ_button_01.png" : "GJ_button_04.png", this, menu_selector(RewardEditPopup::onRarity), .2f, 20);
                b->setTag(i + 1);
                b->setPosition({40.f + i * 60.f, 68.f});
                menu->addChild(b);
            }
            auto bonus = jsonutil::integerOr(m_r, "bonus_crate");
            auto bb = ui::makeTextButton(bonus ? fmt::format("+ Caixa extra: {}", Rarity[std::clamp<int>(bonus, 1, 6) - 1]) : std::string("+ Caixa extra: nao"), 170,
                "GJ_button_02.png", this, menu_selector(RewardEditPopup::onBonus), .24f, 20);
            bb->setPosition({190.f, 44.f});
            menu->addChild(bb);
        }
        else if (kind != "skin") {
            int step = kind == "orbs" ? 50 : kind == "tokens" ? 5 : 1;
            for (int i = 0; i < 4; ++i) {
                int delta = (i < 2 ? -1 : 1) * (i % 3 == 0 ? step * 10 : step);
                auto b = ui::makeTextButton(fmt::format("{}{}", delta > 0 ? "+" : "", delta), 54, "GJ_button_04.png", this, menu_selector(RewardEditPopup::onAmount), .24f, 22);
                b->setTag(delta);
                b->setPosition({70.f + i * 80.f, 62.f});
                menu->addChild(b);
            }
        }
        else {
            auto hint = ui::makeLabel("Uma skin sorteada ao salvar", "chatFont.fnt", .5f, {190, 214, 240});
            hint->setPosition({190.f, 62.f});
            m_view->addChild(hint);
        }
        auto save = ui::makeTextButton("Salvar", 100, "GJ_button_01.png", this, menu_selector(RewardEditPopup::onSave), .3f, 26);
        save->setPosition({190.f, 18.f});
        menu->addChild(save);
    }
    void onKind(CCObject* s) {
        auto kind = std::string(Kinds[std::clamp(s->getTag(), 0, 4)]);
        auto tier = m_r["tier"];
        m_r = matjson::makeObject({{"tier", tier}, {"kind", kind}, {"amount", kind == "orbs" ? 300 : kind == "tokens" ? 40 : 1}, {"crate_rarity", 3}});
        render();
    }
    void onRarity(CCObject* s) { m_r["crate_rarity"] = s->getTag(); render(); }
    void onBonus(CCObject*) { m_r["bonus_crate"] = (jsonutil::integerOr(m_r, "bonus_crate") + 1) % 7; render(); }
    void onAmount(CCObject* s) { m_r["amount"] = std::clamp<int64_t>(jsonutil::integerOr(m_r, "amount", 1) + s->getTag(), 1, 100000); render(); }
    void onSave(CCObject*) { if (m_done) m_done(m_r); onClose(nullptr); }
};
} // namespace

SeasonBuilderPopup* SeasonBuilderPopup::create() {
    auto p = new SeasonBuilderPopup;
    if (p->init()) { p->autorelease(); return p; }
    delete p;
    return nullptr;
}

bool SeasonBuilderPopup::init() {
    if (!Popup::init(W, H)) return false;
    visual::fitPopup(m_mainLayer, {W, H});
    visual::stylePopup(m_mainLayer, m_bgSprite, {W, H}, {34, 40, 82});
    setTitle("Criar passe", "goldFont.fnt", .7f, 15);
    m_name = TextInput::create(470, "Nome da proxima temporada", "chatFont.fnt");
    m_name->setMaxCharCount(60);
    m_name->setString("Expedicao GeoBR");
    m_name->setPosition({260, 252});
    m_mainLayer->addChild(m_name);
    char const* names[] = {"Dias", "Etapas", "Missoes", "XP/etapa"};
    char const* defaults[] = {"30", "40", "40", "100"};
    for (int i = 0; i < 4; ++i) {
        float x = 75.f + 123 * i;
        auto l = ui::makeLabel(names[i], "bigFont.fnt", .26f, {206, 225, 255});
        l->setPosition({x, 226});
        m_mainLayer->addChild(l);
        m_numbers[i] = TextInput::create(100, names[i], "chatFont.fnt");
        m_numbers[i]->setCommonFilter(CommonFilter::Uint);
        m_numbers[i]->setString(defaults[i]);
        m_numbers[i]->setPosition({x, 204});
        m_mainLayer->addChild(m_numbers[i]);
    }
    auto bg = ui::makePanel({478, 124}, {18, 26, 52}, 250);
    bg->setPosition({260, 119});
    m_mainLayer->addChild(bg);
    m_preview = ui::makeScroll({470, 118}, true, true);
    m_preview->setPosition({25, 60});
    m_preview->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(3));
    m_mainLayer->addChild(m_preview, 2);
    auto menu = CCMenu::create();
    menu->setPosition({0, 0});
    m_mainLayer->addChild(menu, 5);
    auto generate = ui::makeTextButton("Gerar previa", 194, "GJ_button_04.png", this, menu_selector(SeasonBuilderPopup::onGenerate), .35f, 28);
    generate->setPosition({142, 29});
    menu->addChild(generate);
    auto publish = ui::makeTextButton("Agendar passe", 194, "GJ_button_01.png", this, menu_selector(SeasonBuilderPopup::onPublish), .35f, 28);
    publish->setPosition({378, 29});
    menu->addChild(publish);
    m_status = ui::makeLabel("Gere a previa e toque num premio para trocar.", "chatFont.fnt", .4f, {183, 231, 223});
    m_status->setPosition({260, 51});
    m_mainLayer->addChild(m_status, 5);
    return true;
}

void SeasonBuilderPopup::onGenerate(CCObject*) {
    if (m_busy) return;
    auto cfg = matjson::makeObject({{"name", std::string(m_name->getString())}});
    char const* keys[] = {"days", "tiers", "quests", "xp_per_tier"};
    for (int i = 0; i < 4; ++i) {
        auto s = m_numbers[i]->getString();
        int n = 0;
        auto r = std::from_chars(s.data(), s.data() + s.size(), n);
        if (r.ec != std::errc{} || r.ptr != s.data() + s.size()) { m_status->setString("Preencha todos os numeros."); return; }
        cfg[keys[i]] = n;
    }
    m_busy = true;
    m_status->setString("Gerando previa...");
    m_request.rpc("geobr_season_builder", matjson::makeObject({{"p_action", "generate"}, {"p_payload", cfg}}), [this](auto r) {
        m_busy = false;
        if (!r.success) { m_status->setString(r.error.c_str()); m_status->limitLabelWidth(470, .4f, .2f); return; }
        m_draft = r.value;
        m_status->setString("Toque em Trocar para mudar o premio de uma etapa.");
        render();
    });
}

void SeasonBuilderPopup::render() {
    ui::clearScroll(m_preview);
    auto c = m_draft.get("config");
    if (!c) return;
    auto const& cfg = c.unwrap();
    int64_t questXp = 0, quests = 0;
    if (auto q = cfg.get("quests"); q && q.unwrap().isArray()) for (auto const& x : q.unwrap().asArray().unwrap()) { questXp += jsonutil::integerOr(x, "xp"); ++quests; }
    auto rewards = cfg.get("rewards");
    int64_t tiers = rewards && rewards.unwrap().isArray() ? static_cast<int64_t>(rewards.unwrap().asArray().unwrap().size()) : 0;
    auto per = jsonutil::integerOr(cfg, "xp_per_tier", 100);
    auto info = ui::makeLabel(fmt::format("{} etapas | {} missoes | missoes dao {}% do XP | {} ate {}", tiers, quests, tiers ? questXp * 100 / std::max<int64_t>(1, tiers * per) : 0,
        ui::slice(jsonutil::stringOr(cfg, "starts_at"), 0, 10), ui::slice(jsonutil::stringOr(cfg, "ends_at"), 0, 10)), "chatFont.fnt", .42f, {255, 226, 140});
    info->limitLabelWidth(460, .42f, .25f);
    auto infoRow = CCNode::create();
    infoRow->setContentSize({464, 18});
    infoRow->setAnchorPoint({.5f, .5f});
    info->setPosition({232, 9});
    infoRow->addChild(info);
    m_preview->m_contentLayer->addChild(infoRow);
    if (rewards && rewards.unwrap().isArray()) {
        for (auto const& r : rewards.unwrap().asArray().unwrap()) {
            auto tier = jsonutil::integerOr(r, "tier");
            auto row = CCNode::create();
            row->setContentSize({464, 24});
            row->setAnchorPoint({.5f, .5f});
            auto text = GeoPassService::rewardLabel(r);
            if (auto bonus = jsonutil::integerOr(r, "bonus_crate"); bonus > 0) text += " + caixa extra";
            auto l = ui::makeLabel(fmt::format("Etapa {}:  {}", tier, text), "bigFont.fnt", .26f);
            l->setAnchorPoint({0, .5f});
            l->limitLabelWidth(360, .26f, .15f);
            l->setPosition({8, 12});
            row->addChild(l);
            auto menu = CCMenu::create();
            menu->setPosition({0, 0});
            auto b = ui::makeTextButton("Trocar", 70, "GJ_button_02.png", this, menu_selector(SeasonBuilderPopup::onEditReward), .24f, 20);
            b->setTag(static_cast<int>(tier));
            b->setPosition({420, 12});
            menu->addChild(b);
            row->addChild(menu);
            m_preview->m_contentLayer->addChild(row);
        }
    }
    m_preview->m_contentLayer->updateLayout();
    m_preview->scrollToTop();
}

void SeasonBuilderPopup::onEditReward(CCObject* s) {
    int tier = s->getTag();
    auto c = m_draft.get("config");
    if (!c || m_busy) return;
    auto rewards = c.unwrap().get("rewards");
    if (!rewards || !rewards.unwrap().isArray() || tier < 1 || tier > static_cast<int>(rewards.unwrap().asArray().unwrap().size())) return;
    auto current = rewards.unwrap().asArray().unwrap()[tier - 1];
    WeakRef<SeasonBuilderPopup> weak = this;
    if (auto p = RewardEditPopup::create(current, [weak](matjson::Value r) {
        auto self = weak.lock();
        if (!self) return;
        self->m_busy = true;
        self->m_status->setString("Salvando premio...");
        auto body = matjson::makeObject({{"id", self->m_draft["id"]}, {"rewards", matjson::Value::array()}});
        body["rewards"].push(r);
        self->m_request.rpc("geobr_season_builder", matjson::makeObject({{"p_action", "update"}, {"p_payload", body}}), [weak](auto res) {
            auto self = weak.lock();
            if (!self) return;
            self->m_busy = false;
            if (!res.success) { self->m_status->setString(res.error.c_str()); self->m_status->limitLabelWidth(470, .4f, .2f); return; }
            self->m_draft = res.value;
            self->m_status->setString("Premio trocado.");
            self->render();
        });
    })) p->show();
}

void SeasonBuilderPopup::onPublish(CCObject*) {
    if (m_busy || !m_draft.contains("id")) { m_status->setString("Gere uma previa primeiro."); return; }
    createQuickPopup("Agendar passe", "O passe comeca quando a temporada atual terminar. Publicar agora?", "Cancelar", "Publicar", [this](auto, bool yes) {
        if (!yes) return;
        m_busy = true;
        m_status->setString("Publicando...");
        m_request.rpc("geobr_season_builder", matjson::makeObject({{"p_action", "publish"}, {"p_payload", matjson::makeObject({{"id", m_draft["id"]}})}}), [this](auto r) {
            m_busy = false;
            m_status->setString(r.success ? "Passe agendado!" : r.error.c_str());
            m_status->limitLabelWidth(470, .4f, .2f);
            if (r.success) geobr::toast("Passe agendado!", NotificationIcon::Success, 3.f);
        });
    });
}

} // namespace geobr
