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
        for (int i = 0; i <= 6; ++i) {
            float a = (c * 90.f + i * 15.f) * 3.14159265f / 180.f;
            pts.push_back(centers[c] + CCPoint{std::cos(a) * r, std::sin(a) * r});
        }
    return pts;
}
ccColor4F f4(ccColor3B c, float a = 1.f) { return {c.r / 255.f, c.g / 255.f, c.b / 255.f, a}; }
} // namespace

CCNode* panel(CCSize size, ccColor3B fill, ccColor3B border, float radius, float borderWidth) {
    auto draw = CCDrawNode::create();
    auto pts = rounded(size, radius);
    draw->drawPolygon(pts.data(), static_cast<unsigned>(pts.size()), f4(fill), borderWidth, f4(border, borderWidth > 0 ? .9f : 0.f));
    draw->setContentSize(size);
    draw->setAnchorPoint({.5f, .5f});
    draw->ignoreAnchorPointForPosition(false);
    return draw;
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

CCMenuItemSpriteExtra* button(std::string const& text, float w, float h, CCObject* target, SEL_MenuHandler sel, bool primary) {
    auto node = CCNode::create();
    node->setContentSize({w, h});
    auto bg = panel({w, h}, primary ? ccColor3B{112, 64, 236} : Panel2, primary ? ccColor3B{170, 140, 255} : Line, h / 2.f, 1.f);
    bg->setPosition({w / 2.f, h / 2.f});
    node->addChild(bg);
    auto l = label(text, std::min(.5f, h / 40.f), Text, true);
    fitLabel(l, w - 14.f);
    l->setPosition({w / 2.f, h / 2.f + 1.f});
    node->addChild(l);
    return CCMenuItemSpriteExtra::create(node, target, sel);
}
}
