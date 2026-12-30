// FW: devmenu (origin: new, card FW-DEVMENU)
// In-game cfg editor for playtest builds. Press L+R+D-pad Down to open/close (the one chord in every game). While open the game's GamePad::GetState reads idle
// (GamePad::SetCaptured) and the menu reads GetRawState. Up/Down select, Left/Right = 1 step, L/R = 10 steps, Cross = reset to default.
// Every change is applied through the registered int* / setter and logged as "cfg: key=val" through the log sink.
// Off by default (DevMenuSetEnabled(false)): Game::Tick then pays one bool test and behaves exactly as before.
// Vita: dev_tuning.cfg key devMenu=1 turns it on and lists the devtune keys (platform/vita/vita_devtune.cpp).
#pragma once

namespace xna {

typedef void (*DevMenuSetter)(void* user, int value);

// Register by pointer: the menu reads and writes *value (value must outlive the menu). Same name again = replaces the entry.
// `name` is the KEY (logged as "cfg: key=val", never changes). Optional `label` = natural words shown in the menu
// ("Snow density" for key rtPct); null/empty = show the key. Triangle toggles showing the key beside each row (default: label only).
void DevMenuRegister(const char* name, int minV, int defV, int maxV, int step, int* value, const char* label = nullptr);
// Register by callback: `current` is the value now; the menu keeps its own copy and calls set(user, v) on every change.
void DevMenuRegister(const char* name, int minV, int defV, int maxV, int step, DevMenuSetter set, void* user, int current, const char* label = nullptr);
// Fractional row (FW-DEVMENU-FLOAT): held as whole units of 10^-decimals (0..6), so steps do not drift; shown and logged with those
// decimals ("cfg: blur=0.25"). Pick decimals that can write min, default, max and step exactly. *value is only written on a change.
void DevMenuRegister(const char* name, float minV, float defV, float maxV, float step, float* value, int decimals = 2, const char* label = nullptr);
// Action row (FW-DEVMENU-ACTION): Cross logs "cfg: action name" and calls fn(user) once; Left/Right do nothing on it; never saved.
typedef void (*DevMenuAction)(void* user);
void DevMenuRegisterAction(const char* name, DevMenuAction fn, void* user = nullptr, const char* label = nullptr);
// Pages (FW-DEVMENU-ACTION): rows registered after this call belong to page `name` (null or "" = the first page). Once rows sit on two or
// more pages only the selected row's page is shown and L/R switch pages (no 10-step then). Never called = the one list, as before.
void DevMenuSetPage(const char* name);
const char* DevMenuPage();                            // page of the selected row ("" = first page)
// Keep changes over a restart (FW-DEVMENU-PERSIST), default off. Closing the menu saves the rows changed in it to the store; a saved value
// replaces the current one when its row is registered (also for rows registered before this call). Vita: the store is dev_tuning.cfg, in
// XNA_PLAYTEST builds only; key devMenuSave=1 turns this on. That file is shared by every game, so give game rows distinct names.
void DevMenuSetPersist(bool on);
bool DevMenuPersist();
typedef bool (*DevMenuLoadFn)(const char* key, char* out, int outN);                       // value text of key; false = not saved
typedef bool (*DevMenuSaveFn)(const char* const* keys, const char* const* values, int n);  // false = nothing was written
void DevMenuSetStore(DevMenuLoadFn load, DevMenuSaveFn save);   // platform side; none (default) = nothing is ever read or written
// Give an already registered key (or a later-registered one: kept pending) its natural name. Does not change the key or logs.
void DevMenuSetLabel(const char* key, const char* label);
const char* DevMenuLabel(int i);                      // label shown for row i (the key when none)
void DevMenuSetShowKeys(bool on);                     // Triangle does the same at runtime
bool DevMenuShowKeys();
void DevMenuClear();                                  // drop all entries (tests)

void DevMenuSetEnabled(bool on);                      // runtime switch, default off
bool DevMenuEnabled();
bool DevMenuIsOpen();
// Input owner (FW-DEVMENU-GUIDE-GATE): while fn() returns true (another overlay, e.g. the Guide, is up) the menu does not open,
// close, navigate, capture the pad or draw. nullptr (default) = never blocked, as before.
typedef bool (*DevMenuBlockedFn)();
void DevMenuSetBlocker(DevMenuBlockedFn fn);
typedef void (*DevMenuLogFn)(const char* line);
void DevMenuSetLogSink(DevMenuLogFn fn);              // receives "cfg: key=val" and "devmenu: ..." lines (Vita: xna::vita::Log)
void DevMenuSetScreen(int w, int h);                  // drawing area, default 960x544

int DevMenuCount();
const char* DevMenuName(int i);
int DevMenuValue(int i);                              // current value (re-read through the pointer for pointer entries); float row: its units; action: 0
const char* DevMenuValueText(int i);                  // value as the menu shows it; valid until the next call

// Called by Game::Tick: Update before the game's Update, Draw after the game's Draw (both no-ops unless enabled / open).
void DevMenuUpdate();
void DevMenuDraw();

}  // namespace xna
