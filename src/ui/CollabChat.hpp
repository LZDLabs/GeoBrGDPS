#pragma once
#include "../services/CloudService.hpp"
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/file.hpp>
#include <functional>

class EditorUI;

// 1.17.1 (Collab V2): the room's chat with @mentions (pings), GD 2.209
// emotes, pasted / picked images, cargos and message deletion; the room's
// notes, the start position workspace and the cargo editor.
namespace geobr {

class CollabChatPopup final : public geode::Popup {
public:
    static CollabChatPopup* create(std::string room);
private:
    std::string m_room, m_requestID, m_pendingBody;
    CloudRequest m_fetch, m_send, m_members, m_upload, m_delete;
    geode::async::TaskHolder<geode::utils::file::PickResult> m_picker;
    geode::ScrollLayer* m_list = nullptr;
    geode::TextInput* m_input = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    CCMenuItemSpriteExtra* m_submit = nullptr;
    cocos2d::CCNode* m_panel = nullptr;
    matjson::Value m_rows, m_memberRows;
    std::vector<std::string> m_ids, m_images;
    int m_rank = 1, m_page = 0, m_panelKind = 0;
    bool m_busy = false, m_fetchPending = false;
    bool init(std::string room);
    void fetch(float = 0);
    void fetchMembers();
    void render();
    void status(std::string const& text);
    void insert(std::string const& text);
    void showPanel(int kind);
    void send(std::string imagePath);
    void useImage(std::vector<uint8_t> bytes);
    void onSend(cocos2d::CCObject*);
    void onEmoji(cocos2d::CCObject*);
    void onMention(cocos2d::CCObject*);
    void onImage(cocos2d::CCObject*);
    void onPickEmoji(cocos2d::CCObject*);
    void onPickMention(cocos2d::CCObject*);
    void onPanelPage(cocos2d::CCObject*);
    void onPanelClose(cocos2d::CCObject*);
    void onDelete(cocos2d::CCObject*);
    void onOpenImage(cocos2d::CCObject*);
};

class CollabTitlePopup final : public geode::Popup {
public:
    static CollabTitlePopup* create(std::string room, matjson::Value member, std::function<void()> done);
private:
    std::string m_room, m_user;
    std::function<void()> m_done;
    CloudRequest m_request;
    geode::TextInput* m_input = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    cocos2d::CCLabelBMFont* m_preview = nullptr;
    std::vector<CCMenuItemSpriteExtra*> m_swatches;
    int m_color = 1;
    bool m_busy = false;
    bool init(std::string room, matjson::Value member, std::function<void()> done);
    void onColor(cocos2d::CCObject*);
    void onSave(cocos2d::CCObject*);
    void onClear(cocos2d::CCObject*);
    void save(std::string title);
    void refresh();
};

class CollabNotesPopup final : public geode::Popup {
public:
    static CollabNotesPopup* create(std::string room, EditorUI* ui);
private:
    std::string m_room;
    EditorUI* m_ui = nullptr;
    CloudRequest m_request;
    geode::TextInput* m_input = nullptr;
    cocos2d::CCNode* m_view = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    std::vector<CCMenuItemSpriteExtra*> m_swatches;
    int m_color = 1, m_page = 0;
    bool m_busy = false;
    bool init(std::string room, EditorUI* ui);
    void render();
    void onColor(cocos2d::CCObject*);
    void onAdd(cocos2d::CCObject*);
    void onGo(cocos2d::CCObject*);
    void onRemove(cocos2d::CCObject*);
    void onPage(cocos2d::CCObject*);
    void onToggleShow(cocos2d::CCObject*);
};

class CollabStartPosPopup final : public geode::Popup {
public:
    static CollabStartPosPopup* create(std::string room, EditorUI* ui);
private:
    std::string m_room;
    EditorUI* m_ui = nullptr;
    cocos2d::CCNode* m_view = nullptr;
    int m_page = 0;
    bool init(std::string room, EditorUI* ui);
    void render();
    void onMode(cocos2d::CCObject*);
    void onGo(cocos2d::CCObject*);
    void onToggle(cocos2d::CCObject*);
    void onPage(cocos2d::CCObject*);
};

} // namespace geobr
