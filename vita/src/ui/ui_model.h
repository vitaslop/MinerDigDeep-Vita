// What the UI may read and change of the game: a plain interface mirroring the Core types of vita/src/game (ItemID,
// Item, ShopItem, SaveSummary). The UI never includes game headers; ui_model_core.cpp adapts the real game.
#pragma once
#include <stdint.h>
#include <vector>

namespace mdd_ui {

// ItemTypes values (game_types.h ItemType) used by the screens.
enum {
    IT_RESOURCE = 0, IT_PICKAXE = 1, IT_DRILL = 2, IT_DRILL_FUEL_CAPACITY = 3, IT_DRILL_FUEL = 4, IT_LIGHT = 5,
    IT_LIGHT_FUEL = 6, IT_LADDER = 7, IT_LIFT = 8, IT_GRABHOOK = 9, IT_BAG = 10, IT_BLUEPRINT1 = 11, IT_BLUEPRINT2 = 12,
    IT_PARACHUTE = 13, IT_LNY2021_COIN = 17, IT_HAMMER = 18
};
enum { MINE_ORIGINAL = 0, MINE_XMAS2020 = 1, MINE_PEACEFUL = 2, MINE_CHALLENGING = 3 };

// Mirror of mdd::ItemID (C# nullable fields as has* flags) + count.
struct UiItem {
    uint8_t type = 0;
    bool hasResource = false, hasLevel = false, hasVariation = false;
    int32_t resource = 0, level = 0, variation = 0;
    int32_t count = 0;
    bool same_id(const UiItem& o) const {
        return type == o.type && hasResource == o.hasResource && (!hasResource || resource == o.resource) &&
               hasLevel == o.hasLevel && (!hasLevel || level == o.level) && hasVariation == o.hasVariation &&
               (!hasVariation || variation == o.variation);
    }
};

struct UiPriceResource { int32_t resource, count; };
// Mirror of mdd::ShopItem (the original never fills price resources; kept so the screen logic stays 1:1).
struct UiShopItem {
    UiItem item;
    int32_t value = 0;
    std::vector<UiPriceResource> priceResources;
};

// Mirror of SaveSlotInfo + SaveSummary (GameController.SaveGameDesc).
struct UiSaveDesc {
    uint32_t id = 0;
    int64_t lastPlayedUtcTicks = 0;   // DateTime ticks (UTC); 0 = unknown
    int64_t totalPlayTimeTicks = 0;   // TimeSpan ticks
    int64_t totalMoneyEarned = 0;
    int32_t mineType = MINE_ORIGINAL;
};

enum UiSound { SND_SELECT, SND_SUBMIT, SND_CANCEL, SND_SLIDER, SND_PURCHASE, SND_SELL_ITEM, SND_SOUND_TEST, SND_SCREEN_OPEN, SND_SCREEN_CLOSE };

// Item-related rules the screens need (ItemDescriptions.cs); the core adapter forwards to mdd::item_desc.
class UiModel {
public:
    virtual ~UiModel() {}
    // --- player inventory (PlayerInventory) ---
    virtual int money() = 0;
    virtual void items(std::vector<UiItem>& out) = 0;          // SessionStorage.items order
    virtual int bag_space_used() = 0;
    virtual int bag_capacity() = 0;
    virtual int bag_space_remaining() = 0;
    virtual int light_fuel() = 0;
    virtual int light_fuel_capacity() = 0;
    virtual float light_fuel_per_capacity() = 0;
    virtual int drill_fuel() = 0;
    virtual int drill_fuel_capacity() = 0;
    virtual int count_item_by_type(uint8_t type) = 0;
    virtual int count_unused_resources(int32_t resource) = 0;
    virtual bool current_dig_item(uint8_t* type) = 0;
    virtual bool current_item(UiItem* id) = 0;
    virtual void select_item(const UiItem& id) = 0;             // PlayerInventory.SelectItem
    // --- ItemDescriptions ---
    virtual bool is_usable(uint8_t type) = 0;
    virtual bool is_for_digging(uint8_t type) = 0;
    virtual bool is_blueprint(uint8_t type) = 0;
    virtual bool is_stack(uint8_t type) = 0;
    virtual bool can_be_sold(uint8_t type) = 0;
    virtual bool uses_level(uint8_t type) = 0;
    virtual bool uses_variation(uint8_t type) = 0;
    virtual int item_space_used(const UiItem& it) = 0;
    virtual bool sell_money_value(const UiItem& id, int* value) = 0;   // false = null
    virtual int resource_value(int32_t resource) = 0;
    virtual void hammer_amount(int inventoryCount, int* hammers, int* health) = 0;
    // --- Shop.cs (purchase/sell request a save like GameController.SaveCurrentGame) ---
    virtual void shop_items(std::vector<UiShopItem>& out) = 0;
    virtual void shop_purchase(const UiShopItem& si) = 0;     // Shop.PurchaseItem (no checks; the screen checks)
    virtual void shop_sell(const UiItem& item) = 0;           // Shop.SellItem
    // --- sessions (GameController) ---
    virtual void saves(std::vector<UiSaveDesc>& out) = 0;
    virtual bool current_save(uint32_t* id) = 0;
    virtual bool load_save(uint32_t id) = 0;                  // LoadGameCoroutine
    virtual bool delete_save(uint32_t id) = 0;
    virtual bool new_game(int mineType) = 0;                  // TryFetchNewSaveID + NewGameCoroutine; false = no id
    virtual void end_game_new_mine() = 0;                     // GameController.EndGameNewMine
    virtual void quit() = 0;                                  // Application.Quit
    // GAME: L1k6 PauseScreen "360 version" button: sets a flag the app main loop polls (same confirm path as Triangle)
    bool req360 = false;
    // --- settings (persisted in misc ints like the original: f, h, g, e, i) ---
    virtual float music_volume() = 0;          // 0..1
    virtual void set_music_volume(float v) = 0;
    virtual float sound_volume() = 0;
    virtual void set_sound_volume(float v) = 0;
    virtual bool reduce_flashes() = 0;
    virtual void set_reduce_flashes(bool on) = 0;
    virtual float stick_deadzone() = 0;        // Inputs.ThumbstickDeadzone
    virtual void set_stick_deadzone(float v) = 0;
    virtual float content_scale() = 0;         // CanvasScalerCustom content scale (1 .. max)
    virtual void set_content_scale(float v) = 0;
    // --- feedback ---
    virtual void play_sound(UiSound s) = 0;
};

} // namespace mdd_ui
