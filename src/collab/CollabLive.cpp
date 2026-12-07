#include "CollabLive.hpp"
#include "../models/JsonModelUtils.hpp"
#include "../services/CloudService.hpp"
#include "CollabService.hpp"
#include "../ui/UIHelpers.hpp"
#include "../ui/GeoBRVisuals.hpp"

#include <Geode/Geode.hpp>
#include <Geode/binding/EditorUI.hpp>
#include <Geode/binding/FLAlertLayer.hpp>
#include <Geode/binding/GJGameLevel.hpp>
#include <Geode/binding/GameObject.hpp>
#include <Geode/binding/LevelEditorLayer.hpp>
#include <Geode/binding/LevelSettingsLayer.hpp>
#include <Geode/binding/LevelSettingsObject.hpp>
#include <Geode/binding/ButtonSprite.hpp>
#include <Geode/binding/CCMenuItemSpriteExtra.hpp>
#include <Geode/binding/TeleportPortalObject.hpp>
#include <Geode/binding/UndoObject.hpp>
#include <Geode/binding/GameObjectCopy.hpp>
#include <Geode/binding/MusicDownloadManager.hpp>
#include <Geode/binding/GJEffectManager.hpp>
#include <Geode/binding/ColorAction.hpp>
#include <Geode/binding/PlayerObject.hpp>
#include <Geode/binding/GameManager.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>
#include <Geode/binding/SimplePlayer.hpp>

#include <Geode/loader/Dirs.hpp>
#include <Geode/ui/Notification.hpp>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <regex>
#include <optional>
#include <random>
#include <unordered_map>
#include <unordered_set>

using namespace geode::prelude;

