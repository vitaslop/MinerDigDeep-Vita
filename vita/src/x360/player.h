// Player of the 360 game (D360 Player.cs): movement/jump/ladder physics in 48 px tiles, pick/drill digging, item use
// (ladder, elevator, grab hook, teleporter), inventory, money, fuel, lantern oil, death/teleport, strip animations, save.
#pragma once
#include <memory>
#include <string>
#include <vector>
#include "x360/animation.h"
#include "x360/item.h"
#include "x360/obj.h"
#include "x360/player_grabhook.h"
#include "x360/sprite.h"
#include "x360/world.h"
#include <xna/sound.h>

namespace xna { class ContentManager; }

namespace x360 {

enum DIRECTIONS_4 { DIR4_UP = 0, DIR4_DOWN = 1, DIR4_LEFT = 2, DIR4_RIGHT = 3 };

// The Minor statics the Player and Grabhook read or write that world.h does not hold (worldWidth / worldHeight /
// earthTop are world.h's). K8 (game.cpp) sets the sounds and particle hook at start and reads rumbleAmount /
// callElevators each frame. A null sound plays nothing (the C# wraps
// every Play in try/catch).
struct PlayerEnv {
    float rumbleAmount = 0.0f;                                 // Minor.rumbleAmount
    bool callElevators = false;                                // Minor.callElevators
    const xna::Texture2D* whiteTexture = nullptr;              // Minor.whiteTexture
    const xna::SoundEffect* equipItemSound = nullptr;
    const xna::SoundEffect* jumpSound = nullptr;
    const xna::SoundEffect* pickSwingSound = nullptr;
    const xna::SoundEffect* drillSound = nullptr;
    const xna::SoundEffect* buildSound = nullptr;
    const xna::SoundEffect* launchGrabHookSound = nullptr;
    const xna::SoundEffect* grabHookMoveSound = nullptr;
    const xna::SoundEffect* teleporterSound = nullptr;
    const xna::SoundEffect* deathSound = nullptr;
    const xna::SoundEffect* newResourceFoundSound = nullptr;
    const xna::SoundEffect* resourceFoundSound = nullptr;
    const xna::SoundEffect* digDirtSound[8] = {};
    // Minor.partSys.addParticle(new Particle(pos, minVel, maxVel, gravity, minLife, maxLife, PARTICLE_REACTION.NONE,
    // text, colour)). The Particle ctor draws Minor.rnd, so the hook must build the particle at once (K10).
    void (*addTextParticle)(xna::Vector2 pos, xna::Vector2 minVel, xna::Vector2 maxVel, xna::Vector2 gravity,
                            int minLife, int maxLife, const std::string& text, xna::Color colour) = nullptr;
};
extern PlayerEnv playerEnv;

// Textures the Player loads in LoadContent (pointers owned by the ContentManager).
struct PlayerTextures {
    const xna::Texture2D *grabhook = nullptr, *climb = nullptr, *still = nullptr, *pick = nullptr, *run = nullptr;
    const xna::Texture2D *drill = nullptr, *jackHammer = nullptr, *pickSwing = nullptr;
    const xna::Texture2D *pickUp = nullptr, *pickDown = nullptr, *pickHorizontal = nullptr;
    static PlayerTextures Load(xna::ContentManager& content);  // the C# paths; also runs Grabhook::LoadContent
};

class Player : public Obj {
public:
    // Controls index (Minor.Update fills controls[]): 0 up, 1 down, 2 left, 3 right, 4 jump, 5 dig, 6 use item,
    // 7 inventory, 8 (unused here).
    bool controls[9] = {};
    float horizontalAmount = 0.0f;
    int bestFetch = 0, currentFetch = 0;
    const xna::Texture2D* drillTexture = nullptr;
    const xna::Texture2D* jackHammerTexture = nullptr;

    static float maxFallSpeed;         // 1000 * gameScale; saved and loaded (static in the C#)
    static float fuelConsuptionRate;   // 100; saved and loaded

    explicit Player(const PlayerTextures& tex);

    void saveData(xna::BinaryWriter& w) const;
    void loadData(xna::BinaryReader& r);

