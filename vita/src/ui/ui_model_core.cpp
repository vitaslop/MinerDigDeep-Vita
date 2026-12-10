// UiModel adapter over vita/src/game (read-only use of the game API).
#include "ui_model_core.h"
#include "../game/inventory.h"
#include "../game/save_store.h"
#include <math.h>

namespace mdd_ui {

static mdd::ItemID to_id(const UiItem& u) {
    mdd::ItemID i;
    i.type = u.type;
    i.hasResource = u.hasResource; i.resource = u.resource;
    i.hasLevel = u.hasLevel; i.level = u.level;
    i.hasVariation = u.hasVariation; i.variation = u.variation;
    return i;
}
static UiItem to_ui(const mdd::ItemID& i, int count) {
    UiItem u;
    u.type = i.type;
    u.hasResource = i.hasResource; u.resource = i.resource;
    u.hasLevel = i.hasLevel; u.level = i.level;
    u.hasVariation = i.hasVariation; u.variation = i.variation;
    u.count = count;
    return u;
}

CoreUiModel::CoreUiModel(mdd::PlayerInventory* inv, mdd::SaveStore* store, const CoreHooks& hooks)
    : inv_(inv), store_(store), hooks_(hooks) {
    // Same misc keys and defaults as MusicController.Start / FollowCamera / Inputs / CanvasScalerCustom.
    if (store_) {
        int32_t v;
        if (store_->GetMiscInt("h", &v)) music_ = v / 10.0f;
        else if (store_->GetMiscInt("c", &v)) music_ = v != 0 ? 1.0f : 0.0f;
        else music_ = 1.0f;
        sound_ = store_->GetMiscInt("f", &v) ? v / 10.0f : 1.0f;
        flashes_ = store_->GetMiscInt("g", &v) && v != 0;
        deadzone_ = store_->GetMiscInt("e", &v) ? v / 1024.0f : 0.1f;
        scale_ = store_->GetMiscInt("i", &v) ? v / 100.0f : 1.0f;
    } else {
        music_ = sound_ = 1.0f;
    }
}

int CoreUiModel::money() { return inv_->Money(); }
void CoreUiModel::items(std::vector<UiItem>& out) {
    out.clear();
    const std::vector<mdd::Item>& it = inv_->storage().items;
    for (size_t i = 0; i < it.size(); i++) out.push_back(to_ui(it[i].id, it[i].count));
}
int CoreUiModel::bag_space_used() { return inv_->CalculateBagSpaceUsed(); }
int CoreUiModel::bag_capacity() { return inv_->BagCapacity(); }
int CoreUiModel::bag_space_remaining() { return inv_->CalculateBagSpaceRemaining(); }
int CoreUiModel::light_fuel() { return inv_->LightFuel(); }
int CoreUiModel::light_fuel_capacity() { return inv_->LightFuelCapacity(); }
float CoreUiModel::light_fuel_per_capacity() { return inv_->LightFuelPerCapacity(); }
int CoreUiModel::drill_fuel() { return inv_->DrillFuelAmount(); }
int CoreUiModel::drill_fuel_capacity() { return inv_->DrillFuelCapacity(); }
int CoreUiModel::count_item_by_type(uint8_t t) { return inv_->CountItemByType(t); }
int CoreUiModel::count_unused_resources(int32_t r) { return inv_->CountUnusedResources(r); }
bool CoreUiModel::current_dig_item(uint8_t* t) { return inv_->CurrentDigItem(t); }
bool CoreUiModel::current_item(UiItem* id) {
    mdd::ItemID i;
    if (!inv_->CurrentItem(&i)) return false;
    *id = to_ui(i, 0);
    return true;
}
void CoreUiModel::select_item(const UiItem& id) { inv_->SelectItem(to_id(id)); }

bool CoreUiModel::is_usable(uint8_t t) { return mdd::item_desc::IsItemUsable(t); }
bool CoreUiModel::is_for_digging(uint8_t t) { return mdd::item_desc::IsItemForDigging(t); }
bool CoreUiModel::is_blueprint(uint8_t t) { return mdd::item_desc::IsItemABlueprint(t); }
bool CoreUiModel::is_stack(uint8_t t) { return mdd::item_desc::IsItemAStack(t); }
bool CoreUiModel::can_be_sold(uint8_t t) { return mdd::item_desc::CanItemBeSoldInShop(t); }
bool CoreUiModel::uses_level(uint8_t t) { return mdd::item_desc::DoesItemUseLevel(t); }
bool CoreUiModel::uses_variation(uint8_t t) { return mdd::item_desc::DoesItemUseVariation(t); }
int CoreUiModel::item_space_used(const UiItem& it) {
    return mdd::item_desc::FetchItemSpaceUsed(mdd::make_item(to_id(it), it.count));
}
bool CoreUiModel::sell_money_value(const UiItem& id, int* v) { return mdd::item_desc::SellMoneyValue(to_id(id), v); }
int CoreUiModel::resource_value(int32_t r) { return mdd::item_desc::GetResourceValue(r); }
void CoreUiModel::hammer_amount(int n, int* h, int* hp) { mdd::item_desc::CalculateHammerAmount(n, h, hp); }

void CoreUiModel::shop_items(std::vector<UiShopItem>& out) {
    out.clear();
    std::vector<mdd::ShopItem> v = mdd::shop::FetchItems(*inv_);
    for (size_t i = 0; i < v.size(); i++) {
        UiShopItem s;
        s.item = to_ui(v[i].item.id, v[i].item.count);
        s.value = v[i].value;
        for (int k = 0; k < v[i].priceResourceCount; k++) {
            UiPriceResource pr = {v[i].priceResources[k].resource, v[i].priceResources[k].count};
            s.priceResources.push_back(pr);
        }
        out.push_back(s);
    }
}
void CoreUiModel::shop_purchase(const UiShopItem& si) {
    mdd::ShopItem s;
    s.item = mdd::make_item(to_id(si.item), si.item.count);
    s.value = si.value;
    std::vector<mdd::PriceResource> pr;
    for (size_t i = 0; i < si.priceResources.size(); i++) {
        mdd::PriceResource p = {si.priceResources[i].count, si.priceResources[i].resource};
        pr.push_back(p);
    }
    if (!pr.empty()) { s.priceResources = &pr[0]; s.priceResourceCount = (int)pr.size(); }
    mdd::shop::PurchaseItem(s, *inv_);
}
void CoreUiModel::shop_sell(const UiItem& item) { mdd::shop::SellItem(mdd::make_item(to_id(item), item.count), *inv_); }

void CoreUiModel::saves(std::vector<UiSaveDesc>& out) {
    out.clear();
    if (!store_) return;
    std::vector<mdd::SaveSlotInfo> v;
    if (!store_->ListSaves(v)) return;
    for (size_t i = 0; i < v.size(); i++) {
        UiSaveDesc d;
        d.id = v[i].id;
        if (v[i].hasSummary) {
            d.lastPlayedUtcTicks = mdd::datetime_binary_to_utc_ticks(v[i].summary.lastPlayedBinary);
            d.totalPlayTimeTicks = v[i].summary.totalPlayTimeTicks;
            d.totalMoneyEarned = v[i].summary.totalMoneyEarned;
            d.mineType = v[i].summary.mineType;
        }
        out.push_back(d);
    }
}
bool CoreUiModel::current_save(uint32_t* id) { if (hasCur_) *id = cur_; return hasCur_; }
bool CoreUiModel::load_save(uint32_t id) { return hooks_.load_save && hooks_.load_save(hooks_.ctx, id); }
bool CoreUiModel::delete_save(uint32_t id) { return store_ && store_->DeleteSave(id); }
bool CoreUiModel::new_game(int mineType) {
    std::vector<mdd::SaveSlotInfo> v;
    if (store_) store_->ListSaves(v);
    uint32_t id;
    if (!mdd::save_next_id(v, &id)) return false;
    return hooks_.new_game && hooks_.new_game(hooks_.ctx, id, mineType);
}
void CoreUiModel::end_game_new_mine() { if (hooks_.end_game_new_mine) hooks_.end_game_new_mine(hooks_.ctx); }
void CoreUiModel::quit() { if (hooks_.quit) hooks_.quit(hooks_.ctx); }

static int round_i(float v) { return (int)floorf(v + 0.5f); }  // Mathf.RoundToInt (ties differ only at .5 exactly)
void CoreUiModel::set_music_volume(float v) {
    if (v == music_) return;
    music_ = v;
    if (store_) store_->SetMiscInt("h", round_i(v * 10.0f));
    if (hooks_.settings_changed) hooks_.settings_changed(hooks_.ctx);
}
void CoreUiModel::set_sound_volume(float v) {
    if (v == sound_) return;
    sound_ = v;
    if (store_) store_->SetMiscInt("f", round_i(v * 10.0f));
    if (hooks_.settings_changed) hooks_.settings_changed(hooks_.ctx);
}
void CoreUiModel::set_reduce_flashes(bool on) {
    flashes_ = on;
    if (store_) store_->SetMiscInt("g", on ? 1 : 0);
    if (hooks_.settings_changed) hooks_.settings_changed(hooks_.ctx);
}
void CoreUiModel::set_stick_deadzone(float v) {
    if (v == deadzone_) return;
    deadzone_ = v;
    if (store_) store_->SetMiscInt("e", round_i(v * 1024.0f));
    if (hooks_.settings_changed) hooks_.settings_changed(hooks_.ctx);
}
void CoreUiModel::set_content_scale(float v) {
    if (v == scale_) return;
    scale_ = v;
    if (store_) store_->SetMiscInt("i", round_i(v * 100.0f));
    if (hooks_.settings_changed) hooks_.settings_changed(hooks_.ctx);
}
void CoreUiModel::play_sound(UiSound s) { if (hooks_.play_sound) hooks_.play_sound(hooks_.ctx, s); }

} // namespace mdd_ui
