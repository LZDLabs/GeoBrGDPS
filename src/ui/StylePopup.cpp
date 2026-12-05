#include "StylePopup.hpp"
#include "GeoBRVisuals.hpp"
#include "ProgressionPopup.hpp"
#include "Toast.hpp"
#include "UIHelpers.hpp"
#include "../arrow/ArrowSkins.hpp"
#include "../models/JsonModelUtils.hpp"
#include "../profile/Cosmetics.hpp"
#include "../profile/CosmeticsService.hpp"
#include "../services/GeoPassService.hpp"

#include <algorithm>

using namespace geode::prelude;

namespace geobr {
namespace {

constexpr float W = 540.f, H = 310.f;
struct Tab { char const* label; char const* kind; };
// "anim" items are split: profile-open animations and name (text) animations ("name-...").
constexpr Tab Tabs[] = {
    {"Molduras", "frame"}, {"Cor do nome", "name_color"}, {"Acessorios", "name_acc"}, {"Decoracao", "name_deco"},
    {"Fontes", "font"}, {"Temas", "theme"}, {"Titulos", "title"}, {"Badges", "badge"},
    {"Abertura", "anim"}, {"Texto", "name_anim"}, {"Arrows", "arrow"}, {"Caixas", "crate"},
};
constexpr int TabCount = sizeof(Tabs) / sizeof(Tabs[0]);
constexpr int PerPage = 6;
char const* const Rarity[] = {"Comum", "Incomum", "Rara", "Epica", "Lendaria", "Mitica"};
ccColor3B rarityColor(int r) {
    static ccColor3B const c[] = {{190, 200, 215}, {110, 230, 120}, {90, 170, 255}, {200, 110, 255}, {255, 190, 60}, {255, 90, 120}};
    return c[std::clamp(r, 1, 6) - 1];
}
bool inTab(matjson::Value const& it, std::string const& tab) {
    auto kind = jsonutil::stringOr(it, "kind");
    bool text = kind == "anim" && jsonutil::stringOr(it, "style").starts_with("name-");
    if (tab == "name_anim") return text;
    if (tab == "anim") return kind == "anim" && !text;
    return kind == tab;
}

} // namespace

StylePopup* StylePopup::create(int tab) {
    auto p = new StylePopup;
    if (p->init(tab)) { p->autorelease(); return p; }
    delete p;
    return nullptr;
}

bool StylePopup::init(int tab) {
    if (!Popup::init(W, H)) return false;
    visual::fitPopup(m_mainLayer, {W, H});
    visual::stylePopup(m_mainLayer, m_bgSprite, {W, H}, {44, 30, 80});
    setTitle("Estilo", "goldFont.fnt", .7f, 15);
    setID("geobr-style");
    m_tab = std::clamp(tab, 0, TabCount - 1);
    m_status = ui::makeLabel("Carregando...", "chatFont.fnt", .4f, {190, 214, 240});
    m_status->setPosition({W / 2.f, 12.f});
    m_mainLayer->addChild(m_status, 10);
    render();
    WeakRef<StylePopup> weak = this;
    CosmeticsService::get()->refresh([weak](bool ok, std::string error) {
        if (auto self = weak.lock()) { self->setStatus(ok ? "" : error); self->render(); }
    });
    return true;
}

void StylePopup::setStatus(std::string const& text) {
    m_status->setString(text.c_str());
    m_status->limitLabelWidth(W - 40.f, .4f, .2f);
}

matjson::Value StylePopup::previewProfile() const {
    auto const& state = CosmeticsService::get()->state();
    auto p = state.get("profile") ? state.get("profile").unwrap() : GeoPassService::get()->state().get("profile").unwrapOr(matjson::Value::object());
    if (m_selected < 0 || m_selected >= static_cast<int>(m_items.size())) return p;
    auto const& it = m_items[m_selected];
    auto kind = jsonutil::stringOr(it, "kind"), st = jsonutil::stringOr(it, "style");
    if (kind == "frame") p["frame_slug"] = st;
    else if (kind == "name_color") p["name_color"] = st;
    else if (kind == "name_acc") p["name_acc"] = st;
    else if (kind == "name_deco") p["name_deco"] = st;
    else if (kind == "font") p["font_slug"] = st;
    else if (kind == "theme") p["theme_slug"] = st;
    else if (kind == "title") p["title_name"] = jsonutil::stringOr(it, "name");
    else if (kind == "anim" && st.starts_with("name-")) p["name_anim"] = st;
    else if (kind == "anim") p["anim_slug"] = st;
    else if (kind == "badge") {
        auto list = matjson::Value::array();
        if (auto b = p.get("badges"); b && b.unwrap().isArray()) for (auto const& v : b.unwrap().asArray().unwrap()) if (v != matjson::Value(st)) list.push(v);
        if (list.asArray().unwrap().size() < 5) list.push(st);
        p["badges"] = list;
    }
    return p;
}

void StylePopup::renderPreview(CCNode* parent, CCMenu* menu) {
    auto p = previewProfile();
    CCSize box{196.f, 176.f};
    CCPoint origin{16.f, 44.f};
    auto bg = visual::theme(box, jsonutil::stringOr(p, "theme_slug", "default"));
    bg->setPosition(origin);
    parent->addChild(bg);
    auto fr = style::frame(jsonutil::stringOr(p, "frame_slug"), box, 30.f);
    fr->setPosition(origin + box / 2);
    parent->addChild(fr, 3);
    auto avatar = visual::avatar(p, 34.f);
    avatar->setPosition(origin + CCPoint{box.width / 2.f, box.height - 36.f});
    parent->addChild(avatar, 2);
    auto name = style::name(p, jsonutil::stringOr(p, "display_name", "Jogador GeoBR"), .5f, box.width - 20.f);
    name->setPosition(origin + CCPoint{box.width / 2.f, box.height - 78.f});
    parent->addChild(name, 2);
    auto title = ui::makeLabel(fmt::format("{} | Nv. {}", jsonutil::stringOr(p, "title_name", "Sem titulo"), jsonutil::integerOr(p, "level", 1)),
        "bigFont.fnt", .26f, visual::palette(jsonutil::stringOr(p, "theme_slug", "default")).accent);
    title->setPosition(origin + CCPoint{box.width / 2.f, box.height - 100.f});
    title->limitLabelWidth(box.width - 20.f, .26f, .15f);
    parent->addChild(title, 2);
    auto badges = style::badges(p, 18.f);
    badges->setPosition(origin + CCPoint{box.width / 2.f, box.height - 122.f});
    parent->addChild(badges, 2);
    if (!jsonutil::stringOr(p, "anim_slug").empty()) {
        auto b = ui::makeTextButton("Ver animacao", 100, "GJ_button_04.png", this, menu_selector(StylePopup::onPlayAnim), .24f, 20);
        b->setPosition(origin + CCPoint{box.width / 2.f, 18.f});
        menu->addChild(b);
    }
}

void StylePopup::render() {
    if (m_view) m_view->removeFromParent();
    m_view = CCNode::create();
    m_mainLayer->addChild(m_view, 2);
    auto menu = CCMenu::create();
    menu->setPosition({0, 0});
    m_view->addChild(menu, 5);
    auto const& state = CosmeticsService::get()->state();

    if (jsonutil::boolOr(state, "staff") || jsonutil::boolOr(state, "owner")) {
        auto adm = ui::makeTextButton(jsonutil::boolOr(state, "unlocked") ? "ADM: tudo liberado" : "ADM", 110, "GJ_button_06.png", this, menu_selector(StylePopup::onAdmin), .24f, 20);
        adm->setPosition({70.f, H - 20.f});
        menu->addChild(adm);
    }
    if (auto token = CCSprite::create("geobr-token.png"_spr)) { token->setScale(18.f / token->getContentWidth()); token->setPosition({W - 92.f, H - 20.f}); m_view->addChild(token); }
    auto tokens = ui::makeLabel(ui::compactNumber(jsonutil::integerOr(state, "tokens")), "bigFont.fnt", .34f, ui::palette::TextGold);
    tokens->setAnchorPoint({0, .5f});
    tokens->setPosition({W - 80.f, H - 20.f});
    m_view->addChild(tokens);

    for (int i = 0; i < TabCount; ++i) {
        int row = i < 6 ? 0 : 1, col = row ? i - 6 : i;
        auto b = ui::makeTextButton(Tabs[i].label, 82, i == m_tab ? "GJ_button_01.png" : "GJ_button_04.png", this, menu_selector(StylePopup::onTab), .22f, 20);
        b->setTag(i);
        b->setPosition({50.f + col * 88.f, H - 48.f - row * 23.f});
        menu->addChild(b);
    }

    m_items.clear();
    auto kind = std::string(Tabs[m_tab].kind);
    if (auto items = state.get("items"); items && items.unwrap().isArray())
        for (auto const& it : items.unwrap().asArray().unwrap()) if (inTab(it, kind)) m_items.push_back(it);
    int pages = std::max(1, (static_cast<int>(m_items.size()) + PerPage - 1) / PerPage);
    m_page = std::clamp(m_page, 0, pages - 1);
    if (m_selected >= static_cast<int>(m_items.size())) m_selected = -1;

    renderPreview(m_view, menu);

    float gx = 232.f, gy = H - 96.f, cw = 100.f, ch = 78.f;
    if (m_items.empty()) {
        auto l = ui::makeLabel(state.contains("items") ? "Nada aqui ainda" : "Carregando itens...", "bigFont.fnt", .36f, {190, 214, 240});
        l->setPosition({gx + 150.f, H / 2.f});
        m_view->addChild(l);
    }
    for (int k = 0; k < PerPage; ++k) {
        int index = m_page * PerPage + k;
        if (index >= static_cast<int>(m_items.size())) break;
        auto const& it = m_items[index];
        bool owned = jsonutil::boolOr(it, "owned") && kind != "crate", equipped = jsonutil::boolOr(it, "equipped");
        auto cell = CCNode::create();
        cell->setContentSize({cw - 6.f, ch - 6.f});
        auto rarity = static_cast<int>(jsonutil::integerOr(it, "rarity", 1));
        auto panel = ui::makePanel(cell->getContentSize(), index == m_selected ? ccColor3B{70, 60, 120} : ccColor3B{24, 26, 52}, 250);
        panel->setPosition(cell->getContentSize() / 2);
        panel->setBorderColor(index == m_selected ? ccColor3B{255, 220, 120} : rarityColor(rarity));
        cell->addChild(panel);
        auto pv = style::preview(it, 38.f);
        pv->setPosition({cell->getContentWidth() / 2.f, ch - 32.f});
        cell->addChild(pv, 2);
        auto nm = ui::makeLabel(jsonutil::stringOr(it, "name"), "bigFont.fnt", .22f);
        nm->setPosition({cell->getContentWidth() / 2.f, 20.f});
        nm->limitLabelWidth(cw - 14.f, .22f, .12f);
        cell->addChild(nm, 2);
        auto acq = jsonutil::stringOr(it, "acquisition");
        std::string tag = equipped ? "Usando" : owned ? "Seu" : acq == "crate" ? "Caixas" : acq == "auto" ? "Jogando" : fmt::format("{} T", jsonutil::integerOr(it, "price"));
        auto tl = ui::makeLabel(tag, "chatFont.fnt", .4f, equipped ? ccColor3B{120, 255, 150} : owned ? ccColor3B{200, 230, 255} : rarityColor(rarity));
        tl->setPosition({cell->getContentWidth() / 2.f, 8.f});
        cell->addChild(tl, 2);
        auto button = CCMenuItemSpriteExtra::create(cell, this, menu_selector(StylePopup::onItem));
        button->setTag(index);
        button->setPosition({gx + (k % 3) * cw + cw / 2.f, gy - (k / 3) * ch - ch / 2.f + 10.f});
        menu->addChild(button);
    }
    for (int side = 0; side < 2 && pages > 1; ++side) {
        auto b = ui::makeTextButton(side ? ">" : "<", 34, "GJ_button_04.png", this, menu_selector(StylePopup::onPage), .3f, 22);
        b->setTag(side ? 1 : -1);
        b->setPosition({side ? W - 30.f : 238.f, 46.f});
        b->setEnabled(side ? m_page + 1 < pages : m_page > 0);
        menu->addChild(b);
    }
    if (pages > 1) {
        auto pl = ui::makeLabel(fmt::format("{} / {}", m_page + 1, pages), "bigFont.fnt", .26f, {190, 214, 240});
        pl->setPosition({W - 64.f, 46.f});
        m_view->addChild(pl);
    }

    if (m_selected >= 0) {
        auto const& it = m_items[m_selected];
        bool owned = jsonutil::boolOr(it, "owned") && kind != "crate", equipped = jsonutil::boolOr(it, "equipped");
        auto acq = jsonutil::stringOr(it, "acquisition");
        std::string text; char const* bg = "GJ_button_01.png"; bool enabled = !m_busy;
        if (kind == "crate" && acq != "shop") {
            text = jsonutil::boolOr(state, "prisma_enabled", true) ? "So por sorte: quase impossivel" : "Bloqueada pelo dono";
            bg = "GJ_button_04.png"; enabled = false;
        }
        else if (kind == "crate") text = fmt::format("Comprar: {} Tokens", jsonutil::integerOr(it, "price"));
        else if (equipped) { text = kind == "badge" ? "Tirar do perfil" : "Usando"; bg = "GJ_button_04.png"; enabled = enabled && kind == "badge"; }
        else if (owned) text = kind == "badge" ? "Mostrar no perfil" : "Equipar";
        else if (acq == "crate") { text = fmt::format("So em caixas ({})", Rarity[std::clamp<int>(jsonutil::integerOr(it, "rarity", 1), 1, 6) - 1]); bg = "GJ_button_04.png"; enabled = false; }
        else if (acq == "auto") { text = jsonutil::stringOr(it, "description"); bg = "GJ_button_04.png"; enabled = false; }
        else text = fmt::format("Comprar: {} Tokens", jsonutil::integerOr(it, "price"));
        auto b = ui::makeTextButton(text, 170, bg, this, menu_selector(StylePopup::onAction), .26f, 26);
        b->setPosition({gx + 108.f, 46.f});
        b->setEnabled(enabled);
        menu->addChild(b);
        if (equipped && kind != "badge" && kind != "title") {
            auto r = ui::makeTextButton("Tirar", 56, "GJ_button_06.png", this, menu_selector(StylePopup::onRemove), .26f, 26);
            r->setPosition({gx + 230.f, 46.f});
            menu->addChild(r);
        }
    }
    else if (kind == "crate") {
        auto b = ui::makeTextButton(fmt::format("Meus baus ({})", jsonutil::integerOr(state, "crates")), 150, "GJ_button_02.png", this, menu_selector(StylePopup::onCrates), .26f, 26);
        b->setPosition({gx + 108.f, 46.f});
        menu->addChild(b);
    }
    else {
        auto hint = ui::makeLabel("Toque num item para ver no seu perfil", "chatFont.fnt", .42f, {190, 214, 240});
        hint->setPosition({gx + 150.f, 46.f});
        m_view->addChild(hint);
    }
}

void StylePopup::done(bool ok, std::string const& error, std::string const& success) {
    m_busy = false;
    if (ok) { setStatus(success); if (!success.empty()) geobr::toast(success, NotificationIcon::Success, 2.5f); }
    else setStatus(error);
    render();
}

void StylePopup::onTab(CCObject* s) { m_tab = s->getTag(); m_page = 0; m_selected = -1; render(); }
void StylePopup::onPage(CCObject* s) { m_page += s->getTag(); render(); }
void StylePopup::onItem(CCObject* s) { m_selected = s->getTag(); render(); }

// Staff panel: unlock / lock everything for themselves, reset the style; the owner also locks the Caixa Prisma.
void StylePopup::onAdmin(CCObject*) {
    auto const& state = CosmeticsService::get()->state();
    bool staff = jsonutil::boolOr(state, "staff"), owner = jsonutil::boolOr(state, "owner"), unlocked = jsonutil::boolOr(state, "unlocked");
    bool prisma = jsonutil::boolOr(state, "prisma_enabled", true);
    WeakRef<StylePopup> weak = this;
    auto run = [weak](std::string action, std::string done) {
        auto self = weak.lock();
        if (!self || self->m_busy) return;
        self->m_busy = true;
        self->setStatus("Aplicando...");
        CosmeticsService::get()->admin(action, [weak, done](bool ok, std::string e) { if (auto self = weak.lock()) self->done(ok, e, done); });
    };
    std::string body = "<cy>Desbloquear tudo</c>: todos os itens ficam seus para testar (nada e gravado no inventario).\n"
        "<cy>Bloquear tudo</c>: volta ao que voce tem de verdade.\n<cr>Resetar</c>: estilo e titulo voltam ao padrao.";
    if (owner) body += fmt::format("\n\n<cp>Caixa Prisma</c>: {}", prisma ? "liberada" : "<cr>bloqueada</c>");
    createQuickPopup("ADM do Estilo", body, staff ? (unlocked ? "Bloquear tudo" : "Desbloquear tudo") : "Fechar", "Mais...",
        [run, staff, unlocked, owner, prisma](auto, bool more) {
            if (!more) { if (staff) run(unlocked ? "lock_all" : "unlock_all", unlocked ? "Itens bloqueados de novo" : "Tudo desbloqueado"); return; }
            createQuickPopup("ADM do Estilo", owner ? fmt::format("Resetar seu estilo ou {} a Caixa Prisma para todos?", prisma ? "<cr>bloquear</c>" : "<cg>liberar</c>")
                : std::string("Resetar seu estilo e titulo para o padrao?"), "Resetar estilo", owner ? (prisma ? "Bloquear Prisma" : "Liberar Prisma") : "Cancelar",
                [run, owner, prisma](auto, bool second) {
                    if (!second) run("reset", "Estilo resetado");
                    else if (owner) run(prisma ? "prisma_off" : "prisma_on", prisma ? "Caixa Prisma bloqueada" : "Caixa Prisma liberada");
                });
        });
}

void StylePopup::onCrates(CCObject*) { if (auto p = ProgressionPopup::create(1)) p->show(); }

void StylePopup::onPlayAnim(CCObject*) { style::playOpen(m_mainLayer, jsonutil::stringOr(previewProfile(), "anim_slug")); }

void StylePopup::onAction(CCObject*) {
    if (m_busy || m_selected < 0 || m_selected >= static_cast<int>(m_items.size())) return;
    auto it = m_items[m_selected];
    auto kind = jsonutil::stringOr(it, "kind"), id = jsonutil::stringOr(it, "id");
    bool owned = jsonutil::boolOr(it, "owned") && kind != "crate";
    WeakRef<StylePopup> weak = this;
    if (owned) {
        m_busy = true;
        setStatus("Equipando...");
        if (kind == "arrow") {
            arrow::ArrowSettings::equip(std::atoi(jsonutil::stringOr(it, "style").c_str()));
            CosmeticsService::get()->refresh([weak](bool ok, std::string e) { if (auto self = weak.lock()) self->done(ok, e, "Arrow equipado!"); });
            return;
        }
        CosmeticsService::get()->equip(id, [weak, kind](bool ok, std::string e) {
            if (auto self = weak.lock()) self->done(ok, e, kind == "badge" ? "Badges do perfil atualizadas" : "Equipado no seu perfil!");
        });
        return;
    }
    auto price = jsonutil::integerOr(it, "price"), balance = jsonutil::integerOr(CosmeticsService::get()->state(), "tokens");
    if (price > balance) {
        createQuickPopup("Tokens insuficientes", fmt::format("Faltam <cy>{}</c> Tokens.\nFaca as <cg>missoes</c> do Passe e resgate o bonus diario.", price - balance), "OK", nullptr, [](auto, bool) {});
        return;
    }
    createQuickPopup("Comprar", fmt::format("<cy>{}</c>\nPreco: <cy>{} Tokens</c>\nSaldo depois: <cg>{}</c>", jsonutil::stringOr(it, "name"), price, balance - price),
        "Cancelar", "Comprar", [weak, it, kind](auto, bool yes) {
            auto self = weak.lock();
            if (!yes || !self || self->m_busy) return;
            self->m_busy = true;
            self->setStatus("Comprando...");
            CosmeticsService::get()->buy(it, [weak, kind](bool ok, std::string e) {
                if (auto self = weak.lock()) self->done(ok, e, kind == "crate" ? "Caixa comprada! Abra em Meus baus" : "Comprado! Toque em Equipar");
            });
        });
}

void StylePopup::onRemove(CCObject*) {
    if (m_busy || m_selected < 0) return;
    auto kind = jsonutil::stringOr(m_items[m_selected], "kind");
    m_busy = true;
    WeakRef<StylePopup> weak = this;
    if (kind == "arrow") arrow::ArrowSettings::equip(1);
    if (kind == "anim" && jsonutil::stringOr(m_items[m_selected], "style").starts_with("name-")) kind = "name_anim";
    CosmeticsService::get()->unequip(kind, [weak](bool ok, std::string e) { if (auto self = weak.lock()) self->done(ok, e, "Removido do perfil"); });
}

} // namespace geobr