namespace geobr::collab {
namespace {

constexpr char const* UidKey = "geobr-collab-uid";
constexpr size_t MaxOpsPerRound = 1500;
constexpr char const* SettingsUid = "__settings";  // the level's music, synced like an object (host / ADMs only)
std::unordered_map<std::string, bool> s_canSave;
std::unordered_map<std::string, int> s_rank;  // 3 host, 2 ADM, 1 editor, 0 out / unknown

std::string uidOf(GameObject* object) {
    if (auto value = typeinfo_cast<CCString*>(object->getUserObject(UidKey))) return value->getCString();
    return {};
}

void setUid(GameObject* object, std::string const& uid) { object->setUserObject(UidKey, CCString::create(uid)); }

// The yellow teleport portal (object 749) is the exit GD creates by itself
// with every blue teleport portal (747). It is part of its blue portal and is
// never a live object of its own: sent on its own, every editor placed one
// more and the copies multiplied without end.
constexpr char const* ExtraKey = "geobr-collab-extra";  // made by GD along with another object
bool isYellowData(std::string const& data) { return data == "1,749" || data.starts_with("1,749,"); }
bool isYellow(GameObject* object) {
    if (!object) return false;
    if (object->m_objectID == 749) return true;
    auto portal = typeinfo_cast<TeleportPortalObject*>(object);
    return portal && portal->m_isYellowPortal;
}
bool isExtra(GameObject* object) { return isYellow(object) || object->getUserObject(ExtraKey); }
void markExtra(GameObject* object) { object->setUserObject(ExtraKey, CCString::create("1")); }

std::string randomPrefix() {
    static constexpr char alphabet[] = "abcdefghijklmnopqrstuvwxyz0123456789";
    std::random_device device;
    std::mt19937 rng(device());
    std::string out;
    for (int i = 0; i < 6; ++i) out += alphabet[rng() % 36];
    return out;
}

bool special(std::string const& uid) { return uid.starts_with("__"); }

// 1.17.1: the level's color channels, synced like an object (any editor).
constexpr char const* ColorsUid = "__colors";
// Start positions only this player has (not sent to the room).
constexpr char const* PrivateKey = "geobr-collab-private";
bool isPrivate(GameObject* object) { return object && object->getUserObject(PrivateKey); }
void markPrivate(GameObject* object, bool on) { object->setUserObject(PrivateKey, on ? CCString::create("1") : nullptr); }
std::unordered_map<std::string, std::vector<std::string>> s_privateLoaded;  // room -> saved private objects

// The object string without the given keys (key,value pairs).
std::string dropKeys(std::string const& data, std::initializer_list<std::string_view> keys) {
    std::string out;
    out.reserve(data.size());
    size_t start = 0;
    while (start <= data.size()) {
        auto keyEnd = data.find(',', start);
        if (keyEnd == std::string::npos) { if (start < data.size()) { if (!out.empty()) out += ','; out += data.substr(start); } break; }
        auto valueEnd = data.find(',', keyEnd + 1);
        if (valueEnd == std::string::npos) valueEnd = data.size();
        std::string_view key(data.data() + start, keyEnd - start);
        if (std::find(keys.begin(), keys.end(), key) == keys.end()) {
            if (!out.empty()) out += ',';
            out.append(data, start, valueEnd - start);
        }
        start = valueEnd + 1;
    }
    return out;
}
// GD gives each editor its own numbers for these (color key indexes 155 / 156,
// linked group 108). They changed on every round trip, so every editor saw
// "changes" nobody made and sent them again without end: the room filled with
// copies. Sent without 155 / 156 and compared without 108.
std::string wireOf(std::string const& data) { return dropKeys(data, {"155", "156"}); }
std::string cmpOf(std::string const& data) { return dropKeys(data, {"155", "156", "108"}); }

// Object string compared with rounding (the level save and the live object
// strings can differ in decimals, e.g. rotation -23 vs -23.02) and key order.
std::string matchKey(std::string const& raw) {
    auto data = cmpOf(raw);
    std::vector<std::string> parts;
    size_t start = 0;
    while (true) {
        auto comma = data.find(',', start);
        parts.push_back(data.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    static std::regex const number(R"(-?\d+(\.\d+)?)");
    std::vector<std::string> pairs;
    for (size_t i = 0; i + 1 < parts.size(); i += 2) {
        auto value = parts[i + 1];
        if (std::regex_match(value, number)) value = fmt::format("{:.1f}", std::round(std::strtod(value.c_str(), nullptr) * 10.0) / 10.0 + 0.0);
        pairs.push_back(parts[i] + "=" + value);
    }
    std::sort(pairs.begin(), pairs.end());
    std::string key;
    for (auto const& pair : pairs) key += pair + ";";
    return key;
}

// ------------------------------------------------------------------ trace
// Each step of the live session goes to a small file, flushed line by line,
// so a crash leaves the last step on disk. On the next start, an unfinished
// trace (no END) and the tail of the previous Geode log are sent to the
// server for diagnosis (tokens removed), then the file is renamed.
std::filesystem::path tracePath() { return geobr6::stdp(Mod::get()->getSaveDir()) / "collab-trace.txt"; }
std::ofstream s_trace;
size_t s_traceLines = 0;

void trace(std::string const& line) {
    if (!s_trace.is_open()) s_trace.open(tracePath(), std::ios::app);
    if (!s_trace) return;
    if (++s_traceLines > 20000) {  // keep the file small
        s_trace.close();
        s_trace.open(tracePath(), std::ios::trunc);
        s_traceLines = 0;
        s_trace << "TRUNC" << std::endl;
    }
    s_trace << std::time(nullptr) << ' ' << line << std::endl;
}

void traceBegin(std::string const& room) {
    s_trace.close();
    s_trace.open(tracePath(), std::ios::trunc);
    s_traceLines = 0;
#if defined(GEODE_IS_WINDOWS)
    constexpr char const* platform = "win";
#elif defined(GEODE_IS_ANDROID)
    constexpr char const* platform = "android";
#else
    constexpr char const* platform = "other";
#endif
    trace(fmt::format("BEGIN {} {} {}", Mod::get()->getVersion().toVString(), platform, room));
}

void traceEnd() {
    trace("END");
    s_trace.close();
}

std::deque<std::string> tailOf(std::filesystem::path const& path, size_t count) {
    std::deque<std::string> lines;
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);) {
        lines.push_back(line.size() > 600 ? line.substr(0, 600) + "..." : line);
        if (lines.size() > count) lines.pop_front();
    }
    return lines;
}

std::string redact(std::string text) {
    static std::regex const jwt(R"(eyJ[A-Za-z0-9_\-]+\.[A-Za-z0-9_\-]+\.[A-Za-z0-9_\-]+)");
    static std::regex const key(R"((apikey|authorization|password|token)(["']?\s*[:=]\s*)[^\s,;"']+)", std::regex::icase);
    text = std::regex_replace(text, jwt, "<jwt>");
    return std::regex_replace(text, key, "$1$2<oculto>");
}

std::filesystem::path previousGeodeLog() {
    std::error_code ec;
    std::vector<std::filesystem::directory_entry> logs;
    for (auto const& entry : std::filesystem::directory_iterator(geobr6::stdp(dirs::getGeodeLogDir()), ec))
        if (entry.is_regular_file(ec) && entry.path().extension() == ".log") logs.push_back(entry);
    if (logs.size() < 2) return {};
    std::sort(logs.begin(), logs.end(), [](auto const& a, auto const& b) {
        std::error_code e1, e2;
        return a.last_write_time(e1) > b.last_write_time(e2);
    });
    return logs[1].path();  // [0] is this session's log
}

// Music of the level (lives in the level / level settings, not in an object).
std::string settingsOf(LevelEditorLayer* editor) {
    auto level = editor->m_level;
    auto settings = editor->m_levelSettings;
    if (!level || !settings) return {};
    // Music plus the level settings (start game mode, speed, mini, dual,
    // mirror, 2 players, platformer, background / ground / font).
    return matjson::makeObject({
        {"a", level->m_audioTrack}, {"s", level->m_songID}, {"o", settings->m_songOffset},
        {"fi", settings->m_fadeIn}, {"fo", settings->m_fadeOut},
        {"gm", settings->m_startMode}, {"sp", static_cast<int>(settings->m_startSpeed)},
        {"mi", settings->m_startMini}, {"du", settings->m_startDual}, {"mr", settings->m_mirrorMode},
        {"rg", settings->m_rotateGameplay}, {"tp", settings->m_twoPlayerMode}, {"pf", settings->m_platformerMode},
        {"bg", settings->m_backgroundIndex}, {"gr", settings->m_groundIndex}, {"ft", settings->m_fontIndex},
        {"mg", settings->m_middleGroundIndex}, {"fl", settings->m_isFlipped}, {"rv", settings->m_reverseGameplay},
    }).dump(matjson::NO_INDENTATION);
}

// The level settings window is open here (its own copy of the values).
bool settingsOpen() {
    auto scene = CCDirector::sharedDirector()->getRunningScene();
    if (!scene) return false;
    for (auto child : CCArrayExt<CCNode*>(scene->getChildren())) if (typeinfo_cast<LevelSettingsLayer*>(child)) return true;
    return false;
}

// The level's color channels (start colors) as GD saves them (kS38).
std::string colorsOf(LevelEditorLayer* editor) {
    auto settings = editor ? editor->m_levelSettings : nullptr;
    if (!settings || !settings->m_effectManager) return {};
    std::string save = settings->getSaveString();
    auto at = save.find("kS38,");
    if (at == std::string::npos) return {};
    at += 5;
    auto end = save.find(',', at);
    auto colors = save.substr(at, end == std::string::npos ? std::string::npos : end - at);
    std::erase(colors, '\0');
    return colors;
}

// Sets the channels in the level's start colors, then the editor redraws them.
bool applyColorsTo(LevelEditorLayer* editor, std::string const& colors) {
    auto settings = editor ? editor->m_levelSettings : nullptr;
    if (!settings || !settings->m_effectManager || colors.empty() || colors.size() > 60000) return false;
    size_t start = 0, applied = 0;
    while (start < colors.size()) {
        auto end = colors.find('|', start);
        if (end == std::string::npos) end = colors.size();
        auto one = colors.substr(start, end - start);
        start = end + 1;
        int id = 0;
        size_t at = 0;
        while (at < one.size()) {  // key_value_key_value..., the channel is key 6
            auto keyEnd = one.find('_', at);
            if (keyEnd == std::string::npos) break;
            auto valueEnd = one.find('_', keyEnd + 1);
            if (valueEnd == std::string::npos) valueEnd = one.size();
            if (one.compare(at, keyEnd - at, "6") == 0) id = std::atoi(one.substr(keyEnd + 1, valueEnd - keyEnd - 1).c_str());
            at = valueEnd + 1;
        }
        if (id <= 0 || id > 1101) continue;
        if (auto action = settings->m_effectManager->getColorAction(id)) { action->setupFromString(one); ++applied; }
    }
    if (applied) editor->updateLevelColors();
    return applied > 0;
}

// A GD window that edits colors or settings is open (its own copy of the values).
bool colorsBusy() {
    auto scene = CCDirector::sharedDirector()->getRunningScene();
    if (!scene) return false;
    for (auto child : CCArrayExt<CCNode*>(scene->getChildren()))
        if (typeinfo_cast<LevelSettingsLayer*>(child) || typeinfo_cast<GJColorSetupLayer*>(child) || typeinfo_cast<ColorSelectPopup*>(child)) return true;
    return false;
}

std::string saveOf(GameObject* object, LevelEditorLayer* editor) {
    std::string data = object->getSaveString(editor);
    std::erase(data, '\0');
    return data;
}

std::vector<GameObject*> objectsOf(LevelEditorLayer* editor) {
    std::vector<GameObject*> out;
    if (editor && editor->m_objects)
        for (auto object : CCArrayExt<GameObject*>(editor->m_objects)) if (object) out.push_back(object);
    return out;
}

// The objects the room keeps (yellow portals and other objects GD made along
// with another one come with it, so they are left out).
std::vector<GameObject*> syncedObjectsOf(LevelEditorLayer* editor) {
    std::vector<GameObject*> out;
    for (auto object : objectsOf(editor)) if (!isExtra(object) && !isPrivate(object)) out.push_back(object);
    return out;
}

std::filesystem::path privatePath(std::string const& room) {
    std::string safe;
    for (char c : room) if (std::isalnum(static_cast<unsigned char>(c)) || c == '-') safe += c;
    return geobr6::stdp(Mod::get()->getSaveDir()) / ("collab-startpos-" + safe + ".txt");
}

bool privateMode(std::string const& room) { return Mod::get()->getSavedValue<bool>("collab-private-sp-" + room, false); }

// Yellow portals that no blue portal owns: the copies left by the old
// collab loop. GD does not let the player delete them.
std::vector<GameObject*> looseYellowPortals(LevelEditorLayer* editor) {
    std::unordered_set<GameObject*> owned;
    std::vector<GameObject*> yellows;
    for (auto object : objectsOf(editor)) {
        if (isYellow(object)) { yellows.push_back(object); continue; }
        if (auto portal = typeinfo_cast<TeleportPortalObject*>(object); portal && portal->m_orangePortal) owned.insert(portal->m_orangePortal);
    }
    std::erase_if(yellows, [&](GameObject* object) { return owned.contains(object); });
    return yellows;
}

// Removes them directly (the editor's Delete skips yellow portals). Each one
// is held until the end and goes through the undo list, then the history is
// cleared: removal without undo freed objects other mods still used.
size_t removeLoose(LevelEditorLayer* editor) {
    if (!editor || !editor->m_objects) return 0;
    auto loose = looseYellowPortals(editor);
    if (loose.empty()) return 0;
    if (editor->m_editorUI) editor->m_editorUI->deselectAll();
    std::vector<Ref<GameObject>> keep(loose.begin(), loose.end());
    size_t removed = 0;
    for (auto const& object : keep) {
        if (!editor->m_objects->containsObject(object)) continue;
        if (auto portal = typeinfo_cast<TeleportPortalObject*>(object.data())) portal->m_orangePortal = nullptr;
        editor->removeObject(object, false);
        ++removed;
    }
    if (editor->m_undoObjects) editor->m_undoObjects->removeAllObjects();
    if (editor->m_redoObjects) editor->m_redoObjects->removeAllObjects();
    return removed;
}

struct Op { std::string uid; std::optional<std::string> data; std::optional<std::string> previous; };

std::unordered_map<std::string, std::vector<NoteInfo>> s_notes;  // room -> notes (1.17.1)

constexpr IconType PlayTypes[] = {IconType::Cube, IconType::Ship, IconType::Ball, IconType::Ufo, IconType::Wave,
    IconType::Robot, IconType::Spider, IconType::Swing, IconType::Jetpack};
constexpr char const* PlayKeys[] = {"", "ship", "ball", "ufo", "wave", "robot", "spider", "swing", "jetpack"};

// Undo / redo lists of the editor, kept while the room changes objects.
struct History { Ref<CCArray> undo, redo; };

class LiveSession final : public CCNode {
    EditorUI* m_ui = nullptr;
    std::string m_room, m_prefix;
    int m_counter = 0;
    int64_t m_seq = 0;
    bool m_ready = false, m_busy = false, m_again = false;
    std::time_t m_busySince = 0, m_lastLoad = 0, m_startedAt = 0;
    std::unordered_map<std::string, std::string> m_known;  // uid -> object string the room has (compare form)
    struct Cursor { CCNode* node = nullptr; CCPoint pos; };
public:
    ~LiveSession() override { traceEnd(); }
private:
    std::unordered_map<std::string, Cursor> m_cursors;      // member name -> tag (on the UI, over the level)
    CCNode* m_cursorLayer = nullptr;
    // Remote changes waiting until it is safe to apply them (playtest, the
    // object selected / in a popup here): uid -> latest data (nullopt = deleted).
    std::unordered_map<std::string, std::optional<std::string>> m_deferred;
    std::string m_roomSettings;  // the room's level settings as last received
    bool m_flushQueued = false;
    static constexpr size_t MaxAppliedPerFlush = 400;
    std::vector<Op> m_pending;
    CloudRequest m_request, m_clean;
    CCLabelBMFont* m_status = nullptr;
    // 1.17: room generation (a change reloads the room), role, chat.
    int64_t m_gen = -1;
    bool m_removed = false, m_viewOnly = false;
    std::string m_chatAt;       // newest chat message seen (server time)
    int m_unread = 0;
    CCNode* m_toastLayer = nullptr;
    std::vector<CCNode*> m_toasts;
    // 1.17.1: colors, notes, playtests, song download, private start positions.
    std::string m_roomColors;
    int m_notesRev = -1;
    int m_songWait = 0;
    std::time_t m_songSince = 0;
    bool m_reloadAfterPlay = false, m_dupesChecked = false, m_privateDone = false, m_showNotes = true;
    CloudRequest m_side;
    struct Ghost { CCNode* node = nullptr; CCPoint target, shown; int mode = -1; };
    std::unordered_map<std::string, Ghost> m_ghosts;  // user id -> playtest icon
    CCNode* m_ghostLayer = nullptr;
    CCNode* m_noteLayer = nullptr;
    struct NoteView { CCNode* node = nullptr; CCPoint pos; };
    std::vector<NoteView> m_noteViews;
    std::string m_privateSaved;
    std::unordered_set<std::string> m_toasted;  // chat ids already shown as a ping

public:
    static LiveSession* create(EditorUI* ui, std::string const& room) {
        auto node = new LiveSession;
        if (node->init(ui, room)) { node->autorelease(); return node; }
        delete node;
        return nullptr;
    }

    bool init(EditorUI* ui, std::string const& room) {
        if (!CCNode::init()) return false;
        m_ui = ui;
        m_room = room;
        m_prefix = randomPrefix();
        setID("geobr-collab-live");
        traceBegin(room);
        auto win = CCDirector::sharedDirector()->getWinSize();
        m_status = CCLabelBMFont::create("Collab ao vivo: conectando...", "chatFont.fnt");
        m_status->setScale(.55f);
        m_status->setColor({120, 255, 160});
        m_status->setPosition({win.width / 2.f, win.height - 40.f});
        m_status->setID("geobr-collab-live-status");
        // Everything this session shows lives inside this node (one child of
        // the EditorUI), so GD and other mods never meet unknown nodes elsewhere.
        m_noteLayer = CCNode::create();
        m_noteLayer->setID("geobr-collab-notes");
        addChild(m_noteLayer, 0);
        m_cursorLayer = CCNode::create();
        m_cursorLayer->setID("geobr-collab-cursors");
        addChild(m_cursorLayer, 1);
        m_ghostLayer = CCNode::create();
        m_ghostLayer->setID("geobr-collab-playtests");
        addChild(m_ghostLayer, 1);
        addChild(m_status, 2);
        m_toastLayer = CCNode::create();
        m_toastLayer->setID("geobr-collab-chat-toasts");
        addChild(m_toastLayer, 3);
        schedule(schedule_selector(LiveSession::tick), 1.f);
        scheduleUpdate();
        m_startedAt = std::time(nullptr);  // the room loads once the editor has settled (see tick)
        return true;
    }

