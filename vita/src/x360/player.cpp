// Port of D360 Player.cs. Float expressions keep the C# order and types (build with -ffp-contract=off).
// walk/jack-hammer sound instances of the C# are never created there (always null): their branches are left out.
#include "x360/player.h"
#include <algorithm>
#include <cmath>
#include "x360/random360.h"
#include <xna/content.h>
#include <xna/sprite_batch.h>

namespace x360 {

PlayerEnv playerEnv;

float Player::maxFallSpeed = 1000.0f * kGameScale;
float Player::fuelConsuptionRate = 100.0f;

static void playSfx(const xna::SoundEffect* fx, float volume = 1.0f, float pitch = 0.0f, float pan = 0.0f) {
    if (fx) fx->Play(volume, pitch, pan);
}

// SoundEffect.Play(volume, pitch, pan, loop: true) of XNA 3.1: returns the playing instance (null if no sound).
static std::unique_ptr<xna::SoundEffectInstance> playLooped(const xna::SoundEffect* fx, float volume, float pitch) {
    if (!fx) return nullptr;
    std::unique_ptr<xna::SoundEffectInstance> inst(new xna::SoundEffectInstance(fx));
    inst->IsLooped = true;
    inst->SetVolume(volume);
    inst->SetPitch(pitch);
    inst->Play();
    return inst;
}

PlayerTextures PlayerTextures::Load(xna::ContentManager& c) {
    PlayerTextures t;
    t.grabhook = c.Load<xna::Texture2D>("player/player_grabhook_animation");
    t.climb = c.Load<xna::Texture2D>("player/player_climb_animation");
    t.still = c.Load<xna::Texture2D>("player/player_still_animation");
    t.pick = c.Load<xna::Texture2D>("player/player_pick_animation");
    t.run = c.Load<xna::Texture2D>("player/player_run_animation");
    t.drill = c.Load<xna::Texture2D>("items/Drill_Green");
    t.jackHammer = c.Load<xna::Texture2D>("items/jackhammer");
    t.pickSwing = c.Load<xna::Texture2D>("items/pick_swing");
    t.pickUp = c.Load<xna::Texture2D>("items/pick_up");
    t.pickDown = c.Load<xna::Texture2D>("items/pick_down");
    t.pickHorizontal = c.Load<xna::Texture2D>("items/pick_horizontal");
    Grabhook::LoadContent(c);
    return t;
}

// Field order of the C# ctor: grab hook first (player position still 0,0), then sizes, speeds, start position, LoadContent.
Player::Player(const PlayerTextures& tex)
    : pickAxeUpAnim_(tex.pickUp, 100.0f, false, 108),
      pickAxeDownAnim_(tex.pickDown, 100.0f, false, 108),
      pickAxeHorizontalAnim_(tex.pickHorizontal, 100.0f, false, 108),
      grabhookAnim_(tex.grabhook, 100.0f, false, 36),
      climbAnim_(tex.climb, 130.0f, true, 36),
      jumpAnim_(tex.still, 50.0f, false, 36),
      stillAnim_(tex.still, 350.0f, true, 36),
      pickAnim_(tex.pick, 166.0f, false, 36),
      runAnim_(tex.run, 150.0f, true, 36),
      maxItems_(Item::getBagCapacity(Items::None)),
      grabHook_(this, nullptr) {
    size.X = (float)(kTileSize - (int)(8.0f * kGameScale));
    size.Y = (float)(kTileSize - (int)(8.0f * kGameScale));
    jumpSpeed_ = -438.0f * kGameScale;
    moveSpeed_ = 180.0f * kGameScale;
    moveAccelerate_ = moveSpeed_ * 4.0f * kGameScale;
    position.X = (float)(kTileSize * (worldWidth / 2));
    position.Y = (float)(kTileSize * (earthTop - 1));
    playerSprite_.play(&stillAnim_);
    drillTexture = tex.drill;
    jackHammerTexture = tex.jackHammer;
    pickImage_ = tex.pickSwing;
}

void Player::saveData(xna::BinaryWriter& w) const {
    saveObjData(w);
    w.WriteDouble((double)moveAccelerate_);
    w.WriteDouble((double)moveSpeed_);
    w.WriteDouble((double)jumpSpeed_);
    w.WriteInt32(lastXDirection_);
    w.WriteInt32((int)lastDirection_);
    w.Write(onLadder_);
    w.Write(isJumping_);
    w.WriteInt32(money_);
    w.WriteInt32(Score);
    w.WriteInt32(lanternOil_);
    w.WriteInt32(lanternOilMaximum_);
    w.WriteInt32(fuel_);
    w.WriteInt32(fuelMaximum_);
    w.WriteInt32(maxItems_);
    w.WriteInt32(currentItem_);
    w.WriteInt32(currentDigItem_);
    w.Write(TouchRope);
    w.WriteDouble(0.0);
    w.WriteDouble(0.0);
    w.Write(OnElevator);
    w.Write(AddRope);
    w.Write(currentItemUsable_);
    w.WriteDouble((double)maxFallSpeed);
    w.WriteDouble((double)fuelConsuptionRate);
    w.WriteInt32((int)items_.size());
    for (size_t i = 0; i < items_.size(); i++) {
        w.WriteInt32((int)items_[i].type);
        w.WriteInt32(items_[i].count);
    }
    w.WriteInt32((int)collectedItems_.size());
    for (size_t j = 0; j < collectedItems_.size(); j++) w.WriteInt32((int)collectedItems_[j]);
    grabHook_.saveData(w);
}

// Appends to items like the C# (the game always loads into a fresh Player).
void Player::loadData(xna::BinaryReader& r) {
    loadObjData(r);
    DiedByBoulder = false;
    DiedByFall = false;
    moveAccelerate_ = (float)r.ReadDouble();
    moveSpeed_ = (float)r.ReadDouble();
    jumpSpeed_ = (float)r.ReadDouble();
    lastXDirection_ = r.ReadInt32();
    lastDirection_ = (DIRECTIONS_4)r.ReadInt32();
    onLadder_ = r.ReadBoolean();
    isJumping_ = r.ReadBoolean();
    money_ = r.ReadInt32();
    Score = r.ReadInt32();
    lanternOil_ = r.ReadInt32();
    lanternOilMaximum_ = r.ReadInt32();
    fuel_ = r.ReadInt32();
    fuelMaximum_ = r.ReadInt32();
    maxItems_ = r.ReadInt32();
    currentItem_ = r.ReadInt32();
    currentDigItem_ = r.ReadInt32();
    TouchRope = r.ReadBoolean();
    r.ReadDouble();
    r.ReadDouble();
    OnElevator = r.ReadBoolean();
    AddRope = r.ReadBoolean();
    currentItemUsable_ = r.ReadBoolean();
    maxFallSpeed = (float)r.ReadDouble();
    fuelConsuptionRate = (float)r.ReadDouble();
    int num = r.ReadInt32();
    for (int i = 0; i < num && !r.fail(); i++) {
        Item item((Items)r.ReadInt32());
        item.count = r.ReadInt32();
        items_.push_back(item);
    }
    int num2 = r.ReadInt32();
    for (int j = 0; j < num2 && !r.fail(); j++) collectedItems_.push_back((Items)r.ReadInt32());
    grabHook_.loadData(r);
}

int Player::getFuelCapacity() const {
    int item = getItem(ItemType::FuelTank);
    return item > -1 ? Item::getFuelCapacity(items_[item].type) : 0;
}

int Player::getLanternCapacity() const {
    int item = getItem(ItemType::Lantern);
    return item > -1 ? Item::getLanternCapacity(items_[item].type) : 0;
}

bool Player::setCurrentDigItem(int currentDigItem) {
    if (currentDigItem < -1 || currentDigItem + 1 > (int)items_.size()) return false;  // C#: throws
    currentDigItem_ = currentDigItem;
    return true;
}

const Item* Player::getCurrentDigItem() const {
    if (currentDigItem_ != -1) {
        if (currentDigItem_ >= (int)items_.size()) return nullptr;  // C#: throws "item removed error"
        return &items_[currentDigItem_];
    }
    return nullptr;
}

float Player::getLanternDistance() const {
    int item = getItem(ItemType::Lantern);
    return item > -1 ? Item::getLanternDistance(items_[item].type) : 0.0f;
}

bool Player::reduceMoney(int amount) {
    if (money_ >= amount) {
        money_ -= amount;
        return true;
    }
    return false;
}

void Player::increaseMoney(int amount) {
    money_ += amount;
    if (money_ > 2000000000) money_ = 2000000000;
}

const Item* Player::getCurrentItem() const {
    if (currentItem_ > -1 && currentItem_ < (int)items_.size()) return &items_[currentItem_];
    return nullptr;
}

int Player::getItem(Items itemType) const {
    for (size_t i = 0; i < items_.size(); i++)
        if (items_[i].type == itemType) return (int)i;
    return -1;
}

int Player::getItem(ItemType itemType) const {
    for (size_t i = 0; i < items_.size(); i++)
        if (items_[i].itemType == itemType) return (int)i;
    return -1;
}

bool Player::removeItem(int index) {
    if (index <= -1 || index >= (int)items_.size()) return false;
    items_[index].count--;
    if (items_[index].count <= 0) {
        if (index == currentItem_) currentItem_ = -1;
        if (index == currentDigItem_) currentDigItem_ = -1;
        items_.erase(items_.begin() + index);
        if (currentItem_ > index) currentItem_--;
        if (currentDigItem_ > index) currentDigItem_--;
        return true;
    }
    return false;
}

bool Player::addItem(Items itemType) {
    Item item(itemType);
    int item2 = getItem(itemType);
    if (item2 >= 0 && item2 < (int)items_.size()) {
        if (isItemMaxReached()) return false;
        items_[item2].count++;
        return true;
    }
    // Buying a tier replaces the tier below it (one step only, as in the C#).
    struct Up { Items to, from; };
    static const Up kLantern[] = {{Items::LanternMedium, Items::LanternSmall}, {Items::LanternLarge, Items::LanternMedium},
        {Items::LanternHuge, Items::LanternLarge}, {Items::LanternGigantic, Items::LanternHuge},
        {Items::LanternColossal, Items::LanternGigantic}};
    static const Up kDrill[] = {{Items::DrillMedium, Items::DrillSlow}, {Items::DrillFast, Items::DrillMedium},
        {Items::DrillLaser, Items::DrillFast}, {Items::DrillGigantic, Items::DrillLaser},
        {Items::DrillColossal, Items::DrillGigantic}};
    static const Up kFuel[] = {{Items::FuelTankMedium, Items::FuelTankSmall}, {Items::FuelTankLarge, Items::FuelTankMedium},
        {Items::FuelTankHuge, Items::FuelTankLarge}, {Items::FuelTankGigantic, Items::FuelTankHuge},
        {Items::FuelTankColossal, Items::FuelTankGigantic}};
    static const Up kHook[] = {{Items::GrabHookMedium, Items::GrabHookShort}, {Items::GrabHookLarge, Items::GrabHookMedium},
        {Items::GrabHookHuge, Items::GrabHookLarge}, {Items::GrabHookGigantic, Items::GrabHookHuge},
        {Items::GrabHookColossal, Items::GrabHookGigantic}};
    static const Up kHammer[] = {{Items::JackHammerMedium, Items::JackHammerSlow}, {Items::JackHammerFast, Items::JackHammerMedium}};
    static const Up kPick[] = {{Items::PickAxeMedium, Items::PickAxeSmall}, {Items::PickAxeLarge, Items::PickAxeMedium},
        {Items::PickAxeHuge, Items::PickAxeLarge}, {Items::PickAxeGigantic, Items::PickAxeHuge},
        {Items::PickAxeColossal, Items::PickAxeGigantic}};
    struct Group { const Up* u; int n; };
    static const Group kGroups[] = {{kLantern, 5}, {kDrill, 5}, {kFuel, 5}, {kHook, 5}, {kHammer, 2}, {kPick, 5}};
    for (const Group& g : kGroups)
        for (int i = 0; i < g.n; i++)
            if (item.type == g.u[i].to) {
                removeItem(getItem(g.u[i].from));
                break;
            }
    return addItemObj(item);
}

bool Player::addItemObj(Item item) {
    if ((item.usage & ItemUse::InstantUse) > 0) {
        if (item.type == Items::FuelRefill) {
            fuel_ += 5000;
            if (fuel_ > fuelMaximum_) fuel_ = fuelMaximum_;
        } else if (item.type == Items::OilRefill) {
            lanternOil_ += 120000;
            if (lanternOil_ > lanternOilMaximum_) lanternOil_ = lanternOilMaximum_;
        } else if (item.type == Items::BluePrint_1 || item.type == Items::BluePrint_2) {
            const bool one = item.type == Items::BluePrint_1;
            const Items p1 = one ? Items::BluePrint_1_1 : Items::BluePrint_2_1;  // pieces 1..5 are consecutive
            bool done = false;
            for (int k = 0; k < 4 && !done; k++) {
                Items have = (Items)((int)p1 + k);
                if (getItem(have) != -1) {
                    removeItem(getItem(have));
                    addItem((Items)((int)have + 1));
                    done = true;
                }
            }
            if (!done && getItem((Items)((int)p1 + 4)) == -1) addItem(p1);
        } else if (item.itemType == ItemType::Bag) {
            maxItems_ = Item::getBagCapacity(item.type);
        }
        return true;
    }
    collectedItems_.push_back(item.type);
    if ((item.usage & ItemUse::CapacityAdd) > 0 && isItemMaxReached()) return false;
    items_.push_back(item);
    fuelMaximum_ = getFuelCapacity();
    lanternOilMaximum_ = getLanternCapacity();
    return true;
}

int Player::getItemCount() const {
    int num = 0;
    for (size_t i = 0; i < items_.size(); i++)
        if ((items_[i].usage & ItemUse::CapacityAdd) > 0) num += items_[i].count;
    return num;
}

bool Player::isItemNew(Items item) const {
    for (size_t i = 0; i < collectedItems_.size(); i++)
        if (collectedItems_[i] == item) return false;
    return true;
}

bool Player::setCurrentItem(int currentItem) {
    if (currentItem < -1 || currentItem >= (int)items_.size()) return false;
    if (currentItem != -1) {
        if ((items_[currentItem].usage & ItemUse::Usable) == 0) return false;
        playSfx(playerEnv.equipItemSound);
        ItemType t = items_[currentItem].itemType;
        if (t == ItemType::Drill || t == ItemType::PickAxe || t == ItemType::JackHammer) return setCurrentDigItem(currentItem);
    }
    if (playerSprite_.isAnimPlaying(&grabhookAnim_)) return true;
    currentItem_ = currentItem;
    return true;
}

// C# bug kept: the clamp writes the local `amount`, so oil is not clamped here.
void Player::addOil(int amount) {
    lanternOil_ += amount;
}

void Player::addFuel(int amount) {
    fuel_ += amount;
    if (fuel_ > fuelMaximum_) fuel_ = fuelMaximum_;
    else if (fuel_ < 0) fuel_ = 0;
}

void Player::addParticle(xna::Vector2 pos, xna::Vector2 minVel, xna::Vector2 maxVel, xna::Vector2 gravity, int minLife,
                         int maxLife, const std::string& text, xna::Color c) {
    if (playerEnv.addTextParticle) playerEnv.addTextParticle(pos, minVel, maxVel, gravity, minLife, maxLife, text, c);
}

void Player::update(float deltaTime, int deltaMS, World& world) {
    playerEnv.rumbleAmount *= 0.8f;
    resumeAllSounds();
    if (usingPick_ > 0) usingPick_ -= deltaMS;
    if (usingPick_ < 0) usingPick_ = 0;
    if (grabHookCoolDown_ > 0) grabHookCoolDown_ -= deltaMS;
    if (digSoundCoolDown_ > 0) {
        digSoundCoolDown_ -= deltaMS;
        if (digSoundCoolDown_ < 0) digSoundCoolDown_ = 0;
    }
    const int nItems = (int)items_.size();
    if (currentItem_ > -1 && currentItem_ < nItems &&
        (items_[currentItem_].itemType == ItemType::Drill || items_[currentItem_].itemType == ItemType::JackHammer ||
         items_[currentItem_].itemType == ItemType::PickAxe))
        currentItem_ = -1;
    if (currentDigItem_ > -1 && currentDigItem_ < nItems && items_[currentDigItem_].itemType != ItemType::Drill &&
        items_[currentDigItem_].itemType != ItemType::JackHammer && items_[currentDigItem_].itemType != ItemType::PickAxe)
        currentDigItem_ = -1;
    if (currentDigItem_ == -1) {
        currentDigItem_ = getItem(ItemType::PickAxe);
        int item = getItem(ItemType::Drill);
        if (item > -1) currentDigItem_ = item;
    }
    TouchingTeleporter = false;
    if (world.objectMapOverlap(*this, 44)) TouchingTeleporter = true;
    grabHook_.world = &world;
    if (world.objectMapOverlap(*this, 1)) lanternOil_ -= deltaMS;
    if (lanternOil_ < 0) lanternOil_ = 0;
    if (lanternOil_ > lanternOilMaximum_) lanternOil_ = lanternOilMaximum_;

    velocity.Y += (float)kTileSize * 80.0f * deltaTime;
    if (velocity.Y * deltaTime > (float)kTileSize) velocity.Y = (float)kTileSize / deltaTime;
    if (!world.mapCollision((int)position.X + kTileSize / 2, (int)position.Y, (int)size.X - kTileSize, (int)size.Y, 22) ||
        velocity.Y > maxFallSpeed) {
        if (controls[0]) lastDirection_ = DIR4_UP;
        if (controls[1]) lastDirection_ = DIR4_DOWN;
        onLadder_ = false;
    } else {
        onLadder_ = true;
        touchingFloor = true;
        bool flag = false;
        velocity.X *= 0.8f;
        if (velocity.Y > 0.0f) velocity.Y = 0.0f;
        if (controls[0]) {
            velocity.Y = -100.0f * kGameScale;
            lastDirection_ = DIR4_UP;
            flag = true;
        }
        if (controls[1]) {
            velocity.Y = 150.0f * kGameScale;
            lastDirection_ = DIR4_DOWN;
            flag = true;
        }
        if (!playerSprite_.isAnimPlaying(&pickAnim_)) playerSprite_.play(flag ? &climbAnim_ : &stillAnim_);
    }
    if (!controls[2] && !controls[3]) velocity.X *= 0.88f;
    bool flag2 = false;
    if (!controls[2] || !controls[3]) {
        if (controls[2]) {
            velocity.X -= moveAccelerate_ * deltaTime * horizontalAmount;
            flag2 = true;
            if (velocity.X < 0.0f - moveSpeed_) velocity.X = 0.0f - moveSpeed_;
            lastXDirection_ = -1;
            lastDirection_ = DIR4_LEFT;
        }
        if (controls[3]) {
            velocity.X += moveAccelerate_ * deltaTime * horizontalAmount;
            flag2 = true;
            if (velocity.X > moveSpeed_) velocity.X = moveSpeed_;
            lastXDirection_ = 1;
            lastDirection_ = DIR4_RIGHT;
        }
    }
    if (!grabHook_.isInUse() && playerSprite_.isAnimPlaying(&grabhookAnim_)) playerSprite_.play(&stillAnim_);
    if (((touchingFloor && !onLadder_) || ScramblingUp) &&
        (playerSprite_.isAnimPlaying(&runAnim_) || playerSprite_.isAnimPlaying(&stillAnim_) ||
         playerSprite_.isAnimPlaying(&jumpAnim_) || playerSprite_.isAnimPlaying(&climbAnim_)))
        playerSprite_.play(flag2 ? &runAnim_ : &stillAnim_);
    if (TouchRope) onLadder_ = false;
    if (controls[4] && touchingFloor && !onLadder_ && !isJumping_ && velocity.Y != -120.0f * kGameScale &&
        velocity.Y != 300.0f * kGameScale && !playerSprite_.isAnimPlaying(&grabhookAnim_)) {
        playerSprite_.play(&jumpAnim_);
        velocity.Y = jumpSpeed_;
        isJumping_ = true;
        if (OnElevator) position.Y -= (float)(kTileSize / 2 + kTileSize / 8);
        float num = (float)rnd.NextDouble() * 0.1f;
        num -= 0.05f;
        playSfx(playerEnv.jumpSound, 0.9f, num, 0.0f);
    }
    if (!controls[4]) isJumping_ = false;
    if (playerSprite_.isAnimOver() && playerSprite_.isAnimPlaying(&pickAnim_) && usingPick_ <= 0 && currentDigItem_ > -1 &&
        currentDigItem_ < (int)items_.size() && items_[currentDigItem_].itemType == ItemType::PickAxe) {
        float num2 = Item::getPickDigRate(items_[currentDigItem_].type);
        dig(num2, deltaTime, world);
        playerSprite_.play(&runAnim_);
        pickAxeSprite_.play(nullptr);
    }
    if (!controls[5]) {
        if (drillSoundInstance_) {
            drillSoundInstance_->SetPitch(drillSoundInstance_->Pitch() - 0.06f);
            if (drillSoundInstance_->Pitch() <= -1.0f) {
                drillSoundInstance_->Stop();
                drillSoundInstance_.reset();
            }
        }
    } else if (drillSoundInstance_) {
        drillSoundInstance_->SetPitch(0.0f);
    }
    usingJackHammer_ = false;
    if (currentDigItem_ > -1 && currentDigItem_ < (int)items_.size()) {
        if (controls[5] && usingPick_ <= 0 && !playerSprite_.isAnimPlaying(&pickAnim_) &&
            items_[currentDigItem_].itemType == ItemType::PickAxe) {
            playSfx(playerEnv.pickSwingSound);
            usingPick_ = 500;
            pickAxeSprite_.play(&pickAnim_);
            if (lastDirection_ == DIR4_DOWN) pickAxeSprite_.play(&pickAxeDownAnim_);
            else if (lastDirection_ == DIR4_UP) pickAxeSprite_.play(&pickAxeUpAnim_);
            else pickAxeSprite_.play(&pickAxeHorizontalAnim_);
            playerSprite_.play(&pickAnim_);
        }
        if (items_[currentDigItem_].itemType == ItemType::Drill) {
            if (fuel_ < 0) fuel_ = 0;
            if (controls[5] && (touchingFloor || onLadder_ || playerSprite_.isAnimPlaying(&grabhookAnim_)) && fuel_ > 0) {
                float num3 = Item::getDrillDigRate(items_[currentDigItem_].type);
                velocity.X *= 0.9f;
                fuel_ -= (int)(deltaTime * fuelConsuptionRate);
                if (!drillSoundInstance_) drillSoundInstance_ = playLooped(playerEnv.drillSound, 0.57f, 0.0f);
                int num4 = dig(num3, deltaTime, world);
                if (num4 == -2) fuel_ -= (int)(deltaTime * fuelConsuptionRate);
            }
        }
    }
    AddRope = false;
    currentItemUsable_ = false;
    if (currentItem_ > -1 && currentItem_ < (int)items_.size()) {
        const ItemType t = items_[currentItem_].itemType;
        const int surfaceY = kTileSize * (earthTop + 1);
        if (t == ItemType::Ladder) {
            if ((touchingFloor || onLadder_) && !TouchRope && (int)position.Y > surfaceY) {
                currentItemUsable_ = true;
                if (controls[6] && world.ladder((int)position.X + (int)size.X / 2, (int)position.Y + (int)size.Y / 2, deltaTime)) {
                    removeItem(currentItem_);
                    playSfx(playerEnv.buildSound);
                }
            }
        } else if (t == ItemType::Elevator) {
            if (touchingFloor && !onLadder_ && !TouchRope && (int)position.Y > surfaceY &&
                position.Y < (float)((worldHeight - 400) * kTileSize)) {
                currentItemUsable_ = true;
                int cx = (int)position.X + (int)size.X / 2, cy = (int)position.Y + (int)size.Y / 2;
                if (controls[6] && (world.mapCollision(cx, cy, 2, 2, 1) || world.mapCollision(cx, cy, 2, 2, 0))) {
                    AddRope = true;
                    AddRopeLength = Item::getElevatorLength(items_[currentItem_].type);
                    removeItem(currentItem_);
                    playSfx(playerEnv.buildSound);
                }
            }
        } else if (t == ItemType::GrabHook) {
            if (touchingFloor && !TouchRope && (int)position.Y > surfaceY) {
                currentItemUsable_ = true;
                if (controls[6]) {
                    grabHook_.setMaxLength(Item::getGrabHookLength(items_[currentItem_].type));
                    shootGrabHook();
                }
            }
        } else if (t == ItemType::Teleporter && (int)position.Y > surfaceY) {
            currentItemUsable_ = true;
            if (controls[6]) teleport();
        }
    }
    bool flag3 = velocity.Y > maxFallSpeed;
    xna::Vector2 val = position;
    bool hitY = false;
    if (world.objectMapSolidCollision(*this, hitY, deltaTime)) {
        if (hitY && flag3) {
            DiedByFall = true;
            kill();
        }
        if (hitY) {
            touchTileFrameCount_++;
        } else {
            touchTileFrameCount_ = 0;
            touchTileMovement_ = xna::Vector2(0.0f, 0.0f);
        }
    } else {
        touchTileFrameCount_ = 0;
        touchTileMovement_ = xna::Vector2(0.0f, 0.0f);
    }
    if (touchTileFrameCount_ > 0) {
        touchTileMovement_.X += (float)((int)val.X - (int)position.X);
        touchTileMovement_.Y += (float)((int)val.Y - (int)position.Y);
    } else {
        touchTileMovement_ = xna::Vector2(0.0f, 0.0f);
    }
    ScramblingUp = false;
    if ((controls[2] || controls[3]) && !controls[1] && !flag3 && !controls[5] && !playerSprite_.isAnimPlaying(&pickAnim_)) {
        int num5 = 0;
        if (lastXDirection_ > 0) {
            num5 = ((int)position.X + (int)(size.X / 3.0f)) / kTileSize;
            num5++;
        } else if (lastXDirection_ < 0) {
            num5 = ((int)position.X + (int)(size.X / 1.5f)) / kTileSize;
            num5--;
        }
        num5 *= kTileSize;
        int num6 = ((int)position.Y + (int)(size.Y / 1.1f)) / kTileSize;
        num6 *= kTileSize;
        if (!controls[5] && !world.mapSolidCollision(num5, num6 - kTileSize, kTileSize, kTileSize) &&
            world.mapSolidCollision(num5, num6, kTileSize, kTileSize)) {
            num5 = ((int)position.X + (int)(size.X / 2.0f)) / kTileSize;
            num5 *= kTileSize;
            if (!world.mapSolidCollision(num5, num6 - kTileSize, kTileSize, kTileSize)) {
                velocity.Y = (float)(-kTileSize * 6);
                ScramblingUp = true;
            }
        }
    }
    if (!pickAxeSprite_.isAnimPlaying(nullptr)) pickAxeSprite_.update((float)deltaMS);
    grabHook_.update(deltaTime);
    playerSprite_.update((float)deltaMS);
}

int Player::dig(float digRate, float deltaTime, World& world) {
    const float s = kGameScale;
    int r = -1;
    if (lastDirection_ == DIR4_LEFT)
        r = world.dig((int)position.X - (int)(6.0f * s), (int)position.Y + (int)(size.Y / 1.5f), deltaTime * digRate, true);
    if (lastDirection_ == DIR4_RIGHT)
        r = world.dig((int)position.X + (int)size.X + (int)(6.0f * s), (int)position.Y + (int)size.Y / 3, deltaTime * digRate, true);
    if (lastDirection_ == DIR4_UP)
        r = world.dig((int)position.X + (int)size.X / 2, (int)position.Y - (int)(12.0f * s), deltaTime * digRate, true);
    if (lastDirection_ == DIR4_DOWN)
        r = world.dig((int)position.X + (int)size.X / 2, (int)position.Y + (int)size.Y + (int)(4.0f * s), deltaTime * digRate, true);
    const Items given = r > -1 ? (Items)tileData[r].itemGiven : Items::None;
    if (r > -1 && given != Items::None) {
        Item item(given);
        const xna::Color white190(255, 255, 255, 190);
        if ((item.usage & ItemUse::Resource) > 0) {
            if (isItemNew(given)) {
                position.X -= (float)(int)(40.0f * s);
                addParticle(position, xna::Vector2(0.0f, -100.0f), xna::Vector2(0.0f, 0.0f), xna::Vector2(0.0f, 0.0f), 1500,
                            1500, "New resource found", white190);
                position.X += (float)(int)(40.0f * s);
                playSfx(playerEnv.newResourceFoundSound);
            } else {
                playSfx(playerEnv.resourceFoundSound);
            }
        }
        if (addItem(given)) {
            position.X -= (float)(int)(32.0f * s);
            addParticle(position, xna::Vector2(-100.0f * s, -300.0f * s), xna::Vector2(100.0f * s, 0.0f),
                        xna::Vector2(0.0f, (float)(kTileSize * 10)), 1000, 1000, Item(given).name, xna::Color(255, 255, 255, 160));
            position.X += (float)(int)(32.0f * s);
            if (getItemCount() == getItemMaximum()) {
                position.X -= 80.0f * s;
                addParticle(position, xna::Vector2(0.0f, -10.0f * s), xna::Vector2(0.0f, 0.0f), xna::Vector2(0.0f, 0.0f), 3000,
                            3000, "Warning: Your inventory is now full", white190);
                position.X += 80.0f * s;
            }
        } else {
            position.X -= 40.0f * s;
            addParticle(position, xna::Vector2(0.0f, -100.0f * s), xna::Vector2(0.0f, 0.0f), xna::Vector2(0.0f, 0.0f), 1500, 1500,
                        "Inventory full", white190);
            position.X += 40.0f * s;
        }
        Score += Item(given).value;
    }
    if (digSoundCoolDown_ <= 0 && (r == -2 || r >= 0)) {
        rnd.NextDouble();
        float num2 = (float)(rnd.NextDouble() * 0.2);
        num2 -= 0.1f;
        // The C# sets the cool-down inside the try: a missing sound leaves it at 0.
        if (playerEnv.digDirtSound[4]) {
            playerEnv.digDirtSound[4]->Play(1.0f, num2, 0.0f);
            digSoundCoolDown_ = 200;
        }
        playerEnv.rumbleAmount = (r == -2) ? 0.6f : 1.0f;
    }
    return r;
}

void Player::shootGrabHook() {
    if (grabHookCoolDown_ <= 0 && !playerSprite_.isAnimPlaying(&grabhookAnim_)) {
        playerSprite_.play(&grabhookAnim_);
        playSfx(playerEnv.launchGrabHookSound);
        grabHookCoolDown_ = grabHookCoolDownAmount_;
        grabHook_.launch();
    }
}

void Player::teleport() {
    playerEnv.callElevators = true;
    isDead = true;
    position.Y = (float)(kTileSize * earthTop);
    position.X = (float)(kTileSize * (worldWidth / 2));
    velocity.X = 0.0f;
    velocity.Y = 0.0f;
    playerSprite_.play(&stillAnim_);
    grabHookCoolDown_ = grabHookCoolDownAmount_;
    grabHook_.stop();
    DiedByTeleporter = true;
    playSfx(playerEnv.teleporterSound, 1.0f, 0.0f, 0.0f);
}

void Player::kill() {
    playerEnv.callElevators = true;
    playSfx(playerEnv.deathSound);
    isDead = true;
    playerSprite_.play(&stillAnim_);
    grabHookCoolDown_ = grabHookCoolDownAmount_;
    grabHook_.stop();
    position.Y = (float)(kTileSize * earthTop);
    position.X = (float)(kTileSize * (worldWidth / 2));
    velocity.X = 0.0f;
    velocity.Y = 0.0f;
    for (int i = 0; i < (int)items_.size(); i++) {
        if ((items_[i].usage & ItemUse::Resource) > 0) {
            removeItem(i);
            i--;
        }
    }
    if (drillSoundInstance_ && drillSoundInstance_->State() == xna::SoundState::Playing) drillSoundInstance_->Stop();
}

// The shim's SoundEffectInstance has no Pause/Resume yet (K6): pausing is a no-op, so resume has nothing to do.
void Player::pauseAllSounds() { grabHook_.pauseSounds(); }
void Player::resumeAllSounds() { grabHook_.resumeSounds(); }

const char* Player::animName() const {
    const Animation* a = playerSprite_.anim();
    if (a == &stillAnim_) return "still";
    if (a == &runAnim_) return "run";
    if (a == &climbAnim_) return "climb";
    if (a == &jumpAnim_) return "jump";
    if (a == &pickAnim_) return "pick";
    if (a == &grabhookAnim_) return "grabhook";
    return "none";
}

void Player::draw(xna::SpriteBatch& sb, xna::Vector2 camera, xna::Vector2 cameraSize) {
    xna::Rectangle val((int)position.X - (int)camera.X, (int)position.Y - (int)camera.Y, (int)size.X, (int)size.Y);
    if (currentItem_ > -1 && currentItem_ < (int)items_.size() && (items_[currentItem_].usage & ItemUse::Buildable) > 0) {
        val.X = ((int)position.X + (int)size.X / 2) / kTileSize;
        val.X *= kTileSize;
        val.X -= (int)camera.X;
        val.Y = ((int)position.Y + (int)size.Y / 2) / kTileSize;
        val.Y *= kTileSize;
        val.Y -= (int)camera.Y;
        val.Width = kTileSize;
        val.Height = kTileSize;
        xna::Color val2 = currentItemUsable_ ? xna::Color(0, 200, 0, 240) : xna::Color(255, 0, 0, 240);
        sb.Draw(items_[currentItem_].image, val, xna::Color(255, 255, 255, 255));
        sb.Draw(playerEnv.whiteTexture, val, val2);
    }
    xna::Vector2 val3((float)((int)position.X - (int)camera.X), (float)((int)position.Y - (int)camera.Y));
    val.X = (int)val3.X;
    val.Y = (int)val3.Y;
    xna::SpriteEffects val4 = lastXDirection_ < 0 ? xna::SpriteEffects_FlipHorizontally : xna::SpriteEffects_None;
    grabHook_.draw(sb, camera, cameraSize);
    float scale = Sprite::scale;
    Sprite::scale = 1.0f;
    playerSprite_.draw(sb, val3, val4);
    Sprite::scale = scale;
    if (currentDigItem_ <= -1 || currentDigItem_ >= (int)items_.size()) return;
    if (!pickAxeSprite_.isAnimPlaying(nullptr) && usingPick_ > 0 && pickImage_) {
        xna::Rectangle val5((int)(val3.X + size.X / 2.0f), (int)(val3.Y + size.Y / 2.0f), (int)(72.0f * kGameScale),
                            (int)(72.0f * kGameScale));
        xna::Rectangle value(0, 0, pickImage_->Width(), pickImage_->Height());
        float num = 0.0f, num2 = 0.0f;
        if (lastDirection_ == DIR4_LEFT) {
            num = 90.0f;
            num2 = -45.0f;
        } else if (lastDirection_ == DIR4_RIGHT) {
            num = -90.0f;
            num2 = 45.0f;
        } else if (lastDirection_ == DIR4_UP) {
            val4 = xna::SpriteEffects_None;
            num = -135.0f;
            num2 = -45.0f;
            if (lastXDirection_ > 0) {
                val4 = xna::SpriteEffects_FlipHorizontally;
                num = 135.0f;
                num2 = 45.0f;
            }
        } else if (lastDirection_ == DIR4_DOWN) {
            val4 = xna::SpriteEffects_FlipHorizontally;
            num = 0.0f;
            num2 = -135.0f;
            if (lastXDirection_ > 0) {
                val4 = xna::SpriteEffects_None;
                num = 0.0f;
                num2 = 135.0f;
            }
        }
        num = num / 180.0f * 3.14159f;
        num2 = num2 / 180.0f * 3.14159f;
        float num3 = std::min((float)(500 - usingPick_) / 400.0f, 1.0f) * (num2 - num) + num;
        xna::Vector2 val6((float)(pickImage_->Width() / 2), 66.0f);
        sb.Draw(pickImage_, val5, &value, xna::Color::White(), num3, val6, val4, 0.0f);
    }
    if (controls[5]) {
        val.X += (int)(size.X / 2.0f);
        val.Y += (int)(size.Y / 2.0f);
        float num4 = 4.0f * kGameScale;
        // Two Minor.rnd draws every drawn frame while dig is held (they shift the shared random sequence).
        float jx = (float)rnd.NextDouble() * num4;
        float jy = (float)rnd.NextDouble() * num4;
        if (fuel_ > 0) {
            val.X += (int)(jx - num4 / 2.0f);
            val.Y += (int)(jy - num4 / 2.0f);
        }
        val4 = xna::SpriteEffects_None;
        float num5 = 0.0f;
        if (lastDirection_ == DIR4_LEFT) {
            num5 = 0.0f;
            val.X -= (int)(size.X / 2.0f);
        } else if (lastDirection_ == DIR4_RIGHT) {
            num5 = 3.14159274f;  // (float)Math.PI
            val.X += (int)(size.X / 2.0f);
        } else if (lastDirection_ == DIR4_UP) {
            num5 = 1.57079637f;  // (float)Math.PI / 2f
            val.Y -= (int)(size.Y / 2.0f);
        } else if (lastDirection_ == DIR4_DOWN) {
            num5 = 4.712389f;
            val.Y += (int)(size.Y / 2.0f);
        }
        if (items_[currentDigItem_].itemType == ItemType::Drill && drillTexture) {
            xna::Rectangle value2(0, 0, drillTexture->Width(), drillTexture->Height());
            sb.Draw(items_[currentDigItem_].image, val, &value2, xna::Color::White(), num5,
                    xna::Vector2((float)(value2.Width / 2), (float)(value2.Height / 2)), val4, 0.0f);
        } else if (usingJackHammer_ && jackHammerTexture) {
            xna::Rectangle value2(0, 0, jackHammerTexture->Width(), jackHammerTexture->Height());
            sb.Draw(drillTexture, val, &value2, xna::Color::White(), num5,
                    xna::Vector2((float)(value2.Width / 2), (float)(value2.Height / 2)), val4, 0.0f);
        }
    }
}

}  // namespace x360
