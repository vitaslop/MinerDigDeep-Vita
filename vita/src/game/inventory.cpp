#include "inventory.h"
#include <limits.h>

namespace mdd {

// ---- PlayerInventory ----
static const uint8_t kDigItemCycleOrder[3] = {ITEM_PICKAXE, ITEM_DRILL, ITEM_HAMMER};

bool PlayerInventory::CurrentItem(ItemID* out) const {
    if (!ss_.currentItemEnabled || !ss_.hasCurrentItem) return false;
    *out = ss_.currentItem;
    return true;
}

void PlayerInventory::SetCurrentItem(const ItemID* id) {
    ss_.hasCurrentItem = id != 0;
    if (id) ss_.currentItem = *id;
    ss_.currentItemEnabled = id != 0;
}

bool PlayerInventory::CurrentDigItem(uint8_t* out) const {
    if (!ss_.hasCurrentDigItem) return false;
    *out = ss_.currentDigItem;
    return true;
}

int PlayerInventory::DrillFuelCapacity() const {
    const Item* i = FindItemByType(ITEM_DRILL_FUEL_CAPACITY);
    return i ? item_desc::DrillFuelCapacityByLevel[i->id.level] : 0;
}
int PlayerInventory::BagCapacity() const {
    const Item* i = FindItemByType(ITEM_BAG);
    return i ? item_desc::BagCapacityByLevel[i->id.level] : 0;
}
int PlayerInventory::PickAxeDamage() const {
    const Item* i = FindItemByType(ITEM_PICKAXE);
    return i ? item_desc::PickAxeDamageByLevel[i->id.level] : 0;
}
int PlayerInventory::GrabHookLength() const {
    const Item* i = FindItemByType(ITEM_GRABHOOK);
    return i ? item_desc::GrabHookLengthByLevel[i->id.level] : 0;
}
int PlayerInventory::DrillFuelAmount() const {
    const Item* i = FindItemByType(ITEM_DRILL_FUEL);
    return i ? i->count : 0;
}
int PlayerInventory::LightFuel() const {
    const Item* i = FindItemByType(ITEM_LIGHT_FUEL);
    return i ? i->count : 0;
}
int PlayerInventory::LightFuelCapacity() const {
    const Item* i = FindItemByType(ITEM_LIGHT);
    return i ? item_desc::LightFuelCapacityByLevel[i->id.level] : 0;
}
float PlayerInventory::LightFullRadius() const {
    const Item* i = FindItemByType(ITEM_LIGHT);
    return i ? item_desc::LightRadiusByLevel[i->id.level] : 0.0f;
}
float PlayerInventory::LightFuelPerCapacity() const {
    const Item* i = FindItemByType(ITEM_LIGHT_FUEL);
    if (!i) return 0.0f;
    int cap = LightFuelCapacity();
    if (cap == 0) return 0.0f;
    return (float)i->count / (float)cap;
}

void PlayerInventory::AddMoney(int amount) {
    if (amount < 0) { game_error("cannot add money by a negative amount"); return; }
    ss_.totalMoneyEarned += amount;
    if (ss_.money > INT_MAX - amount) ss_.money = INT_MAX;
    else ss_.money += amount;
}

void PlayerInventory::ReduceMoney(int amount) {
    if (amount < 0) { game_error("cannot reduce money by a negative amount"); return; }
    if (ss_.money < amount) { game_error("not enough money to reduce by %d", amount); return; }
    ss_.money -= amount;
}

const Item* PlayerInventory::FindResource(int32_t r) const {
    int i = FindItemIndexByResource(r);
    return i < 0 ? 0 : &ss_.items[i];
}

int PlayerInventory::FindItemIndexByResource(int32_t r) const {
    for (size_t i = 0; i < ss_.items.size(); i++) {
        const ItemID& id = ss_.items[i].id;
        if (id.type == ITEM_RESOURCE && id.resource == r) return (int)i;
    }
    return -1;
}

int PlayerInventory::CountResources() const {
    int num = 0;
    for (size_t i = 0; i < ss_.items.size(); i++)
        if (ss_.items[i].id.type == ITEM_RESOURCE) num += ss_.items[i].count;
    return num;
}

int PlayerInventory::FindItemIndexByType(uint8_t it) const {
    if (it == ITEM_RESOURCE) { game_error("FindItemIndexByType: resource isn't a valid item type"); return -1; }
    if (item_desc::DoesItemUseVariation(it)) {
        game_error("FindItemIndexByType: type and variation are required to fetch");
        return -1;
    }
    for (size_t i = 0; i < ss_.items.size(); i++)
        if (ss_.items[i].id.type == it) return (int)i;
    return -1;
}

const Item* PlayerInventory::FindItemByType(uint8_t it) const {
    int i = FindItemIndexByType(it);
    return i < 0 ? 0 : &ss_.items[i];
}

const Item* PlayerInventory::FindItemByID(const ItemID& id) const {
    int i = FindItemIndexByID(id);
    return i < 0 ? 0 : &ss_.items[i];
}

int PlayerInventory::FindItemIndexByID(const ItemID& id) const {
    if (item_desc::DoesItemUseVariation(id.type)) return FindItemIndexByTypeAndVariation(id.type, id.variation);
    return FindItemIndexByType(id.type);
}

int PlayerInventory::FindItemIndexByTypeAndVariation(uint8_t it, int variation) const {
    if (it == ITEM_RESOURCE) { game_error("FindItemIndexByType: resource isn't a valid item type"); return -1; }
    for (size_t i = 0; i < ss_.items.size(); i++) {
        const ItemID& id = ss_.items[i].id;
        if (id.type == it && id.variation == variation) return (int)i;
    }
    return -1;
}

bool PlayerInventory::HasItemByType(uint8_t it) const {
    const Item* i = FindItemByType(it);
    return i && i->count > 0;
}

int PlayerInventory::CountItemByType(uint8_t it) const {
    const Item* i = FindItemByType(it);
    return i ? i->count : 0;
}

int PlayerInventory::CalculateBagSpaceUsed() const {
    int num = 0;
    for (int i = (int)ss_.items.size() - 1; i >= 0; i--) num += item_desc::FetchItemSpaceUsed(ss_.items[i]);
    return num;
}

int PlayerInventory::CalculateBagSpaceRemaining() const { return BagCapacity() - CalculateBagSpaceUsed(); }

void PlayerInventory::AddItemRequired(const Item& i) {
    int overflow;
    AddItem(i, &overflow);
    if (overflow != 0) game_error("bag overflow when adding an item that's required to be complete");
}

void PlayerInventory::AddItemIgnoreOverflow(const Item& i) {
    int overflow;
    AddItem(i, &overflow);
}

void PlayerInventory::AddItem(Item item, int* overflowAmount) {
    *overflowAmount = 0;
    if (item.count < 0) { game_error("add item: counts cannot be less than zero"); return; }
    const ItemID& id = item.id;
    std::vector<Item>& items = ss_.items;
    int num = id.type == ITEM_RESOURCE ? FindItemIndexByResource(id.resource)
              : !item_desc::DoesItemUseVariation(id.type) ? FindItemIndexByType(id.type)
                                                          : FindItemIndexByTypeAndVariation(id.type, id.variation);
    int num2 = item_desc::FetchItemSpaceUsed(item);
    if (num != -1 && item_desc::DoesItemUseLevel(id.type)) num2 = 0;
    int num3 = CalculateBagSpaceRemaining();
    *overflowAmount = num2 >= num3 ? num2 - num3 : 0;
    if (num != -1) {
        if (id.type == ITEM_LIGHT_FUEL) {
            int cap = LightFuelCapacity();
            int c = items[num].count + item.count;
            items[num].count = c < cap ? c : cap;
            return;
        }
        if (id.type == ITEM_DRILL_FUEL) {
            int cap = DrillFuelCapacity();
            int c = items[num].count + item.count;
            items[num].count = c < cap ? c : cap;
            return;
        }
        if (item_desc::IsItemAStack(id.type)) {
            if (item.count < 1) { game_error("zero-count stackable item being added"); return; }
            items[num].count = items[num].count + item.count - *overflowAmount;
            return;
        }
        if (!item_desc::DoesItemUseLevel(id.type)) { game_error("adding unknown item: %d", id.type); return; }
        if (items[num].id.level >= item.id.level) { game_error("adding an item with the equal or less level"); return; }
        if (item.count == 0) { game_error("adding an item that has a count of zero"); return; }
        items[num] = item;
    } else if (num2 > 0) {
        item.count = item.count < num3 ? item.count : num3;
        if (item.count > 0) items.push_back(item);
    } else {
        items.push_back(item);
    }
}

void PlayerInventory::RemoveItemByType(uint8_t it, int amount, const int* variation) {
    if (amount < 0) { game_error("removing item by type cannot have a negative amount"); return; }
    std::vector<Item>& items = ss_.items;
    int num = variation ? FindItemIndexByTypeAndVariation(it, *variation) : FindItemIndexByType(it);
    if (num == -1) {
        if (amount != 0) game_error("removing item by type failed to find the item: %d", it);
        return;
    }
    Item value = items[num];
    if (value.count < amount) {
        game_error("removing item by type failed, insufficient amount: type=%d amount=%d itemAmount=%d", it, amount,
                   value.count);
        return;
    }
    if (value.count == amount) {
        items.erase(items.begin() + num);
        if (ss_.hasCurrentItem && ss_.currentItem == value.id) ss_.hasCurrentItem = false;
    } else {
        value.count -= amount;
        items[num] = value;
    }
    // Original compares the local copy: only true for a removed zero-count stack.
    if (ss_.hasCurrentDigItem && ss_.currentDigItem == it && value.count == 0) SelectDigItem(ITEM_PICKAXE);
}

void PlayerInventory::RemoveResource(int32_t resource, int amount) {
    if (amount < 0) { game_error("removing item by type cannot have a negative amount"); return; }
    std::vector<Item>& items = ss_.items;
    int num = FindItemIndexByResource(resource);
    if (num == -1) {
        if (amount != 0) game_error("removing item by type failed to find the resource: %d", resource);
        return;
    }
    Item value = items[num];
    if (value.count < amount) {
        game_error("removing item by resource failed, insufficient amount: resource=%d amount=%d itemAmount=%d",
                   resource, amount, value.count);
        return;
    }
    if (value.count == amount) {
        items.erase(items.begin() + num);
        if (ss_.hasCurrentItem && ss_.currentItem == value.id) ss_.hasCurrentItem = false;
    } else {
        value.count -= amount;
        items[num] = value;
    }
}

bool PlayerInventory::ToggleUsableItem() {
    ss_.currentItemEnabled = !ss_.currentItemEnabled;
    return ss_.hasCurrentItem;
}

void PlayerInventory::SelectDigItem(uint8_t it) {
    if (!item_desc::IsItemForDigging(it)) { game_error("selecting dig item: invalid item: %d", it); return; }
    if (FindItemByType(it)) {
        ss_.hasCurrentDigItem = true;
        ss_.currentDigItem = it;
    }
}

bool PlayerInventory::CycleDigItem() {
    if (!ss_.hasCurrentDigItem) {
        for (int i = 0; i < 3; i++) {
            if (HasItemByType(kDigItemCycleOrder[i])) {
                SelectDigItem(kDigItemCycleOrder[i]);
                return true;
            }
        }
    } else {
        int num = -1;
        for (int i = 0; i < 3; i++)
            if (kDigItemCycleOrder[i] == ss_.currentDigItem) num = i;
        int num2 = num;
        int guard = 0;
        do {
            num2 = (num2 + 1) % 3; // Array.IndexOf -1 for a non-dig item: starts at PickAxe like the C#
            if (HasItemByType(kDigItemCycleOrder[num2])) {
                SelectDigItem(kDigItemCycleOrder[num2]);
                return true;
            }
        } while (num2 != num && ++guard < 3); // the C# spins forever when num == -1 and nothing is owned
    }
    return false;
}

void PlayerInventory::SelectUsableItem(const ItemID& id) {
    if (!item_desc::IsItemUsable(id.type)) { game_error("selecting usable item: invalid item: %d", id.type); return; }
    if (FindItemByID(id)) SetCurrentItem(&id);
}

void PlayerInventory::CycleUsableItem(int cycleDirection, bool* changed) {
    std::vector<Item>& items = ss_.items;
    int first = -1;
    for (size_t i = 0; i < items.size(); i++)
        if (item_desc::IsItemUsable(items[i].id.type)) { first = (int)i; break; }
    if (first < 0) { *changed = false; return; }
    ItemID cur;
    if (!CurrentItem(&cur)) {
        ItemID f = items[first].id;
        SelectUsableItem(f);
        *changed = true;
        return;
    }
    bool found = false;
    for (size_t i = 0; i < items.size(); i++)
        if (item_desc::IsItemUsable(items[i].id.type) && items[i].id == cur) found = true;
    if (!found) {
        ItemID f = items[first].id;
        SelectUsableItem(f);
        *changed = true;
        return;
    }
    int num = FindItemIndexByID(cur);
    int num2 = 0;
    int count2 = (int)items.size();
    int num3 = num;
    do {
        int count = (int)items.size();
        int v = (num3 + cycleDirection) % count;
        num3 = v >= 0 ? v : count + v;
        if (num3 == num) { *changed = false; return; }
        if (item_desc::IsItemUsable(items[num3].id.type)) {
            ItemID id = items[num3].id;
            SelectUsableItem(id);
            *changed = true;
            return;
        }
        num2++;
        if (num2 > count2) {
            game_error("CycleUsableItem: searching for too long. Error in cycle algorithm?");
            *changed = false;
            return;
        }
    } while (num3 != num);
    *changed = false;
}

void PlayerInventory::SelectItem(const ItemID& id) {
    if (item_desc::IsItemForDigging(id.type)) SelectDigItem(id.type);
    else if (item_desc::IsItemUsable(id.type)) SelectUsableItem(id);
    // else: Debug.Log "not selectable"
}

int PlayerInventory::CountUnusedResources(int32_t r) const {
    return ss_.resourceSoldCounts[r] - ss_.resourceRedeemedCount[r];
}

void PlayerInventory::RedeemResources(int32_t r, int count) {
    int num = ss_.resourceSoldCounts[r], num2 = ss_.resourceRedeemedCount[r];
    if (num - num2 >= count) {
        ss_.resourceRedeemedCount[r] += count;
        return;
    }
    game_error("attempted to redeem more resources than are available: %d sold %d redeemed %d count %d", r, num, num2,
               count);
}

// ---- save requests ----
static SaveRequestHandler s_saveHandler = 0;
static void* s_saveCtx = 0;
void set_save_request_handler(SaveRequestHandler h, void* ctx) { s_saveHandler = h; s_saveCtx = ctx; }
void game_request_save() { if (s_saveHandler) s_saveHandler(s_saveCtx); }

// ---- Shop ----
namespace shop {

void PurchaseItem(const ShopItem& si, PlayerInventory& p) {
    if (si.item.id.type == ITEM_DRILL && !p.FindItemByType(ITEM_DRILL_FUEL_CAPACITY))
        p.AddItemRequired(make_item(itemid_level(ITEM_DRILL_FUEL_CAPACITY, 0), 1));
    for (int i = 0; si.priceResources && i < si.priceResourceCount; i++)
        p.RedeemResources(si.priceResources[i].resource, si.priceResources[i].count);
    p.ReduceMoney(si.value);
    p.AddItemRequired(si.item);
    if (si.item.id.type == ITEM_LIGHT)
        p.AddItemIgnoreOverflow(make_item(itemid_plain(ITEM_LIGHT_FUEL), p.LightFuelCapacity() - p.LightFuel()));
    int num = p.CountItemByType(ITEM_BLUEPRINT1);
    const Item* pick = p.FindItemByType(ITEM_PICKAXE);
    int pickLevel = pick ? pick->id.level : 0;
    if (num > 0 && pickLevel >= 2) p.RemoveItemByType(ITEM_BLUEPRINT1, num);
    int num2 = p.CountItemByType(ITEM_BLUEPRINT2);
    const Item* drill = p.FindItemByType(ITEM_DRILL);
    int drillLevel = drill ? drill->id.level : 0;
    if (num2 > 0 && drillLevel >= 2) p.RemoveItemByType(ITEM_BLUEPRINT2, num2);
    if (si.item.id.type == ITEM_PARACHUTE) p.RemoveItemByType(ITEM_LNY2021_COIN, 1);
    game_request_save();
}

void SellItem(const Item& item, PlayerInventory& p) {
    if (!item_desc::CanItemBeSoldInShop(item.id.type)) {
        game_error("sell item: attempted to sell item type that cannot be sold");
        return;
    }
    if (item_desc::DoesItemUseVariation(item.id.type)) {
        int v = item.id.variation;
        p.RemoveItemByType(item.id.type, item.count, &v);
    } else {
        p.RemoveItemByType(item.id.type, item.count);
    }
    int value = 0;
    if (!item_desc::SellMoneyValue(item.id, &value)) { game_error("sell item: no money value"); return; }
    p.AddMoney(value);
    uint8_t dig;
    if (!p.CurrentDigItem(&dig) || !p.HasItemByType(dig)) p.SelectDigItem(ITEM_PICKAXE);
    game_request_save();
}

bool HasSomethingToSell(const PlayerInventory& p) {
    const std::vector<Item>& items = p.storage().items;
    for (size_t i = 0; i < items.size(); i++)
        if (items[i].id.type == ITEM_RESOURCE && items[i].count > 0) return true;
    return false;
}

void SellResources(PlayerInventory& p, int* resourcesSoldCount, int* moneyGained) {
    SessionStorage& ss = p.storage();
    int num = 0;
    uint32_t num2 = 0; // C# int arithmetic wraps
    for (size_t i = 0; i < ss.items.size(); i++) {
        const Item& item = ss.items[i];
        if (item.id.type == ITEM_RESOURCE) {
            num2 += (uint32_t)item_desc::GetResourceValue(item.id.resource) * (uint32_t)item.count;
            num += item.count;
            ss.resourceSoldCounts[item.id.resource] += item.count;
        }
    }
    if (num > 0) {
        p.AddMoney((int32_t)num2);
        std::vector<Item> kept;
        for (size_t i = 0; i < ss.items.size(); i++)
            if (ss.items[i].id.type != ITEM_RESOURCE) kept.push_back(ss.items[i]);
        ss.items.swap(kept);
        game_request_save();
    }
    *resourcesSoldCount = num;
    *moneyGained = (int32_t)num2;
}

static bool CreateNextLevelItem(uint8_t it, const PlayerInventory& p, ShopItem* out) {
    int n;
    const int* array = item_desc::item_level_values(it, &n);
    const Item* item = p.FindItemByType(it);
    if (!item || item->id.level + 1 < n) {
        int num = item ? item->id.level + 1 : 0;
        out->item = make_item(itemid_level(it, num), 1);
        out->value = array[num];
        return true;
    }
    return false;
}

static ShopItem make_shop_item(const Item& item, int value) {
    ShopItem s;
    s.item = item;
    s.value = value;
    return s;
}

std::vector<ShopItem> FetchItems(const PlayerInventory& p) {
    std::vector<ShopItem> out;
    out.push_back(make_shop_item(make_item(itemid_plain(ITEM_LIGHT_FUEL), 120000), 30));
    out.push_back(make_shop_item(make_item(itemid_plain(ITEM_LADDER), 1), 75));
    int n;
    const int* lift = item_desc::item_level_values(ITEM_LIFT, &n);
    for (int variation = 0; variation <= 1; variation++)
        out.push_back(make_shop_item(make_item(itemid_variation(ITEM_LIFT, variation), 1), lift[variation]));
    if (p.HasItemByType(ITEM_LNY2021_COIN))
        out.push_back(make_shop_item(make_item(itemid_plain(ITEM_PARACHUTE), 1), 0));
    ShopItem si;
    if (p.FindItemByType(ITEM_DRILL_FUEL_CAPACITY)) {
        out.push_back(make_shop_item(make_item(itemid_plain(ITEM_DRILL_FUEL), 5000), 3500));
        if (CreateNextLevelItem(ITEM_DRILL_FUEL_CAPACITY, p, &si)) out.push_back(si);
    }
    if (CreateNextLevelItem(ITEM_PICKAXE, p, &si)) {
        int num = p.CountItemByType(ITEM_BLUEPRINT1);
        if (si.item.id.level != 2 || num >= 5) out.push_back(si);
    }
    const Item* pick = p.FindItemByType(ITEM_PICKAXE);
    if (pick && pick->id.level >= 2) {
        if (CreateNextLevelItem(ITEM_DRILL, p, &si)) {
            int num2 = p.CountItemByType(ITEM_BLUEPRINT2);
            if (si.item.id.level != 2 || num2 >= 5) out.push_back(si);
        }
    }
    if (CreateNextLevelItem(ITEM_BAG, p, &si)) out.push_back(si);
    if (CreateNextLevelItem(ITEM_LIGHT, p, &si)) out.push_back(si);
    if (CreateNextLevelItem(ITEM_GRABHOOK, p, &si)) out.push_back(si);
    return out;
}

} // namespace shop

void inventory_new_game_kit(PlayerInventory& p) {
    p.AddMoney(300);
    p.AddItemRequired(make_item(itemid_level(ITEM_BAG, 0), 1));
    p.AddItemRequired(make_item(itemid_level(ITEM_PICKAXE, 0), 1));
    p.SelectDigItem(ITEM_PICKAXE);
    p.AddItemRequired(make_item(itemid_level(ITEM_LIGHT, 0), 1));
    p.AddItemRequired(make_item(itemid_plain(ITEM_LIGHT_FUEL), 120000));
}

} // namespace mdd