    LevelEditorLayer* editor() const { return m_ui ? m_ui->m_editorLayer : nullptr; }

    void status(std::string const& text) { if (m_status) m_status->setString(text.c_str()); }

    std::string newUid() { return fmt::format("{}.{}", m_prefix, ++m_counter); }

    bool canSave() const { auto it = s_canSave.find(m_room); return it != s_canSave.end() && it->second; }

    // The editor finished opening (transition over, running) and other mods had
    // a moment to set up their own editor state before the room changes objects.
    bool settled(std::time_t now) const {
        auto ed = editor();
        if (!ed || !m_ui || !ed->isRunning() || !m_ui->isRunning()) return false;
        if (ed->getParent() != CCDirector::sharedDirector()->getRunningScene()) return false;
        return now - m_startedAt >= 2;
    }

    bool playing() const { auto ed = editor(); return ed && ed->m_playbackMode != PlaybackMode::Not; }

    // Full reload only: undo/redo entries can point at objects the room replaced.
    void clearHistory() {
        auto ed = editor();
        if (!ed) return;
        if (ed->m_undoObjects) ed->m_undoObjects->removeAllObjects();
        if (ed->m_redoObjects) ed->m_redoObjects->removeAllObjects();
    }

    History saveHistory() {
        History h;
        auto ed = editor();
        if (!ed) return h;
        // Shallow copies: CCArray::createWithArray copies every element, and
        // UndoObject has no copy (null element -> crash in retain).
        auto shallow = [](CCArray* from) { auto list = CCArray::create(); list->addObjectsFromArray(from); return list; };
        if (ed->m_undoObjects) h.undo = shallow(ed->m_undoObjects);
        if (ed->m_redoObjects) h.redo = shallow(ed->m_redoObjects);
        return h;
    }

    // Puts the player's undo / redo lists back after the room changed objects
    // (1.17 cleared them on every change, so nobody could undo their own
    // actions). What the room did itself (its delete) is not in them; a
    // replaced object is swapped for its new copy, and an entry that needs an
    // object the room deleted (or has a newer copy of) goes away.
    void restoreHistory(History const& h, std::unordered_map<GameObject*, GameObject*> const& replaced, std::unordered_set<std::string> const& placed) {
        auto ed = editor();
        if (!ed) return;
        std::unordered_set<GameObject*> level;
        if (!placed.empty()) for (auto object : objectsOf(ed)) level.insert(object);
        auto affected = [&](GameObject* object) -> int {  // 0 keep, 1 swap, 2 drop
            if (!object) return 0;
            if (auto it = replaced.find(object); it != replaced.end()) return it->second ? 1 : 2;
            if (!placed.empty() && !level.contains(object)) {
                auto uid = uidOf(object);
                if (!uid.empty() && placed.contains(uid)) return 2;
            }
            return 0;
        };
        auto fix = [&](CCArray* saved, CCArray* target) {
            if (!target) return;
            target->removeAllObjects();
            if (!saved) return;
            for (auto item : CCArrayExt<CCObject*>(saved)) {
                auto entry = typeinfo_cast<UndoObject*>(item);
                if (!entry) { if (item) target->addObject(item); continue; }
                bool drop = entry->m_objectCopy && affected(entry->m_objectCopy->m_object) != 0;
                if (!drop && entry->m_objects) {
                    for (unsigned i = 0; i < entry->m_objects->count() && !drop; ++i) {
                        auto item = entry->m_objects->objectAtIndex(i);
                        if (auto copy = typeinfo_cast<GameObjectCopy*>(item)) { if (affected(copy->m_object)) drop = true; continue; }
                        auto object = typeinfo_cast<GameObject*>(item);
                        auto what = affected(object);
                        if (what == 1) entry->m_objects->replaceObjectAtIndex(i, replaced.at(object));
                        else if (what == 2) drop = true;
                    }
                }
                if (!drop) target->addObject(entry);
            }
        };
        fix(h.undo.data(), ed->m_undoObjects);
        fix(h.redo.data(), ed->m_redoObjects);
    }

    void applySettings(std::string const& data) {
        auto ed = editor();
        if (!ed || !ed->m_level || !ed->m_levelSettings) return;
        auto parsed = matjson::parse(data);
        if (!parsed) return;
        auto const& v = parsed.unwrap();
        auto settings = ed->m_levelSettings;
        log::info("Collab ao vivo: configuracoes da sala {}", data);
        m_roomSettings = data;
        auto before = settingsOf(ed);
        // The song lives in the level; the settings window edits the level its
        // settings object points to, which can be another object: set both.
        for (auto level : {ed->m_level, settings->m_level}) {
            if (!level) continue;
            level->m_audioTrack = static_cast<int>(jsonutil::integerOr(v, "a", level->m_audioTrack));
            level->m_songID = static_cast<int>(jsonutil::integerOr(v, "s", level->m_songID));
        }
        auto num = [&](char const* key, int fallback) { return static_cast<int>(jsonutil::integerOr(v, key, fallback)); };
        auto flag = [&](char const* key, bool fallback) { return jsonutil::boolOr(v, key, fallback); };
        settings->m_songOffset = static_cast<float>(v["o"].asDouble().unwrapOr(settings->m_songOffset));
        settings->m_fadeIn = flag("fi", settings->m_fadeIn);
        settings->m_fadeOut = flag("fo", settings->m_fadeOut);
        settings->m_startMode = std::clamp(num("gm", settings->m_startMode), 0, 7);
        settings->m_startSpeed = static_cast<Speed>(std::clamp(num("sp", static_cast<int>(settings->m_startSpeed)), 0, 4));
        settings->m_startMini = flag("mi", settings->m_startMini);
        settings->m_startDual = flag("du", settings->m_startDual);
        settings->m_mirrorMode = flag("mr", settings->m_mirrorMode);
        settings->m_rotateGameplay = flag("rg", settings->m_rotateGameplay);
        settings->m_twoPlayerMode = flag("tp", settings->m_twoPlayerMode);
        settings->m_platformerMode = flag("pf", settings->m_platformerMode);
        settings->m_backgroundIndex = std::max(0, num("bg", settings->m_backgroundIndex));
        settings->m_groundIndex = std::max(0, num("gr", settings->m_groundIndex));
        settings->m_fontIndex = std::max(0, num("ft", settings->m_fontIndex));
        settings->m_middleGroundIndex = std::max(0, num("mg", settings->m_middleGroundIndex));
        settings->m_isFlipped = flag("fl", settings->m_isFlipped);
        settings->m_reverseGameplay = flag("rv", settings->m_reverseGameplay);
        auto after = settingsOf(ed);
        m_known[SettingsUid] = after;
        noticeSong(ed->m_level->m_songID);
        // Like closing the settings window: the editor redraws background,
        // ground, font and mode. At the start of a frame, never in playtest.
        if (after != before) {
            WeakRef<LiveSession> weak = this;
            Loader::get()->queueInMainThread([weak] {
                auto self = weak.lock();
                if (!self) return;
                auto ed = self->editor();
                if (ed && !self->playing() && !settingsOpen()) { trace("configuracoes aplicadas"); ed->levelSettingsUpdated(); }
            });
        }
    }

    // The room's color channels, here (the editor redraws them).
    void applyColors(std::string const& data) {
        auto ed = editor();
        if (!ed || data.empty()) return;
        m_roomColors = data;
        if (colorsOf(ed) != data) {
            trace("cores");
            applyColorsTo(ed, data);
        }
        m_known[ColorsUid] = colorsOf(ed);
    }

    // The room's song is not on this device yet: GD downloads it and the
    // player is told (once, and again when it is ready). Nothing when it is.
    void noticeSong(int id) {
        if (id <= 0 || id == m_songWait) return;
        auto music = MusicDownloadManager::sharedState();
        if (!music || music->isSongDownloaded(id)) return;
        m_songWait = id;
        m_songSince = std::time(nullptr);
        trace(fmt::format("baixando musica {}", id));
        Notification::create(fmt::format("Collab: baixando a musica da sala ({})...", id), NotificationIcon::Loading, 3.f)->show();
        if (music->getSongInfoObject(id)) music->downloadSong(id);
        else music->getSongInfo(id, true);
    }

    void checkSong(std::time_t now) {
        if (!m_songWait) return;
        auto music = MusicDownloadManager::sharedState();
        if (music && music->isSongDownloaded(m_songWait)) {
            Notification::create("Collab: musica da sala baixada", NotificationIcon::Success, 2.f)->show();
            m_songWait = 0;
        }
        else if (now - m_songSince > 180) m_songWait = 0;
    }

    // Someone who cannot change the room's settings changed them here: back to
    // the room's. A member in view-only mode gets the room's colors back too.
    void keepRoomSettings() {
        auto ed = editor();
        if (!ed) return;
        if (!canSave() && !m_roomSettings.empty() && !settingsOpen()) {
            auto it = m_known.find(SettingsUid);
            if (it != m_known.end() && settingsOf(ed) != it->second) applySettings(m_roomSettings);
        }
        if (m_viewOnly && !m_roomColors.empty() && !colorsBusy()) {
            auto it = m_known.find(ColorsUid);
            if (it != m_known.end() && colorsOf(ed) != it->second) applyColors(m_roomColors);
        }
    }

    // Object changes are made at the start of a frame (like a touch), never in
    // the middle of the editor's own per-frame updates.
    void queueFlush() {
        if (m_flushQueued || m_deferred.empty()) return;
        m_flushQueued = true;
        WeakRef<LiveSession> weak = this;
        Loader::get()->queueInMainThread([weak] {
            if (auto self = weak.lock()) { self->m_flushQueued = false; self->flushDeferred(); }
        });
    }

