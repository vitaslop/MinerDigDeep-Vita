// UiModel over the real game core (mdd::PlayerInventory, mdd::shop, mdd::item_desc, mdd::SaveStore).
// Session changes (load/new/end/quit) and sounds go to callbacks the integrator (main.cpp, card G1) fills in.
#pragma once
#include "ui_model.h"

namespace mdd { class PlayerInventory; class SaveStore; }

namespace mdd_ui {

struct CoreHooks {
    void* ctx = 0;
    bool (*load_save)(void* ctx, uint32_t id) = 0;
    bool (*new_game)(void* ctx, uint32_t newId, int mineType) = 0;
    void (*end_game_new_mine)(void* ctx) = 0;
    void (*quit)(void* ctx) = 0;
    void (*play_sound)(void* ctx, UiSound s) = 0;
    void (*settings_changed)(void* ctx) = 0;   // volumes / flashes / deadzone / scale: apply to audio, camera, input
};

class CoreUiModel : public UiModel {
public:
    // inv must outlive the model; store may be null (no saves list, settings not persisted).
    CoreUiModel(mdd::PlayerInventory* inv, mdd::SaveStore* store, const CoreHooks& hooks);
    void set_inventory(mdd::PlayerInventory* inv) { inv_ = inv; }
    void set_current_save(bool has, uint32_t id) { hasCur_ = has; cur_ = id; }

    int money() override;
    void items(std::vector<UiItem>& out) override;
    int bag_space_used() override;
    int bag_capacity() override;
    int bag_space_remaining() override;
    int light_fuel() override;
    int light_fuel_capacity() override;
    float light_fuel_per_capacity() override;
    int drill_fuel() override;
    int drill_fuel_capacity() override;
    int count_item_by_type(uint8_t type) override;
    int count_unused_resources(int32_t resource) override;
    bool current_dig_item(uint8_t* type) override;
    bool current_item(UiItem* id) override;
    void select_item(const UiItem& id) override;
    bool is_usable(uint8_t type) override;
    bool is_for_digging(uint8_t type) override;
    bool is_blueprint(uint8_t type) override;
    bool is_stack(uint8_t type) override;
    bool can_be_sold(uint8_t type) override;
    bool uses_level(uint8_t type) override;
    bool uses_variation(uint8_t type) override;
    int item_space_used(const UiItem& it) override;
    bool sell_money_value(const UiItem& id, int* value) override;
    int resource_value(int32_t resource) override;
    void hammer_amount(int inventoryCount, int* hammers, int* health) override;
    void shop_items(std::vector<UiShopItem>& out) override;
    void shop_purchase(const UiShopItem& si) override;
    void shop_sell(const UiItem& item) override;
    void saves(std::vector<UiSaveDesc>& out) override;
    bool current_save(uint32_t* id) override;
    bool load_save(uint32_t id) override;
    bool delete_save(uint32_t id) override;
    bool new_game(int mineType) override;
    void end_game_new_mine() override;
    void quit() override;
    float music_volume() override { return music_; }
    void set_music_volume(float v) override;
    float sound_volume() override { return sound_; }
    void set_sound_volume(float v) override;
    bool reduce_flashes() override { return flashes_; }
    void set_reduce_flashes(bool on) override;
    float stick_deadzone() override { return deadzone_; }
    void set_stick_deadzone(float v) override;
    float content_scale() override { return scale_; }
    void set_content_scale(float v) override;
    void play_sound(UiSound s) override;

private:
    mdd::PlayerInventory* inv_;
    mdd::SaveStore* store_;
    CoreHooks hooks_;
    bool hasCur_ = false;
    uint32_t cur_ = 0;
    float music_ = 0.5f, sound_ = 0.5f, deadzone_ = 0.1f, scale_ = 1.0f;
    bool flashes_ = false;
};

} // namespace mdd_ui
