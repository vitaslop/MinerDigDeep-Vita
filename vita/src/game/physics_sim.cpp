// Gameplay simulation context (see header): World lift helpers, World.DigCell side effects, Unity frame order and
// the trigger tests that replace Physics2D.
#include "physics_sim.h"

namespace mdd {
namespace phys {

PhysicsSim::PhysicsSim(World* w, SessionStorage* s, PlayerInventory* i, int32_t caveInSeed)
    : world(w), ss(s), inv(i), caveIns(caveInSeed) {}

void PhysicsSim::emit(int type, int a, int b, int c, int d, float x, float y) {
    SimEvent e;
    e.type = type;
    e.a = a;
    e.b = b;
    e.c = c;
    e.d = d;
    e.x = x;
    e.y = y;
    events.push_back(e);
}

DigResult PhysicsSim::DigCell(int x, int y, int damage, float damagePerSecond, bool canDigRock, int playerDepth,
                              TileData* dug) {
    DigResult r = world->DigCell(x, y, damage, damagePerSecond, canDigRock, playerDepth, dug);
    if (r == DIG_COMPLETED) {
        movingTiles.OnTileChangedToEmpty(*this, x, y, TotalPlayTimeSeconds());
        caveIns.CheckForCaveIn(*this, x, y, false);
        emit(EV_CELL_DUG, x, y, dug->hasResource ? 128 + dug->resource : dug->type);
    }
    return r;
}

void PhysicsSim::CreateLiftFromState(const LiftState& ls) {
    LiftModel m;
    m.state = ls;
    lifts.push_back(m);
    LiftModel& lm = lifts.back();
    lm.PresentationInit(); // LiftObject.Initialise -> LiftPresentation.AddLift -> OnPresentationUpdate(0)
    emit(EV_LIFT_ADDED, (int)lifts.size() - 1);
    Cell mn, mx;
    lm.CreateCellArea(&mn.x, &mn.y, &mx.x, &mx.y);
    world->SetTileArea(mn, mx, TILE_LIFT);
}

bool PhysicsSim::CanBuildLift(int x, int y) const {
    std::vector<LiftState> states;
    for (size_t i = 0; i < lifts.size(); i++) states.push_back(lifts[i].state);
    int idx;
    return world->CanBuildLift(x, y, states.empty() ? 0 : &states[0], (int)states.size(), &idx);
}

void PhysicsSim::BuildLift(float px, float py, const Item& item) {
    Cell c = World::CalculateCellAtPosition(px, py);
    if (!CanBuildLift(c.x, c.y)) { game_error("build lift: failed, invalid placement"); return; }
    LiftState ls;
    ls.topCellLoc.x = ls.bottomCellLoc.x = c.x;
    ls.topCellLoc.y = ls.bottomCellLoc.y = c.y;
    ls.platformDepth = 1.0f;
    ls.maxLength = item_desc::LiftLengthByVariation[item.id.variation];
    CreateLiftFromState(ls);
    game_request_save();
}

void PhysicsSim::RaiseLiftPlatforms() {
    for (size_t i = 0; i < lifts.size(); i++) lifts[i].RaiseLiftPlatform();
}

void PhysicsSim::OnTileBecomingSolid(int x, int y) {
    for (size_t i = 0; i < lifts.size(); i++) lifts[i].OnCellBecomingSolid(x, y);
}

bool PhysicsSim::IsTouchingLift(int x, int y) const {
    for (size_t i = 0; i < lifts.size(); i++) {
        const LiftState& s = lifts[i].state;
        if (s.topCellLoc.x == x && y >= s.bottomCellLoc.y && y <= s.topCellLoc.y) return true;
    }
    return false;
}

bool PhysicsSim::IsTouchingOrDirectlyUnderLift(int x, int y) const {
    for (size_t i = 0; i < lifts.size(); i++) {
        const LiftState& s = lifts[i].state;
        if (s.topCellLoc.x == x && y >= s.bottomCellLoc.y - 1 && y <= s.topCellLoc.y) return true;
    }
    return false;
}

void PhysicsSim::ClearLifts() {
    // DestroyLifts. The original's player lists would hold destroyed models until their trigger exit; the
    // indexes here would dangle, so they are dropped with the lifts.
    lifts.clear();
    player.touchingLifts.clear();
    player.callingLifts.clear();
    player.onLiftPlatform = -1;
}

void PhysicsSim::LoadFromStorage() {
    ClearLifts();
    for (size_t i = 0; i < ss->liftStates.size(); i++) CreateLiftFromState(ss->liftStates[i]);
    caveIns.LoadFromStorage(*this, *ss);
    movingTiles.LoadFrom(*this, *ss);
}

void PhysicsSim::SaveToStorage() {
    ss->liftStates.clear();
    for (size_t i = 0; i < lifts.size(); i++) ss->liftStates.push_back(lifts[i].state);
    caveIns.SaveToStorage(*ss);
    movingTiles.SaveTo(*ss);
}

void PhysicsSim::AddTaggedTrigger(int tag, float cx, float cy, float sx, float sy) {
    TaggedTrigger t;
    t.tag = tag;
    t.box = box_make(cx, cy, sx, sy);
    t.touching = false;
    tagged.push_back(t);
}

// ---- TouchTracker ----
void PhysicsSim::TouchStarted(int tag) {
    if (touch.present[tag]) touch.count[tag]++;
    else { touch.present[tag] = true; touch.count[tag] = 1; }
    touch.globalTouchCount++;
    emit(EV_INPUT_CONTEXT_CHANGED); // TouchChangedEvent -> PlatformerCharacter.OnTouchChanged
}

void PhysicsSim::TouchEnded(int tag) {
    if (touch.present[tag]) {
        touch.count[tag]--;
        touch.globalTouchCount--;
        if (touch.count[tag] < 0) {
            touch.globalTouchCount -= touch.count[tag];
            touch.count[tag] = 0;
        }
    }
    emit(EV_INPUT_CONTEXT_CHANGED);
}

static Box player_box(const Player& p) {
    return box_make(p.pres.renderPos.x, p.pres.renderPos.y, PLAYER_SIZE, PLAYER_SIZE);
}

void PhysicsSim::TouchTrackerUpdate(float deltaTime) {
    touch.refreshTick -= deltaTime;
    if (!(touch.refreshTick < 0.0f)) return;
    touch.refreshTick += 0.5f;
    if (touch.globalTouchCount <= 0) return;
    int num = 0;
    int tmpCount[TAG_COUNT] = {};
    bool tmpPresent[TAG_COUNT];
    for (int t = 0; t < TAG_COUNT; t++) tmpPresent[t] = touch.present[t];
    // Physics2D.OverlapBoxNonAlloc(position, 0.75 box): tagged colliders only (16 hits max).
    Box pb = player_box(player);
    for (size_t i = 0; i < tagged.size() && num < 16; i++) {
        if (!boxes_touch(pb, tagged[i].box)) continue;
        tmpPresent[tagged[i].tag] = true;
        tmpCount[tagged[i].tag]++;
        num++;
    }
    bool equal = true;
    for (int t = 0; t < TAG_COUNT; t++) {
        if (tmpPresent[t] != touch.present[t]) equal = false;
        else if (tmpPresent[t] && tmpCount[t] != touch.count[t]) equal = false;
    }
    if (num != touch.globalTouchCount || !equal) {
        for (int t = 0; t < TAG_COUNT; t++) {
            touch.present[t] = tmpPresent[t];
            touch.count[t] = tmpCount[t];
        }
        emit(EV_INPUT_CONTEXT_CHANGED);
    }
    touch.globalTouchCount = num;
}

// ---- physics step: triggers ----
static void sync_body(void*, MovingObject& o, int) { o.bodyPos = o.pos; }

struct HazardCollect {
    Box pb;
    std::vector<MovingObject> hits;
};
static void collect_hazard(void* ctx, MovingObject& o, int) {
    HazardCollect* hc = (HazardCollect*)ctx;
    if (!o.hasHazard) return;
    if (boxes_touch(hc->pb, box_make(o.bodyPos.x, o.bodyPos.y, o.colliderSize, o.colliderSize))) hc->hits.push_back(o);
}

static void remove_index(std::vector<int>& v, int x) {
    for (size_t i = 0; i < v.size(); i++)
        if (v[i] == x) { v.erase(v.begin() + i); return; }
}

void PhysicsSim::FixedStep() {
    movingTiles.ForEachObject(sync_body, 0); // MovePosition targets are reached during the step
    Box pb = player_box(player);
    // lifts: "lift call volume" -> _callingLifts, LiftObject box -> _touchingLifts (OnTriggerEnter/Exit2D)
    for (size_t i = 0; i < lifts.size(); i++) {
        LiftModel& l = lifts[i];
        int idx = (int)i;
        bool inCall = boxes_touch(pb, l.callBox);
        if (inCall != l.playerInCall) {
            l.playerInCall = inCall;
            if (inCall) player.callingLifts.push_back(idx);
            else remove_index(player.callingLifts, idx);
        }
        bool inShaft = boxes_touch(pb, l.shaftBox);
        if (inShaft != l.playerInShaft) {
            l.playerInShaft = inShaft;
            if (inShaft) {
                player.touchingLifts.push_back(idx);
            } else {
                if (player.onLiftPlatform == idx) {
                    l.SetVelocity(0.0f);
                    player.onLiftPlatform = -1;
                }
                remove_index(player.touchingLifts, idx);
            }
        }
    }
    // tagged triggers (TouchTracker.OnTriggerEnter2D / Exit2D)
    for (size_t i = 0; i < tagged.size(); i++) {
        bool t = tagged[i].enabled && boxes_touch(pb, tagged[i].box);
        if (t == tagged[i].touching) continue;
        tagged[i].touching = t;
        if (t) TouchStarted(tagged[i].tag);
        else TouchEnded(tagged[i].tag);
    }
    // falling object hazards (OnTriggerEnter2D + OnTriggerStay2D both call OnPlayerHit)
    HazardCollect hc;
    hc.pb = pb;
    movingTiles.ForEachObject(collect_hazard, &hc);
    for (size_t i = 0; i < hc.hits.size(); i++) falling_object_on_player_hit(*this, hc.hits[i]);
}

void PhysicsSim::Frame(const PlayerInput& in, float deltaTime) {
    if (deltaTime > MAXIMUM_DELTA_TIME) deltaTime = MAXIMUM_DELTA_TIME;
    if (paused) return;
    fixedAccumulator += deltaTime;
    while (fixedAccumulator >= (double)FIXED_DELTA_TIME) {
        fixedAccumulator -= FIXED_DELTA_TIME;
        FixedStep();
    }
    // GameController.Update: totalPlayTime += TimeSpan.FromSeconds(Time.deltaTime) (rounded to ms)
    int64_t t = 0;
    if (timespan_from_seconds((double)deltaTime, &t)) ss->totalPlayTimeTicks += t;
    // World.Update
    int cx, cy;
    player_cell_location(player, &cx, &cy);
    caveIns.Update(*this, deltaTime, cx, cy);
    for (size_t i = 0; i < lifts.size(); i++) lifts[i].Update(*this, deltaTime);
    movingTiles.Update(*this);
    player_update(*this, in, deltaTime);
    TouchTrackerUpdate(deltaTime);
    // LiftPresentation.Update: only lifts whose top is from 120 above to 20 below the player's depth
    int depth = player_depth(player);
    int lo = (depth - 120) / 50, hi = (depth + 20) / 50;
    lo = lo < 0 ? 0 : (lo > 29 ? 29 : lo);
    hi = hi < 0 ? 0 : (hi > 29 ? 29 : hi);
    for (size_t i = 0; i < lifts.size(); i++)
        if (lifts[i].bucket >= lo && lifts[i].bucket <= hi) lifts[i].PresentationUpdate(deltaTime);
}

} // namespace phys
} // namespace mdd