    // ------------------------------------------------------------- start
    void load() {
        m_busy = true;
        m_busySince = m_lastLoad = std::time(nullptr);
        m_request.rpc("geobr_collab_live_load", matjson::makeObject({{"p_room", m_room}}), [this](auto r) {
            m_busy = false;
            if (!r.success) { trace("load erro " + r.error); log::warn("Collab ao vivo: load falhou: {}", r.error); status("Collab: " + r.error); return; }
            s_canSave[m_room] = jsonutil::boolOr(r.value, "can_save", false);
            auto seq = jsonutil::integerOr(r.value, "seq");
            auto objects = r.value["objects"].asArray();
            if (seq == 0 && (!objects || objects.unwrap().empty())) { seed(); return; }
            log::info("Collab ao vivo: sala {} seq {} com {} itens (salvar: {})", m_room, seq, objects ? objects.unwrap().size() : 0, canSave());
            trace(fmt::format("load seq {} itens {} salvar {}", seq, objects ? objects.unwrap().size() : 0, canSave()));
            if (objects) rebuild(objects.unwrap());
            trace("load ok");
            m_seq = seq;
            m_ready = true;
            loadPrivate();
            if (auto ed = editor(); ed && ed->m_level) noticeSong(ed->m_level->m_songID);
            status("Collab ao vivo");
        });
    }

    // First editor in a room without live objects: the room starts from this level.
    void seed() {
        auto ed = editor();
        if (!ed) return;
        auto list = matjson::Value::array();
        int index = 0;
        m_known.clear();
        for (auto object : syncedObjectsOf(ed)) {
            auto uid = fmt::format("s{}", index++);
            setUid(object, uid);
            auto data = saveOf(object, ed);
            m_known[uid] = cmpOf(data);
            list.push(matjson::makeObject({{"u", uid}, {"d", wireOf(data)}}));
        }
        if (canSave()) {
            auto settings = settingsOf(ed);
            m_known[SettingsUid] = settings;
            list.push(matjson::makeObject({{"u", SettingsUid}, {"d", settings}}));
        }
        if (auto colors = colorsOf(ed); !colors.empty()) {
            m_known[ColorsUid] = colors;
            list.push(matjson::makeObject({{"u", ColorsUid}, {"d", colors}}));
        }
        m_busy = true;
        m_busySince = std::time(nullptr);
        m_request.rpc("geobr_collab_live_seed", matjson::makeObject({{"p_room", m_room}, {"p_objects", list}}), [this](auto r) {
            m_busy = false;
            if (!r.success) { log::warn("Collab ao vivo: seed falhou: {}", r.error); status("Collab: " + r.error); return; }
            if (!jsonutil::boolOr(r.value, "ok", false)) { load(); return; }  // someone seeded first
            log::info("Collab ao vivo: sala iniciada com este level");
            m_seq = jsonutil::integerOr(r.value, "seq", 1);
            m_ready = true;
            loadPrivate();
            status("Collab ao vivo");
        });
    }

    // Makes the editor's objects the room's live objects. Objects already
    // identical here only get the room's id; the rest are removed / created.
    void rebuild(std::vector<matjson::Value> const& objects) {
        auto ed = editor();
        if (!ed) return;
        trace("rebuild inicio");
        m_ui->deselectAll();
        m_known.clear();
        m_deferred.clear();
        struct Local { GameObject* object; std::string data; };
        std::unordered_map<std::string, std::vector<Local>> local;
        for (auto object : syncedObjectsOf(ed)) {
            auto data = saveOf(object, ed);
            local[matchKey(data)].push_back({object, data});
        }
        std::vector<std::pair<std::string, std::string>> missing;
        size_t matched = 0;
        for (auto const& o : objects) {
            auto uid = jsonutil::stringOr(o, "u");
            auto data = jsonutil::stringOr(o, "d");
            if (uid == SettingsUid) { trace("musica " + data); applySettings(data); continue; }
            if (uid == ColorsUid) { if (!data.empty()) applyColors(data); continue; }
            if (special(uid) || uid.empty() || data.empty() || isYellowData(data)) continue;
            if (auto it = local.find(matchKey(data)); it != local.end() && !it->second.empty()) {
                auto const& here = it->second.back();
                setUid(here.object, uid);
                m_known[uid] = cmpOf(here.data);  // what this editor has (no change to send)
                it->second.pop_back();
                ++matched;
                continue;
            }
            missing.emplace_back(uid, data);
        }
        std::vector<GameObject*> leftovers;
        for (auto& [key, list] : local) for (auto const& here : list) { trace("apagar local " + here.data); leftovers.push_back(here.object); }
        trace(fmt::format("rebuild iguais {} apagar {} criar {}", matched, leftovers.size(), missing.size()));
        removeSafely(leftovers);
        for (auto const& [uid, data] : missing) place(uid, data);
        clearHistory();
        trace("rebuild fim");
    }

    // Deletes objects the way a player does (select, then Delete), which GD
    // handles for any object, also the ones off screen. LevelEditorLayer::
    // removeObject alone crashed on objects loaded with the level and not on
    // screen (crash reports). The player's selection is kept. The undo lists
    // are the caller's (saveHistory / restoreHistory, or a full reload).
    void removeSafely(std::vector<GameObject*> const& targets) {
        auto ed = editor();
        if (!ed || !m_ui || targets.empty()) return;
        std::vector<Ref<GameObject>> keep;
        if (m_ui->m_selectedObject) keep.emplace_back(m_ui->m_selectedObject);
        if (m_ui->m_selectedObjects)
            for (auto object : CCArrayExt<GameObject*>(m_ui->m_selectedObjects)) if (object) keep.emplace_back(object);
        std::vector<Ref<GameObject>> alive(targets.begin(), targets.end());  // valid until the end of this call
        m_ui->deselectAll();
        // Every editor layer, unlocked, while the room deletes: an object on a
        // locked or other layer stayed, and the next round sent it as a new
        // object (the copies that filled rooms in 1.17).
        auto layer = ed->m_currentLayer;
        auto locked = ed->m_lockedLayers;
        ed->m_currentLayer = -1;
        std::fill(ed->m_lockedLayers.begin(), ed->m_lockedLayers.end(), false);
        auto list = CCArray::create();
        for (auto const& object : alive) list->addObject(object);
        trace(fmt::format("apagar {}", list->count()));
        m_ui->selectObjects(list, true);
        m_ui->onDeleteSelected(nullptr);
        m_ui->deselectAll();
        ed->m_currentLayer = layer;
        ed->m_lockedLayers = locked;
        // What Delete skipped goes directly (held until the end of this call).
        std::unordered_set<CCObject*> present;
        if (ed->m_objects) for (auto object : CCArrayExt<CCObject*>(ed->m_objects)) present.insert(object);
        size_t left = 0;
        for (auto const& object : alive) {
            if (!present.contains(object.data())) continue;
            ++left;
            if (auto portal = typeinfo_cast<TeleportPortalObject*>(object.data()); portal && portal->m_orangePortal) {
                Ref<GameObject> exit = portal->m_orangePortal;
                portal->m_orangePortal = nullptr;
                if (present.contains(exit.data())) ed->removeObject(exit, false);
            }
            ed->removeObject(object, false);
        }
        if (left) trace(fmt::format("apagar: {} removidos direto", left));
        auto again = CCArray::create();
        std::unordered_set<CCObject*> still;
        if (ed->m_objects) for (auto object : CCArrayExt<CCObject*>(ed->m_objects)) still.insert(object);
        for (auto const& object : keep) if (object && still.contains(object.data())) again->addObject(object);
        if (again->count()) m_ui->selectObjects(again, true);
        trace("apagar ok");
    }

    GameObject* place(std::string const& uid, std::string const& data) {
        auto ed = editor();
        if (!ed || uid.empty() || data.empty()) return nullptr;
        if (isYellowData(data)) { trace("place amarelo ignorado " + uid); m_known.erase(uid); return nullptr; }
        trace("place " + uid + " " + data);
        auto created = ed->createObjectsFromString(gd::string(wireOf(data) + ";"), true, true);
        if (!created || created->count() == 0) { trace("place vazio"); return nullptr; }
        // GD can make more than one object from one string (a blue teleport
        // portal brings its yellow exit): only the main one is the room's.
        GameObject* object = nullptr;
        for (auto made : CCArrayExt<GameObject*>(created)) {
            if (!made) continue;
            if (!object && !isYellow(made)) { object = made; continue; }
            if (made != object) markExtra(made);
        }
        if (!object) { trace("place sem objeto principal"); return nullptr; }
        setUid(object, uid);
        m_known[uid] = cmpOf(saveOf(object, ed));
        return object;
    }

    // -------------------------------------------------------------- live
    // What this editor added / changed / deleted since the last round. A
    // second object with the same room id and the same content is a leftover
    // copy (removed here, never sent as a new object).
    std::vector<Op> localChanges(std::vector<GameObject*>& extra) {
        std::vector<Op> ops;
        auto ed = editor();
        if (!ed) return ops;
        if (privateMode(m_room))
            for (auto object : objectsOf(ed))
                if (object->m_objectID == 31 && !isPrivate(object) && uidOf(object).empty()) markPrivate(object, true);
        std::unordered_map<std::string, GameObject*> seen;
        for (auto object : syncedObjectsOf(ed)) {
            auto uid = uidOf(object);
            if (uid.empty()) { uid = newUid(); setUid(object, uid); }
            std::string data;
            if (auto first = seen.find(uid); first != seen.end()) {
                data = saveOf(object, ed);
                if (cmpOf(data) == cmpOf(saveOf(first->second, ed))) { extra.push_back(object); continue; }
                uid = newUid();  // pasted copy of a tagged object
                setUid(object, uid);
            }
            seen[uid] = object;
            if (ops.size() >= MaxOpsPerRound) continue;
            if (data.empty()) data = saveOf(object, ed);
            auto cmp = cmpOf(data);
            auto it = m_known.find(uid);
            if (it != m_known.end() && it->second == cmp) continue;
            ops.push_back({uid, wireOf(data), it != m_known.end() ? std::optional<std::string>(it->second) : std::nullopt});
            m_known[uid] = std::move(cmp);
        }
        for (auto it = m_known.begin(); it != m_known.end();) {
            if (special(it->first) || seen.contains(it->first) || ops.size() >= MaxOpsPerRound) { ++it; continue; }
            ops.push_back({it->first, std::nullopt, it->second});
            it = m_known.erase(it);
        }
        if (canSave()) {
            auto settings = settingsOf(ed);
            auto it = m_known.find(SettingsUid);
            if (!settings.empty() && (it == m_known.end() || it->second != settings)) {
                ops.push_back({SettingsUid, settings, it != m_known.end() ? std::optional<std::string>(it->second) : std::nullopt});
                m_known[SettingsUid] = settings;
            }
        }
        // Color channels: any editor (not while a color / settings window is open).
        if (!m_viewOnly && !colorsBusy() && !m_deferred.contains(ColorsUid)) {
            auto colors = colorsOf(ed);
            auto it = m_known.find(ColorsUid);
            if (!colors.empty() && (it == m_known.end() || it->second != colors)) {
                ops.push_back({ColorsUid, colors, it != m_known.end() ? std::optional<std::string>(it->second) : std::nullopt});
                m_known[ColorsUid] = colors;
                m_roomColors = colors;
            }
        }
        // What this editor changed now wins over a remote change still waiting.
        for (auto const& op : ops) m_deferred.erase(op.uid);
        return ops;
    }

