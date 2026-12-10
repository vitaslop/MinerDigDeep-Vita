// Entry of the 360 game on the Vita (card K8). main.cpp runs it instead of the Steam-based game when
// ux0:data/MinerDigDeepVita/pack360/native/manifest.json exists and the file switch_game_steam does not.
#pragma once

bool x360_selected(void);  // Vita only (false elsewhere); reads game_version.cfg (L1k; consumes its one-shot next=)
const char* x360_select_reason(void);  // why x360_selected chose as it did (for the boot log line)
const char* x360_launch_param(void);   // raw LiveArea launch string read by x360_selected ("" = none) (L1j)
int x360_select_migrated(void);        // 1 = game_version.cfg was created from the old 360/options key this boot (L1k)
int x360_relaunch_self(void);          // L1k sceAppMgrLoadExec("app0:eboot.bin"); returns only on failure (rc < 0)
int main360(void);         // runs the 360 game until quit; returns the process exit code
