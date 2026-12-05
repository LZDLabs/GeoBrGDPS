// Visual Map Pack / Gauntlet editors for the GDPS admin panel (owners and
// staff with packs.manage): difficulty buttons instead of numbers, any number
// of levels (packs up to 20, the server limit; gauntlets 5), steppers and colours.
#include "GdpsPackEditor.hpp"
#include "GeoBRVisuals.hpp"
#include "Toast.hpp"
#include "UIHelpers.hpp"
#include "../models/JsonModelUtils.hpp"

#include <Geode/ui/TextInput.hpp>
#include <algorithm>
#include <sstream>

using namespace geode::prelude;

namespace geobr {
namespace {
constexpr float W = 460.f, H = 300.f;
struct Diff { char const* name; int value; ccColor3B color; };
// GD's map pack scale: 0 Auto, 1-5 Easy..Insane, 7 Easy / 8 Medium / 6 Hard / 9 Insane / 10 Extreme Demon.
constexpr Diff Diffs[] = {
    {"Auto", 0, {255, 200, 90}}, {"Easy", 1, {90, 200, 255}}, {"Normal", 2, {90, 230, 120}}, {"Hard", 3, {255, 210, 70}},
    {"Harder", 4, {255, 120, 70}}, {"Insane", 5, {255, 90, 200}}, {"Easy D", 7, {200, 150, 255}}, {"Medium D", 8, {255, 150, 90}},
    {"Hard D", 6, {255, 80, 80}}, {"Insane D", 9, {255, 60, 140}}, {"Extreme D", 10, {255, 40, 40}},
};
char const* const Colors[] = {"#ffffff", "#ffd54a", "#4ad6ff", "#7cff6b", "#ff6b6b", "#c27bff", "#ff9a3c"};
char const* const GauntletNames[] = {"", "Fire", "Ice", "Poison", "Shadow", "Lava", "Bonus", "Chaos", "Demon", "Time", "Crystal", "Magic", "Spike", "Monster", "Doom", "Death"};

std::vector<std::string> ids(std::string const& text) {
    std::vector<std::string> out;
    std::stringstream ss(text);
    std::string part;
    while (std::getline(ss, part, ',')) if (!part.empty() && std::ranges::all_of(part, ::isdigit)) out.push_back(part);
    return out;
}
ccColor3B hexColor(std::string const& h) {
    if (h.size() != 7) return {255, 255, 255};
    auto n = std::strtoul(h.c_str() + 1, nullptr, 16);
    return {static_cast<GLubyte>(n >> 16), static_cast<GLubyte>((n >> 8) & 255), static_cast<GLubyte>(n & 255)};
}
} // namespace

GdpsPackEditor* GdpsPackEditor::create(matjson::Value item, bool gauntlet, Save save) {
    auto p = new GdpsPackEditor;
    if (p->init(std::move(item), gauntlet, std::move(save))) { p->autorelease(); return p; }
    delete p;
    return nullptr;
}

bool GdpsPackEditor::init(matjson::Value item, bool gauntlet, Save save) {
    if (!Popup::init(W, H)) return false;
    visual::fitPopup(m_mainLayer, {W, H});
    visual::stylePopup(m_mainLayer, m_bgSprite, {W, H}, {36, 44, 78});
    m_gauntlet = gauntlet;
    m_save = std::move(save);
    m_id = static_cast<int>(jsonutil::integerOr(item, "id"));
    m_levels = ids(jsonutil::stringOr(item, "level_ids"));
    m_stars = static_cast<int>(jsonutil::integerOr(item, "stars"));
    m_coins = static_cast<int>(jsonutil::integerOr(item, "coins"));
    m_difficulty = static_cast<int>(jsonutil::integerOr(item, "difficulty"));
    m_color = jsonutil::stringOr(item, "text_color", "#ffffff");
    m_type = gauntlet ? std::max(1, m_id) : 0;
    setTitle(gauntlet ? (m_id ? fmt::format("Gauntlet {}", m_id) : std::string("Nova Gauntlet")) : (m_id ? fmt::format("Map Pack #{}", m_id) : std::string("Novo Map Pack")),
        "goldFont.fnt", .65f, 15);
    if (!gauntlet) {
        m_name = TextInput::create(200, "Nome do pack", "bigFont.fnt");
        m_name->setString(jsonutil::stringOr(item, "name"));
        m_name->setMaxCharCount(40);
        m_name->setPosition({120.f, H - 48.f});
        m_mainLayer->addChild(m_name, 5);
    }
    m_levelInput = TextInput::create(110, "ID do level", "bigFont.fnt");
    m_levelInput->setCommonFilter(CommonFilter::Uint);
    m_levelInput->setMaxCharCount(10);
    m_levelInput->setPosition({gauntlet ? 120.f : 300.f, H - 48.f});
    m_mainLayer->addChild(m_levelInput, 5);
    render();
    return true;
}

void GdpsPackEditor::render() {
    if (m_view) m_view->removeFromParent();
    m_view = CCNode::create();
    m_mainLayer->addChild(m_view, 3);
    auto menu = CCMenu::create();
    menu->setPosition({0, 0});
    m_view->addChild(menu, 5);
    size_t limit = m_gauntlet ? 5 : 20;
    auto add = ui::makeTextButton("+ Adicionar", 90, "GJ_button_01.png", this, menu_selector(GdpsPackEditor::onAddLevel), .26f, 24);
    add->setPosition({(m_gauntlet ? 120.f : 300.f) + 108.f, H - 48.f});
    add->setEnabled(m_levels.size() < limit);
    menu->addChild(add);

    // Levels: chips with a remove button, in order.
    auto head = ui::makeLabel(fmt::format("Levels ({}/{}) - toque para remover", m_levels.size(), limit), "bigFont.fnt", .26f, {190, 214, 240});
    head->setAnchorPoint({0, .5f});
    head->setPosition({20.f, H - 76.f});
    m_view->addChild(head);
    for (size_t i = 0; i < m_levels.size(); ++i) {
        auto b = ui::makeTextButton(fmt::format("{}. {}  x", i + 1, m_levels[i]), 82, "GJ_button_04.png", this, menu_selector(GdpsPackEditor::onRemoveLevel), .22f, 20);
        b->setTag(static_cast<int>(i));
        b->setPosition({62.f + (i % 5) * 86.f, H - 98.f - (i / 5) * 23.f});
        menu->addChild(b);
    }

    float y = m_gauntlet ? 120.f : 108.f;
    if (m_gauntlet) {
        auto l = ui::makeLabel("Tipo da Gauntlet", "goldFont.fnt", .5f);
        l->setPosition({W / 2.f, y + 34.f});
        m_view->addChild(l);
        for (int side = 0; side < 2; ++side) {
            auto b = ui::makeTextButton(side ? ">" : "<", 34, "GJ_button_04.png", this, menu_selector(GdpsPackEditor::onType), .32f, 26);
            b->setTag(side ? 1 : -1);
            b->setPosition({W / 2.f + (side ? 110.f : -110.f), y});
            menu->addChild(b);
        }
        auto name = ui::makeLabel(fmt::format("{} ({})", m_type >= 1 && m_type <= 15 ? GauntletNames[m_type] : "Tema do GD", m_type), "bigFont.fnt", .5f, {255, 220, 120});
        name->setPosition({W / 2.f, y});
        m_view->addChild(name);
    }
    else {
        // Difficulty buttons (two rows) and the stars / coins steppers.
        auto dl = ui::makeLabel("Dificuldade", "goldFont.fnt", .45f);
        dl->setAnchorPoint({0, .5f});
        dl->setPosition({20.f, y + 26.f});
        m_view->addChild(dl);
        for (int i = 0; i < 11; ++i) {
            bool on = Diffs[i].value == m_difficulty;
            auto b = ui::makeTextButton(Diffs[i].name, 66, on ? "GJ_button_01.png" : "GJ_button_04.png", this, menu_selector(GdpsPackEditor::onDifficulty), .22f, 20);
            b->setTag(Diffs[i].value);
            b->setPosition({54.f + (i % 6) * 70.f, y + 4.f - (i / 6) * 23.f});
            menu->addChild(b);
            if (on) if (auto lbl = ui::makeLabel("*", "bigFont.fnt", .3f, Diffs[i].color)) { lbl->setPosition({54.f + (i % 6) * 70.f + 28.f, y + 12.f - (i / 6) * 23.f}); m_view->addChild(lbl, 6); }
        }
        auto stepper = [&](char const* label, int value, float x, int tagBase) {
            auto l = ui::makeLabel(fmt::format("{}: {}", label, value), "bigFont.fnt", .3f);
            l->setPosition({x, y - 52.f});
            m_view->addChild(l);
            for (int side = 0; side < 2; ++side) {
                auto b = ui::makeTextButton(side ? "+" : "-", 26, "GJ_button_04.png", this, menu_selector(GdpsPackEditor::onStep), .32f, 22);
                b->setTag(tagBase + side);
                b->setPosition({x + (side ? 62.f : -62.f), y - 52.f});
                menu->addChild(b);
            }
        };
        stepper("Estrelas", m_stars, 110.f, 0);
        stepper("Moedas", m_coins, 290.f, 2);
        for (int i = 0; i < 7; ++i) {
            auto swatch = ui::makePanel({22.f, 18.f}, hexColor(Colors[i]), 255);
            if (m_color == Colors[i]) swatch->setBorderColor({255, 255, 255});
            auto b = CCMenuItemSpriteExtra::create(swatch, this, menu_selector(GdpsPackEditor::onColor));
            b->setTag(i);
            b->setPosition({140.f + i * 30.f, y - 78.f});
            menu->addChild(b);
        }
        auto cl = ui::makeLabel("Cor", "bigFont.fnt", .28f);
        cl->setPosition({100.f, y - 78.f});
        m_view->addChild(cl);
    }
    auto save = ui::makeTextButton("Salvar", 120, "GJ_button_01.png", this, menu_selector(GdpsPackEditor::onSave), .34f, 28);
    save->setPosition({W / 2.f + 70.f, 24.f});
    save->setEnabled(!m_levels.empty());
    menu->addChild(save);
    auto cancel = ui::makeTextButton("Cancelar", 100, "GJ_button_06.png", this, menu_selector(GdpsPackEditor::onClose), .32f, 28);
    cancel->setPosition({W / 2.f - 70.f, 24.f});
    menu->addChild(cancel);
}

void GdpsPackEditor::onAddLevel(CCObject*) {
    std::string id = m_levelInput->getString();
    if (id.empty() || !std::ranges::all_of(id, ::isdigit)) { geobr::toast("Digite o ID de um level", NotificationIcon::Warning); return; }
    if (std::ranges::find(m_levels, id) != m_levels.end()) { geobr::toast("Esse level ja esta na lista", NotificationIcon::Warning); return; }
    m_levels.push_back(id);
    m_levelInput->setString("");
    render();
}
void GdpsPackEditor::onRemoveLevel(CCObject* s) {
    auto i = static_cast<size_t>(s->getTag());
    if (i < m_levels.size()) m_levels.erase(m_levels.begin() + static_cast<long>(i));
    render();
}
void GdpsPackEditor::onDifficulty(CCObject* s) { m_difficulty = s->getTag(); render(); }
void GdpsPackEditor::onStep(CCObject* s) {
    int t = s->getTag();
    if (t < 2) m_stars = std::clamp(m_stars + (t ? 1 : -1), 0, 50);
    else m_coins = std::clamp(m_coins + (t == 3 ? 1 : -1), 0, 10);
    render();
}
void GdpsPackEditor::onColor(CCObject* s) { m_color = Colors[std::clamp(s->getTag(), 0, 6)]; render(); }
void GdpsPackEditor::onType(CCObject* s) { m_type = std::clamp(m_type + s->getTag(), 1, 99); render(); }

void GdpsPackEditor::onSave(CCObject*) {
    std::string joined;
    for (auto const& id : m_levels) joined += (joined.empty() ? "" : ",") + id;
    matjson::Value body;
    if (m_gauntlet) body = matjson::makeObject({{"gauntlet_id", m_type}, {"levels", joined}});
    else {
        body = matjson::makeObject({{"name", std::string(m_name->getString())}, {"levels", joined}, {"stars", m_stars}, {"coins", m_coins},
            {"difficulty", m_difficulty}, {"text_color", m_color}, {"bar_color", m_color}});
        if (m_id) body["pack_id"] = m_id;
    }
    if (m_save) m_save(body);
    onClose(nullptr);
}

} // namespace geobr