    // Leftover copies (same id and content as another object): removed here,
    // the player's undo list stays.
    void removeExtra(std::vector<GameObject*> const& extra) {
        trace(fmt::format("copias locais removidas {}", extra.size()));
        std::vector<Ref<GameObject>> hold(extra.begin(), extra.end());
        auto history = saveHistory();
        removeSafely(extra);
        std::unordered_map<GameObject*, GameObject*> replaced;
        for (auto object : extra) replaced[object] = nullptr;
        restoreHistory(history, replaced, {});
    }

    CCPoint viewPoint() const {
        auto ed = editor();
        auto win = CCDirector::sharedDirector()->getWinSize();
        return ed && ed->m_objectLayer ? ed->m_objectLayer->convertToNodeSpace({win.width / 2.f, win.height / 2.f}) : CCPoint{0, 0};
    }

    // This player's icon in playtest (shown to the room when enabled).
    matjson::Value playInfo() const {
        auto ed = editor();
        auto p = ed ? ed->m_player1 : nullptr;
        if (!p) return nullptr;
        int mode = p->m_isShip ? (ed->m_isPlatformer ? 8 : 1) : p->m_isBall ? 2 : p->m_isBird ? 3 : p->m_isDart ? 4
            : p->m_isRobot ? 5 : p->m_isSpider ? 6 : p->m_isSwing ? 7 : 0;
        auto gm = GameManager::sharedState();
        auto pack = [](ccColor3B c) { return (static_cast<int>(c.r) << 16) | (static_cast<int>(c.g) << 8) | static_cast<int>(c.b); };
        auto pos = p->getPosition();
        return matjson::makeObject({{"m", mode}, {"x", std::round(pos.x)}, {"y", std::round(pos.y)},
            {"i", gm->activeIconForType(PlayTypes[mode])},
            {"c1", pack(gm->colorForIdx(gm->getPlayerColor()))}, {"c2", pack(gm->colorForIdx(gm->getPlayerColor2()))}});
    }

    void tick(float) {
        if (m_removed) return;
        auto now = std::time(nullptr);
        if (m_unread && chatOpen()) { m_unread = 0; updateBadge(); }
        m_showNotes = Mod::get()->getSettingValue<bool>("collab-anotacoes");
        checkSong(now);
        if (m_busy && now - m_busySince < 20) return;
        if (!m_ready) { if (settled(now) && now - m_lastLoad >= 5) load(); return; }
        auto ed = editor();
        if (!ed) return;
        // Playtest moves objects around: no reading or replacing them until it
        // stops. The round still goes (presence, chat, this player's icon).
        if (playing()) {
            send(matjson::Value::array(), Mod::get()->getSettingValue<bool>("collab-mostrar-meu-teste") ? playInfo() : matjson::Value(nullptr), false);
            return;
        }
        if (m_reloadAfterPlay) { m_reloadAfterPlay = false; reload("sala recarregada pelo host"); return; }
        keepRoomSettings();
        queueFlush();
        std::vector<GameObject*> extra;
        m_pending = localChanges(extra);
        if (!extra.empty()) removeExtra(extra);
        savePrivate();
        // View only (the host blocked this member): local edits go back.
        if (m_viewOnly && !m_pending.empty()) { undoLocal(m_pending); m_pending.clear(); }
        auto ops = matjson::Value::array();
        for (auto const& op : m_pending)
            ops.push(op.data ? matjson::makeObject({{"u", op.uid}, {"d", *op.data}}) : matjson::makeObject({{"u", op.uid}, {"d", nullptr}}));
        send(std::move(ops), nullptr, true);
    }

    // One round with the server. live = objects too (not in playtest).
    void send(matjson::Value ops, matjson::Value play, bool live) {
        auto view = viewPoint();
        m_busy = true;
        m_busySince = std::time(nullptr);
        auto chatSince = m_chatAt.empty() ? matjson::Value(nullptr) : matjson::Value(m_chatAt);
        m_request.rpc("geobr_collab_live3", matjson::makeObject({{"p_room", m_room}, {"p_since", live ? m_seq : int64_t(999999999999)},
            {"p_ops", std::move(ops)}, {"p_x", view.x}, {"p_y", view.y}, {"p_chat", chatSince}, {"p_play", std::move(play)},
            {"p_notes_rev", m_notesRev}}),
            [this, live](auto r) {
                m_busy = false;
                if (!r.success) {
                    // Not sent: restore what the room has, so the changes go next round.
                    for (auto const& op : m_pending) {
                        if (op.previous) m_known[op.uid] = *op.previous; else m_known.erase(op.uid);
                    }
                    m_pending.clear();
                    log::warn("Collab ao vivo: rodada falhou: {}", r.error);
                    status("Collab: " + r.error);
                    return;
                }
                if (live) trace(fmt::format("live enviados {} seq {} recebidos {}", m_pending.size(), jsonutil::integerOr(r.value, "seq"),
                    r.value["ops"].isArray() ? r.value["ops"].asArray().unwrap().size() : 0));
                m_pending.clear();
                if (jsonutil::boolOr(r.value, "removed", false)) { removedFromRoom(jsonutil::stringOr(r.value, "reason")); return; }
                if (r.value.contains("can_save")) s_canSave[m_room] = jsonutil::boolOr(r.value, "can_save", false);
                updateRole(r.value);
                showChat(r.value);
                if (r.value["notes"].isArray()) showNotes(r.value["notes"]);
                if (r.value["notes_rev"].isNumber()) m_notesRev = static_cast<int>(jsonutil::integerOr(r.value, "notes_rev", m_notesRev));
                // The host / an ADM reloaded, restored or cleaned the room: start over from it.
                auto gen = jsonutil::integerOr(r.value, "gen", -1);
                if (gen >= 0 && m_gen >= 0 && gen != m_gen) {
                    m_gen = gen;
                    if (live) { reload("sala recarregada pelo host"); return; }
                    m_reloadAfterPlay = true;
                }
                if (gen >= 0) m_gen = gen;
                showPresence(r.value["presence"]);
                if (!live) return;
                applyRemote(r.value);
                m_seq = jsonutil::integerOr(r.value, "seq", m_seq);
                checkDupes();
            });
    }

    void applyRemote(matjson::Value const& value) {
        auto ops = value["ops"].asArray();
        if (!ops) return;
        for (auto const& op : ops.unwrap()) {
            if (jsonutil::boolOr(op, "mine", false)) continue;
            auto uid = jsonutil::stringOr(op, "u");
            if (uid.empty()) continue;
            auto data = op["d"].asString();
            m_deferred[uid] = data && !data.unwrap().empty() ? std::optional<std::string>(data.unwrap()) : std::nullopt;
        }
        queueFlush();
    }

    // Applies the waiting remote changes that are safe now. An object that is
    // selected here (being moved / edited) or any object while a popup is
    // open keeps its change for later; new objects go in right away.
    void flushDeferred() {
        auto ed = editor();
        if (!ed || !m_ui || m_deferred.empty() || playing()) return;
        std::unordered_map<std::string, std::vector<GameObject*>> byUid;
        for (auto object : syncedObjectsOf(ed)) if (auto uid = uidOf(object); !uid.empty()) byUid[uid].push_back(object);
        std::unordered_set<GameObject*> busy;
        if (m_ui->m_selectedObject) busy.insert(m_ui->m_selectedObject);
        if (m_ui->m_selectedObjects)
            for (auto object : CCArrayExt<GameObject*>(m_ui->m_selectedObjects)) if (object) busy.insert(object);
        // Selected objects (moved / edited / in an edit window) wait; so do all
        // existing objects while the player drags a selection box or the camera.
        bool popup = m_ui->m_swipeActive || m_ui->m_isDraggingCamera;
        bool settingsBusy = settingsOpen();
        bool colorBusy = colorsBusy();
        size_t waiting = m_deferred.size();
        std::vector<std::pair<std::string, std::optional<std::string>>> ready;
        std::vector<GameObject*> remove;
        for (auto it = m_deferred.begin(); it != m_deferred.end();) {
            if (ready.size() >= MaxAppliedPerFlush) break;  // the rest next round
            auto const& uid = it->first;
            auto const& data = it->second;
            if (special(uid)) {
                if (uid == SettingsUid && data) { if (settingsBusy) { ++it; continue; } trace("musica " + *data); applySettings(*data); }
                else if (uid == ColorsUid && data) { if (colorBusy) { ++it; continue; } applyColors(*data); }
                it = m_deferred.erase(it);
                continue;
            }
            if (data && isYellowData(*data)) { it = m_deferred.erase(it); continue; }  // comes with its blue portal
            if (auto found = byUid.find(uid); found != byUid.end()) {
                bool held = popup;
                for (auto object : found->second) if (busy.contains(object)) held = true;
                if (held) { ++it; continue; }
                // Already the same here (only GD's own numbers differ): nothing to replace.
                if (data && found->second.size() == 1) {
                    auto here = cmpOf(saveOf(found->second.front(), ed));
                    if (here == cmpOf(*data)) { m_known[uid] = here; it = m_deferred.erase(it); continue; }
                }
                trace("trocar " + uid);
                for (auto object : found->second) remove.push_back(object);
            }
            ready.emplace_back(uid, data);
            it = m_deferred.erase(it);
        }
        if (ready.empty()) return;
        std::vector<Ref<GameObject>> hold(remove.begin(), remove.end());  // no address reuse until the end
        auto history = saveHistory();
        removeSafely(remove);
        std::unordered_map<GameObject*, GameObject*> replaced;
        std::unordered_set<std::string> placed;
        for (auto object : remove) replaced[object] = nullptr;
        for (auto const& [uid, data] : ready) {
            GameObject* made = nullptr;
            if (data) { made = place(uid, *data); if (made) placed.insert(uid); }
            else m_known.erase(uid);
            if (auto found = byUid.find(uid); made && found != byUid.end() && !found->second.empty()) replaced[found->second.front()] = made;
        }
        restoreHistory(history, replaced, placed);
        log::info("Collab ao vivo: {} de {} mudancas aplicadas, {} esperando", ready.size(), waiting, m_deferred.size());
    }

