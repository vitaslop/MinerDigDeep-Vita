// Port of decomp Granite/PlatformerCharacter.cs (see header). Line references are to that file.
#include "physics_player.h"
#include "physics_sim.h"
#include "tiles.h"
#include "world.h"

namespace mdd {
namespace phys {

// Probe transforms: children of "playerSizedContainer" (scale 0.75) under the Player root (world.unity).
static const float LOCAL_GROUND_L_X = -0.3300001f, LOCAL_GROUND_R_X = 0.3300001f, LOCAL_GROUND_Y = -0.549998f;
static const float LOCAL_LEFT_X = -0.7679998f, LOCAL_LEFT_Y = 0.024998983f;
static const float LOCAL_RIGHT_X = 0.77699995f, LOCAL_RIGHT_Y = 0.008000692f;
static const float LOCAL_UP_Y = 1.0f, LOCAL_DOWN_Y = -0.549998f;
static const float CONTAINER_SCALE = 0.75f;

static Vec2 probe(const Player& p, float lx, float ly) {
    // Transform.position of a child: root position + container scale * local (identity rotations).
    return v2(CONTAINER_SCALE * lx + p.pres.renderPos.x, CONTAINER_SCALE * ly + p.pres.renderPos.y);
}

static Vec2 transform_for_direction(const Player& p, int d) {
    switch (d) {
    case DIR_DOWN: return probe(p, 0.0f, LOCAL_DOWN_Y);
    case DIR_LEFT: return probe(p, LOCAL_LEFT_X, LOCAL_LEFT_Y);
    case DIR_RIGHT: return probe(p, LOCAL_RIGHT_X, LOCAL_RIGHT_Y);
    default: return probe(p, 0.0f, LOCAL_UP_Y);
    }
}

static Vec2 size_v() { return v2(PLAYER_SIZE, PLAYER_SIZE); }

static bool touching_solid(const World& w, Vec2 c, Vec2 s) {
    return w.IsTouchingSolidForPlayerByCenterAndSize(c.x, c.y, s.x, s.y);
}
static bool solid_at(const World& w, Vec2 p) { return w.IsSolidAtPosition(p.x, p.y); }
static uint8_t tile_at(const World& w, Vec2 p) { return w.CalculateTileAtPosition(p.x, p.y); }

// ---- queries ----
bool player_is_above_ground(const Player& p) { return p.position.y > 725.0f; }
bool player_is_fall_speed_fatal(const Player& p) { return p.velocity.y < -31.25f; }
static bool is_fall_speed_a_landing(const Player& p) { return p.velocity.y < -10.0f; }
int player_depth(const Player& p) {
    Cell c = World::CalculateCellAtPosition(p.position.x - PLAYER_SIZE / 2.0f, p.position.y - PLAYER_SIZE / 2.0f);
    return World::CalculateDepthOfCellY(c.y);
}
bool player_is_standing_on_something(const Player& p) {
    if (!p.touchingGround && !p.touchingLadder && !p.grabhook.IsInUse()) return p.onLiftPlatform >= 0;
    return true;
}
bool player_is_over_teleporter_go_down(const PhysicsSim& sim) {
    if (sim.touch.IsTouchingTag(TAG_TELEPORTER_GO_DOWN)) return sim.ss->hasLastTeleporterLocation;
    return false;
}
void player_cell_location(const Player& p, int* cx, int* cy) {
    Cell c = World::CalculateCellAtPosition(p.position.x, p.position.y);
    *cx = c.x;
    *cy = c.y;
}
static bool is_touching_lift(const Player& p) { return !p.touchingLifts.empty(); }

static void input_context_changed(PhysicsSim& sim, Vec2 tutorialPos) {
    sim.emit(EV_INPUT_CONTEXT_CHANGED, 0, 0, 0, 0, tutorialPos.x, tutorialPos.y);
}

// ---- position ----
static void apply_position(Player& p) {
    Vec2 v = p.position / (1.0f / 128.0f);
    p.pres.renderPos = v2(mf_round(v.x) * (1.0f / 128.0f), mf_round(v.y) * (1.0f / 128.0f));
}

static bool attempt_overlap_fix(const World& w, Vec2* pos) {
    if (solid_at(w, *pos)) return false;
    Vec2 size = size_v();
    Vec2 v = v2(pos->x - mf_floor(pos->x), pos->y - mf_floor(pos->y));
    Vec2 h = size * 0.5f;
    if (v.x < h.x + 0.00390625f && solid_at(w, *pos + v2(0.0f - h.x, 0.0f)))
        pos->x = mf_ceil(pos->x - h.x) + h.x + 0.00390625f;
    else if (v.x > 1.0f - h.x - 0.00390625f && solid_at(w, *pos + v2(h.x, 0.0f)))
        pos->x = mf_floor(pos->x + h.x) - h.x - 0.00390625f;
    if (v.y < h.y + 0.00390625f && solid_at(w, *pos + v2(0.0f, 0.0f - h.y)))
        pos->y = mf_ceil(pos->y - h.y) + h.y + 0.00390625f;
    else if (v.y > 1.0f - h.y - 0.00390625f && solid_at(w, *pos + v2(0.0f, h.y)))
        pos->y = mf_floor(pos->y + h.y) - h.y - 0.00390625f;
    return true;
}

void player_set_position(PhysicsSim& sim, Vec2 p) {
    if (touching_solid(*sim.world, p, size_v())) {
        attempt_overlap_fix(*sim.world, &p);
        // still overlapping: Debug.LogWarning only
    }
    sim.player.position = p;
    apply_position(sim.player);
}

void player_set_position_by_cell(PhysicsSim& sim, int cx, int cy) {
    player_set_position(sim, v2((float)cx + 0.5f, (float)cy + PLAYER_SIZE / 2.0f));
}

void player_set_storage(PhysicsSim& sim) {
    Player& p = sim.player;
    p.touchingLifts.clear();
    p.callingLifts.clear();
    p.pickSwingTimeRemaining = -1.0f;
    p.continuousSwingCount = 0;
    input_context_changed(sim, sim.player.tutorialPosition);
}

// ---- Move (lines 1081-1192) ----
void player_move(PhysicsSim& sim, Vec2* origin, Vec2 size, Vec2 movement, Vec2 velocity, bool* hitX, bool* hitY,
                 float* forceHorizontal) {
    const World& w = *sim.world;
    *forceHorizontal = 0.0f;
    Vec2 v = *origin;
    // (the C# logs when origin + movement loses more than 1/1024 to float precision; nothing else)
    v.x += movement.x;
    if (touching_solid(w, v, size)) {
        if (movement.x < 0.0f) v.x = mf_floor(v.x) + size.x / 2.0f + 0.00390625f;
        else v.x = mf_ceil(v.x) - size.x / 2.0f - 0.00390625f;
        *hitX = true;
    } else {
        *hitX = false;
    }
    v.y += movement.y;
    if (touching_solid(w, v, size)) {
        if (movement.y > 0.0f) {
            bool num7 = solid_at(w, v + v2((0.0f - size.x) * 0.5f, size.y * 0.5f));
            bool flag = solid_at(w, v + v2(size.x * 0.5f, size.y * 0.5f));
            float num8 = size.x / 2.0f / 8.0f;
            bool flag2 = solid_at(w, v + v2(0.0f - num8, size.y * 0.5f));
            bool flag3 = solid_at(w, v + v2(num8, size.y * 0.5f));
            if (num7 && !flag2) v.x = mf_ceil(v.x - size.x / 2.0f) + size.x / 2.0f + 0.00390625f;
            else if (flag && !flag3) v.x = mf_floor(v.x + size.x / 2.0f) - size.x / 2.0f - 0.00390625f;
        } else if (mf_abs(v2_magnitude(velocity)) < 2.0f) {
            bool num9 = solid_at(w, v + v2((0.0f - size.x) * 0.5f, (0.0f - size.y) * 0.5f));
            bool flag4 = solid_at(w, v + v2(size.x * 0.5f, (0.0f - size.y) * 0.5f));
            float num10 = size.x / 2.0f / 4.0f;
            Vec2 p1 = v + v2(0.0f - num10, (0.0f - size.y) * 0.5f);
            Vec2 p2 = v + v2(num10, (0.0f - size.y) * 0.5f);
            Cell c1 = World::CalculateCellAtPosition(p1.x, p1.y);
            Cell c2 = World::CalculateCellAtPosition(p2.x, p2.y);
            bool flag5 = w.IsSolidAtCell(c1.x, c1.y);
            bool flag6 = w.IsSolidAtCell(c2.x, c2.y);
            if (num9 && !flag5 && movement.x > 0.0f) {
                if (w.CalculateTileAtCell(c1.x, c1.y) != TILE_LADDER) *forceHorizontal = 0.9f;
            } else if (flag4 && !flag6 && movement.x < 0.0f && w.CalculateTileAtCell(c2.x, c2.y) != TILE_LADDER) {
                *forceHorizontal = -0.9f;
            }
        }
    }
    if (touching_solid(w, v, size)) {
        if (movement.y < 0.0f) v.y = mf_floor(v.y) + size.y / 2.0f + 0.00390625f;
        else v.y = mf_ceil(v.y) - size.y / 2.0f - 0.00390625f;
        *hitY = true;
    } else {
        *hitY = false;
    }
    *origin = v;
}

// ---- input ----
static Vec2 fetch_move_input(const Player& p) {
    Vec2 v = v2(p.input.moveX, p.input.moveY);
    v = v + p.cheatMove;
    float magnitude = v2_magnitude(v);
    float dz = p.thumbstickDeadzone;
    if (magnitude < dz) return v2(0.0f, 0.0f);
    float num = (magnitude - dz) / (1.0f - dz);
    return v / magnitude * num;
}

// ---- reset / death ----
void player_reset_activity(PhysicsSim& sim) {
    Player& p = sim.player;
    p.pres.loopPlaying = false; // all AudioSources stopped
    p.grabhook = Grabhook();    // GrabhookSetup
    p.pickSwingTimeRemaining = -1.0f;
    p.pres.pickSpriteEnabled = false;
    p.isDrilling = false;
    p.isScrambling = false;
    p.onTile = TILE_EMPTY;
    p.touchingLadder = false;
    p.touchLadderDuration = -1.0f;
    p.onLiftPlatform = -1;
    p.lastIsAboveGround = -1;
    p.lastIsSwingingPick = -1;
    p.lastDepth = -1000;
    p.drillWindUp = 0.0f;
    sim.ss->usingParachute = false;
    p.pres.parachute = false;
    p.pres.isDrilling = false;
    p.pres.swingingPick = false;
    p.continuousSwingCount = 0;
}

void player_death(PhysicsSim& sim) {
    Player& p = sim.player;
    player_reset_activity(sim);
    sim.emit(EV_SND_FAINTED);
    sim.RaiseLiftPlatforms();
    std::vector<Item>& items = sim.ss->items;
    switch (g_rules.FaintingRemoveResourcesRule) {
    case GameplayRules::FAINT_HALF: {
        std::vector<Item> snapshot = items; // ForEachResources(items.ToArray())
        int num = 0;
        for (size_t j = 0; j < snapshot.size(); j++) {
            if (snapshot[j].id.type != ITEM_RESOURCE) continue;
            int cnt = snapshot[j].count;
            for (int i = 0; i < cnt; i++) {
                if (num == 0) sim.inv->RemoveResource(snapshot[j].id.resource, 1);
                num = (num + 1) % 2;
            }
        }
        break;
    }
    case GameplayRules::FAINT_ALL: {
        std::vector<Item> keep;
        for (size_t j = 0; j < items.size(); j++)
            if (items[j].id.type != ITEM_RESOURCE) keep.push_back(items[j]);
        items.swap(keep);
        break;
    }
    default: break;
    }
    p.velocity = v2(0.0f, 0.0f);
    player_set_position(sim, v2(-7.0f, 725.0f + PLAYER_SIZE / 2.0f));
    sim.emit(EV_PLAYER_DIED);
    game_request_save();
}

void player_hit_by_falling_object(PhysicsSim& sim) {
    sim.emit(EV_HIT_BY_ROCK);
    player_death(sim);
}

void player_pushed_by_falling_object(PhysicsSim& sim, Vec2 collisionCenter, float /*horizontalOverlap*/) {
    Player& p = sim.player;
    float num = 0.5f + PLAYER_SIZE / 2.0f + 0.05f;
    if (p.position.x < collisionCenter.x) {
        player_set_position(sim, v2(collisionCenter.x - num, p.position.y));
        p.velocity.x = -10.0f;
    } else {
        player_set_position(sim, v2(collisionCenter.x + num, p.position.y));
        p.velocity.x = 10.0f;
    }
}

void player_on_new_solid_tile(PhysicsSim& sim, Vec2 overlap, Vec2 characterToTile) {
    Player& p = sim.player;
    if (overlap.x < overlap.y) {
        if (overlap.x < 0.2f) {
            if (characterToTile.x < 0.0f) {
                player_set_position(sim, v2(p.position.x + overlap.x + 0.05f, p.position.y));
                p.velocity.x = 3.0f;
            } else {
                player_set_position(sim, v2(p.position.x - overlap.x - 0.05f, p.position.y));
                p.velocity.x = -3.0f;
            }
        }
    } else if (overlap.y < 0.2f) {
        if (characterToTile.y < 0.0f) player_set_position(sim, v2(p.position.x, p.position.y + overlap.y + 0.05f));
        else player_set_position(sim, v2(p.position.x, p.position.y - overlap.y - 0.05f));
    }
}

void player_gave_up(PhysicsSim& sim) { player_death(sim); }

void player_teleport(PhysicsSim& sim) {
    Player& p = sim.player;
    int cx, cy;
    player_cell_location(p, &cx, &cy);
    sim.ss->hasLastTeleporterLocation = true;
    sim.ss->lastTeleporterLocation.x = cx;
    sim.ss->lastTeleporterLocation.y = cy;
    player_reset_activity(sim);
    sim.emit(EV_SND_TELEPORT);
    sim.RaiseLiftPlatforms();
    p.velocity = v2(0.0f, 0.0f);
    player_set_position(sim, v2(-4.0f, 725.0f + PLAYER_SIZE / 2.0f));
    game_request_save();
}

void player_end_game_return_to_surface(PhysicsSim& sim) {
    sim.ss->hasLastTeleporterLocation = false;
    player_reset_activity(sim);
    sim.player.velocity = v2(0.0f, 0.0f);
    player_set_position(sim, v2(-4.0f, 725.0f + PLAYER_SIZE / 2.0f));
}

void player_teleport_go_down(PhysicsSim& sim) {
    if (!sim.ss->hasLastTeleporterLocation) return;
    CellCoord c = sim.ss->lastTeleporterLocation;
    player_reset_activity(sim);
    sim.emit(EV_SND_TELEPORT);
    sim.player.velocity = v2(0.0f, 0.0f);
    player_set_position_by_cell(sim, c.x, c.y);
    game_request_save();
}

void player_ignore_teleporter(PhysicsSim& sim) {
    sim.TouchEnded(TAG_TELEPORTER);
    input_context_changed(sim, sim.player.tutorialPosition);
}

// ---- digging (lines 1635-1669) ----
static DigResult player_dig(PhysicsSim& sim, int damage, float damagePerSecond, bool canDigRocks, bool* hitRock) {
    Player& p = sim.player;
    Vec2 pos = transform_for_direction(p, p.direction);
    Cell c = World::CalculateCellAtPosition(pos.x, pos.y);
    TileData dug;
    DigResult r = sim.DigCell(c.x, c.y, damage, damagePerSecond, canDigRocks, player_depth(p), &dug);
    *hitRock = dug.type == TILE_ROCK || dug.type == TILE_ROCK_ROUND;
    int overflowAmount = 0;
    if (r == DIG_COMPLETED) {
        if (dug.type == TILE_ROCK) sim.world->SetTile(c.x, c.y, TILE_ROCK_ROUND);
        Item given;
        if (tile_item_given(dug, &given)) {
            sim.inv->AddItem(given, &overflowAmount);
            game_request_save();
        } else if (*hitRock) {
            sim.emit(EV_SND_ROCK_BREAKING);
        } else {
            sim.emit(EV_SND_DIRT_CRUMBLING);
        }
    }
    // GAME: x,y = target cell (L1d: device log shows where each swing aims)
    sim.emit(EV_DIG, (int)r, dug.type, overflowAmount > 0 ? 1 : 0, dug.hasResource ? dug.resource : -1, (float)c.x,
             (float)c.y);
    return r;
}

static void create_dig_particles(PhysicsSim& sim) {
    Player& p = sim.player;
    Vec2 v = transform_for_direction(p, p.direction) - p.position;
    Vec2 at = p.position + v * 0.5f;
    sim.emit(EV_FX_DIG_PARTICLES, 0, 0, 0, 0, at.x, at.y);
}

static bool diggin_down(PhysicsSim& sim) {
    const World& w = *sim.world;
    if (sim.inv->FindItemByType(ITEM_GRABHOOK) || sim.inv->FindItemByType(ITEM_LADDER)) return false;
    int cx, cy;
    player_cell_location(sim.player, &cx, &cy);
    if (w.IsSolidAtCell(cx - 1, cy + 2) && w.IsSolidAtCell(cx + 1, cy + 2) && w.IsSolidAtCell(cx - 1, cy + 1) &&
        w.IsSolidAtCell(cx + 1, cy + 1) && w.IsEmpty(cx, cy + 2))
        return w.IsEmpty(cx, cy + 1);
    return false;
}

static void update_limited_duration(PhysicsSim& sim, float limitedDeltaTime);

// ---- InternalUpdate (lines 553-1058) ----
static void internal_update(PhysicsSim& sim, float deltaTime) {
    Player& p = sim.player;
    World& w = *sim.world;
    PlayerInventory& inv = *sim.inv;
    bool isAboveGround0 = player_is_above_ground(p);
    if (isAboveGround0) p.reportedMayRequireRescue = false;
    if (!p.reportedMayRequireRescue && player_depth(p) >= 4 && (inv.LightFuel() == 0 || diggin_down(sim))) {
        sim.emit(EV_MAY_REQUIRE_RESCUE);
        p.reportedMayRequireRescue = true;
    }
    bool flag = false;
    if (p.evInteract) {
        p.evInteract = false;
        if (sim.touch.IsTouchingTag(TAG_SHOP) && player_is_above_ground(p)) { sim.emit(EV_OPEN_SHOP); flag = true; }
        if (sim.touch.IsTouchingTag(TAG_SELL_CART) && player_is_above_ground(p)) { sim.emit(EV_SELL_CART); flag = true; }
        if (sim.touch.IsTouchingTag(TAG_TELEPORTER)) { sim.emit(EV_TELEPORTER_USED); flag = true; }
        if (g_rules.ReturnTeleporter && player_is_over_teleporter_go_down(sim)) {
            sim.emit(EV_TELEPORTER_GO_DOWN_USED);
            flag = true;
        }
        if (sim.touch.IsTouchingTag(TAG_GIANT_CRYSTAL)) {
            sim.ss->hasGiantCrystal = true;
            sim.emit(EV_FOUND_GIANT_CRYSTAL);
            flag = true;
        }
        if (sim.touch.IsTouchingTag(TAG_VIEW_STATISTICS)) { sim.emit(EV_VIEW_STATISTICS); flag = true; }
    }
    bool isDrilling = p.isDrilling;
    p.isDrilling = false;
    bool isAboveGround = player_is_above_ground(p);
    bool hitRock = isAboveGround;
    if (p.lastIsAboveGround != (hitRock ? 1 : 0)) {
        input_context_changed(sim, sim.player.tutorialPosition);
        p.lastIsAboveGround = isAboveGround ? 1 : 0;
        if (!isAboveGround) sim.emit(EV_ENTERING_MINE);
        p.pres.shadowActive = isAboveGround;
    }
    if (isAboveGround) p.pres.shadowActive = p.position.x < 16.0f || p.position.x > 19.0f;

    uint8_t digItem = 0;
    bool hasDigItem = false;
    if (!flag) {
        hasDigItem = inv.CurrentDigItem(&digItem);
        if (!hasDigItem || (digItem != ITEM_PICKAXE && digItem != ITEM_HAMMER)) p.pickSwingTimeRemaining = -1.0f;
    }
    if (!flag && !isAboveGround) {
        bool flag2 = (!g_rules.CanDigOnGrabhook && !inv.HasItemByType(ITEM_GRABHOOK_DIG_SUPPORT))
                         ? !p.grabhook.IsInUse()
                         : (p.grabhook.IsHoldingPlayer() || !p.grabhook.IsInUse());
        int num = (p.input.digHeld || p.cheatDig) ? 1 : 0;
        if (num == 0 || !hasDigItem || p.evJump) { // IL_02b5
            if (p.continuousSwingCount >= 2 && p.pickSwingTimeRemaining < 0.4f) p.pickSwingTimeRemaining = -1.0f;
            p.continuousSwingCount = 0;
        }
        // IL_02dd
        if (num != 0 && hasDigItem && player_is_standing_on_something(p) && flag2 && !p.evJump) {
            if (digItem == ITEM_PICKAXE) {
                if (p.pickSwingTimeRemaining < 0.0f) {
                    p.continuousSwingCount++;
                    p.pickSwingTimeRemaining = 0.5f;
                    sim.emit(EV_ANIM_SWING_PICK);
                }
            } else if (digItem == ITEM_DRILL) {
                p.drillTime += deltaTime;
                const Item* drill = inv.FindItemByType(ITEM_DRILL);
                if (!drill) { game_error("Nullable object must have a value."); return; }
                ItemID iD = drill->id;
                int damage = item_desc::DrillDamagePerIntervalByLevel[iD.level];
                float dps = item_desc::GetDrillDamagePerSecondByLevel(iD.level);
                bool canDigRocks = inv.HasItemByType(ITEM_DRILL_ROCK_DIG);
                int num2 = 10;
                p.isDrilling = num2 <= inv.DrillFuelAmount();
                bool flag3 = false;
                while (num2 <= inv.DrillFuelAmount() && p.drillTime >= 0.1f) {
                    p.drillTime -= 0.1f;
                    inv.RemoveItemByType(ITEM_DRILL_FUEL, num2);
                    switch (player_dig(sim, damage, dps, canDigRocks, &hitRock)) {
                    case DIG_NOTHING:
                        if (inv.DrillFuelAmount() >= num2) inv.RemoveItemByType(ITEM_DRILL_FUEL, num2);
                        break;
                    case DIG_DIGGING: flag3 = true; break;
                    default: break;
                    }
                }
                if (flag3) create_dig_particles(sim);
            } else {
                if (digItem != ITEM_HAMMER) { game_error("Not implemented"); return; }
                if (p.continuousSwingCount == 0 && p.pickSwingTimeRemaining < 0.0f) {
                    p.continuousSwingCount++;
                    p.pickSwingTimeRemaining = 1.0f;
                    sim.emit(EV_ANIM_SWING_HAMMER);
                }
            }
        }
        p.pres.isDrilling = p.isDrilling;
        bool flag4 = p.pres.loopClip == LOOP_DRILL;
        if (p.isDrilling && !flag4) {
            p.pres.loopClip = LOOP_DRILL;
            p.pres.loopPlaying = true;
        } else if (!p.isDrilling && flag4 && p.drillWindUp <= 0.0f) {
            p.pres.loopPlaying = false;
            p.pres.loopClip = LOOP_NONE;
            p.pres.loopPitch = 1.0f;
            p.pres.loopVolume = 1.0f;
        }
        if (p.isDrilling) p.drillWindUp += deltaTime / 0.3f;
        else p.drillWindUp -= deltaTime / 0.6f;
        p.drillWindUp = mf_clamp(p.drillWindUp, 0.0f, 1.0f);
        if (p.drillWindUp > 0.0f) {
            p.pres.loopPitch = mf_lerp(0.3f, 1.0f, p.drillWindUp);
            p.pres.loopVolume = p.drillWindUp * 0.5f;
        }
        if (hasDigItem && digItem == ITEM_PICKAXE && p.pickSwingTimeRemaining >= 0.0f) {
            float num3 = 0.25f;
            if (p.pickSwingTimeRemaining > num3 && p.pickSwingTimeRemaining - deltaTime <= num3)
                sim.emit(EV_SND_PICKAXE_USE);
            p.pickSwingTimeRemaining -= deltaTime;
            if (p.pickSwingTimeRemaining <= 0.0f) {
                const Item* pick = inv.FindItemByType(ITEM_PICKAXE);
                if (!pick) { game_error("Nullable object must have a value."); return; }
                float dps = item_desc::GetPickAxeDamagePerSecondByLevel(pick->id.level);
                bool canDigRocks2 = inv.HasItemByType(ITEM_PICKAXE_ROCK_DIG);
                DigResult r = player_dig(sim, inv.PickAxeDamage(), dps, canDigRocks2, &hitRock);
                if (r == DIG_DIGGING) create_dig_particles(sim);
                if (r == DIG_COMPLETED || r == DIG_DIGGING) sim.emit(EV_SND_PICKAXE_DIG_IMPACT);
            }
        }
        if (hasDigItem && digItem == ITEM_HAMMER && p.pickSwingTimeRemaining >= 0.0f &&
            inv.CountItemByType(ITEM_HAMMER) != 0) {
            float num4 = 0.5f;
            if (p.pickSwingTimeRemaining > num4 && p.pickSwingTimeRemaining - deltaTime <= num4)
                sim.emit(EV_SND_PICKAXE_USE);
            p.pickSwingTimeRemaining -= deltaTime;
            if (p.pickSwingTimeRemaining <= 0.0f) {
                bool hitRock2 = false;
                DigResult r2 = player_dig(sim, 10, 1.0f, true, &hitRock2);
                if (r2 == DIG_DIGGING) create_dig_particles(sim);
                if (r2 == DIG_COMPLETED || r2 == DIG_DIGGING) sim.emit(EV_SND_HAMMER_IMPACT);
                if (hitRock2) {
                    bool num5 = inv.CountItemByType(ITEM_HAMMER) % 3 == 1;
                    inv.RemoveItemByType(ITEM_HAMMER, 1);
                    if (!inv.HasItemByType(ITEM_HAMMER)) inv.SelectDigItem(ITEM_PICKAXE);
                    if (num5) {
                        Vec2 at = transform_for_direction(p, p.direction); // _pickSprite position (approx.)
                        sim.emit(EV_ANIM_HAMMER_BROKEN, 0, 0, 0, 0, at.x, at.y);
                    }
                }
            }
        }
    }
    // IL_08a6
    if (isDrilling != p.isDrilling) p.pres.drillSpriteEnabled = p.isDrilling;
    bool flag5 = p.pickSwingTimeRemaining >= 0.0f;
    if (p.lastIsSwingingPick != (flag5 ? 1 : 0)) {
        uint8_t di = 0;
        if (inv.CurrentDigItem(&di) && di == ITEM_PICKAXE) p.pres.swingingPick = flag5;
    }
    p.lastIsSwingingPick = flag5 ? 1 : 0;
    p.pres.pickSpriteEnabled = p.pickSwingTimeRemaining >= 0.0f;
    int depth = player_depth(p);
    if (depth != p.lastDepth) {
        if (depth == FIRST_TELEPORTER_DEPTH) sim.emit(EV_TELEPORTER_DEPTH);
        if (depth == LIFT_NO_BUILD_DEPTH) sim.emit(EV_NO_LIFTS_BELOW_HERE);
    }
    p.lastDepth = depth;
    bool usableItemAvailable = p.usableItemAvailable;
    p.usableItemAvailable = false;
    p.pres.usingGrabhook = p.grabhook.IsInUse();
    p.pres.grabhookSupportingCharacter = p.grabhook.IsSupportingPlayer();
    bool active = false;
    ItemID cur;
    if (inv.CurrentItem(&cur)) {
        if (cur.type == ITEM_LADDER) {
            if ((p.touchingGround || p.touchingLadder) && !is_touching_lift(p) &&
                w.CanBuildLadder(p.position.x, p.position.y)) {
                const Item* item2 = inv.FindItemByType(ITEM_LADDER);
                if (item2 && item2->count >= 1) {
                    p.pres.placePos = v2(mf_floor(p.position.x) + 0.5f, mf_floor(p.position.y) + 0.5f);
                    p.pres.placeItem = item2->id;
                    active = true;
                    p.usableItemAvailable = true;
                    if (p.evUse) {
                        p.evUse = false;
                        w.BuildLadder(p.position.x, p.position.y);
                        game_request_save(); // World.BuildLadder saves, then the player saves again
                        inv.RemoveItemByType(ITEM_LADDER, 1);
                        sim.emit(EV_SND_LADDER_BUILT);
                        game_request_save();
                    }
                }
            }
        } else if (cur.type == ITEM_LIFT) {
            Cell c = World::CalculateCellAtPosition(p.position.x, p.position.y);
            if (p.touchingGround && !p.touchingLadder && !is_touching_lift(p) && sim.CanBuildLift(c.x, c.y)) {
                const Item* item3 = inv.FindItemByID(cur);
                if (item3 && item3->count >= 1) {
                    p.pres.placePos = v2(mf_floor(p.position.x) + 0.5f, mf_floor(p.position.y) + 0.5f);
                    p.pres.placeItem = item3->id;
                    active = true;
                    p.usableItemAvailable = true;
                    if (p.evUse) {
                        p.evUse = false;
                        Item it = *item3;
                        sim.BuildLift(p.position.x, p.position.y, it);
                        int var = cur.variation;
                        inv.RemoveItemByType(ITEM_LIFT, 1, cur.hasVariation ? &var : 0);
                        sim.emit(EV_SND_LIFT_BUILT);
                        game_request_save();
                    }
                }
            }
        } else if (cur.type == ITEM_GRABHOOK && player_is_standing_on_something(p) && !is_touching_lift(p) &&
                   !player_is_above_ground(p) && p.grabhook.CanBeUsed()) {
            p.usableItemAvailable = true;
            if (p.evUse) {
                p.evUse = false;
                int cx, cy;
                player_cell_location(p, &cx, &cy);
                p.grabhook.Use(v2((float)cx + 0.5f, (float)cy + PLAYER_SIZE), (float)inv.GrabHookLength());
                sim.emit(EV_SND_GRABHOOK_USE);
            }
        }
    }
    p.pres.placeActive = active;
    p.evUse = false;
    if (usableItemAvailable != p.usableItemAvailable) input_context_changed(sim, sim.player.tutorialPosition);
    if (p.grabhook.IsMoving()) {
        if (p.pres.loopClip != LOOP_GRABHOOK_WORKING) {
            p.pres.loopClip = LOOP_GRABHOOK_WORKING;
            p.pres.loopPlaying = true;
        }
    } else if (p.pres.loopClip == LOOP_GRABHOOK_WORKING) {
        p.pres.loopPlaying = false;
        p.pres.loopClip = LOOP_NONE;
    }
    int direction = p.direction;
    Vec2 mv = fetch_move_input(p);
    float y = mv.y;
    if (y > 0.0f) p.direction = DIR_UP;
    else if (y < 0.0f) p.direction = DIR_DOWN;
    float x = mv.x;
    if (x > 0.0f) {
        if (mf_abs(x) > mf_abs(y)) p.direction = DIR_RIGHT;
    } else if (x < 0.0f && mf_abs(x) > mf_abs(y)) {
        p.direction = DIR_LEFT;
    }
    if (x > 0.0f) p.directionHorizontal = DIR_RIGHT;
    else if (x < 0.0f) p.directionHorizontal = DIR_LEFT;
    p.pres.facingLeft = p.directionHorizontal == DIR_LEFT;
    if (direction != p.direction) {
        p.pres.xDir = p.direction == DIR_RIGHT ? 1.0f : (p.direction == DIR_LEFT ? -1.0f : 0.0f);
        p.pres.yDir = p.direction == DIR_UP ? 1.0f : (p.direction == DIR_DOWN ? -1.0f : 0.0f);
    }
    float t = 0.0f;
    if (p.grabhook.CooldownProgress() < 1.0f) t = p.grabhook.CooldownProgress();
    if (p.pickSwingTimeRemaining >= 0.0f) t = 1.0f - p.pickSwingTimeRemaining / 0.5f;
    p.pres.progressT = t;
    if (player_is_above_ground(p)) {
        p.pres.lightScale = 0.0f;
        p.pres.lightEnabled = false;
    } else {
        float num6 = 0.0f;
        int lightFuel = inv.LightFuel();
        int cap = inv.LightFuelCapacity();
        if (cap > 0 && lightFuel > 0) {
            float t2 = (float)lightFuel / (float)cap;
            num6 = mf_lerp(PLAYER_SIZE, inv.LightFullRadius() * 2.0f, t2);
        }
        p.pres.lightScale = num6;
        p.pres.lightEnabled = num6 > 0.0f;
        bool flag6 = v2_sqr_magnitude(p.velocity) > 0.8f || p.grabhook.IsInUse() || p.isDrilling ||
                     p.pickSwingTimeRemaining >= 0.0f;
        if (g_rules.LightConsumedWhileInactive || flag6) {
            int lightFuel2 = inv.LightFuel();
            if (lightFuel2 > 0) {
                int num7 = mf_round_to_int(deltaTime * 1000.0f);
                if (lightFuel2 < num7) num7 = lightFuel2;
                inv.RemoveItemByType(ITEM_LIGHT_FUEL, num7);
                if (inv.LightFuel() == 0) sim.emit(EV_LIGHT_FUEL_EMPTY);
            }
        }
    }
    p.ts.ProgressTime(deltaTime);
    float step;
    while (p.ts.NextStep(&step)) update_limited_duration(sim, step);
}

// ---- UpdateLimitedDuration (lines 1194-1633) ----
static bool is_touching_solid_08(const World& w, float minX, float minY) {
    return w.IsTouchingSolidForPlayerByCenterAndSize(minX + 0.5f, minY + 0.5f, 1.0f * 0.8f, 1.0f * 0.8f);
}

static void update_limited_duration(PhysicsSim& sim, float limitedDeltaTime) {
    Player& p = sim.player;
    World& w = *sim.world;
    const Vec2 Size = size_v();
    bool flag = false;  // ledge scrambling this step
    bool flag2 = false; // landed / on platform
    bool flag3 = p.input.digHeld;
    Vec2 mv = fetch_move_input(p);
    float y = mv.y;
    float x = mv.x;
    bool flag4 = mf_abs(y) > 0.05f;
    w.TouchFakeDirt(p.position.x, p.position.y);
    uint8_t tt = w.CalculateTileAtPosition(p.position.x, p.position.y);
    if (p.onTile != tt) {
        uint8_t onTile = p.onTile;
        p.onTile = tt;
        switch (tt) {
        case TILE_TUTORIAL_FIRST_JUMP: w.ClearTutorialTile(TILE_TUTORIAL_FIRST_DIG); break;
        case TILE_TUTORIAL_FIRST_SCRAMBLE_HELP: w.ClearTutorialTile(TILE_TUTORIAL_FIRST_JUMP); break;
        case TILE_TUTORIAL_FIRST_LADDER_HELP:
            w.ClearTutorialTile(TILE_TUTORIAL_FIRST_SCRAMBLE_HELP);
            w.ClearTutorialTile(TILE_TUTORIAL_FIRST_JUMP);
            break;
        case TILE_TUTORIAL_COMPLETE:
            w.ClearTutorialTile(TILE_TUTORIAL_FIRST_LADDER_HELP);
            w.ClearTutorialTile(TILE_TUTORIAL_COMPLETE);
            break;
        default: break;
        }
        if (tile_is_tutorial(tt) || tile_is_tutorial(onTile)) {
            sim.player.tutorialPosition = v2(mf_floor(p.position.x) + 0.5f, mf_floor(p.position.y) + 0.5f);
            input_context_changed(sim, sim.player.tutorialPosition);
        }
    }
    Vec2 gl = probe(p, LOCAL_GROUND_L_X, LOCAL_GROUND_Y), gr = probe(p, LOCAL_GROUND_R_X, LOCAL_GROUND_Y);
    p.touchingGround = solid_at(w, gl) || solid_at(w, gr);
    if (p.touchingGround) {
        bool ice = tile_at(w, gl) == TILE_ICE || tile_at(w, gr) == TILE_ICE;
        p.lastTouchIce = ice;
    }
    if (p.evJump) {
        p.evJump = false;
        bool flag6 = !p.touchingLadder;
        bool flag7 = false;
        if (g_rules.CanJumpFromLadder) {
            Vec2 v = p.position;
            if (tile_at(w, v + v2(Size.x / 4.0f, 0.0f)) != TILE_LADDER &&
                tile_at(w, v + v2(Size.x / -4.0f, 0.0f)) != TILE_LADDER &&
                (tile_at(w, v + v2(Size.x / 4.0f, Size.y / -2.0f)) == TILE_LADDER ||
                 tile_at(w, v + v2(Size.x / -4.0f, Size.y / -2.0f)) == TILE_LADDER)) {
                flag6 = true;
                flag7 = true;
            }
        }
        if ((p.touchingGround || p.onLiftPlatform >= 0 || flag7) &&
            (g_rules.CanJumpWhileDigging || (p.pickSwingTimeRemaining < 0.0f && !p.isDrilling)) && flag6 &&
            !p.grabhook.IsInUse()) {
            sim.emit(EV_SND_JUMP);
            sim.emit(EV_ANIM_JUMP);
            p.velocity.y += 14.0f;
            if (p.onLiftPlatform >= 0) {
                sim.lifts[p.onLiftPlatform].SetVelocity(0.0f);
                p.onLiftPlatform = -1;
            }
        }
        if (p.grabhook.IsHoldingPlayer()) {
            p.grabhook.ReleasePlayer();
            input_context_changed(sim, sim.player.tutorialPosition);
        }
    }
    bool flag8 = false; // walking input applied
    bool flag9 = sim.inv->HasItemByType(ITEM_PARACHUTE);
    p.movementTS.ProgressTime(limitedDeltaTime);
    float stepDuration;
    while (p.movementTS.NextStep(&stepDuration)) {
        Vec2 velocity = p.velocity;
        velocity.y -= 80.0f * stepDuration;
        if (flag9 && velocity.y <= -30.9375f && !sim.ss->usingParachute) {
            sim.inv->RemoveItemByType(ITEM_PARACHUTE, 1);
            sim.ss->usingParachute = true;
            p.pres.parachute = true;
        }
        if (sim.ss->usingParachute) velocity.y = -6.25f;
        if (velocity.y < -60.0f) velocity.y = -60.0f;
        bool touchingLadder = p.touchingLadder;
        Vec2 v3 = p.position;
        p.touchingLadder = !player_is_fall_speed_fatal(p) &&
                           (tile_at(w, v3 + v2(Size.x / 4.0f, Size.y / 2.0f)) == TILE_LADDER ||
                            tile_at(w, v3 + v2(Size.x / -4.0f, Size.y / 2.0f)) == TILE_LADDER ||
                            tile_at(w, v3 + v2(Size.x / 4.0f, Size.y / -2.0f)) == TILE_LADDER ||
                            tile_at(w, v3 + v2(Size.x / -4.0f, Size.y / -2.0f)) == TILE_LADDER);
        if (p.touchingLadder) {
            p.touchLadderDuration += limitedDeltaTime;
            p.lastTouchIce = false;
        } else {
            p.touchLadderDuration = 0.0f;
        }
        if (!touchingLadder && p.touchingLadder) {
            p.ladderSoundLastPositionY = p.position.y;
            if (is_fall_speed_a_landing(p)) sim.emit(EV_ANIM_LANDED);
        }
        if (p.touchingLadder && p.grabhook.IsInUse() && velocity.y < 0.0f) velocity.y = 0.0f;
        bool climbing = false;
        if (p.touchingLadder && !p.grabhook.IsInUse()) {
            float num = mf_lerp_unclamped(0.0f, 3.125f, mf_clamp(p.touchLadderDuration * 3.0f, 0.0f, 1.0f));
            p.pres.climbSpeed = mf_abs(velocity.y) / num;
            if (velocity.y < 0.0f) velocity.y = 0.0f;
            if (flag4) {
                if (y > 0.0f) velocity.y = num * y;
                else velocity.y = num * 1.5f * y;
                climbing = num > 0.5f;
                if (mf_abs(p.position.y - p.ladderSoundLastPositionY) > 0.25f) {
                    p.ladderSoundLastPositionY = p.position.y;
                    sim.emit(EV_SND_LADDER_RUNG);
                }
            } else if (mf_abs(x) > 0.0f) {
                float x2 = mf_sign(x);
                if (solid_at(w, p.position + v2(x2, Size.y * -0.5f)) &&
                    !solid_at(w, p.position + v2(x2, Size.y * -0.4f))) {
                    float num2 = mf_floor(p.position.y) + Size.y * 0.5f + 0.00390625f;
                    bool hx, hy;
                    float fh;
                    player_move(sim, &p.position, Size, v2(0.0f, num2 - p.position.y), v2(0.0f, 1.0f), &hx, &hy, &fh);
                }
            }
        }
        p.pres.isClimbing = climbing;
        if (p.isScrambling && p.onLiftPlatform >= 0) {
            sim.lifts[p.onLiftPlatform].SetVelocity(0.0f);
            p.onLiftPlatform = -1;
        }
        if (p.onLiftPlatform >= 0) {
            LiftModel& lift = sim.lifts[p.onLiftPlatform];
            Vec2 v5 = lift.PlatformPosition() + v2(0.0f, Size.y / 2.0f);
            v5.y += 0.01f;
            bool num3 = mf_abs(y) > mf_abs(x);
            bool hx, hy;
            float fh;
            if (num3 && lift.CanPlatformMove(y)) {
                player_move(sim, &p.position, Size, v2(v5.x - p.position.x, 0.0f), v2(0.0f, 0.0f), &hx, &hy, &fh);
            }
            if (!touching_solid(w, v2(p.position.x, v5.y), Size))
                player_move(sim, &p.position, Size, v2(0.0f, v5.y - p.position.y), v2(0.0f, 0.0f), &hx, &hy, &fh);
            flag2 = true;
            velocity.y = 0.0f;
            if (num3) {
                lift.SetVelocity(y);
            } else {
                Vec2 pp = lift.PlatformPosition();
                pp.y = mf_round(pp.y);
                lift.SeekPosition(pp, 0.3f, false);
            }
        } else {
            Vec2 v6 = p.position - v2(0.0f, Size.y / 2.0f);
            for (size_t i = 0; i < p.touchingLifts.size(); i++) {
                if (p.onLiftPlatform >= 0 || !(velocity.y < 0.0f)) continue;
                int li = p.touchingLifts[i];
                Vec2 v7 = sim.lifts[li].PlatformPosition() - v6;
                if (mf_abs(v7.x) < 0.5f && mf_abs(v7.y) < 0.5f) {
                    p.onLiftPlatform = li;
                    if (player_is_fall_speed_fatal(p)) {
                        player_death(sim);
                        return;
                    }
                    if (is_fall_speed_a_landing(p)) sim.emit(EV_ANIM_LANDED);
                }
            }
        }
        Vec2 v8 = p.position - v2(0.0f, Size.y / 2.0f);
        for (size_t i = 0; i < p.callingLifts.size(); i++) {
            int li = p.callingLifts[i];
            if (p.onLiftPlatform != li) sim.lifts[li].SeekPosition(v8, 1.0f, false);
        }
        if (touching_solid(w, p.position, Size)) {
            // Debug.LogWarning("player is stuck")
            player_death(sim);
            return;
        }
        Vec2 movement = velocity * stepDuration;
        bool hitX4, hitY4;
        float forceHorizontal4;
        player_move(sim, &p.position, Size, movement, velocity, &hitX4, &hitY4, &forceHorizontal4);
        apply_position(p);
        if (hitY4) {
            if (player_is_fall_speed_fatal(p)) {
                player_death(sim);
                return;
            }
            if (is_fall_speed_a_landing(p)) sim.emit(EV_ANIM_LANDED);
            if (velocity.y < 0.0f) flag2 = true;
        }
        if (hitX4) velocity.x = 0.0f;
        if (hitY4) {
            if (velocity.y < -10.0f) sim.emit(EV_SND_JUMP_LANDING);
            else if (velocity.y < -15.0f) sim.emit(EV_SND_FALL_LANDING); // unreachable in the original too
            velocity.y = 0.0f;
        }
        float num4 = stepDuration / limitedDeltaTime;
        velocity.x += forceHorizontal4 * num4;
        bool flag10 = false;
        float num5 = 0.05f;
        if (p.onLiftPlatform >= 0) num5 = 0.6f;
        if (mf_abs(x) >= num5) {
            bool flag11 = false;
            if (g_rules.EdgeScrambleRule == GameplayRules::ALWAYS_UNLESS_INPUT_DOWN) {
                flag11 = y >= 0.0f;
            } else if (g_rules.EdgeScrambleRule == GameplayRules::GROUND_INPUT_UP_AIR_ALWAYS) {
                if (!p.touchingGround) {
                    if (y >= 0.0f) flag11 = true;
                } else if (y > 0.0f) {
                    flag11 = true;
                }
            } else {
                if (g_rules.EdgeScrambleRule != GameplayRules::ONLY_WHEN_INPUT_UP) {
                    game_error("unknown edge scramble rule: %d", (int)g_rules.EdgeScrambleRule);
                    return;
                }
                if (y > 0.0f) flag11 = true;
            }
            if (flag11 && !player_is_fall_speed_fatal(p) && !p.isDrilling && p.pickSwingTimeRemaining < 0.0f &&
                !flag3 && !p.grabhook.IsInUse()) {
                Vec2 v9 = v2(p.position.x - Size.x * 0.5f, p.position.y + Size.y * 0.5f);
                float minX2 = 0.0f;
                if (x > 0.0f) {
                    minX2 = mf_floor(v9.x + Size.x * 0.333f);
                    minX2 += 1.0f;
                } else if (x < 0.0f) {
                    minX2 = mf_floor(v9.x + Size.x * 0.667f);
                    minX2 -= 1.0f;
                }
                float num6 = mf_ceil(v9.y - Size.y * 0.909f);
                num6 -= 1.0f;
                bool num7 = !is_touching_solid_08(w, minX2, num6 + 1.0f);
                bool flag12 = is_touching_solid_08(w, minX2, num6);
                float minX3 = mf_floor(v9.x + Size.x / 2.0f);
                bool flag13 = !is_touching_solid_08(w, minX3, num6 + 1.0f);
                if (num7 && flag12 && flag13) {
                    velocity.y = 6.0f;
                    flag10 = true;
                }
            }
        }
        p.isScrambling = flag10;
        if (flag10) flag = true;
        if (mf_abs(x) >= 0.05f && !p.grabhook.IsInUse()) {
            float num8 = mf_abs(x) / mf_abs(y);
            float num9 = mf_atan(PI_F / 12.0f);
            if (num8 > num9) {
                float num10 = 22.5f;
                if (p.lastTouchIce) num10 *= 0.1f;
                velocity.x += num10 * x * stepDuration;
                velocity.x = mf_clamp(velocity.x, -5.625f, 5.625f);
                flag8 = true;
            }
        }
        if (p.grabhook.IsInUse()) {
            bool isHoldingPlayer = p.grabhook.IsHoldingPlayer();
            p.grabhook.UpdateFixedTimestep(w); // Time.fixedDeltaTime per 0.002 s substep (original quirk)
            if (p.grabhook.IsSupportingPlayer()) {
                velocity.y = 0.0f;
                player_set_position(sim, p.grabhook.playerPosition + v2(0.0f, (0.0f - Size.y) / 2.0f));
            }
            velocity.x = 0.0f;
            if (!isHoldingPlayer && p.grabhook.IsHoldingPlayer()) input_context_changed(sim, sim.player.tutorialPosition);
        }
        if (!flag8 && !p.lastTouchIce && !g_rules.MinerOldStyleStopping) {
            float num11 = stepDuration * 28.0f;
            if (velocity.x > 0.0f) velocity.x = mf_max(0.0f, velocity.x - num11);
            else if (velocity.x < 0.0f) velocity.x = mf_min(0.0f, velocity.x + num11);
        }
        p.velocity = velocity;
    }
    if (p.isDrilling) p.velocity.x *= mf_pow(0.9f, limitedDeltaTime / 0.016f);
    if (p.touchingLadder && (g_rules.WalkingPastLaddersIsSlow || !p.touchingGround))
        p.velocity.x *= mf_pow(0.8f, limitedDeltaTime / 0.016f);
    if (!flag8 && !p.lastTouchIce && g_rules.MinerOldStyleStopping)
        p.velocity.x *= mf_pow(0.82f, limitedDeltaTime / 0.016f);
    if (flag2 && sim.ss->usingParachute) {
        sim.ss->usingParachute = false;
        p.pres.parachute = false;
        sim.emit(EV_ANIM_LANDED);
        sim.emit(EV_FX_PARACHUTE_CLOSING, 0, 0, 0, 0, p.pres.renderPos.x, p.pres.renderPos.y);
    }
    float num12 = mf_abs(p.velocity.x) / 5.625f;
    p.pres.moveSpeed = num12;
    if (!p.lastTouchIce) {
        p.pres.isWalkingStarted = (double)num12 > 0.1;
        p.pres.isWalkingEnded = (double)num12 < 0.01;
    } else {
        p.pres.isWalkingStarted = flag8;
        p.pres.isWalkingEnded = !flag8;
    }
    p.pres.isLedgeScrambling = !p.touchingLadder && flag;
    p.pres.touchingGround = flag2 || p.touchingGround;
    p.pres.touchingLadder = p.touchingLadder;
    p.pres.parachuteSpriteEnabled = sim.ss->usingParachute;
}

static void take_input(Player& p, const PlayerInput& in) {
    p.input = in;
    if (in.jumpPressed) p.evJump = true;
    if (in.interactPressed) p.evInteract = true;
    if (in.usePressed) p.evUse = true;
}

void player_update(PhysicsSim& sim, const PlayerInput& in, float deltaTime) {
    Player& p = sim.player;
    take_input(p, in);
    p.bts.ProgressTime(deltaTime);
    float step;
    while (p.bts.NextStep(&step)) internal_update(sim, step);
}

void player_step_movement(PhysicsSim& sim, const PlayerInput& in, float dt) {
    take_input(sim.player, in);
    update_limited_duration(sim, dt);
}

} // namespace phys
} // namespace mdd