    int getFuelCapacity() const;
    int getLanternCapacity() const;
    bool setCurrentDigItem(int currentDigItem);  // C# throws on an invalid index; here: false, unchanged
    const Item* getCurrentDigItem() const;
    float getLanternDistance() const;
    bool reduceMoney(int amount);
    void increaseMoney(int amount);
    const Item* getCurrentItem() const;
    int getItem(Items itemType) const;
    int getItem(ItemType itemType) const;
    bool removeItem(int index);
    bool addItem(Items itemType);
    int getItemCount() const;
    int getItemMaximum() const { return maxItems_; }
    bool isItemMaxReached() const { return getItemCount() >= maxItems_; }
    bool isItemNew(Items item) const;
    bool setCurrentItem(int currentItem);
    std::vector<Item>& getItems() { return items_; }
    const std::vector<Item>& getItems() const { return items_; }
    void addOil(int amount);
    float getLanternOilPercent() const { return (float)lanternOil_ / (float)lanternOilMaximum_; }
    int getLanternOilAmount() const { return lanternOil_; }
    int getLanternOilMaximum() const { return lanternOilMaximum_; }
    void addFuel(int amount);
    float getFuelPercent() const { return (float)fuel_ / (float)fuelMaximum_; }
    int getFuelAmount() const { return fuel_; }
    int getFuelMaximum() const { return fuelMaximum_; }
    int getMoney() const { return money_; }

    using Obj::update;
    void update(float deltaTime, int deltaMS, World& world);
    void teleport();
    void kill();
    void pauseAllSounds();
    void resumeAllSounds();
    void draw(xna::SpriteBatch& sb, xna::Vector2 camera, xna::Vector2 cameraSize) override;

    // C# properties.
    bool ScramblingUp = false;
    int Score = 0;
    int AddRopeLength = 0;
    bool TouchRope = false;
    bool OnElevator = false;
    bool AddRope = false;
    bool AboveGround = false;
    bool DiedByBoulder = false;
    bool DiedByFall = false;
    bool DiedByTeleporter = false;
    bool isDead = false;
    bool TouchingTeleporter = false;
    bool isOverShop = false;
    bool isOverSavePoint = false;

    // Read-only state for HUD, menus and golden traces.
    int lastXDirection() const { return lastXDirection_; }
    DIRECTIONS_4 lastDirection() const { return lastDirection_; }
    bool onLadder() const { return onLadder_; }
    bool isJumping() const { return isJumping_; }
    int usingPick() const { return usingPick_; }
    int currentItemIndex() const { return currentItem_; }
    int currentDigItemIndex() const { return currentDigItem_; }
    bool currentItemUsable() const { return currentItemUsable_; }
    const Sprite& playerSprite() const { return playerSprite_; }
    const char* animName() const;  // still / run / climb / jump / pick / grabhook (golden trace names)
    const Grabhook& grabHook() const { return grabHook_; }

private:
    int dig(float digRate, float deltaTime, World& world);
    void shootGrabHook();
    bool addItemObj(Item item);  // C# private addItem(Item)
    void addParticle(xna::Vector2 pos, xna::Vector2 minVel, xna::Vector2 maxVel, xna::Vector2 gravity, int minLife,
                     int maxLife, const std::string& text, xna::Color c);

    float moveAccelerate_, moveSpeed_, jumpSpeed_;
    int lastXDirection_ = 0;
    DIRECTIONS_4 lastDirection_ = DIR4_UP;
    bool onLadder_ = false;
    bool isJumping_ = false;
    int money_ = 300;
    int lanternOil_ = 0, lanternOilMaximum_ = 0;
    int fuel_ = 0, fuelMaximum_ = 0;
    Animation pickAxeUpAnim_, pickAxeDownAnim_, pickAxeHorizontalAnim_;
    Sprite pickAxeSprite_;
    Animation grabhookAnim_, climbAnim_, jumpAnim_, stillAnim_, pickAnim_, runAnim_;
    Sprite playerSprite_;
    int maxItems_;
    std::vector<Item> items_;
    std::vector<Items> collectedItems_;
    int currentItem_ = -1;
    int currentDigItem_ = -1;
    int usingPick_ = 0;
    bool currentItemUsable_ = false;
    std::unique_ptr<xna::SoundEffectInstance> drillSoundInstance_;
    bool usingJackHammer_ = false;
    Grabhook grabHook_;
    int grabHookCoolDown_ = 0;
    int grabHookCoolDownAmount_ = 500;
    int touchTileFrameCount_ = 0;
    xna::Vector2 touchTileMovement_;
    int digSoundCoolDown_ = 0;
    const xna::Texture2D* pickImage_ = nullptr;
};

}  // namespace x360
