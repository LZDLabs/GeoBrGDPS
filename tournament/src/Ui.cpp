#include "Ui.hpp"
#include <cmath>
#include <vector>
using namespace geode::prelude;

namespace tour::ui {
namespace {
std::vector<CCPoint> rounded(CCSize s, float r) {
    std::vector<CCPoint> pts;
    r = std::min({r, s.width / 2.f, s.height / 2.f});
    CCPoint centers[4] = {{s.width - r, s.height - r}, {r, s.height - r}, {r, r}, {s.width - r, r}};
    for (int c = 0; c < 4; ++c)
        for (int i = 0; i <= 8; ++i) {
            float a = (c * 90.f + i * 11.25f) * 3.14159265f / 180.f;
            pts.push_back(centers[c] + CCPoint{std::cos(a) * r, std::sin(a) * r});
        }
    return pts;
}
ccColor4F f4(ccColor3B c, float a = 1.f) { return {c.r / 255.f, c.g / 255.f, c.b / 255.f, a}; }
ccColor3B mix(ccColor3B a, ccColor3B b, float t) {
    return {static_cast<GLubyte>(a.r + (b.r - a.r) * t), static_cast<GLubyte>(a.g + (b.g - a.g) * t), static_cast<GLubyte>(a.b + (b.b - a.b) * t)};
}
} // namespace

CCNode* panel(CCSize size, ccColor3B fill, ccColor3B border, float radius, float borderWidth, float alpha) {
    auto draw = CCDrawNode::create();
    auto pts = rounded(size, radius);
    draw->drawPolygon(pts.data(), static_cast<unsigned>(pts.size()), f4(fill, alpha), borderWidth, f4(border, borderWidth > 0 ? 1.f : 0.f));
    draw->setContentSize(size);
    draw->setAnchorPoint({.5f, .5f});
    draw->ignoreAnchorPointForPosition(false);
    return draw;
}

CCNode* card(CCSize size, ccColor3B accent, bool showAccent) {
    auto node = CCNode::create();
    node->setContentSize(size);
    node->setAnchorPoint({.5f, .5f});
    auto bg = panel(size, Card, Edge, 12.f, 1.f);
    bg->setPosition(size / 2);
    node->addChild(bg);
    if (showAccent) {
        auto bar = panel({4.f, size.height - 18.f}, accent, accent, 2.f, 0.f);
        bar->setPosition({8.f, size.height / 2.f});
        node->addChild(bar, 1);
    }
    return node;
}

CCLabelBMFont* label(std::string const& text, float scale, ccColor3B color, bool big) {
    auto l = CCLabelBMFont::create(text.c_str(), big ? "bigFont.fnt" : "chatFont.fnt");
    l->setScale(scale);
    l->setColor(color);
    return l;
}

void fitLabel(CCLabelBMFont* l, float width) {
    if (l && l->getScaledContentWidth() > width) l->setScale(l->getScale() * width / l->getScaledContentWidth());
}

CCMenuItemSpriteExtra* button(std::string const& text, float w, float h, CCObject* target, SEL_MenuHandler sel, Style style) {
    auto node = CCNode::create();
    node->setContentSize({w, h});
    ccColor3B fill = style == Style::Primary ? Purple : style == Style::Danger ? mix(Card2, Bad, .35f) : Card2;
    ccColor3B border = style == Style::Primary ? mix(Purple, Text, .3f) : style == Style::Danger ? Bad : Edge;
    if (style != Style::Ghost) {
        auto bg = panel({w, h}, fill, border, h / 2.f, 1.f);
        bg->setPosition({w / 2.f, h / 2.f});
        node->addChild(bg);
    }
    auto l = label(text, std::min(.36f, h / 70.f + .02f), style == Style::Ghost ? Accent : Text, true);
    fitLabel(l, w - 16.f);
    l->setPosition({w / 2.f, h / 2.f + .5f});
    node->addChild(l);
    return CCMenuItemSpriteExtra::create(node, target, sel);
}

CCNode* chip(std::string const& text, ccColor3B color) {
    auto l = label(text, .26f, color, true);
    float w = l->getScaledContentWidth() + 16.f;
    auto node = CCNode::create();
    node->setContentSize({w, 16.f});
    node->setAnchorPoint({.5f, .5f});
    auto bg = panel({w, 16.f}, color, color, 8.f, 0.f, .16f);
    bg->setPosition({w / 2.f, 8.f});
    node->addChild(bg);
    l->setPosition({w / 2.f, 8.5f});
    node->addChild(l);
    return node;
}

TextInput* input(CCNode* parent, CCPoint at, float width, std::string const& placeholder) {
    auto bg = panel({width, 30.f}, Card2, Edge, 10.f, 1.f);
    bg->setPosition(at);
    parent->addChild(bg, 3);
    auto in = TextInput::create(width - 14.f, placeholder, "chatFont.fnt");
    in->hideBG();
    in->setPosition(at);
    parent->addChild(in, 4);
    return in;
}

CCNode* background(CCSize win) {
    auto node = CCNode::create();
    auto grad = CCLayerGradient::create({16, 10, 30, 255}, {6, 5, 10, 255});
    grad->setContentSize(win);
    node->addChild(grad);
    auto glow = CCDrawNode::create();
    for (int i = 10; i > 0; --i) {
        float r = win.width * .05f * i;
        glow->drawDot({win.width * .15f, win.height * .95f}, r, f4(Purple, .012f));
        glow->drawDot({win.width * .9f, win.height * .1f}, r * .8f, f4({90, 40, 200}, .01f));
    }
    node->addChild(glow);
    return node;
}
}
