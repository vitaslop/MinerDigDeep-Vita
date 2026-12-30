// OptionsMenu.cs: viewable area toggle (persisted); the storage-device item is gone (one fixed device).
#pragma once
#include "x360/menus/menus1_common.h"
namespace x360 {
MenuBase* makeOptionsMenu(Minor& game, GameState previous);
// GAME: dev tunables table access (Options dev page + hidden dev menu). dir -1/+1 = one step, 0 = step up and wrap.
int devTuneCount();
const char* devTuneLabel(int i);
int devTuneValue(int i);
int devTuneDefault(int i);
void devTuneStep(Minor& game, int i, int dir);
void devTuneReset(Minor& game);
void devTuneSave(Minor& game);
int optionsReadCount();  // GAME: loadOptions calls so far (host test: the Options page must not read the file per frame)
}