    // ------------------------------------------------- private start pos
    void savePrivate() {
        auto ed = editor();
        if (!ed || !m_privateDone) return;
        std::string all;
        for (auto object : objectsOf(ed)) if (isPrivate(object)) { all += saveOf(object, ed); all += '\n'; }
        if (all == m_privateSaved) return;
        m_privateSaved = all;
        std::ofstream out(privatePath(m_room), std::ios::trunc);
        out << all;
    }

    // Once per session, after the room loaded: this player's private start
    // positions come back (the level file has them without the mark, so the
    // room's load removed them).
    void loadPrivate() {
        if (m_privateDone) return;
        m_privateDone = true;
        auto ed = editor();
        if (!ed) return;
        for (auto object : objectsOf(ed)) if (isPrivate(object)) return;
        std::ifstream in(privatePath(m_room));
        size_t count = 0;
        for (std::string line; std::getline(in, line) && count < 200;) {
            std::erase(line, '\r');
            if (line.empty() || line.size() > 16384 || !(line.starts_with("1,31,") || line == "1,31")) continue;
            auto created = ed->createObjectsFromString(gd::string(line + ";"), true, true);
            if (!created) continue;
            for (auto made : CCArrayExt<GameObject*>(created)) if (made) { markPrivate(made, true); ++count; }
        }
        if (count) trace(fmt::format("start pos privados {}", count));
    }

    // ---------------------------------------------------------- 1.17
public:
    void reload(std::string const& why) {
        if (m_removed) return;
        trace("recarregar " + why);
        m_ready = false;
        m_known.clear();
        m_deferred.clear();
        m_seq = 0;
        m_gen = -1;
        status("Collab: " + why);
        load();
    }

    std::string const& room() const { return m_room; }

    void setNotes(matjson::Value const& result) {
        if (result["notes"].isArray()) showNotes(result["notes"]);
        if (result["notes_rev"].isNumber()) m_notesRev = static_cast<int>(jsonutil::integerOr(result, "notes_rev", m_notesRev));
    }

private:
    void updateRole(matjson::Value const& v) {
        auto role = jsonutil::stringOr(v, "role");
        bool view = role == "viewer";
        if (view != m_viewOnly) {
            m_viewOnly = view;
            status(view ? "Collab: modo so ver (o host bloqueou sua edicao)" : "Collab ao vivo: edicao liberada");
        }
        int rank = jsonutil::boolOr(v, "owner", false) ? 3 : jsonutil::boolOr(v, "can_save", false) ? 2 : view ? 0 : 1;
        if (v["rank"].isNumber()) rank = std::clamp(static_cast<int>(jsonutil::integerOr(v, "rank", rank)), 0, 3);
        s_rank[m_room] = std::max(rank, 1);
    }

    // The host / an ADM is told once when the room has duplicated objects
    // (left by the 1.17 bug) and can delete the copies right away.
    void checkDupes() {
        if (m_dupesChecked || roomRank(m_room) < 2) return;
        m_dupesChecked = true;
        WeakRef<LiveSession> weak = this;
        m_side.rpc("geobr_collab_room_info", matjson::makeObject({{"p_room", m_room}}), [weak](auto r) {
            auto self = weak.lock();
            if (!self || !r.success) return;
            auto dupes = jsonutil::integerOr(r.value, "dupes");
            if (dupes <= 0) return;
            createQuickPopup("Objetos duplicados",
                fmt::format("A sala tem <cy>{}</c> objetos duplicados (copias criadas pelo bug da versao anterior).\nApagar as copias agora? Os originais ficam.", dupes),
                "Depois", "Apagar", [weak](auto, bool yes) {
                    auto self = weak.lock();
                    if (!yes || !self) return;
                    self->m_side.rpc("geobr_collab_clean", matjson::makeObject({{"p_room", self->m_room}, {"p_what", "dupes"}}), [weak](auto r) {
                        auto self = weak.lock();
                        if (!self) return;
                        Notification::create(r.success ? "Collab: copias apagadas" : "Collab: " + r.error,
                            r.success ? NotificationIcon::Success : NotificationIcon::Warning, 2.f)->show();
                        if (r.success) self->reload("duplicados apagados");
                    });
                });
        });
    }

    // Puts back what this editor changed (view only): changed and deleted
    // objects return to the room's version, new ones go away.
    void undoLocal(std::vector<Op> const& ops) {
        for (auto const& op : ops) {
            if (special(op.uid)) continue;  // settings / colors: keepRoomSettings
            if (op.previous) { m_known[op.uid] = *op.previous; m_deferred[op.uid] = *op.previous; }
            else { m_known.erase(op.uid); m_deferred[op.uid] = std::nullopt; }
        }
        queueFlush();
    }

    void removedFromRoom(std::string const& reason) {
        if (m_removed) return;
        m_removed = true;
        m_ready = false;
        s_canSave[m_room] = false;
        s_rank[m_room] = 0;
        m_deferred.clear();
        trace("removido " + reason);
        for (auto& [name, cursor] : m_cursors) if (cursor.node) cursor.node->removeFromParent();
        m_cursors.clear();
        for (auto& [id, ghost] : m_ghosts) if (ghost.node) ghost.node->removeFromParent();
        m_ghosts.clear();
        std::string text = reason == "ban" ? "Voce foi <cr>banido</c> desta sala. Suas edicoes daqui nao vao mais para a sala."
            : reason == "kick" ? "Voce foi <cy>expulso</c> da sala pelo host. Para voltar, entre de novo com o codigo."
            : reason == "closed" ? "Esta sala foi fechada."
            : "Voce nao esta mais nesta sala.";
        if (m_status) {
            m_status->setString(reason == "ban" ? "Collab: voce foi banido da sala" : reason == "kick" ? "Collab: voce foi expulso da sala" : "Collab: fora da sala");
            m_status->setColor({255, 120, 120});
        }
        FLAlertLayer::create("Collab", text.c_str(), "OK")->show();
    }

    static bool chatOpen() {
        auto scene = CCDirector::sharedDirector()->getRunningScene();
        return scene && scene->getChildByID("geobr-chat");
    }

    // New chat messages: a small line at the top for a few seconds (never
    // over the editing area's middle) and a counter on the Chat button. A
    // message that marks this player (@) shows highlighted, with a sound.
    void showChat(matjson::Value const& v) {
        if (auto at = v["chat_at"].asString()) m_chatAt = at.unwrap();
        else if (m_chatAt.empty()) m_chatAt = "1970-01-01T00:00:00Z";  // no message yet: every new one counts
        bool open = chatOpen();
        if (auto pings = v["pings"].asArray(); pings && !pings.unwrap().empty()) {
            for (auto const& m : pings.unwrap()) {
                m_toasted.insert(jsonutil::stringOr(m, "id"));
                auto name = jsonutil::stringOr(m, "sender_name", "Jogador");
                auto body = jsonutil::stringOr(m, "body");
                if (playing() || open) Notification::create(fmt::format("{} te marcou: {}", name, body.substr(0, 60)), NotificationIcon::Info, 3.f)->show();
                else toast(name + " te marcou", body, false, true);
                if (!open) ++m_unread;
            }
            if (Mod::get()->getSettingValue<bool>("collab-ping-som")) FMODAudioEngine::sharedEngine()->playEffect("counter003.ogg");
        }
        auto list = v["chat"].asArray();
        if (list && !open) {
            for (auto const& m : list.unwrap()) {
                if (m_toasted.contains(jsonutil::stringOr(m, "id"))) continue;
                ++m_unread;
                bool system = jsonutil::stringOr(m, "kind") == "system";
                toast(system ? std::string("Sala") : jsonutil::stringOr(m, "sender_name", "Jogador"), jsonutil::stringOr(m, "body"), system, false);
            }
        }
        if (m_toasted.size() > 200) m_toasted.clear();
        updateBadge();
    }

    void toast(std::string const& name, std::string body, bool system, bool ping) {
        if (!m_toastLayer) return;
        if (body.size() > 90) body = body.substr(0, 87) + "...";
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto node = CCNodeRGBA::create();
        node->setCascadeOpacityEnabled(true);
        node->setID("geobr-collab-chat-toast");
        auto who = CCLabelBMFont::create((name + ":").c_str(), "chatFont.fnt");
        who->setScale(.5f);
        who->setColor(system ? ccColor3B{120, 255, 160} : ping ? ccColor3B{255, 140, 90} : ccColor3B{255, 214, 110});
        who->setAnchorPoint({0, .5f});
        auto text = CCLabelBMFont::create(body.c_str(), "chatFont.fnt");
        text->setScale(.5f);
        text->setAnchorPoint({0, .5f});
        who->limitLabelWidth(120.f, .5f, .3f);
        text->limitLabelWidth(250.f, .5f, .3f);
        float whoWidth = who->getScaledContentSize().width;
        float width = whoWidth + 4.f + text->getScaledContentSize().width + 14.f;
        auto bg = extension::CCScale9Sprite::create("square02_small.png");
        bg->setContentSize({width, 18.f});
        bg->setColor(ping ? ccColor3B{90, 30, 10} : ccColor3B{0, 0, 0});
        bg->setOpacity(ping ? 200 : 130);
        node->setContentSize({width, 18.f});
        node->setAnchorPoint({.5f, .5f});
        bg->setPosition({width / 2.f, 9.f});
        node->addChild(bg);
        who->setPosition({7.f, 9.f});
        node->addChild(who);
        text->setPosition({7.f + whoWidth + 4.f, 9.f});
        node->addChild(text);
        // Newest on top, at most 3 lines; older ones move down.
        for (auto old : m_toasts) old->runAction(CCMoveBy::create(.15f, {0.f, -21.f}));
        if (m_toasts.size() >= 3) { m_toasts.front()->removeFromParent(); m_toasts.erase(m_toasts.begin()); }
        node->setPosition({win.width / 2.f, win.height - 62.f});
        node->setOpacity(0);
        m_toastLayer->addChild(node);
        m_toasts.push_back(node);
        WeakRef<LiveSession> weak = this;
        node->runAction(CCSequence::create(CCFadeIn::create(.2f), CCDelayTime::create(ping ? 6.f : 4.5f), CCFadeOut::create(.5f),
            CallFuncExt::create([weak, node] {
                auto self = weak.lock();
                if (self) std::erase(self->m_toasts, node);
                node->removeFromParent();
            }), nullptr));
    }

