// SaveMenu.cs over one fixed storage folder (MinorConfig::saveDir): slots game0.sav .. game7.sav, no sign-in or device selector.
#pragma once
#include <string>
#include <vector>
#include "x360/menus/menus1_common.h"
namespace x360 {

struct SaveSlot {
    std::string file;  // relative to saveDir, as Minor::saveGame/loadGame take it
    std::string name;  // "game N   MM/dd/yyyy HH:mm:ss"
};
extern const int kMaxSavedGames;  // 8

// The contiguous slots game0.sav.. that exist (the C# stops at the first gap).
std::vector<SaveSlot> listSaveSlots(const std::string& saveDir);
// GAME: X2 put back a slot whose write was cut between the two renames (gameN.sav gone, .bak left); drop stale .tmp
int recoverSaveSlots(const std::string& saveDir);
// Deletes slot idx and shifts the later ones down (SaveMenu/LoadMenu "Delete saved game?").
bool deleteSaveSlot(const std::string& saveDir, const std::vector<SaveSlot>& slots, int idx);

MenuBase* makeSaveMenu(Minor& game, GameState previous);
}
