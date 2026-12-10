// switch_ui_demo test mode: every screen on a fake player (real PlayerInventory/Shop rules, in-memory saves).
#include "../collection.h"
#include "ui.h"
#include "ui_core.h"
#include "ui_model_core.h"
#include "../game/inventory.h"
#include <stdio.h>
#include <string>
#include <vector>

namespace mdd_ui {

namespace {

struct DemoState {
    mdd::SessionStorage ss;
    mdd::PlayerInventory inv;
    DemoState() : inv(ss) {}
};

class DemoModel : public CoreUiModel {
public:
    explicit DemoModel(DemoState* d) : CoreUiModel(&d->inv, 0, CoreHooks()), d_(d) {
        const int64_t day = 864000000000LL;
        int64_t now = 739000LL * day;   // 2024-05-xx, fixed so screenshots compare
        UiSaveDesc a; a.id = 1; a.lastPlayedUtcTicks = now - 3 * day; a.totalPlayTimeTicks = 45LL * 600000000LL; a.totalMoneyEarned = 1200; a.mineType = MINE_PEACEFUL;
        UiSaveDesc b; b.id = 2; b.lastPlayedUtcTicks = now; b.totalPlayTimeTicks = 3 * 36000000000LL; b.totalMoneyEarned = 98765; b.mineType = MINE_ORIGINAL;
        UiSaveDesc c; c.id = 5; c.lastPlayedUtcTicks = now - 40 * day; c.totalPlayTimeTicks = 2 * day; c.totalMoneyEarned = 1234567; c.mineType = MINE_XMAS2020;
        saves_.push_back(a); saves_.push_back(b); saves_.push_back(c);
        set_current_save(true, 2);
    }
    void saves(std::vector<UiSaveDesc>& out) override { out = saves_; }
    bool load_save(uint32_t id) override { set_current_save(true, id); note("load", id); return true; }
    bool delete_save(uint32_t id) override {
        for (size_t i = 0; i < saves_.size(); i++) if (saves_[i].id == id) { saves_.erase(saves_.begin() + i); break; }
        note("delete", id);
        return true;
    }
    bool new_game(int mineType) override {
        UiSaveDesc n; n.id = saves_.empty() ? 1 : saves_.back().id + 1; n.mineType = mineType;
        saves_.push_back(n);
        set_current_save(true, n.id);
        note("new game", (uint32_t)mineType);
        return true;
    }
    void end_game_new_mine() override { note("end game new mine", 0); }
    void quit() override { note("quit (ignored in the demo)", 0); }
    void play_sound(UiSound s) override { (void)s; }
private:
    void note(const char* what, uint32_t v) {
        FILE* f = fopen(mdd_xgc::log_path("ui.log").c_str(), "a");
        if (f) { fprintf(f, "ui demo: %s %u\n", what, v); fclose(f); }
    }
    DemoState* d_;
    std::vector<UiSaveDesc> saves_;
};

DemoState* g_demo = 0;
DemoModel* g_model = 0;
bool g_failed = false;
int g_cycle = 0;

void fill_inventory(mdd::PlayerInventory& p) {
    mdd::inventory_new_game_kit(p);
    p.AddMoney(250000);
    for (int r = 0; r < 8; r++) p.AddItemIgnoreOverflow(mdd::make_item(mdd::itemid_resource(r), 3 + r));
    p.AddItemIgnoreOverflow(mdd::make_item(mdd::itemid_plain(mdd::ITEM_LADDER), 12));
    p.AddItemIgnoreOverflow(mdd::make_item(mdd::itemid_plain(mdd::ITEM_BLUEPRINT1), 3));
    p.AddItemIgnoreOverflow(mdd::make_item(mdd::itemid_variation(mdd::ITEM_LIFT, 0), 2));
}
} // namespace

bool ui_demo_enabled(const char* dataDir) {
    FILE* f = fopen((std::string(dataDir) + "switch_ui_demo").c_str(), "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

void ui_demo_frame(const char* packDir, const InputState& in, float dt) {
    if (g_failed) return;
    if (!g_demo) {
        g_demo = new DemoState();
        fill_inventory(g_demo->inv);
        g_model = new DemoModel(g_demo);
        const char* err = 0;
        if (!ui_init(packDir, "en", g_model, 960, 544, &err)) {
            FILE* f = fopen(mdd_xgc::log_path("ui.log").c_str(), "a");
            if (f) { fprintf(f, "ui demo: init failed: %s\n", err ? err : "?"); fclose(f); }
            g_failed = true;
            return;
        }
        ui_open_pause();
    }
    if (in.pressed & BTN_START) ui_open_pause();
    if (in.pressed & BTN_SELECT) {
        switch (g_cycle++ % 5) {
        case 0: ui_open_shop(); break;
        case 1: ui_open_inventory(); break;
        case 2: ui_open_select_save(); break;
        case 3: ui_open_new_mine(true); break;
        default: ui_open_end_game(); break;
        }
    }
    ui_update(in, dt);
    if (!ui_active()) ui_open_pause();   // "back to the game" has no game here
    ui_draw();
}

} // namespace mdd_ui