    void updateBadge() {
        auto menu = m_ui ? m_ui->getChildByID("geobr-collab-editor-menu") : nullptr;
        auto button = menu ? menu->getChildByID("geobr-collab-chat") : nullptr;
        if (!button) return;
        auto badge = button->getChildByID("geobr-collab-chat-badge");
        if (m_unread <= 0) { if (badge) badge->removeFromParent(); return; }
        if (!badge) {
            badge = CCNode::create();
            badge->setID("geobr-collab-chat-badge");
            auto dot = CCDrawNode::create();
            dot->drawDot({0, 0}, 7.f, ccc4f(.9f, .2f, .25f, 1.f));
            badge->addChild(dot);
            auto count = CCLabelBMFont::create("", "bigFont.fnt");
            count->setID("count");
            count->setScale(.3f);
            badge->addChild(count);
            badge->setPosition({button->getContentSize().width - 2.f, button->getContentSize().height - 2.f});
            button->addChild(badge, 10);
        }
        if (auto count = typeinfo_cast<CCLabelBMFont*>(badge->getChildByID("count")))
            count->setString(m_unread > 9 ? "9+" : std::to_string(m_unread).c_str());
    }

    // ------------------------------------------------------------- notes
    void showNotes(matjson::Value const& list) {
        auto& notes = s_notes[m_room];
        notes.clear();
        if (auto items = list.asArray()) {
            for (auto const& n : items.unwrap()) {
                NoteInfo note;
                note.id = jsonutil::stringOr(n, "id");
                note.body = jsonutil::stringOr(n, "body");
                note.name = jsonutil::stringOr(n, "name", "Jogador");
                note.userID = jsonutil::stringOr(n, "user_id");
                note.x = static_cast<float>(n["x"].asDouble().unwrapOr(0.0));
                note.y = static_cast<float>(n["y"].asDouble().unwrapOr(0.0));
                note.color = static_cast<int>(jsonutil::integerOr(n, "color"));
                note.mine = jsonutil::boolOr(n, "mine", false);
                if (!note.id.empty()) notes.push_back(std::move(note));
            }
        }
        if (!m_noteLayer) return;
        m_noteLayer->removeAllChildren();
        m_noteViews.clear();
        for (auto const& note : notes) {
            auto node = CCNode::create();
            node->setID("geobr-collab-note");
            auto color = collabColor(note.color);
            auto text = CCLabelBMFont::create(note.body.c_str(), "chatFont.fnt", 240.f, kCCTextAlignmentLeft);
            text->setScale(.5f);
            text->setAnchorPoint({0, 0});
            auto who = CCLabelBMFont::create(note.name.c_str(), "goldFont.fnt");
            who->setScale(.4f);
            who->setAnchorPoint({0, 0});
            who->limitLabelWidth(110.f, .4f, .2f);
            auto size = text->getScaledContentSize();
            float width = std::max(size.width, who->getScaledContentSize().width) + 10.f;
            float height = size.height + 16.f;
            auto bg = extension::CCScale9Sprite::create("square02_small.png");
            bg->setContentSize({width, height});
            bg->setColor({static_cast<GLubyte>(color.r / 3), static_cast<GLubyte>(color.g / 3), static_cast<GLubyte>(color.b / 3)});
            bg->setOpacity(215);
            bg->setAnchorPoint({0, 0});
            bg->setPosition({4.f, 4.f});
            node->addChild(bg);
            auto bar = CCLayerColor::create({color.r, color.g, color.b, 255}, 3.f, height - 4.f);
            bar->setPosition({6.f, 6.f});
            node->addChild(bar);
            who->setPosition({11.f, 4.f + height - 13.f});
            who->setColor(color);
            node->addChild(who);
            text->setPosition({11.f, 7.f});
            node->addChild(text);
            auto pin = CCDrawNode::create();
            pin->drawDot({0, 0}, 3.5f, ccc4f(color.r / 255.f, color.g / 255.f, color.b / 255.f, 1.f));
            node->addChild(pin);
            m_noteLayer->addChild(node);
            m_noteViews.push_back({node, {note.x, note.y}});
        }
        update(0.f);
    }

    // --------------------------------------------------------- presence
    CCNode* makeGhost(std::string const& name, matjson::Value const& play, int mode) {
        auto icon = static_cast<int>(jsonutil::integerOr(play, "i", 1));
        auto profile = matjson::makeObject({{"icon_id", icon}, {"color1", jsonutil::integerOr(play, "c1", 0x42e0ff)},
            {"color2", jsonutil::integerOr(play, "c2", 0xa155ff)}});
        if (mode > 0) profile["icons"] = matjson::makeObject({{PlayKeys[mode], icon}});
        auto node = CCNode::create();
        node->setID("geobr-collab-playtest");
        if (auto sprite = visual::playerIcon(profile, PlayTypes[mode], 30.f)) node->addChild(sprite);
        auto label = CCLabelBMFont::create(name.c_str(), "goldFont.fnt");
        label->setScale(.45f);
        label->setPosition({0, 24});
        label->limitLabelWidth(120.f, .45f, .2f);
        node->addChild(label);
        return node;
    }

    void showPresence(matjson::Value const& list) {
        if (!m_cursorLayer) return;
        std::unordered_set<std::string> here, testing;
        bool showTests = Mod::get()->getSettingValue<bool>("collab-ver-testes");
        size_t playingCount = 0;
        if (auto people = list.asArray()) {
            for (auto const& p : people.unwrap()) {
                auto name = jsonutil::stringOr(p, "name", "Jogador");
                auto const& play = p["play"];
                if (play.isObject()) {
                    ++playingCount;
                    if (showTests && m_ghostLayer) {
                        auto id = jsonutil::stringOr(p, "user_id", name);
                        testing.insert(id);
                        int mode = std::clamp(static_cast<int>(jsonutil::integerOr(play, "m")), 0, 8);
                        auto& ghost = m_ghosts[id];
                        CCPoint target(static_cast<float>(play["x"].asDouble().unwrapOr(0.0)), static_cast<float>(play["y"].asDouble().unwrapOr(0.0)));
                        if (!ghost.node || ghost.mode != mode) {
                            if (ghost.node) ghost.node->removeFromParent();
                            ghost.node = makeGhost(name, play, mode);
                            ghost.mode = mode;
                            m_ghostLayer->addChild(ghost.node);
                            if (ghost.target.equals(CCPointZero)) ghost.shown = target;
                        }
                        ghost.target = target;
                    }
                    continue;  // in playtest: no editing cursor
                }
                here.insert(name);
                auto& cursor = m_cursors[name];
                if (!cursor.node) {
                    cursor.node = CCNode::create();
                    if (auto dot = CCSprite::createWithSpriteFrameName("GJ_select_001.png")) {
                        dot->setScale(.6f);
                        dot->setColor({120, 255, 160});
                        cursor.node->addChild(dot);
                    }
                    auto label = CCLabelBMFont::create(name.c_str(), "goldFont.fnt");
                    label->setScale(.55f);
                    label->setPosition({0, 18});
                    cursor.node->addChild(label);
                    if (auto title = jsonutil::stringOr(p, "title"); !title.empty()) {
                        auto tag = CCLabelBMFont::create(title.c_str(), "chatFont.fnt");
                        tag->setScale(.45f);
                        tag->setColor(collabColor(static_cast<int>(jsonutil::integerOr(p, "title_color"))));
                        tag->setPosition({0, 29});
                        cursor.node->addChild(tag);
                    }
                    cursor.node->setID("geobr-collab-cursor");
                    m_cursorLayer->addChild(cursor.node);
                }
                cursor.pos = CCPoint(static_cast<float>(p["x"].asDouble().unwrapOr(0.0)), static_cast<float>(p["y"].asDouble().unwrapOr(0.0)));
            }
        }
        for (auto it = m_cursors.begin(); it != m_cursors.end();) {
            if (here.contains(it->first)) { ++it; continue; }
            if (it->second.node) it->second.node->removeFromParent();
            it = m_cursors.erase(it);
        }
        for (auto it = m_ghosts.begin(); it != m_ghosts.end();) {
            if (testing.contains(it->first)) { ++it; continue; }
            if (it->second.node) it->second.node->removeFromParent();
            it = m_ghosts.erase(it);
        }
        update(0.f);
        auto others = here.size() + playingCount;
        std::string text = others == 0 ? std::string("Collab ao vivo (so voce agora)") : fmt::format("Collab ao vivo: {} pessoa(s) na sala", others + 1);
        if (playingCount) text += fmt::format("  |  {} testando", playingCount);
        status(text + (m_viewOnly ? "  |  modo so ver" : ""));
    }

