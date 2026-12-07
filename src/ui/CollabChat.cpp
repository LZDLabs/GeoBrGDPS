#include "CollabChat.hpp"
#include "GeoBRVisuals.hpp"
#include "UIHelpers.hpp"
#include "../collab/CollabLive.hpp"
#include "../config/GeoBRConfig.hpp"
#include "../models/JsonModelUtils.hpp"
#include "../services/AccessService.hpp"
#include "../utils/TextSanitizer.hpp"
#include "../compat/Geode6Compat.hpp"
#include "../compat/LayoutGuard.hpp"

#include <Geode/binding/EditorUI.hpp>
#include <Geode/binding/EmoteSprite.hpp>
#include <Geode/binding/EmoteDef.hpp>
#include <Geode/binding/GameObject.hpp>
#include <Geode/ui/LazySprite.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/TextArea.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>

#ifdef GEODE_IS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#endif

using namespace geode::prelude;

namespace geobr {
namespace {

constexpr size_t MaxImageBytes = 2 * 1024 * 1024;

void label(CCNode* parent, std::string const& text, CCPoint pos, float scale, float width, ccColor3B color = {255, 255, 255}, bool left = false,
    char const* font = "bigFont.fnt") {
    auto l = ui::makeLabel(text, font, scale, color);
    l->setAnchorPoint({left ? 0.f : .5f, .5f});
    l->setPosition(pos);
    l->limitLabelWidth(width, scale, .18f);
    parent->addChild(l);
}

std::string imageUrl(std::string const& path) {
    return GeoBRConfig::supabaseUrl() + "/storage/v1/object/public/geobr-collab-images/" + path;
}

std::string compact(std::string text) {  // "Joao Silva" -> "JoaoSilva" (how @mentions match names)
    std::erase_if(text, [](unsigned char c) { return std::isspace(c); });
    return text;
}

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

char const* rankName(int rank) { return rank >= 3 ? "Dono" : rank == 2 ? "Admin" : rank == 0 ? "Visitante" : "Editor"; }

// GD 2.209 emotes, in GD's own order (aliases left out).
std::vector<EmoteDef const*> const& emotes() {
    static std::vector<EmoteDef const*> list;
    static bool loaded = false;
    if (loaded) return list;
    loaded = true;
    if (!geobr::compat::layoutMatches()) return list;  // another GD build: its emote table may differ
    int count = EmoteSprite::defCount();
    for (int i = 0; i < count && i < 4000; ++i) {
        auto def = EmoteSprite::defAtIndex(i);
        if (def && def->m_name && def->m_name[0] && !def->m_isAlias) list.push_back(def);
    }
    return list;
}

EmoteDef const* emoteNamed(std::string const& name) {
    if (name.empty() || name.size() > 40) return nullptr;
    for (unsigned char c : name) if (!std::isalnum(c) && c != '_') return nullptr;
    if (emotes().empty()) return nullptr;
    return EmoteSprite::defForName(name);
}

// ----------------------------------------------------------- rich text
struct Piece { std::string text; EmoteDef const* emote = nullptr; bool space = false, mention = false, me = false; };

std::vector<Piece> parse(std::string const& body, std::vector<std::string> const& mine) {
    std::vector<Piece> pieces;
    size_t start = 0;
    while (start < body.size()) {
        auto end = body.find(' ', start);
        if (end == std::string::npos) end = body.size();
        auto word = body.substr(start, end - start);
        bool space = end < body.size();
        start = end + 1;
        if (word.empty()) continue;
        std::string buffer;
        auto flush = [&](bool last) {
            if (buffer.empty()) return;
            Piece piece{buffer};
            if (buffer.size() > 1 && buffer[0] == '@') {
                piece.mention = true;
                auto who = lower(buffer.substr(1));
                while (!who.empty() && !std::isalnum(static_cast<unsigned char>(who.back())) && who.back() != '_') who.pop_back();
                piece.me = std::find(mine.begin(), mine.end(), who) != mine.end();
            }
            piece.space = last && space;
            pieces.push_back(std::move(piece));
            buffer.clear();
        };
        size_t i = 0;
        while (i < word.size()) {
            if (word[i] == ':') {
                auto close = word.find(':', i + 1);
                if (close != std::string::npos && close > i + 1) {
                    if (auto def = emoteNamed(word.substr(i + 1, close - i - 1))) {
                        flush(false);
                        pieces.push_back({"", def, false});
                        i = close + 1;
                        continue;
                    }
                }
            }
            buffer += word[i++];
        }
        flush(true);
        if (!pieces.empty() && pieces.back().emote) pieces.back().space = space;
    }
    return pieces;
}

// Words, @mentions (highlighted, stronger when they mark this player) and
// emotes laid out in lines of the given width.
CCNode* richText(std::string const& body, std::vector<std::string> const& mine, float width, float scale, ccColor3B color, int maxLines) {
    auto node = CCNode::create();
    auto probe = CCLabelBMFont::create("Ay", "chatFont.fnt");
    float lineHeight = probe->getContentSize().height * scale;
    auto spaceLabel = CCLabelBMFont::create("a a", "chatFont.fnt");
    auto aLabel = CCLabelBMFont::create("aa", "chatFont.fnt");
    float spaceWidth = std::max(2.f, (spaceLabel->getContentSize().width - aLabel->getContentSize().width) * scale);
    struct Placed { CCNode* item; float x; int line; };
    std::vector<Placed> placed;
    float x = 0;
    int line = 0;
    bool cut = false;
    for (auto const& piece : parse(body, mine)) {
        CCNode* item = nullptr;
        float w = 0;
        if (piece.emote) {
            auto sprite = EmoteSprite::createWithDef(piece.emote);
            if (!sprite) continue;
            sprite->fitToHeight(lineHeight * 1.2f, 2.f);
            w = sprite->getScaledContentSize().width;
            item = sprite;
        }
        else {
            auto text = CCLabelBMFont::create(piece.text.c_str(), "chatFont.fnt");
            text->setScale(scale);
            text->setColor(piece.me ? ccColor3B{255, 160, 80} : piece.mention ? ccColor3B{110, 210, 255} : color);
            w = text->getScaledContentSize().width;
            if (w > width) { text->limitLabelWidth(width, scale, .1f); w = text->getScaledContentSize().width; }
            item = text;
        }
        if (x > 0 && x + w > width) { x = 0; ++line; }
        if (line >= maxLines) { cut = true; break; }
        placed.push_back({item, x, line});
        x += w + (piece.space ? spaceWidth : 0);
    }
    int lines = placed.empty() ? 1 : placed.back().line + 1;
    float height = lines * lineHeight;
    for (auto const& p : placed) {
        p.item->setAnchorPoint({0, .5f});
        p.item->setPosition({p.x, height - p.line * lineHeight - lineHeight / 2.f});
        node->addChild(p.item);
    }
    if (cut) {
        auto more = CCLabelBMFont::create("...", "chatFont.fnt");
        more->setScale(scale);
        more->setAnchorPoint({1, .5f});
        more->setPosition({width, lineHeight / 2.f});
        node->addChild(more);
    }
    node->setContentSize({width, height});
    return node;
}

// ------------------------------------------------------------- images
bool isPng(std::vector<uint8_t> const& b) { return b.size() > 8 && b[0] == 0x89 && b[1] == 'P' && b[2] == 'N' && b[3] == 'G'; }
bool isJpg(std::vector<uint8_t> const& b) { return b.size() > 3 && b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF; }

std::filesystem::path tempImage(char const* ext) { return geobr6::stdp(Mod::get()->getSaveDir()) / (std::string("collab-imagem.") + ext); }

std::vector<uint8_t> readAll(std::filesystem::path const& path) {
    std::ifstream in(path, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// Through cocos2d's own image codec: RGBA pixels (or a PNG / JPG file in
// memory) saved as PNG, or as JPG when the PNG is over the limit.
std::vector<uint8_t> encode(CCImage* image) {
    std::vector<uint8_t> out;
    std::error_code ec;
    auto png = tempImage("png");
    if (image->saveToFile(png.string().c_str(), false)) out = readAll(png);
    std::filesystem::remove(png, ec);
    if (!out.empty() && out.size() <= MaxImageBytes) return out;
    auto jpg = tempImage("jpg");
    out.clear();
    if (image->saveToFile(jpg.string().c_str(), true)) out = readAll(jpg);
    std::filesystem::remove(jpg, ec);
    return out;
}

std::vector<uint8_t> shrink(std::vector<uint8_t> const& bytes) {
    auto image = new CCImage();
    std::vector<uint8_t> out;
    if (image->initWithImageData(const_cast<uint8_t*>(bytes.data()), static_cast<int>(bytes.size()), isPng(bytes) ? CCImage::kFmtPng : CCImage::kFmtJpg))
        out = encode(image);
    image->release();
    return out;
}

#ifdef GEODE_IS_WINDOWS
// The image copied on this PC: a PNG (browsers, Discord, snipping tool), a
// copied image file, or a plain bitmap (Print Screen).
std::vector<uint8_t> clipboardImage(std::string& error) {
    std::vector<uint8_t> out;
    if (!OpenClipboard(nullptr)) { error = "Nao deu para abrir a area de transferencia"; return out; }
    UINT pngFormat = RegisterClipboardFormatW(L"PNG");
    if (pngFormat && IsClipboardFormatAvailable(pngFormat)) {
        if (auto handle = GetClipboardData(pngFormat)) {
            auto size = GlobalSize(handle);
            if (auto data = static_cast<uint8_t const*>(GlobalLock(handle))) { out.assign(data, data + size); GlobalUnlock(handle); }
        }
    }
    if (out.empty() && IsClipboardFormatAvailable(CF_HDROP)) {
        if (auto drop = static_cast<HDROP>(GetClipboardData(CF_HDROP))) {
            wchar_t path[MAX_PATH * 2] = {};
            if (DragQueryFileW(drop, 0, path, MAX_PATH * 2)) {
                std::filesystem::path file(path);
                auto ext = lower(file.extension().string());
                if (ext == ".png" || ext == ".jpg" || ext == ".jpeg") {
                    std::error_code ec;
                    if (std::filesystem::file_size(file, ec) <= 30u * 1024 * 1024) out = readAll(file);
                }
                else error = "O arquivo copiado nao e PNG nem JPG";
            }
        }
    }
    if (out.empty() && error.empty() && IsClipboardFormatAvailable(CF_DIB)) {
        if (auto handle = GetClipboardData(CF_DIB)) {
            auto size = GlobalSize(handle);
            auto info = static_cast<BITMAPINFOHEADER const*>(GlobalLock(handle));
            if (info && size >= sizeof(BITMAPINFOHEADER) && (info->biBitCount == 32 || info->biBitCount == 24)
                && (info->biCompression == BI_RGB || info->biCompression == BI_BITFIELDS)) {
                int w = info->biWidth, h = std::abs(info->biHeight);
                bool bottomUp = info->biHeight > 0;
                size_t offset = info->biSize + (info->biCompression == BI_BITFIELDS ? 12 : 0) + info->biClrUsed * 4;
                size_t stride = ((static_cast<size_t>(w) * info->biBitCount + 31) / 32) * 4;
                if (w > 0 && h > 0 && w <= 16384 && h <= 16384 && offset + stride * h <= size) {
                    auto pixels = reinterpret_cast<uint8_t const*>(info) + offset;
                    std::vector<uint8_t> rgba(static_cast<size_t>(w) * h * 4);
                    bool anyAlpha = false;
                    for (int y = 0; y < h; ++y) {
                        auto row = pixels + stride * (bottomUp ? h - 1 - y : y);
                        for (int x = 0; x < w; ++x) {
                            auto px = row + x * (info->biBitCount / 8);
                            auto dst = &rgba[(static_cast<size_t>(y) * w + x) * 4];
                            dst[0] = px[2]; dst[1] = px[1]; dst[2] = px[0];
                            dst[3] = info->biBitCount == 32 ? px[3] : 255;
                            if (dst[3]) anyAlpha = true;
                        }
                    }
                    if (!anyAlpha) for (size_t i = 3; i < rgba.size(); i += 4) rgba[i] = 255;
                    GlobalUnlock(handle);
                    info = nullptr;
                    CloseClipboard();
                    auto image = new CCImage();
                    if (image->initWithImageData(rgba.data(), static_cast<int>(rgba.size()), CCImage::kFmtRawData, w, h, 8)) out = encode(image);
                    image->release();
                    if (out.empty()) error = "Nao deu para converter a imagem copiada";
                    return out;
                }
            }
            if (info) GlobalUnlock(handle);
        }
    }
    CloseClipboard();
    if (out.empty() && error.empty()) error = "Nenhuma imagem copiada (copie uma imagem e tente de novo)";
    return out;
}
#endif

// Big view of a chat image.
class ImageViewPopup final : public geode::Popup {
public:
    static ImageViewPopup* create(std::string url) {
        auto p = new ImageViewPopup;
        if (p->init(std::move(url))) { p->autorelease(); return p; }
        delete p;
        return nullptr;
    }
private:
    bool init(std::string url) {
        if (!Popup::init(440, 290)) return false;
        visual::fitPopup(m_mainLayer, {440, 290});
        visual::stylePopup(m_mainLayer, m_bgSprite, {440, 290}, {20, 24, 44});
        setID("geobr-collab-image");
        auto image = LazySprite::create({410, 250}, true);
        image->setAutoResize(true);
        image->setPosition({220, 140});
        image->loadFromUrl(url);
        m_mainLayer->addChild(image);
        return true;
    }
};

} // namespace

// ================================================================== chat
CollabChatPopup* CollabChatPopup::create(std::string room) {
    auto p = new CollabChatPopup;
    if (p->init(std::move(room))) { p->autorelease(); return p; }
    delete p;
    return nullptr;
}

bool CollabChatPopup::init(std::string room) {
    if (!Popup::init(470, 300)) return false;
    visual::fitPopup(m_mainLayer, {470, 300});
    visual::stylePopup(m_mainLayer, m_bgSprite, {470, 300}, {31, 30, 55});
    setTitle("Chat do collab", "goldFont.fnt", .65f, 16);
    setID("geobr-chat");
    m_room = std::move(room);
    auto panel = ui::makePanel({440, 184}, {14, 24, 43}, 255);
    panel->setPosition({235, 160});
    m_mainLayer->addChild(panel);
    m_list = ui::makeScroll({432, 178}, true, true);
    m_list->setPosition({19, 71});
    m_list->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(4));
    m_mainLayer->addChild(m_list);
    auto menu = CCMenu::create();
    menu->setPosition({0, 0});
    m_mainLayer->addChild(menu, 2);
    auto smallButton = [&](char const* text, float x, SEL_MenuHandler handler, char const* bg) {
        auto b = ui::makeTextButton(text, 34, bg, this, handler, .32f, 28);
        b->setPosition({x, 38});
        menu->addChild(b);
        return b;
    };
    // Emote button: one of GD's own emotes as the icon when there is one.
    auto emoji = smallButton(":)", 26, menu_selector(CollabChatPopup::onEmoji), "GJ_button_05.png");
    if (!emotes().empty()) {
        if (auto sprite = EmoteSprite::createWithDef(emotes().front())) {
            sprite->fitToHeight(18.f, 1.5f);
            sprite->setPosition(emoji->getContentSize() / 2.f);
            if (auto label = emoji->getNormalImage()->getChildByType<CCLabelBMFont>(0)) label->setVisible(false);
            emoji->addChild(sprite, 5);
        }
    }
    smallButton("@", 63, menu_selector(CollabChatPopup::onMention), "GJ_button_02.png");
    smallButton("Img", 100, menu_selector(CollabChatPopup::onImage), "GJ_button_04.png");
    m_input = TextInput::create(226, "Mensagem... (@nome marca)", "chatFont.fnt");
    m_input->setCommonFilter(CommonFilter::Any);
    m_input->setMaxCharCount(200);
    m_input->setPosition({235, 38});
    m_mainLayer->addChild(m_input);
    m_submit = ui::makeTextButton("Enviar", 86, "GJ_button_01.png", this, menu_selector(CollabChatPopup::onSend), .33f, 30);
    m_submit->setPosition({410, 38});
    menu->addChild(m_submit);
    m_status = ui::makeLabel("Carregando...", "chatFont.fnt", .38f, {174, 209, 237});
    m_status->setPosition({235, 13});
    m_mainLayer->addChild(m_status);
    fetchMembers();
    fetch();
    schedule(schedule_selector(CollabChatPopup::fetch), 3);
    return true;
}

void CollabChatPopup::status(std::string const& text) {
    if (!m_status) return;
    m_status->setString(text.c_str());
    m_status->limitLabelWidth(440, .38f, .22f);
}

void CollabChatPopup::fetchMembers() {
    WeakRef<CollabChatPopup> weak = this;
    m_members.rpc("geobr_collab_members2", matjson::makeObject({{"p_room", m_room}}), [weak](auto r) {
        auto self = weak.lock();
        if (!self || !r.success || !r.value.isArray()) return;
        self->m_memberRows = r.value;
        for (auto const& m : r.value.asArray().unwrap())
            if (jsonutil::boolOr(m, "me", false)) self->m_rank = static_cast<int>(jsonutil::integerOr(m, "rank", 1));
        if (self->m_rows.isArray()) self->render();
    });
}

void CollabChatPopup::fetch(float) {
    if (m_fetchPending) return;
    m_fetchPending = true;
    WeakRef<CollabChatPopup> weak = this;
    m_fetch.rpc("geobr_collab_chat2", matjson::makeObject({{"p_room", m_room}}), [weak](auto r) {
        auto self = weak.lock();
        if (!self) return;
        self->m_fetchPending = false;
        if (!r.success) { self->status(r.error); return; }
        if (r.value == self->m_rows) return;
        self->m_rows = r.value;
        self->render();
    });
}

void CollabChatPopup::render() {
    ui::clearScroll(m_list);
    m_ids.clear();
    m_images.clear();
    auto rows = m_rows.isArray() ? m_rows.asArray().unwrap() : std::vector<matjson::Value>{};
    if (rows.empty()) {
        auto hint = ui::makeLabel("Nenhuma mensagem ainda. Diga oi!", "bigFont.fnt", .36f, {174, 203, 233});
        hint->setPosition({216, 89});
        m_list->m_contentLayer->addChild(hint);
        status("Use @nome para marcar alguem, @admins, ou @todos (admins).");
        return;
    }
    // How this player can be marked: name without spaces and cargo.
    std::vector<std::string> mine;
    for (auto const& m : m_memberRows.isArray() ? m_memberRows.asArray().unwrap() : std::vector<matjson::Value>{}) {
        if (!jsonutil::boolOr(m, "me", false)) continue;
        mine.push_back(lower(compact(jsonutil::stringOr(m, "display_name"))));
        if (auto title = jsonutil::stringOr(m, "title"); !title.empty()) mine.push_back(lower(compact(title)));
        if (jsonutil::integerOr(m, "rank", 1) >= 2) mine.push_back("admins");
        mine.push_back("todos"); mine.push_back("everyone"); mine.push_back("all");
    }
    auto me = CloudService::userID();
    for (auto const& row : rows) {
        auto kind = jsonutil::stringOr(row, "kind");
        auto body = jsonutil::stringOr(row, "body");
        auto stamp = jsonutil::stringOr(row, "created_at");
        auto time = stamp.size() > 15 ? stamp.substr(11, 5) : std::string();
        if (kind == "system") {
            auto line = CCNode::create();
            line->setContentSize({424, 20});
            line->setAnchorPoint({.5f, .5f});
            auto text = ui::makeLabel((time.empty() ? std::string() : time + "  ") + body, "chatFont.fnt", .45f, {130, 235, 160});
            text->setPosition({212, 10});
            text->limitLabelWidth(410, .45f, .25f);
            line->addChild(text);
            m_list->m_contentLayer->addChild(line);
            continue;
        }
        bool mineMsg = jsonutil::stringOr(row, "user_id") == me;
        bool deleted = kind == "deleted";
        bool ping = jsonutil::boolOr(row, "mentions_me", false) && !mineMsg;
        auto image = deleted ? std::string() : jsonutil::stringOr(row, "image");
        if (!image.empty() && body == "[imagem]") body.clear();
        auto text = body.empty() ? nullptr : richText(body, mine, 330, .48f, deleted ? ccColor3B{150, 150, 160} : ccColor3B{255, 255, 255}, 6);
        float textHeight = text ? text->getContentSize().height : 0.f;
        float height = std::max(44.f, 28.f + textHeight + (image.empty() ? 0.f : 96.f) + 6.f);
        auto node = CCNode::create();
        node->setContentSize({424, height});
        node->setAnchorPoint({.5f, .5f});
        auto color = ping ? ccColor3B{78, 44, 22} : mineMsg ? ccColor3B{49, 42, 85} : ccColor3B{25, 43, 65};
        auto bubble = ui::makePanel({396, height}, color, 255);
        bubble->setPosition({mineMsg ? 224.f : 200.f, height / 2});
        if (ping) bubble->setBorderColor({255, 160, 80});
        node->addChild(bubble);
        auto avatar = visual::playerIcon(row, IconType::Cube, 22);
        avatar->setPosition({20, height - 18});
        bubble->addChild(avatar);
        // Name, cargo (in its color) and level, then the time.
        auto name = ui::makeLabel(mineMsg ? std::string("Voce") : jsonutil::stringOr(row, "sender_name", "Jogador"), "bigFont.fnt", .28f, {255, 222, 134});
        name->setAnchorPoint({0, .5f});
        name->limitLabelWidth(150, .28f, .15f);
        name->setPosition({38, height - 12});
        bubble->addChild(name);
        float x = 38 + name->getScaledContentSize().width + 6;
        if (auto title = jsonutil::stringOr(row, "title"); !title.empty()) {
            auto tag = ui::makeLabel(title, "bigFont.fnt", .24f, geobr::collab::collabColor(static_cast<int>(jsonutil::integerOr(row, "title_color", 1))));
            tag->setAnchorPoint({0, .5f});
            tag->limitLabelWidth(110, .24f, .12f);
            tag->setPosition({x, height - 12});
            bubble->addChild(tag);
            x += tag->getScaledContentSize().width + 6;
        }
        int rank = static_cast<int>(jsonutil::integerOr(row, "rank", 1));
        if (rank >= 2) {
            auto tag = ui::makeLabel(rankName(rank), "chatFont.fnt", .38f, rank >= 3 ? ccColor3B{255, 190, 0} : ccColor3B{120, 255, 160});
            tag->setAnchorPoint({0, .5f});
            tag->setPosition({x, height - 12});
            bubble->addChild(tag);
        }
        label(bubble, time, {338, height - 12}, .3f, 50, {155, 189, 216}, false, "chatFont.fnt");
        if (text) {
            text->setAnchorPoint({0, 1});
            text->setPosition({38, height - 24});
            bubble->addChild(text);
        }
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        bubble->addChild(menu, 3);
        int index = static_cast<int>(m_ids.size());
        m_ids.push_back(jsonutil::stringOr(row, "id"));
        m_images.push_back(image);
        if (!image.empty()) {
            auto holder = CCNode::create();
            holder->setContentSize({160, 90});
            auto frame = ui::makePanel({160, 90}, {10, 14, 26}, 255);
            frame->setPosition({80, 45});
            holder->addChild(frame);
            auto pic = LazySprite::create({156, 86}, true);
            pic->setAutoResize(true);
            pic->setPosition({80, 45});
            pic->loadFromUrl(imageUrl(image));
            holder->addChild(pic);
            auto open = CCMenuItemSpriteExtra::create(holder, this, menu_selector(CollabChatPopup::onOpenImage));
            open->setTag(index);
            open->setPosition({38 + 80, 6 + 45});
            menu->addChild(open);
        }
        if (!deleted && (mineMsg || m_rank >= 2)) {
            auto del = ui::makeTextButton("x", 22, "GJ_button_06.png", this, menu_selector(CollabChatPopup::onDelete), .3f, 18);
            del->setTag(index);
            del->setPosition({380, height - 12});
            menu->addChild(del);
        }
        m_list->m_contentLayer->addChild(node);
    }
    m_list->m_contentLayer->updateLayout();
    m_list->scrollToTop();
    status("Atualiza sozinho. @nome marca a pessoa (ela recebe um aviso).");
}

void CollabChatPopup::insert(std::string const& text) {
    std::string now = m_input->getString();
    if (!now.empty() && now.back() != ' ') now += ' ';
    now += text;
    if (now.size() > 200) { status("A mensagem chegou no limite de 200 letras."); return; }
    m_input->setString(now);
}

// ------------------------------------------------------------ pickers
void CollabChatPopup::onEmoji(CCObject*) { showPanel(m_panelKind == 1 ? 0 : 1); }
void CollabChatPopup::onMention(CCObject*) { showPanel(m_panelKind == 2 ? 0 : 2); }
void CollabChatPopup::onPanelClose(CCObject*) { showPanel(0); }
void CollabChatPopup::onPanelPage(CCObject* sender) { m_page += sender->getTag(); showPanel(m_panelKind); }

void CollabChatPopup::showPanel(int kind) {
    if (m_panel) { m_panel->removeFromParent(); m_panel = nullptr; }
    if (kind != m_panelKind) m_page = 0;
    m_panelKind = kind;
    if (!kind) return;
    m_panel = CCNode::create();
    m_panel->setID("geobr-chat-picker");
    m_mainLayer->addChild(m_panel, 10);
    auto bg = ui::makePanel({440, 150}, {22, 30, 58}, 252);
    bg->setPosition({235, 142});
    m_panel->addChild(bg);
    auto menu = CCMenu::create();
    menu->setPosition({0, 0});
    m_panel->addChild(menu);
    auto close = ui::makeTextButton("x", 26, "GJ_button_06.png", this, menu_selector(CollabChatPopup::onPanelClose), .32f, 22);
    close->setPosition({440, 204});
    menu->addChild(close);
    int pages = 1;
    if (kind == 1) {
        auto const& list = emotes();
        if (list.empty()) { label(m_panel, "Os emojis do GD 2.209 nao foram encontrados neste jogo.", {235, 142}, .3f, 400); return; }
        constexpr int perPage = 33;  // 11 x 3
        pages = std::max<int>(1, (static_cast<int>(list.size()) + perPage - 1) / perPage);
        m_page = std::clamp(m_page, 0, pages - 1);
        for (int i = 0; i < perPage; ++i) {
            size_t index = static_cast<size_t>(m_page * perPage + i);
            if (index >= list.size()) break;
            auto cell = CCNode::create();
            cell->setContentSize({34, 34});
            if (auto sprite = EmoteSprite::createWithDef(list[index])) {
                sprite->fitToHeight(26.f, 1.4f);
                sprite->setPosition({17, 17});
                cell->addChild(sprite);
            }
            auto button = CCMenuItemSpriteExtra::create(cell, this, menu_selector(CollabChatPopup::onPickEmoji));
            button->setTag(static_cast<int>(index));
            button->setPosition({55.f + (i % 11) * 36.f, 186.f - (i / 11) * 36.f});
            menu->addChild(button);
        }
        label(m_panel, fmt::format("Emojis do GD  |  {} de {}", m_page + 1, pages), {235, 80}, .3f, 300, {190, 214, 240}, false, "chatFont.fnt");
    }
    else {
        std::vector<std::string> names = {"admins"};
        if (m_rank >= 2) names.push_back("todos");
        for (auto const& m : m_memberRows.isArray() ? m_memberRows.asArray().unwrap() : std::vector<matjson::Value>{}) {
            if (jsonutil::boolOr(m, "me", false)) continue;
            auto name = compact(jsonutil::stringOr(m, "display_name"));
            if (name.size() >= 2) names.push_back(name);
            if (auto title = compact(jsonutil::stringOr(m, "title")); title.size() >= 2 && std::find(names.begin(), names.end(), title) == names.end())
                names.push_back(title);
        }
        constexpr int perPage = 12;  // 4 x 3
        pages = std::max<int>(1, (static_cast<int>(names.size()) + perPage - 1) / perPage);
        m_page = std::clamp(m_page, 0, pages - 1);
        for (int i = 0; i < perPage; ++i) {
            size_t index = static_cast<size_t>(m_page * perPage + i);
            if (index >= names.size()) break;
            auto button = ui::makeTextButton("@" + names[index], 100, "GJ_button_04.png", this, menu_selector(CollabChatPopup::onPickMention), .28f, 26);
            button->setID("@" + names[index]);
            button->setPosition({82.f + (i % 4) * 103.f, 182.f - (i / 4) * 32.f});
            menu->addChild(button);
        }
        label(m_panel, m_memberRows.isArray() ? "Toque para marcar: a pessoa recebe um aviso com som" : "Carregando membros...", {235, 80}, .3f, 380,
            {190, 214, 240}, false, "chatFont.fnt");
    }
    if (pages > 1) {
        for (int side = 0; side < 2; ++side) {
            auto b = ui::makeTextButton(side ? ">" : "<", 30, "GJ_button_04.png", this, menu_selector(CollabChatPopup::onPanelPage), .32f, 22);
            b->setTag(side ? 1 : -1);
            b->setPosition({side ? 420.f : 50.f, 80});
            b->setEnabled(side ? m_page + 1 < pages : m_page > 0);
            menu->addChild(b);
        }
    }
}

void CollabChatPopup::onPickEmoji(CCObject* sender) {
    auto const& list = emotes();
    auto index = static_cast<size_t>(sender->getTag());
    if (index < list.size() && list[index]->m_name) insert(fmt::format(":{}:", list[index]->m_name));
}

void CollabChatPopup::onPickMention(CCObject* sender) {
    if (auto node = typeinfo_cast<CCNode*>(sender)) insert(node->getID() + " ");
}

// --------------------------------------------------------------- send
void CollabChatPopup::onSend(CCObject*) { send(""); }

void CollabChatPopup::send(std::string imagePath) {
    if (m_busy) return;
    if (!AccessService::get()->canChat()) { status(AccessService::get()->reason()); return; }
    auto body = text::sanitizeMessage(EmoteSprite::translateUnicodeEmoji(m_input->getString()), 200);
    if (body.empty() && imagePath.empty()) return;
    if (m_requestID.empty() || m_pendingBody != body + imagePath) { m_requestID = visual::uuid(); m_pendingBody = body + imagePath; }
    m_busy = true;
    m_submit->setEnabled(false);
    status(imagePath.empty() ? "Enviando..." : "Enviando a imagem...");
    WeakRef<CollabChatPopup> weak = this;
    auto args = matjson::makeObject({{"p_room", m_room}, {"p_body", body}, {"p_id", m_requestID},
        {"p_image", imagePath.empty() ? matjson::Value(nullptr) : matjson::Value(imagePath)}});
    m_send.rpc("geobr_collab_send2", args, [weak](auto r) {
        auto self = weak.lock();
        if (!self) return;
        self->m_busy = false;
        self->m_submit->setEnabled(true);
        if (!r.success) {
            if (r.httpStatus >= 400 && r.httpStatus < 500 && r.httpStatus != 401 && r.httpStatus != 429) { self->m_requestID.clear(); self->m_pendingBody.clear(); }
            self->status(r.error);
            return;
        }
        self->m_requestID.clear();
        self->m_pendingBody.clear();
        self->m_input->setString("");
        auto pinged = jsonutil::integerOr(r.value, "pinged");
        self->status(pinged > 0 ? fmt::format("Mensagem enviada. {} pessoa(s) marcada(s).", pinged) : std::string("Mensagem enviada."));
        self->fetch();
    });
}

void CollabChatPopup::onImage(CCObject*) {
    if (m_busy) return;
    if (!AccessService::get()->canChat()) { status(AccessService::get()->reason()); return; }
    WeakRef<CollabChatPopup> weak = this;
    auto pick = [weak] {
        auto self = weak.lock();
        if (!self) return;
        self->status("Escolha a imagem (PNG ou JPG)...");
        self->m_picker.spawn("GeoBR - imagem do chat", file::pick(file::PickMode::OpenFile, {{}, {{"Imagem", {"*.png", "*.jpg", "*.jpeg"}}}}), [weak](auto result) {
            auto self = weak.lock();
            if (!self) return;
            if (result.isErr()) { self->status(fmt::format("O seletor nao abriu ({})", result.unwrapErr())); return; }
            if (!result.unwrap()) { self->status("Nenhuma imagem escolhida."); return; }
            auto path = geobr6::stdp(*result.unwrap());
            std::error_code ec;
            if (std::filesystem::file_size(path, ec) > 30u * 1024 * 1024) { self->status("Imagem grande demais."); return; }
            self->useImage(readAll(path));
        });
    };
#ifdef GEODE_IS_WINDOWS
    createQuickPopup("Enviar imagem", "<cy>Colar</c> a imagem que voce copiou (Print, navegador, Discord...) ou escolher um <cg>arquivo</c>?",
        "Arquivo", "Colar", [weak, pick](auto, bool paste) {
            auto self = weak.lock();
            if (!self) return;
            if (!paste) { pick(); return; }
            std::string error;
            auto bytes = clipboardImage(error);
            if (bytes.empty()) { self->status(error); return; }
            self->useImage(std::move(bytes));
        });
#else
    pick();
#endif
}

// PNG / JPG up to 2 MB as they are; bigger ones are re-encoded first.
void CollabChatPopup::useImage(std::vector<uint8_t> bytes) {
    if (!isPng(bytes) && !isJpg(bytes)) { status("Use uma imagem PNG ou JPG."); return; }
    if (bytes.size() > MaxImageBytes) {
        status("Diminuindo a imagem...");
        bytes = shrink(bytes);
        if (bytes.empty() || bytes.size() > MaxImageBytes) { status("Imagem grande demais (maximo 2 MB)."); return; }
    }
    auto ext = isPng(bytes) ? "png" : "jpg";
    auto path = fmt::format("{}/{}/{}.{}", m_room, CloudService::userID(), visual::uuid(), ext);
    m_busy = true;
    m_submit->setEnabled(false);
    status(fmt::format("Enviando a imagem ({} KB)...", bytes.size() / 1024));
    WeakRef<CollabChatPopup> weak = this;
    m_upload.call("POST", "/storage/v1/object/geobr-collab-images/" + path, matjson::Value::object(), [weak, path](auto upload) {
        auto self = weak.lock();
        if (!self) return;
        self->m_busy = false;
        self->m_submit->setEnabled(true);
        if (!upload.success) { self->status("A imagem nao foi enviada: " + upload.error); return; }
        self->send(path);
    }, true, std::move(bytes));
}

void CollabChatPopup::onDelete(CCObject* sender) {
    auto index = static_cast<size_t>(sender->getTag());
    if (index >= m_ids.size()) return;
    auto id = m_ids[index];
    WeakRef<CollabChatPopup> weak = this;
    createQuickPopup("Apagar mensagem", "Apagar esta mensagem para todos da sala?", "Cancelar", "Apagar", [weak, id](auto, bool yes) {
        auto self = weak.lock();
        if (!yes || !self) return;
        self->m_delete.rpc("geobr_collab_msg_delete", matjson::makeObject({{"p_room", self->m_room}, {"p_id", id}}), [weak](auto r) {
            auto self = weak.lock();
            if (!self) return;
            self->status(r.success ? "Mensagem apagada." : r.error);
            if (r.success) self->fetch();
        });
    });
}

void CollabChatPopup::onOpenImage(CCObject* sender) {
    auto index = static_cast<size_t>(sender->getTag());
    if (index < m_images.size() && !m_images[index].empty())
        if (auto p = ImageViewPopup::create(imageUrl(m_images[index]))) p->show();
}

// ================================================================= cargo
CollabTitlePopup* CollabTitlePopup::create(std::string room, matjson::Value member, std::function<void()> done) {
    auto p = new CollabTitlePopup;
    if (p->init(std::move(room), std::move(member), std::move(done))) { p->autorelease(); return p; }
    delete p;
    return nullptr;
}

bool CollabTitlePopup::init(std::string room, matjson::Value member, std::function<void()> done) {
    constexpr float w = 360.f, h = 230.f;
    if (!Popup::init(w, h)) return false;
    visual::fitPopup(m_mainLayer, {w, h});
    visual::stylePopup(m_mainLayer, m_bgSprite, {w, h}, {36, 52, 96});
    m_room = std::move(room);
    m_user = jsonutil::stringOr(member, "user_id");
    m_done = std::move(done);
    m_color = std::clamp(static_cast<int>(jsonutil::integerOr(member, "title_color", 1)), 0, 11);
    setTitle("Cargo de " + jsonutil::stringOr(member, "display_name", "Jogador"), "goldFont.fnt", .55f, 16);
    setID("geobr-collab-title");
    label(m_mainLayer, "Nome do cargo (ex.: Decorador, Gameplay, Sync)", {w / 2, h - 48}, .3f, 320, ui::palette::TextSoft, false, "chatFont.fnt");
    m_input = TextInput::create(220, "Cargo", "chatFont.fnt");
    m_input->setCommonFilter(CommonFilter::Any);
    m_input->setMaxCharCount(20);
    m_input->setString(jsonutil::stringOr(member, "title"));
    m_input->setPosition({w / 2, h - 74});
    m_input->setCallback([this](std::string const&) { refresh(); });
    m_mainLayer->addChild(m_input);
    auto menu = CCMenu::create();
    menu->setPosition({0, 0});
    m_mainLayer->addChild(menu, 2);
    for (int i = 0; i < 12; ++i) {
        auto swatch = ui::makePanel({20, 20}, geobr::collab::collabColor(i), 255);
        swatch->setContentSize({20, 20});
        auto button = CCMenuItemSpriteExtra::create(swatch, this, menu_selector(CollabTitlePopup::onColor));
        button->setTag(i);
        button->setPosition({w / 2 + (i - 5.5f) * 26.f, h - 108});
        menu->addChild(button);
        m_swatches.push_back(button);
    }
    m_preview = ui::makeLabel("", "bigFont.fnt", .4f);
    m_preview->setPosition({w / 2, h - 138});
    m_mainLayer->addChild(m_preview);
    auto save = ui::makeTextButton("Salvar", 110, "GJ_button_01.png", this, menu_selector(CollabTitlePopup::onSave), .34f, 28);
    save->setPosition({w / 2 - 62, 52});
    menu->addChild(save);
    auto clear = ui::makeTextButton("Tirar cargo", 110, "GJ_button_06.png", this, menu_selector(CollabTitlePopup::onClear), .3f, 28);
    clear->setPosition({w / 2 + 62, 52});
    menu->addChild(clear);
    m_status = ui::makeLabel("O cargo aparece no chat, na lista de membros e no cursor.", "chatFont.fnt", .34f, {174, 209, 237});
    m_status->setPosition({w / 2, 18});
    m_status->limitLabelWidth(330, .34f, .2f);
    m_mainLayer->addChild(m_status);
    refresh();
    return true;
}

void CollabTitlePopup::refresh() {
    for (auto swatch : m_swatches) swatch->setScale(swatch->getTag() == m_color ? 1.25f : 1.f);
    auto text = m_input->getString();
    m_preview->setString(text.empty() ? "(sem cargo)" : text.c_str());
    m_preview->setColor(text.empty() ? ccColor3B{150, 150, 160} : geobr::collab::collabColor(m_color));
    m_preview->limitLabelWidth(300, .4f, .2f);
}

void CollabTitlePopup::onColor(CCObject* sender) { m_color = sender->getTag(); refresh(); }
void CollabTitlePopup::onSave(CCObject*) { save(m_input->getString()); }
void CollabTitlePopup::onClear(CCObject*) { save(""); }

void CollabTitlePopup::save(std::string title) {
    if (m_busy) return;
    m_busy = true;
    m_status->setString("Salvando...");
    WeakRef<CollabTitlePopup> weak = this;
    m_request.rpc("geobr_collab_set_member", matjson::makeObject({{"p_room", m_room}, {"p_user", m_user}, {"p_level", nullptr},
        {"p_title", text::sanitizeMessage(title, 20)}, {"p_color", m_color}}), [weak, title](auto r) {
        auto self = weak.lock();
        if (!self) return;
        self->m_busy = false;
        if (!r.success) { self->m_status->setString(r.error.c_str()); self->m_status->limitLabelWidth(330, .34f, .2f); return; }
        Notification::create(title.empty() ? "Cargo removido" : "Cargo salvo: " + title, NotificationIcon::Success, 2.f)->show();
        if (self->m_done) self->m_done();
        self->onClose(nullptr);
    });
}

// ================================================================= notes
CollabNotesPopup* CollabNotesPopup::create(std::string room, EditorUI* ui) {
    auto p = new CollabNotesPopup;
    if (p->init(std::move(room), ui)) { p->autorelease(); return p; }
    delete p;
    return nullptr;
}

bool CollabNotesPopup::init(std::string room, EditorUI* ui) {
    constexpr float w = 440.f, h = 290.f;
    if (!Popup::init(w, h)) return false;
    visual::fitPopup(m_mainLayer, {w, h});
    visual::stylePopup(m_mainLayer, m_bgSprite, {w, h}, {40, 46, 30});
    setTitle("Anotacoes do level", "goldFont.fnt", .6f, 16);
    setID("geobr-collab-notes-popup");
    m_room = std::move(room);
    m_ui = ui;
    auto menu = CCMenu::create();
    menu->setPosition({0, 0});
    m_mainLayer->addChild(menu, 2);
    m_input = TextInput::create(250, "Escreva a anotacao (fica no meio da tela)", "chatFont.fnt");
    m_input->setCommonFilter(CommonFilter::Any);
    m_input->setMaxCharCount(150);
    m_input->setPosition({150, 64});
    m_mainLayer->addChild(m_input);
    auto add = ui::makeTextButton("Anotar aqui", 110, "GJ_button_01.png", this, menu_selector(CollabNotesPopup::onAdd), .3f, 28);
    add->setPosition({360, 64});
    menu->addChild(add);
    for (int i = 0; i < 12; ++i) {
        auto swatch = ui::makePanel({16, 16}, geobr::collab::collabColor(i), 255);
        auto button = CCMenuItemSpriteExtra::create(swatch, this, menu_selector(CollabNotesPopup::onColor));
        button->setTag(i);
        button->setPosition({40.f + i * 21.f, 38});
        menu->addChild(button);
        m_swatches.push_back(button);
    }
    bool show = Mod::get()->getSettingValue<bool>("collab-anotacoes");
    auto toggle = ui::makeTextButton(show ? "Esconder no editor" : "Mostrar no editor", 130, "GJ_button_04.png", this, menu_selector(CollabNotesPopup::onToggleShow), .26f, 24);
    toggle->setPosition({360, 38});
    menu->addChild(toggle);
    m_status = ui::makeLabel("Cada membro pode anotar no level; todos veem.", "chatFont.fnt", .34f, {174, 209, 237});
    m_status->setPosition({w / 2, 14});
    m_mainLayer->addChild(m_status, 5);
    onColor(menu->getChildByTag(1));
    render();
    return true;
}

void CollabNotesPopup::onColor(CCObject* sender) {
    if (!sender) return;
    m_color = sender->getTag();
    for (auto swatch : m_swatches) swatch->setScale(swatch->getTag() == m_color ? 1.3f : 1.f);
}

void CollabNotesPopup::onToggleShow(CCObject* sender) {
    bool show = !Mod::get()->getSettingValue<bool>("collab-anotacoes");
    Mod::get()->setSettingValue<bool>("collab-anotacoes", show);
    if (auto button = typeinfo_cast<CCMenuItemSpriteExtra*>(sender))
        if (auto label = button->getNormalImage()->getChildByType<CCLabelBMFont>(0)) label->setString(show ? "Esconder no editor" : "Mostrar no editor");
}

void CollabNotesPopup::render() {
    if (m_view) m_view->removeFromParent();
    m_view = CCNode::create();
    m_mainLayer->addChild(m_view, 3);
    auto menu = CCMenu::create();
    menu->setPosition({0, 0});
    m_view->addChild(menu);
    auto notes = geobr::collab::roomNotes(m_room);
    constexpr int perPage = 4;
    int pages = std::max<int>(1, (static_cast<int>(notes.size()) + perPage - 1) / perPage);
    m_page = std::clamp(m_page, 0, pages - 1);
    if (notes.empty()) label(m_view, "Nenhuma anotacao ainda.", {220, 170}, .36f, 300, {190, 214, 240});
    int rank = geobr::collab::roomRank(m_room);
    for (int i = 0; i < perPage; ++i) {
        size_t index = static_cast<size_t>(m_page * perPage + i);
        if (index >= notes.size()) break;
        auto const& n = notes[index];
        float y = 232.f - i * 40.f;
        auto row = ui::makePanel({300, 36}, {24, 30, 22}, 245);
        row->setPosition({170, y});
        m_view->addChild(row);
        auto bar = CCLayerColor::create({geobr::collab::collabColor(n.color).r, geobr::collab::collabColor(n.color).g, geobr::collab::collabColor(n.color).b, 255}, 4, 30);
        bar->setPosition({24, y - 15});
        m_view->addChild(bar);
        label(m_view, n.name, {34, y + 9}, .26f, 120, geobr::collab::collabColor(n.color), true);
        label(m_view, n.body, {34, y - 6}, .34f, 280, {255, 255, 255}, true, "chatFont.fnt");
        auto go = ui::makeTextButton("Ir", 40, "GJ_button_02.png", this, menu_selector(CollabNotesPopup::onGo), .3f, 24);
        go->setTag(static_cast<int>(index));
        go->setPosition({350, y});
        menu->addChild(go);
        if (n.mine || rank >= 2) {
            auto del = ui::makeTextButton("Apagar", 60, "GJ_button_06.png", this, menu_selector(CollabNotesPopup::onRemove), .26f, 24);
            del->setTag(static_cast<int>(index));
            del->setPosition({402, y});
            menu->addChild(del);
        }
    }
    if (pages > 1) {
        for (int side = 0; side < 2; ++side) {
            auto b = ui::makeTextButton(side ? ">" : "<", 30, "GJ_button_04.png", this, menu_selector(CollabNotesPopup::onPage), .32f, 22);
            b->setTag(side ? 1 : -1);
            b->setPosition({side ? 420.f : 20.f, 172});
            b->setEnabled(side ? m_page + 1 < pages : m_page > 0);
            menu->addChild(b);
        }
    }
}

void CollabNotesPopup::onPage(CCObject* sender) { m_page += sender->getTag(); render(); }

void CollabNotesPopup::onGo(CCObject* sender) {
    auto notes = geobr::collab::roomNotes(m_room);
    auto index = static_cast<size_t>(sender->getTag());
    if (index >= notes.size()) return;
    geobr::collab::moveViewTo(m_ui, {notes[index].x, notes[index].y});
    onClose(nullptr);
}

void CollabNotesPopup::onAdd(CCObject*) {
    if (m_busy) return;
    if (!AccessService::get()->canChat()) { m_status->setString(AccessService::get()->reason().c_str()); return; }
    auto body = text::sanitizeMessage(EmoteSprite::translateUnicodeEmoji(m_input->getString()), 150);
    if (body.empty()) { m_status->setString("Escreva a anotacao primeiro."); return; }
    auto at = geobr::collab::viewCenter(m_ui);
    m_busy = true;
    m_status->setString("Salvando...");
    WeakRef<CollabNotesPopup> weak = this;
    m_request.rpc("geobr_collab_note_add", matjson::makeObject({{"p_room", m_room}, {"p_x", std::round(at.x)}, {"p_y", std::round(at.y)},
        {"p_body", body}, {"p_color", m_color}}), [weak](auto r) {
        auto self = weak.lock();
        if (!self) return;
        self->m_busy = false;
        if (!r.success) { self->m_status->setString(r.error.c_str()); self->m_status->limitLabelWidth(410, .34f, .2f); return; }
        geobr::collab::setRoomNotes(self->m_ui, r.value);
        self->m_input->setString("");
        self->m_status->setString("Anotacao salva no meio da tela.");
        self->m_page = 9999;
        self->render();
    });
}

void CollabNotesPopup::onRemove(CCObject* sender) {
    auto notes = geobr::collab::roomNotes(m_room);
    auto index = static_cast<size_t>(sender->getTag());
    if (index >= notes.size() || m_busy) return;
    m_busy = true;
    WeakRef<CollabNotesPopup> weak = this;
    m_request.rpc("geobr_collab_note_remove", matjson::makeObject({{"p_room", m_room}, {"p_id", notes[index].id}}), [weak](auto r) {
        auto self = weak.lock();
        if (!self) return;
        self->m_busy = false;
        if (!r.success) { self->m_status->setString(r.error.c_str()); return; }
        geobr::collab::setRoomNotes(self->m_ui, r.value);
        self->m_status->setString("Anotacao apagada.");
        self->render();
    });
}

// ============================================================= start pos
CollabStartPosPopup* CollabStartPosPopup::create(std::string room, EditorUI* ui) {
    auto p = new CollabStartPosPopup;
    if (p->init(std::move(room), ui)) { p->autorelease(); return p; }
    delete p;
    return nullptr;
}

bool CollabStartPosPopup::init(std::string room, EditorUI* ui) {
    constexpr float w = 420.f, h = 280.f;
    if (!Popup::init(w, h)) return false;
    visual::fitPopup(m_mainLayer, {w, h});
    visual::stylePopup(m_mainLayer, m_bgSprite, {w, h}, {30, 44, 70});
    setTitle("Start Pos", "goldFont.fnt", .6f, 16);
    setID("geobr-collab-startpos");
    m_room = std::move(room);
    m_ui = ui;
    render();
    return true;
}

void CollabStartPosPopup::render() {
    if (m_view) m_view->removeFromParent();
    m_view = CCNode::create();
    m_mainLayer->addChild(m_view, 3);
    auto menu = CCMenu::create();
    menu->setPosition({0, 0});
    m_view->addChild(menu);
    bool mode = geobr::collab::privateStartPosMode(m_room);
    auto toggle = ui::makeTextButton(mode ? "Novos start pos: SO MEUS" : "Novos start pos: DA SALA", 210, mode ? "GJ_button_05.png" : "GJ_button_04.png",
        this, menu_selector(CollabStartPosPopup::onMode), .3f, 28);
    toggle->setPosition({210, 240});
    menu->addChild(toggle);
    label(m_view, mode ? "Os start pos que voce colocar agora so voce ve (nao vao para a sala)." : "Os start pos que voce colocar vao para todos da sala.",
        {210, 216}, .3f, 390, ui::palette::TextSoft, false, "chatFont.fnt");
    auto list = geobr::collab::startPositions(m_ui);
    constexpr int perPage = 4;
    int pages = std::max<int>(1, (static_cast<int>(list.size()) + perPage - 1) / perPage);
    m_page = std::clamp(m_page, 0, pages - 1);
    if (list.empty()) label(m_view, "Nenhum start pos no level.", {210, 140}, .36f, 300, {190, 214, 240});
    for (int i = 0; i < perPage; ++i) {
        size_t index = static_cast<size_t>(m_page * perPage + i);
        if (index >= list.size()) break;
        auto const& sp = list[index];
        float y = 186.f - i * 36.f;
        auto row = ui::makePanel({250, 32}, sp.mine ? ccColor3B{60, 46, 20} : ccColor3B{22, 34, 56}, 245);
        row->setPosition({145, y});
        m_view->addChild(row);
        label(m_view, fmt::format("{}  x {:.0f}", sp.mine ? "Meu (privado)" : "Da sala", sp.pos.x), {30, y}, .3f, 230,
            sp.mine ? ccColor3B{255, 214, 110} : ccColor3B{190, 214, 240}, true);
        auto go = ui::makeTextButton("Ir", 40, "GJ_button_02.png", this, menu_selector(CollabStartPosPopup::onGo), .3f, 24);
        go->setTag(static_cast<int>(index));
        go->setPosition({300, y});
        menu->addChild(go);
        auto flip = ui::makeTextButton(sp.mine ? "Publicar" : "So meu", 70, sp.mine ? "GJ_button_01.png" : "GJ_button_05.png", this,
            menu_selector(CollabStartPosPopup::onToggle), .26f, 24);
        flip->setTag(static_cast<int>(index));
        flip->setPosition({362, y});
        menu->addChild(flip);
    }
    if (pages > 1) {
        for (int side = 0; side < 2; ++side) {
            auto b = ui::makeTextButton(side ? ">" : "<", 30, "GJ_button_04.png", this, menu_selector(CollabStartPosPopup::onPage), .32f, 22);
            b->setTag(side ? 1 : -1);
            b->setPosition({side ? 250.f : 170.f, 42});
            b->setEnabled(side ? m_page + 1 < pages : m_page > 0);
            menu->addChild(b);
        }
    }
    label(m_view, "\"So meu\" tira o start pos da sala e deixa so com voce; \"Publicar\" manda para a sala.", {210, 16}, .28f, 400,
        {174, 209, 237}, false, "chatFont.fnt");
}

void CollabStartPosPopup::onMode(CCObject*) {
    geobr::collab::setPrivateStartPosMode(m_room, !geobr::collab::privateStartPosMode(m_room));
    render();
}

void CollabStartPosPopup::onPage(CCObject* sender) { m_page += sender->getTag(); render(); }

void CollabStartPosPopup::onGo(CCObject* sender) {
    auto list = geobr::collab::startPositions(m_ui);
    auto index = static_cast<size_t>(sender->getTag());
    if (index >= list.size()) return;
    geobr::collab::moveViewTo(m_ui, list[index].pos);
    onClose(nullptr);
}

void CollabStartPosPopup::onToggle(CCObject* sender) {
    auto list = geobr::collab::startPositions(m_ui);
    auto index = static_cast<size_t>(sender->getTag());
    if (index >= list.size()) return;
    Ref<GameObject> object = list[index].object;
    bool makePrivate = !list[index].mine;
    if (!makePrivate) { geobr::collab::setStartPosPrivate(object, false); render(); return; }
    WeakRef<CollabStartPosPopup> weak = this;
    createQuickPopup("So meu", "Este start pos sai da sala (os outros deixam de ver) e fica so com voce. Continuar?", "Cancelar", "So meu",
        [weak, object](auto, bool yes) {
            auto self = weak.lock();
            if (!yes || !self) return;
            geobr::collab::setStartPosPrivate(object, true);
            self->render();
        });
}

} // namespace geobr
