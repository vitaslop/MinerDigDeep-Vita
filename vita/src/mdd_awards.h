// GAME: achievement unlocks that feed the 3 avatar awards (miner_helmet <- depth_1430, giant_crystal_prop <- giant_crystal,
// golden_pickaxe <- pickaxe_max). The avatar rewards link in the collection reads the earned achievements; the game only unlocks.
// Idempotent walk, called about once a second; also catches old saves.
#pragma once
#include <xna/achievements_c.h>
#include "game/physics_player.h"
#include "game/inventory.h"
#include "game/session_storage.h"
#include "game/items.h"

namespace mdd_awards {
// FW: opens the standalone achievement list (app0:achievements.json); title id "mdd" matches the collection id.
inline void open(void (*log)(const char*), bool test) {
    xna_ach_setup s = {};
    s.title_id = "mdd"; s.title_name = "Miner Dig Deep";
    s.collection_id = "mdd";
    s.test = test ? 1 : 0;
    s.log = log;
    xna_ach_open(&s);
}
inline void poll(float dt, const mdd::phys::Player& p, const mdd::PlayerInventory* inv, const mdd::SessionStorage& ss) {
    static float acc = 1.0f;
    acc += dt;
    if (acc < 1.0f) return;
    acc = 0.0f;
    if (mdd::phys::player_depth(p) >= 1430) xna_ach_unlock("depth_1430");
    if (ss.hasGiantCrystal) xna_ach_unlock("giant_crystal");
    if (inv) {
        const mdd::Item* pick = inv->FindItemByType(mdd::ITEM_PICKAXE);
        if (pick && pick->id.level >= mdd::item_desc::PickAxeMaxLevel) xna_ach_unlock("pickaxe_max");
    }
}
}  // namespace mdd_awards