    // Keeps each member's tag over the point of the level they look at, the
    // playtest icons over their player and the notes on their spot.
    void update(float dt) override {
        auto ed = editor();
        if (!ed || !ed->m_objectLayer || !m_cursorLayer) return;
        bool play = playing();
        m_cursorLayer->setVisible(!play);
        if (m_toastLayer) m_toastLayer->setVisible(!play);
        if (m_noteLayer) m_noteLayer->setVisible(!play && m_showNotes);
        auto layer = ed->m_objectLayer;
        for (auto& [name, cursor] : m_cursors) {
            if (!cursor.node) continue;
            cursor.node->setPosition(m_cursorLayer->convertToNodeSpace(layer->convertToWorldSpace(cursor.pos)));
        }
        float zoom = layer->getScale();
        if (m_ghostLayer) {
            float k = dt <= 0.f ? 0.f : std::min(1.f, dt * 5.f);
            for (auto& [id, ghost] : m_ghosts) {
                if (!ghost.node) continue;
                ghost.shown = ghost.shown + (ghost.target - ghost.shown) * k;
                ghost.node->setPosition(m_ghostLayer->convertToNodeSpace(layer->convertToWorldSpace(ghost.shown)));
                ghost.node->setScale(zoom);
            }
        }
        if (m_noteLayer && m_noteLayer->isVisible()) {
            float scale = std::clamp(zoom, .6f, 1.3f);
            for (auto& note : m_noteViews) {
                if (!note.node) continue;
                note.node->setPosition(m_noteLayer->convertToNodeSpace(layer->convertToWorldSpace(note.pos)));
                note.node->setScale(scale);
            }
        }
    }
};

LiveSession* sessionOf(EditorUI* ui) { return ui ? typeinfo_cast<LiveSession*>(ui->getChildByID("geobr-collab-live")) : nullptr; }

} // namespace

void startLive(EditorUI* ui, std::string const& room) {
    if (!ui || room.empty() || ui->getChildByID("geobr-collab-live")) return;
    if (auto session = LiveSession::create(ui, room)) ui->addChild(session, 100);
}

void reloadRoom(EditorUI* ui) {
    if (auto session = sessionOf(ui)) session->reload("sala recarregada");
}

cocos2d::ccColor3B collabColor(int index) {
    static constexpr cocos2d::ccColor3B colors[] = {{255, 255, 255}, {255, 214, 110}, {255, 150, 60}, {255, 90, 90}, {255, 120, 200}, {180, 120, 255},
        {90, 160, 255}, {80, 230, 240}, {120, 255, 160}, {190, 255, 90}, {255, 190, 0}, {170, 170, 170}};
    return colors[std::clamp(index, 0, 11)];
}

std::vector<NoteInfo> roomNotes(std::string const& room) {
    auto it = s_notes.find(room);
    return it != s_notes.end() ? it->second : std::vector<NoteInfo>{};
}

void setRoomNotes(EditorUI* ui, matjson::Value const& result) {
    if (auto session = sessionOf(ui)) session->setNotes(result);
}

cocos2d::CCPoint viewCenter(EditorUI* ui) {
    auto ed = ui ? ui->m_editorLayer : nullptr;
    auto win = CCDirector::sharedDirector()->getWinSize();
    return ed && ed->m_objectLayer ? ed->m_objectLayer->convertToNodeSpace({win.width / 2.f, win.height / 2.f}) : CCPoint{0, 0};
}

void moveViewTo(EditorUI* ui, cocos2d::CCPoint point) {
    auto ed = ui ? ui->m_editorLayer : nullptr;
    auto layer = ed ? ed->m_objectLayer : nullptr;
    auto parent = layer ? layer->getParent() : nullptr;
    if (!parent) return;
    auto win = CCDirector::sharedDirector()->getWinSize();
    auto now = parent->convertToNodeSpace(layer->convertToWorldSpace(point));
    auto target = parent->convertToNodeSpace({win.width / 2.f, win.height / 2.f});
    layer->setPosition(layer->getPosition() + (target - now));
}

std::vector<StartPosInfo> startPositions(EditorUI* ui) {
    std::vector<StartPosInfo> out;
    auto ed = ui ? ui->m_editorLayer : nullptr;
    for (auto object : objectsOf(ed)) if (object->m_objectID == 31) out.push_back({object, isPrivate(object), object->getPosition()});
    std::sort(out.begin(), out.end(), [](auto const& a, auto const& b) { return a.pos.x < b.pos.x; });
    return out;
}

bool privateStartPosMode(std::string const& room) { return privateMode(room); }

void setPrivateStartPosMode(std::string const& room, bool on) { Mod::get()->setSavedValue<bool>("collab-private-sp-" + room, on); }

void setStartPosPrivate(GameObject* object, bool on) { if (object && object->m_objectID == 31) markPrivate(object, on); }

std::string withoutPrivate(LevelEditorLayer* editor, std::string const& level) {
    std::unordered_multiset<std::string> drop;
    for (auto object : objectsOf(editor)) if (isPrivate(object)) drop.insert(saveOf(object, editor));
    if (drop.empty()) return level;
    std::string out;
    size_t start = 0, index = 0;
    while (true) {
        auto end = level.find(';', start);
        auto part = level.substr(start, end == std::string::npos ? std::string::npos : end - start);
        auto it = index > 0 ? drop.find(part) : drop.end();
        if (it != drop.end()) drop.erase(it);
        else { out += part; if (end != std::string::npos) out += ';'; }
        if (end == std::string::npos) break;
        start = end + 1;
        ++index;
    }
    return out;
}

int roomRank(std::string const& room) {
    auto it = s_rank.find(room);
    return it != s_rank.end() ? it->second : 0;
}

size_t countLooseYellowPortals(LevelEditorLayer* editor) { return editor ? looseYellowPortals(editor).size() : 0; }

size_t deleteLooseYellowPortals(LevelEditorLayer* editor) { return removeLoose(editor); }

namespace {
// Any level in the editor: a button appears while there are yellow portals
// without their blue portal (left by the old collab loop) and deletes them.
class YellowWatch final : public CCNode {
    EditorUI* m_ui = nullptr;
    CCMenu* m_ownMenu = nullptr;
    CCMenuItemSpriteExtra* m_button = nullptr;
    size_t m_count = 0;
    CloudRequest m_clean;

public:
    static YellowWatch* create(EditorUI* ui) {
        auto node = new YellowWatch;
        if (node->init(ui)) { node->autorelease(); return node; }
        delete node;
        return nullptr;
    }

    bool init(EditorUI* ui) {
        if (!CCNode::init()) return false;
        m_ui = ui;
        setID("geobr-yellow-portal-watch");
        schedule(schedule_selector(YellowWatch::check), 2.f);
        return true;
    }

    std::string room() const {
        auto ed = m_ui ? m_ui->m_editorLayer : nullptr;
        return ed ? roomOfSettings(ed->m_levelSettings) : std::string();
    }

    CCNode* menu() {
        if (auto collab = m_ui->getChildByID("geobr-collab-editor-menu")) return collab;
        if (!m_ownMenu) {
            auto win = CCDirector::sharedDirector()->getWinSize();
            m_ownMenu = CCMenu::create();
            m_ownMenu->setID("geobr-yellow-portal-menu");
            m_ownMenu->setPosition({win.width / 2.f, win.height - 18.f});
            m_ui->addChild(m_ownMenu, 100);
        }
        return m_ownMenu;
    }

    void check(float) {
        auto ed = m_ui ? m_ui->m_editorLayer : nullptr;
        if (!ed || ed->m_playbackMode != PlaybackMode::Not) return;
        auto count = looseYellowPortals(ed).size();
        if (count == m_count) return;
        m_count = count;
        if (m_button) { auto parent = m_button->getParent(); m_button->removeFromParent(); m_button = nullptr; if (parent) parent->updateLayout(); }
        if (!count) return;
        auto target = menu();
        m_button = ui::makeTextButton(fmt::format("Apagar {} portais amarelos", count), 170, "GJ_button_06.png", this,
            menu_selector(YellowWatch::onDelete), .3f, 26);
        m_button->setID("geobr-yellow-portal-delete");
        if (target == m_ownMenu) m_button->setPosition({0, 0});
        target->addChild(m_button);
        if (target != m_ownMenu) target->updateLayout();
    }

    void onDelete(CCObject*) {
        WeakRef<YellowWatch> weak = this;
        createQuickPopup("Portais amarelos",
            fmt::format("Apagar os <cy>{}</c> portais amarelos soltos?\nSao as copias que o bug da collab criou (sem portal azul). "
                "Os portais de teleporte de verdade continuam.", m_count),
            "Cancelar", "Apagar", [weak](auto, bool yes) {
                auto self = weak.lock();
                if (!yes || !self || !self->m_ui) return;
                auto removed = removeLoose(self->m_ui->m_editorLayer);
                auto room = self->room();
                // The copies saved in the room go too (host and ADMs).
                if (!room.empty() && roomRank(room) >= 2)
                    self->m_clean.rpc("geobr_collab_clean", matjson::makeObject({{"p_room", room}, {"p_what", "yellow"}}), [](auto) {});
                Notification::create(fmt::format("{} portais amarelos apagados", removed), NotificationIcon::Success, 2.f)->show();
                self->m_count = SIZE_MAX;
                self->check(0);
            });
    }
};
} // namespace

void startYellowWatch(EditorUI* ui) {
    if (!ui || ui->getChildByID("geobr-yellow-portal-watch")) return;
    if (auto watch = YellowWatch::create(ui)) ui->addChild(watch);
}

void uploadPendingTrace() {
    static bool busy = false, sent = false;
    if (busy || sent) return;
    std::error_code ec;
    auto path = tracePath();
    if (!std::filesystem::exists(path, ec)) { sent = true; return; }
    auto lines = tailOf(path, 250);
    if (lines.empty() || lines.back().ends_with(" END")) { sent = true; return; }
    std::string body = "== trace ==\n";
    for (auto const& line : lines) body += line + "\n";
    if (auto previous = previousGeodeLog(); !previous.empty()) {
        body += "== geode log " + previous.filename().string() + " ==\n";
        for (auto const& line : tailOf(previous, 150)) body += line + "\n";
    }
    body = redact(body);
    if (body.size() > 60000) body = body.substr(body.size() - 60000);
    busy = true;
    static auto request = new CloudRequest();  // lives until the game closes
    request->rpc("geobr_client_report", matjson::makeObject({
        {"p_kind", "collab-crash"}, {"p_version", Mod::get()->getVersion().toVString()}, {"p_body", body},
    }), [path](auto r) {
        busy = false;
        if (!r.success) { log::warn("Relatorio do collab nao enviado: {}", r.error); return; }
        sent = true;
        std::error_code ec;
        std::filesystem::rename(path, path.parent_path() / "collab-trace-enviado.txt", ec);
        log::info("Relatorio do collab enviado");
    });
}

bool canSaveRoom(std::string const& room) {
    auto it = s_canSave.find(room);
    return it != s_canSave.end() && it->second;
}

} // namespace geobr::collab
