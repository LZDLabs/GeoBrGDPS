#include "Cosmetics.hpp"
#include "../models/JsonModelUtils.hpp"
#include "../ui/GeoBRVisuals.hpp"
#include "../ui/UIHelpers.hpp"
#include "../arrow/ArrowSkins.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <random>

using namespace geode::prelude;

namespace geobr::style {
namespace {

ccColor3B hex(std::string const& value, ccColor3B fallback = {255, 255, 255}) {
    if (value.size() != 6) return fallback;
    auto n = std::strtoul(value.c_str(), nullptr, 16);
    return {static_cast<GLubyte>((n >> 16) & 255), static_cast<GLubyte>((n >> 8) & 255), static_cast<GLubyte>(n & 255)};
}

ccColor3B mix(ccColor3B a, ccColor3B b, float t) {
    t = std::clamp(t, 0.f, 1.f);
    return {static_cast<GLubyte>(a.r + (b.r - a.r) * t), static_cast<GLubyte>(a.g + (b.g - a.g) * t), static_cast<GLubyte>(a.b + (b.b - a.b) * t)};
}

ccColor3B hue(float h) {
    h = std::fmod(h, 1.f) * 6.f;
    float x = 1.f - std::fabs(std::fmod(h, 2.f) - 1.f);
    float r = 0, g = 0, b = 0;
    if (h < 1) { r = 1; g = x; } else if (h < 2) { r = x; g = 1; } else if (h < 3) { g = 1; b = x; }
    else if (h < 4) { g = x; b = 1; } else if (h < 5) { r = x; b = 1; } else { r = 1; b = x; }
    return {static_cast<GLubyte>(80 + r * 175), static_cast<GLubyte>(80 + g * 175), static_cast<GLubyte>(80 + b * 175)};
}

std::vector<std::string> split(std::string const& s) {
    std::vector<std::string> out;
    size_t start = 0;
    while (true) {
        auto at = s.find(':', start);
        out.push_back(s.substr(start, at == std::string::npos ? std::string::npos : at - start));
        if (at == std::string::npos) break;
        start = at + 1;
    }
    return out;
}

// Letters of a bitmap label are its child sprites (one per glyph).
std::vector<CCSprite*> glyphs(CCLabelBMFont* label) {
    std::vector<CCSprite*> out;
    if (auto children = label->getChildren())
        for (auto child : CCArrayExt<CCNode*>(children)) if (auto s = typeinfo_cast<CCSprite*>(child)) out.push_back(s);
    return out;
}

class RainbowAction final : public CCActionInterval {
public:
    static RainbowAction* create(CCLabelBMFont* label) {
        auto a = new RainbowAction;
        a->initWithDuration(3.f);
        a->m_label = label;
        a->autorelease();
        return a;
    }
    void update(float t) override {
        auto letters = glyphs(m_label);
        for (size_t i = 0; i < letters.size(); ++i) letters[i]->setColor(hue(t + i * 0.06f));
    }
private:
    CCLabelBMFont* m_label = nullptr;
};

// Text animations of the name, letter by letter (style "name-...").
class NameAnimAction final : public CCActionInterval {
public:
    static NameAnimAction* create(CCLabelBMFont* label, std::string mode) {
        auto a = new NameAnimAction;
        float d = mode == "name-onda" ? 1.8f : mode == "name-brilho" ? 2.2f : mode == "name-tremor" ? .6f : 2.4f;
        a->initWithDuration(d);
        a->m_label = label;
        a->m_mode = std::move(mode);
        a->autorelease();
        return a;
    }
    void startWithTarget(CCNode* target) override {
        CCActionInterval::startWithTarget(target);
        if (m_base.empty()) for (auto g : glyphs(m_label)) { m_base.push_back(g->getPosition()); m_colors.push_back(g->getColor()); }
    }
    void update(float t) override {
        auto letters = glyphs(m_label);
        if (letters.size() != m_base.size()) return;
        float h = m_label->getContentSize().height, n = float(letters.size());
        for (size_t i = 0; i < letters.size(); ++i) {
            auto g = letters[i];
            float fi = float(i), ph = t * 6.2831853f;
            if (m_mode == "name-flutuar" || m_mode == "name-arcoiris") {
                g->setPosition(m_base[i] + CCPoint{0, std::sin(ph + fi * .6f) * h * .13f});
                if (m_mode == "name-arcoiris") g->setColor(hue(t + fi * .07f));
            } else if (m_mode == "name-onda") {
                float x = t * (n + 6.f) - 3.f - fi, k = std::exp(-x * x * .5f);
                g->setPosition(m_base[i] + CCPoint{0, k * h * .22f});
                g->setScale(1.f + .28f * k);
            } else if (m_mode == "name-brilho") {
                float x = t * (n + 8.f) - 4.f - fi, k = std::exp(-x * x * .35f);
                g->setColor(mix(m_colors[i], {255, 255, 255}, k * .9f));
                g->setScale(1.f + .08f * k);
            } else if (m_mode == "name-tremor") {
                float k = h * .045f;
                g->setPosition(m_base[i] + CCPoint{std::sin(ph * 7.f + fi * 2.3f) * k, std::cos(ph * 5.f + fi * 1.7f) * k});
            }
        }
    }
private:
    CCLabelBMFont* m_label = nullptr;
    std::string m_mode;
    std::vector<CCPoint> m_base;
    std::vector<ccColor3B> m_colors;
};

void animateName(CCLabelBMFont* label, std::string const& mode) {
    if (!label || mode.empty()) return;
    if (mode == "name-pulsar") {
        float s = label->getScale();
        label->runAction(CCRepeatForever::create(CCSequence::create(CCEaseSineInOut::create(CCScaleTo::create(.8f, s * 1.09f)),
            CCEaseSineInOut::create(CCScaleTo::create(.8f, s)), nullptr)));
        return;
    }
    label->runAction(CCRepeatForever::create(NameAnimAction::create(label, mode)));
}

bool litFrame(std::string const& f) {
    static char const* const lit[] = {"pisca", "festa", "rena", "coroa", "diabinho", "anjo", "aventureiro", "prisma"};
    return std::ranges::any_of(lit, [&](char const* x) { return f == x; });
}

std::vector<ccColor3B> bulbColors(std::string const& f) {
    if (f == "pisca") return {{255, 70, 70}, {70, 230, 110}, {80, 160, 255}, {255, 220, 60}, {255, 110, 230}};
    if (f == "festa") return {{255, 70, 210}, {60, 240, 255}};
    if (f == "rena") return {{255, 236, 190}, {255, 190, 70}, {255, 80, 70}};
    if (f == "coroa") return {{255, 215, 90}, {255, 245, 210}};
    if (f == "diabinho") return {{255, 60, 40}, {255, 150, 40}};
    if (f == "anjo") return {{255, 255, 255}, {190, 225, 255}};
    if (f == "aventureiro") return {{255, 190, 90}, {255, 220, 150}};
    return {{255, 90, 90}, {255, 190, 60}, {255, 245, 80}, {90, 235, 120}, {80, 170, 255}, {180, 110, 255}};
}

CCSprite* art(char const* file) { return CCSprite::create(file); }  // file: an already expanded "_spr" name

// Bulbs on a wire around the box, blinking, plus the frame's ornaments.
void addLights(CCNode* node, std::string const& f, CCSize size) {
    float w = size.width, h = size.height;
    float step = std::clamp(std::min(w, h) / 7.f, 13.f, 28.f), bulbH = step * .62f;
    auto colors = bulbColors(f);
    std::vector<std::pair<CCPoint, float>> spots;
    for (float x = step / 2; x < w; x += step) spots.push_back({{x, h}, 180.f});
    for (float y = h - step / 2; y > 0; y -= step) spots.push_back({{w, y}, -90.f});
    for (float x = w - step / 2; x > 0; x -= step) spots.push_back({{x, 0}, 0.f});
    for (float y = step / 2; y < h; y += step) spots.push_back({{0, y}, 90.f});
    int i = 0;
    for (auto const& [at, rot] : spots) {
        auto bulb = CCNodeRGBA::create();
        bulb->setCascadeOpacityEnabled(true);
        bulb->setCascadeColorEnabled(false);
        bulb->setPosition(at);
        bulb->setRotation(rot);
        auto color = colors[i % colors.size()];
        if (auto glow = art("geobr-glow.png"_spr)) {
            glow->setScale(bulbH * 2.2f / glow->getContentWidth());
            glow->setColor(color);
            glow->setBlendFunc({GL_SRC_ALPHA, GL_ONE});
            glow->setPosition({0, -bulbH * .45f});
            bulb->addChild(glow, 0);
        }
        if (auto glass = art("geobr-bulb.png"_spr)) {
            glass->setScale(bulbH / glass->getContentHeight());
            glass->setColor(color);
            glass->setAnchorPoint({.5f, 1.f});
            glass->setPosition({0, bulbH * .3f});
            bulb->addChild(glass, 1);
            if (auto cap = art("geobr-bulb-cap.png"_spr)) {
                cap->setScale(glass->getScale());
                cap->setAnchorPoint({.5f, 1.f});
                cap->setPosition(glass->getPosition());
                bulb->addChild(cap, 2);
            }
        }
        node->addChild(bulb, 3);
        CCActionInterval* blink = nullptr;
        if (f == "pisca") blink = CCSequence::create(CCDelayTime::create((i % 2) * .5f), CCFadeTo::create(.08f, 255), CCDelayTime::create(.42f),
            CCFadeTo::create(.08f, 60), CCDelayTime::create(.92f - (i % 2) * .5f), nullptr);
        else if (f == "festa" || f == "coroa" || f == "aventureiro") {
            float period = 1.6f, delay = std::fmod(i * .09f, period);
            blink = CCSequence::create(CCDelayTime::create(delay), CCFadeTo::create(.12f, 255), CCFadeTo::create(.5f, 80), CCDelayTime::create(period - delay), nullptr);
        } else if (f == "prisma") {
            CCArray* tints = CCArray::create();
            for (size_t k = 0; k < colors.size(); ++k) { auto c = colors[(i + k) % colors.size()]; tints->addObject(CCTintTo::create(.35f, c.r, c.g, c.b)); }
            for (auto child : CCArrayExt<CCNode*>(bulb->getChildren())) if (child->getZOrder() < 2) child->runAction(CCRepeatForever::create(CCSequence::create(tints)));
            ++i;
            continue;
        } else {
            float d = .4f + float((i * 37) % 10) / 10.f;
            blink = CCSequence::create(CCDelayTime::create(d), CCFadeTo::create(.3f, 110), CCFadeTo::create(.3f, 255), nullptr);
        }
        if (blink) bulb->runAction(CCRepeatForever::create(blink));
        ++i;
    }
    auto place = [&](char const* file, float height, CCPoint at, CCPoint anchor, bool flip, float rot = 0.f) {
        auto s = art(file);
        if (!s) return;
        s->setScale(height / s->getContentHeight());
        s->setAnchorPoint(anchor);
        s->setFlipX(flip);
        s->setRotation(rot);
        s->setPosition(at);
        node->addChild(s, 4);
    };
    float big = std::min(h * .34f, 92.f);
    if (f == "rena") {
        place("geobr-orn-antler.png"_spr, big, {w * .22f, h - 4.f}, {.5f, .02f}, false, -8.f);
        place("geobr-orn-antler.png"_spr, big, {w * .78f, h - 4.f}, {.5f, .02f}, true, 8.f);
    } else if (f == "diabinho") {
        place("geobr-orn-devil.png"_spr, big * .7f, {w / 2.f, h - 6.f}, {.5f, .1f}, false);
    } else if (f == "coroa") {
        place("geobr-orn-crown.png"_spr, big * .62f, {w / 2.f, h - 6.f}, {.5f, .12f}, false);
    } else if (f == "anjo") {
        place("geobr-orn-wing.png"_spr, std::min(h * .55f, 120.f), {4.f, h * .55f}, {1.f, .5f}, false);
        place("geobr-orn-wing.png"_spr, std::min(h * .55f, 120.f), {w - 4.f, h * .55f}, {1.f, .5f}, true);
        if (auto halo = nameAccessory("aureola")) { halo->setScale(big * .45f / halo->getContentHeight()); halo->setPosition({w / 2.f, h + big * .12f}); node->addChild(halo, 4); }
    } else if (f == "aventureiro") {
        place("geobr-orn-compass.png"_spr, big * .62f, {w / 2.f, h}, {.5f, .5f}, false);
    } else if (f == "prisma") {
        place("geobr-orn-crystal.png"_spr, big * .55f, {6.f, 0.f}, {.4f, .15f}, false, -12.f);
        place("geobr-orn-crystal.png"_spr, big * .55f, {w - 6.f, 0.f}, {.6f, .15f}, true, 12.f);
        place("geobr-orn-crystal.png"_spr, big * .45f, {w / 2.f, h - 4.f}, {.5f, .1f}, false);
    } else if (f == "pisca") {
        place("geobr-orn-bow.png"_spr, big * .5f, {w / 2.f, h}, {.5f, .45f}, false);
    }
}

std::string fontFile(std::string const& slug) {
    if (slug.empty()) return "bigFont.fnt";
    if (slug == "goldFont.fnt" || slug == "chatFont.fnt" || slug == "bigFont.fnt") return slug;
    if (slug.size() == 12 && slug.starts_with("gjFont") && slug.ends_with(".fnt")) return slug;
    return "bigFont.fnt";
}

} // namespace

bool colorLabel(CCLabelBMFont* label, std::string const& style) {
    if (!label || style.empty()) return false;
    auto parts = split(style);
    if (parts[0] == "solid" && parts.size() >= 2) { label->setColor(hex(parts[1])); return true; }
    if (parts[0] == "rainbow") {
        label->setColor({255, 255, 255});
        label->runAction(CCRepeatForever::create(RainbowAction::create(label)));
        return true;
    }
    if ((parts[0] == "grad" && parts.size() >= 3) || (parts[0] == "grad3" && parts.size() >= 4)) {
        label->setColor({255, 255, 255});
        auto letters = glyphs(label);
        std::vector<ccColor3B> stops;
        for (size_t i = 1; i < parts.size(); ++i) stops.push_back(hex(parts[i]));
        for (size_t i = 0; i < letters.size(); ++i) {
            float t = letters.size() > 1 ? float(i) / float(letters.size() - 1) : 0.f;
            float pos = t * float(stops.size() - 1);
            size_t a = std::min<size_t>(static_cast<size_t>(pos), stops.size() - 2);
            letters[i]->setColor(mix(stops[a], stops[a + 1], pos - float(a)));
        }
        return true;
    }
    return false;
}

CCSprite* nameAccessory(std::string const& acc) {
    if (acc.empty()) return nullptr;
    return CCSprite::create(Mod::get()->expandSpriteName(fmt::format("geobr-nameacc-{}.png", acc)).data());
}

CCSprite* nameDecoration(std::string const& deco, bool right) {
    if (deco.empty()) return nullptr;
    auto s = CCSprite::create(Mod::get()->expandSpriteName(fmt::format("geobr-namedeco-{}.png", deco)).data());
    if (s && right) s->setFlipX(true);
    return s;
}

CCNode* name(matjson::Value const& profile, std::string const& text, float scale, float maxWidth) {
    auto node = CCNode::create();
    node->setAnchorPoint({.5f, .5f});
    auto font = fontFile(jsonutil::stringOr(profile, "font_slug"));
    auto label = CCLabelBMFont::create(text.c_str(), font.c_str());
    if (!label) label = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
    float target = 32.f * scale;
    float s = target / std::max(1.f, label->getContentSize().height);
    label->setScale(s);
    auto deco = jsonutil::stringOr(profile, "name_deco");
    float side = deco.empty() ? 0.f : target * 1.15f;
    float room = std::max(20.f, maxWidth - side * 2.f);
    if (label->getScaledContentSize().width > room) label->setScale(s * room / label->getScaledContentSize().width);
    auto size = label->getScaledContentSize();
    node->setContentSize({size.width + side * 2.f, size.height});
    label->setPosition({node->getContentWidth() / 2.f, size.height / 2.f});
    label->setID("geobr-styled-name");
    node->addChild(label, 2);
    if (!colorLabel(label, jsonutil::stringOr(profile, "name_color"))) label->setColor({255, 255, 255});
    animateName(label, jsonutil::stringOr(profile, "name_anim"));
    if (auto acc = nameAccessory(jsonutil::stringOr(profile, "name_acc"))) {
        acc->setScale(target * 1.05f / acc->getContentHeight());
        acc->setPosition({node->getContentWidth() / 2.f, size.height + target * .18f});
        node->addChild(acc, 3);
    }
    for (int r = 0; r < 2 && side > 0.f; ++r) {
        if (auto d = nameDecoration(deco, r == 1)) {
            d->setScale(side / d->getContentWidth());
            d->setPosition({r ? node->getContentWidth() - side / 2.f : side / 2.f, size.height / 2.f});
            node->addChild(d, 1);
        }
    }
    return node;
}

CCSprite* badgeSprite(std::string const& badge, float size) {
    auto s = CCSprite::create(Mod::get()->expandSpriteName(fmt::format("geobr-badge-{}.png", badge)).data());
    if (s) s->setScale(size / std::max(1.f, s->getContentWidth()));
    return s;
}

CCNode* badges(matjson::Value const& profile, float size) {
    auto node = CCNode::create();
    node->setAnchorPoint({.5f, .5f});
    std::vector<std::string> list;
    if (auto b = profile.get("badges"); b && b.unwrap().isArray())
        for (auto const& v : b.unwrap().asArray().unwrap()) if (v.isString() && list.size() < 5) list.push_back(v.asString().unwrap());
    float gap = size * .2f;
    node->setContentSize({list.empty() ? 0.f : list.size() * size + (list.size() - 1) * gap, size});
    for (size_t i = 0; i < list.size(); ++i) {
        if (auto s = badgeSprite(list[i], size)) {
            s->setPosition({size / 2.f + i * (size + gap), size / 2.f});
            node->addChild(s);
        }
    }
    return node;
}

ccColor3B frameColor(std::string const& f) {
    static std::pair<char const*, ccColor3B> const colors[] = {
        {"ouro", {255, 200, 60}}, {"prata", {225, 232, 240}}, {"neon", {40, 255, 230}}, {"fogo", {255, 140, 30}}, {"gelo", {170, 240, 255}},
        {"brasil", {255, 214, 0}}, {"diamante", {150, 230, 255}}, {"espinhos", {150, 70, 70}}, {"estelar", {255, 245, 170}},
        {"realeza", {200, 120, 255}}, {"rubi", {255, 70, 90}}, {"esmeralda", {60, 230, 120}}, {"sombra", {110, 85, 150}},
        {"aurora", {80, 240, 220}}, {"pisca", {40, 120, 60}}, {"festa", {255, 80, 210}}, {"rena", {170, 110, 60}}, {"coroa", {255, 200, 60}},
        {"diabinho", {220, 40, 40}}, {"anjo", {240, 245, 255}}, {"aventureiro", {170, 120, 60}}, {"prisma", {200, 160, 255}},
    };
    for (auto const& [k, c] : colors) if (f == k) return c;
    return {255, 255, 255};
}

CCNode* frame(std::string const& f, CCSize size, float corner) {
    auto node = CCNode::create();
    node->setContentSize(size);
    node->setAnchorPoint({.5f, .5f});
    node->setID("geobr-profile-frame");
    if (f.empty()) return node;
    auto color = frameColor(f);
    auto lines = CCDrawNode::create();
    ccColor4F c{color.r / 255.f, color.g / 255.f, color.b / 255.f, 1.f};
    ccColor4F dark{0, 0, 0, .85f};
    CCPoint pts[4] = {{0, 0}, {size.width, 0}, {size.width, size.height}, {0, size.height}};
    for (int i = 0; i < 4; ++i) lines->drawSegment(pts[i], pts[(i + 1) % 4], 3.2f, dark);
    for (int i = 0; i < 4; ++i) lines->drawSegment(pts[i], pts[(i + 1) % 4], 1.8f, c);
    node->addChild(lines);
    if (litFrame(f)) { addLights(node, f, size); return node; }
    for (int i = 0; i < 4; ++i) {
        auto s = CCSprite::create(Mod::get()->expandSpriteName(fmt::format("geobr-frame-{}.png", f)).data());
        if (!s) break;
        s->setScale(corner / s->getContentWidth());
        bool right = i == 1 || i == 2, top = i >= 2;
        s->setFlipX(right);
        s->setFlipY(!top);
        s->setAnchorPoint({right ? 1.f : 0.f, top ? 1.f : 0.f});
        s->setPosition({right ? size.width + corner * .2f : -corner * .2f, top ? size.height + corner * .2f : -corner * .2f});
        node->addChild(s, 2);
    }
    if (f == "neon" || f == "aurora" || f == "estelar" || f == "realeza")
        lines->runAction(CCRepeatForever::create(CCSequence::create(CCFadeTo::create(.9f, 150), CCFadeTo::create(.9f, 255), nullptr)));
    return node;
}

void playOpen(CCNode* target, std::string const& anim) {
    if (!target || anim.empty()) return;
    auto size = target->getContentSize();
    if (size.width <= 0 || size.height <= 0) size = CCDirector::sharedDirector()->getWinSize();
    float s0 = target->getScale();
    if (anim == "pop") {
        target->setScale(s0 * .72f);
        target->runAction(CCEaseElasticOut::create(CCScaleTo::create(.6f, s0), .45f));
        return;
    }
    if (anim == "portal" || anim == "prisma") {
        target->setScale(s0 * .15f);
        target->setRotation(-200.f);
        target->runAction(CCSpawn::create(CCEaseBackOut::create(CCScaleTo::create(.55f, s0)), CCEaseSineOut::create(CCRotateTo::create(.55f, 0.f)), nullptr));
    }
    if (anim == "slide") {
        auto p = target->getPosition();
        target->setPosition(p - CCPoint{0.f, 30.f});
        target->runAction(CCEaseBackOut::create(CCMoveTo::create(.35f, p)));
        return;
    }
    if (anim == "spin") {
        target->setRotation(-14.f);
        target->setScale(s0 * .86f);
        target->runAction(CCSpawn::create(CCEaseBackOut::create(CCRotateTo::create(.4f, 0.f)), CCEaseBackOut::create(CCScaleTo::create(.4f, s0)), nullptr));
        return;
    }
    if (anim == "glitch") {
        auto p = target->getPosition();
        CCArray* steps = CCArray::create();
        std::mt19937 rng(std::random_device{}());
        for (int i = 0; i < 8; ++i) steps->addObject(CCMoveTo::create(.03f, p + CCPoint{float(int(rng() % 9) - 4), float(int(rng() % 7) - 3)}));
        steps->addObject(CCMoveTo::create(.03f, p));
        target->runAction(CCSequence::create(steps));
    }
    auto layer = CCNode::create();
    layer->setContentSize(size);
    layer->setID("geobr-open-anim");
    target->addChild(layer, 500);
    std::mt19937 rng(std::random_device{}());
    auto rnd = [&](float a, float b) { return a + (b - a) * float(rng() % 1000) / 1000.f; };
    auto dot = [&](ccColor3B c, float sz) -> CCSprite* {
        auto g = art("geobr-glow.png"_spr);
        if (!g) return nullptr;
        g->setScale(sz / g->getContentWidth());
        g->setColor(c);
        g->setBlendFunc({GL_SRC_ALPHA, GL_ONE});
        layer->addChild(g);
        return g;
    };
    if (anim == "glitch") {
        auto flash = CCLayerColor::create(ccColor4B{80, 255, 230, 90}, size.width, size.height);
        layer->addChild(flash);
        flash->runAction(CCFadeOut::create(.3f));
    }
    if (anim == "flash") {
        if (auto g = dot({255, 255, 255}, std::max(size.width, size.height) * 1.6f)) {
            g->setPosition(size / 2);
            g->runAction(CCSpawn::create(CCEaseSineOut::create(CCScaleBy::create(.5f, 1.4f)), CCFadeOut::create(.55f), nullptr));
        }
    }
    if (anim == "sparkle" || anim == "rainbow" || anim == "prisma") {
        for (int i = 0; i < 26; ++i) {
            auto g = dot(anim != "sparkle" ? hue(i / 26.f) : ccColor3B{255, 235, 150}, 16.f);
            if (!g) break;
            g->setPosition({rnd(20, size.width - 20), rnd(20, size.height - 20)});
            float sc = g->getScale() * rnd(.7f, 1.4f);
            g->setScale(0.f);
            g->runAction(CCSequence::create(CCDelayTime::create(rnd(0, .5f)), CCEaseBackOut::create(CCScaleTo::create(.2f, sc)),
                CCDelayTime::create(rnd(.1f, .4f)), CCScaleTo::create(.25f, 0.f), nullptr));
        }
    }
    if (anim == "rainbow") {
        auto ring = CCDrawNode::create();
        for (int i = 0; i < 6; ++i) {
            auto c = hue(i / 6.f);
            CCPoint a{0, size.height * i / 6.f}, b{0, size.height * (i + 1) / 6.f};
            ring->drawSegment(a, b, 3.f, {c.r / 255.f, c.g / 255.f, c.b / 255.f, 1});
            ring->drawSegment(a + CCPoint{size.width, 0}, b + CCPoint{size.width, 0}, 3.f, {c.r / 255.f, c.g / 255.f, c.b / 255.f, 1});
        }
        layer->addChild(ring);
    }
    if (anim == "confetti") {
        for (int i = 0; i < 40; ++i) {
            auto piece = CCLayerColor::create({static_cast<GLubyte>(rnd(120, 255)), static_cast<GLubyte>(rnd(80, 255)), static_cast<GLubyte>(rnd(80, 255)), 255}, 4, 7);
            piece->setPosition({rnd(0, size.width), size.height + rnd(0, 40)});
            piece->setRotation(rnd(0, 360));
            layer->addChild(piece);
            piece->runAction(CCSequence::create(CCDelayTime::create(rnd(0, .3f)),
                CCSpawn::create(CCMoveBy::create(rnd(.9f, 1.4f), {rnd(-30, 30), -size.height - 50}), CCRotateBy::create(1.2f, rnd(-360, 360)), nullptr), nullptr));
        }
    }
    if (anim == "curtain") {
        for (int side = 0; side < 2; ++side) {
            auto half = CCLayerColor::create({120, 16, 40, 255}, size.width / 2.f + 2.f, size.height);
            half->setPosition({side ? size.width / 2.f - 1.f : 0.f, 0.f});
            for (int k = 0; k < 6; ++k) {
                auto fold = CCLayerColor::create({70, 6, 24, 140}, 6, size.height);
                fold->setPosition({10.f + k * size.width / 13.f, 0});
                half->addChild(fold);
            }
            auto trim = CCLayerColor::create({255, 205, 90, 255}, 3, size.height);
            trim->setPosition({side ? 0.f : size.width / 2.f - 1.f, 0});
            half->addChild(trim);
            layer->addChild(half);
            half->runAction(CCSequence::create(CCDelayTime::create(.15f), CCEaseSineIn::create(CCMoveBy::create(.55f, {side ? size.width / 2.f + 6.f : -size.width / 2.f - 6.f, 0})), CCRemoveSelf::create(), nullptr));
        }
    }
    if (anim == "fireworks" || anim == "prisma") {
        for (int b = 0; b < 4; ++b) {
            CCPoint c{rnd(size.width * .15f, size.width * .85f), rnd(size.height * .45f, size.height * .9f)};
            auto color = hue(rnd(0, 1));
            float delay = b * .22f;
            for (int k = 0; k < 18; ++k) {
                auto p = dot(color, rnd(10, 16));
                if (!p) break;
                float a = k / 18.f * 6.2831853f, r = rnd(45, 70);
                p->setPosition(c);
                p->setOpacity(0);
                p->runAction(CCSequence::create(CCDelayTime::create(delay), CCFadeIn::create(.02f),
                    CCSpawn::create(CCEaseExponentialOut::create(CCMoveBy::create(.7f, {std::cos(a) * r, std::sin(a) * r - 12.f})),
                        CCSequence::create(CCDelayTime::create(.35f), CCFadeOut::create(.4f), nullptr), nullptr), nullptr));
            }
        }
    }
    if (anim == "portal") {
        for (int k = 0; k < 14; ++k) {
            auto p = dot(hue(k / 14.f), 22);
            if (!p) break;
            float a = k / 14.f * 6.2831853f, r = std::min(size.width, size.height) * .45f;
            p->setPosition(size / 2 + CCPoint{std::cos(a) * r, std::sin(a) * r});
            p->runAction(CCSpawn::create(CCEaseSineIn::create(CCMoveTo::create(.6f, size / 2)), CCFadeOut::create(.6f), nullptr));
        }
    }
    layer->runAction(CCSequence::create(CCDelayTime::create(1.6f), CCRemoveSelf::create(), nullptr));
}

CCNode* preview(matjson::Value const& item, float size) {
    auto kind = jsonutil::stringOr(item, "kind"), st = jsonutil::stringOr(item, "style");
    auto box = CCNode::create();
    box->setContentSize({size, size});
    box->setAnchorPoint({.5f, .5f});
    auto put = [&](CCNode* n, float fit) {
        if (!n) return;
        auto cs = n->getContentSize();
        float e = std::max(cs.width, cs.height);
        if (e > 0) n->setScale(fit * size / e);
        n->setAnchorPoint({.5f, .5f});
        n->setPosition({size / 2.f, size / 2.f});
        box->addChild(n);
    };
    if (kind == "frame") { auto f = frame(st, {size * .62f, size * .62f}, size * .3f); f->setPosition({size / 2.f, size / 2.f}); box->addChild(f); }
    else if (kind == "badge") put(badgeSprite(st, size), .8f);
    else if (kind == "name_acc") put(nameAccessory(st), .85f);
    else if (kind == "name_deco") {
        for (int r = 0; r < 2; ++r) if (auto d = nameDecoration(st, r)) { d->setScale(size * .45f / d->getContentWidth()); d->setPosition({r ? size * .75f : size * .25f, size / 2.f}); box->addChild(d); }
    }
    else if (kind == "name_color" || kind == "font" || kind == "title") {
        auto text = kind == "title" ? jsonutil::stringOr(item, "name") : std::string("Aa");
        auto font = kind == "font" ? fontFile(st) : std::string("bigFont.fnt");
        auto l = CCLabelBMFont::create(text.c_str(), font.c_str());
        if (l) { if (kind == "name_color") colorLabel(l, st); else if (kind == "title") l->setColor({255, 226, 120}); put(l, kind == "title" ? .95f : .7f); }
    }
    else if (kind == "theme") { auto t = visual::theme({size, size * .62f}, st); t->setPosition({0, size * .19f}); box->addChild(t); }
    else if (kind == "arrow") {
        auto look = arrow::ArrowSettings::localAppearance();
        look.skin = std::atoi(st.c_str());
        if (auto a = arrow::ArrowIcon::create(look)) { a->setRotation(-45.f); put(a, .8f); }
    }
    else if (kind == "crate") {
        auto file = std::isdigit(static_cast<unsigned char>(st.empty() ? 'x' : st[0])) ? fmt::format("geobr-crate-{}.png", std::clamp(std::atoi(st.c_str()), 1, 6)) : fmt::format("geobr-crate-{}.png", st);
        put(CCSprite::create(Mod::get()->expandSpriteName(file).data()), .85f);
    }
    else if (kind == "anim" && st.starts_with("name-")) {
        if (auto l = CCLabelBMFont::create("Abc", "bigFont.fnt")) { if (st == "name-brilho") l->setColor({255, 200, 90}); put(l, .8f); animateName(l, st); }
    }
    else if (kind == "anim") put(CCSprite::createWithSpriteFrameName("GJ_playBtn2_001.png"), .6f);
    return box;
}

} // namespace geobr::style
