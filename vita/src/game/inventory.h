// Player inventory and shop: port of decomp Granite/PlayerInventory.cs and Granite/Shop.cs. Operates on the
// SessionStorage like the original. Where the C# throws, game_error() is called and the function returns early.
#pragma once
#include <vector>
#include "session_storage.h"

namespace mdd {

class PlayerInventory {
public:
    explicit PlayerInventory(SessionStorage& ss) : ss_(ss) {}
    SessionStorage& storage() { return ss_; }
    const SessionStorage& storage() const { return ss_; }

    int Money() const { return ss_.money; }
    // CurrentItem: null when not enabled.
    bool CurrentItem(ItemID* out) const;
    void SetCurrentItem(const ItemID* id); // null clears (currentItemEnabled = has value)
    bool CurrentDigItem(uint8_t* out) const;

    int DrillFuelCapacity() const;
    int BagCapacity() const;
    int PickAxeDamage() const;
    int GrabHookLength() const;
    int DrillFuelAmount() const;
    int LightFuel() const;
    int LightFuelCapacity() const;
    float LightFullRadius() const;
    float LightFuelPerCapacity() const;

    void AddMoney(int amount);
    void ReduceMoney(int amount);
    const Item* FindResource(int32_t r) const;
    int CountResources() const;
    const Item* FindItemByType(uint8_t it) const;   // null = C# null
    const Item* FindItemByID(const ItemID& id) const;
    bool HasItemByType(uint8_t it) const;
    int CountItemByType(uint8_t it) const;
    int CalculateBagSpaceUsed() const;
    int CalculateBagSpaceRemaining() const;
    void AddItemRequired(const Item& i);
    void AddItemIgnoreOverflow(const Item& i);
    void AddItem(Item item, int* overflowAmount);
    void RemoveItemByType(uint8_t it, int amount, const int* variation = 0);
    void RemoveResource(int32_t resource, int amount);
    bool ToggleUsableItem();
    void SelectDigItem(uint8_t it);
    bool CycleDigItem();
    void SelectUsableItem(const ItemID& id);
    void CycleUsableItem(int cycleDirection, bool* changed);
    void SelectItem(const ItemID& id);
    int CountUnusedResources(int32_t r) const;
    void RedeemResources(int32_t r, int count);

private:
    int FindItemIndexByResource(int32_t r) const;
    int FindItemIndexByType(uint8_t it) const;
    int FindItemIndexByID(const ItemID& id) const;
    int FindItemIndexByTypeAndVariation(uint8_t it, int variation) const;
    SessionStorage& ss_;
};

// Shop.cs. Purchase/Sell call game_request_save() where the original calls GameController.SaveCurrentGame().
typedef void (*SaveRequestHandler)(void* ctx);
void set_save_request_handler(SaveRequestHandler h, void* ctx);
void game_request_save();

namespace shop {
enum { DrillFuelPerPurchase = 5000 };
void PurchaseItem(const ShopItem& si, PlayerInventory& p);
void SellItem(const Item& item, PlayerInventory& p);
bool HasSomethingToSell(const PlayerInventory& p);
void SellResources(PlayerInventory& p, int* resourcesSoldCount, int* moneyGained);
std::vector<ShopItem> FetchItems(const PlayerInventory& p);
} // namespace shop

// GameController.NewGameCoroutine starting kit (after world generation): 300 money, bag 0, pickaxe 0 (selected),
// light 0, 120000 light fuel.
void inventory_new_game_kit(PlayerInventory& p);

} // namespace mdd
