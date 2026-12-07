#pragma once
// Live collab editing. When a collab room's level is open in the editor, every
// object carries a room-wide id; about once per second the editor sends its
// added / changed / deleted objects, receives everyone else's and applies them
// in place, and shows each member's name where they are looking in the level.
#include <Geode/Geode.hpp>
#include <cstddef>
#include <string>
#include <vector>

class EditorUI;
class LevelEditorLayer;
class GameObject;

namespace geobr::collab {

/** Starts the live session for this editor (child node of the EditorUI). */
void startLive(EditorUI* ui, std::string const& room);

/** Sends the trace of a live session that ended in a crash (once, at start). */
void uploadPendingTrace();

/** Whether this account may save / publish the room's level (owner or ADM). */
bool canSaveRoom(std::string const& room);

/** This account in the room, from the live session: 3 host, 2 ADM, 1 editor, 0 out / unknown. */
int roomRank(std::string const& room);

/** This editor reloads the room's objects from the server. */
void reloadRoom(EditorUI* ui);

/** Yellow teleport portals without their blue portal (copies of the old collab loop). */
size_t countLooseYellowPortals(LevelEditorLayer* editor);
size_t deleteLooseYellowPortals(LevelEditorLayer* editor);

/** Any editor: a button to delete those yellow portals while there are any. */
void startYellowWatch(EditorUI* ui);

// ---- 1.17.1 (Collab V2)
/** The 12 colors of cargos and notes (0 white ... 11 gray). */
cocos2d::ccColor3B collabColor(int index);

struct NoteInfo { std::string id, body, name, userID; float x = 0, y = 0; int color = 0; bool mine = false; };
/** The room's notes as the live session last received them. */
std::vector<NoteInfo> roomNotes(std::string const& room);
/** A note add / remove result ({notes, notes_rev}) goes to the live session (shown at once). */
void setRoomNotes(EditorUI* ui, matjson::Value const& result);

/** The level point in the middle of the screen / moves the camera there. */
cocos2d::CCPoint viewCenter(EditorUI* ui);
void moveViewTo(EditorUI* ui, cocos2d::CCPoint point);

/** Start positions in the editor; mine = private (only this player has it). */
struct StartPosInfo { GameObject* object; bool mine; cocos2d::CCPoint pos; };
std::vector<StartPosInfo> startPositions(EditorUI* ui);
/** New start positions this player places are private (per room). */
bool privateStartPosMode(std::string const& room);
void setPrivateStartPosMode(std::string const& room, bool on);
/** Private: leaves the room (only here); public: goes to the room. */
void setStartPosPrivate(GameObject* object, bool on);
/** The level string without this player's private start positions (room save). */
std::string withoutPrivate(LevelEditorLayer* editor, std::string const& level);

} // namespace geobr::collab
