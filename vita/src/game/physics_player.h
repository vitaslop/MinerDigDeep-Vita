// Player character: port of decomp Granite/PlatformerCharacter.cs (movement, digging, item use, death/teleport).
// Kinematic AABB mover against the tile grid; no physics engine (docs/REF_physics.md). Time stepping is the
// original's: Update -> 0.25 s steps (InternalUpdate) -> 0.016 s steps (UpdateLimitedDuration) -> fixed 0.002 s
// movement substeps whose remainder carries over (TimeStepper, double accumulators).
// Animator/Audio/Instantiate calls become PlayerPresentation fields and SimEvents.
#pragma once
#include <vector>
#include "items.h"
#include "physics_common.h"
#include "physics_grabhook.h"

namespace mdd {
namespace phys {
struct PhysicsSim;

static const float PLAYER_SIZE = 0.75f;           // Size (both axes)
static const float CONTACT_BOUNDARY = 0.00390625f; // 1/256
static const float JUMP_VELOCITY = 14.0f, GRAVITY_ACCELERATION = 80.0f, FALL_SPEED_LIMIT = 60.0f;
static const float MOVE_ACCELERATION = 22.5f, WALK_SPEED_LIMIT = 5.625f, MOVE_DECELERATION = 28.0f;
static const float FALL_SPEED_FATAL = 31.25f, INPUT_MINIMUM = 0.05f, EDGE_PUSH_FORCE = 0.9f;

// One frame of input, as the Unity Input System delivered it.
struct PlayerInput {
    float moveX = 0.0f, moveY = 0.0f; // Player.Move value before the thumbstick deadzone
    bool digHeld = false;             // Player.Dig.phase == Started
    bool jumpPressed = false, interactPressed = false, usePressed = false; // `started` since the last frame
};

enum PlayerDirection { DIR_RIGHT = 0, DIR_DOWN = 1, DIR_LEFT = 2, DIR_UP = 3 };
enum LoopClip { LOOP_NONE, LOOP_DRILL, LOOP_GRABHOOK_WORKING };

// Everything the original pushed into Animator parameters, sprites, light and the looping AudioSource.
struct PlayerPresentation {
    Vec2 renderPos = {0, 0};      // transform/body position: _position rounded to 1/128 (ApplyPosition)
    bool facingLeft = false;      // _characterTransform rotated 180 and x = +0.04 (else -0.04)
    float xDir = 0, yDir = 0;     // "xDir" / "yDir"
    bool isDrilling = false, swingingPick = false, isClimbing = false, isWalkingStarted = false;
    bool isWalkingEnded = false, isLedgeScrambling = false, touchingGround = false, touchingLadder = false;
    bool parachute = false, usingGrabhook = false, grabhookSupportingCharacter = false;
    float climbSpeed = 0, moveSpeed = 0;
    bool drillSpriteEnabled = false, pickSpriteEnabled = false, parachuteSpriteEnabled = false;
    bool shadowActive = true;
    float lightScale = 0;         // _lightTransform.localScale (x = y)
    bool lightEnabled = false;
    float progressT = 0;          // _progress bar: localPosition.x = lerp(-0.5,0,t), scale.x = t
    bool placeActive = false;     // ladder/lift placement ghost at placePos showing placeItem's icon
    Vec2 placePos = {0, 0};
    ItemID placeItem;
    int loopClip = LOOP_NONE;     // _audioPlayerLooping
    bool loopPlaying = false;
    float loopPitch = 1, loopVolume = 1;
};

struct Player {
    Vec2 position = {0, 0}, velocity = {0, 0};
    bool touchingGround = false, touchingLadder = false, lastTouchIce = false;
    float touchLadderDuration = 0, ladderSoundLastPositionY = 0;
    int direction = DIR_RIGHT, directionHorizontal = DIR_RIGHT;
    float pickSwingTimeRemaining = -1.0f, drillTime = 0, drillWindUp = 0;
    bool isDrilling = false, isScrambling = false;
    Grabhook grabhook;
    std::vector<int> touchingLifts, callingLifts; // indexes into PhysicsSim::lifts, trigger-enter order
    int onLiftPlatform = -1;
    bool usableItemAvailable = false;
    uint8_t onTile = 0;
    TimeStepper bts = TimeStepper(0.25f, true), ts = TimeStepper(0.016f, true), movementTS = TimeStepper(0.002f, false);
    int continuousSwingCount = 0;
    bool evJump = false, evInteract = false, evUse = false; // PlayerInputEvents buffer
    int lastIsAboveGround = -1, lastIsSwingingPick = -1;    // bool? (-1 = null)
    int lastDepth = 0;
    bool reportedMayRequireRescue = false;
    float thumbstickDeadzone = 0.1f; // Inputs.ThumbstickDeadzone (misc key "e" / 1024)
    Vec2 cheatMove = {0, 0};
    bool cheatDig = false;
    PlayerPresentation pres;
    PlayerInput input; // current frame (Inputs.Instance.Player.* reads)
    Vec2 tutorialPosition = {0, 0}; // _inputContextArgs.TutorialPosition
};

// PlatformerCharacter.Update(deltaTime) with this frame's input.
void player_update(PhysicsSim& sim, const PlayerInput& in, float deltaTime);
// Small step API for tests: run one UpdateLimitedDuration(dt) (dt <= 0.016) without InternalUpdate.
void player_step_movement(PhysicsSim& sim, const PlayerInput& in, float dt);

void player_set_storage(PhysicsSim& sim);              // SetStorage (sim.ss / sim.inv already set)
void player_set_position(PhysicsSim& sim, Vec2 p);     // SetPosition (overlap fix + ApplyPosition)
void player_set_position_by_cell(PhysicsSim& sim, int cx, int cy);
void player_reset_activity(PhysicsSim& sim);
void player_death(PhysicsSim& sim);
void player_hit_by_falling_object(PhysicsSim& sim);
void player_pushed_by_falling_object(PhysicsSim& sim, Vec2 collisionCenter, float horizontalOverlap);
void player_on_new_solid_tile(PhysicsSim& sim, Vec2 overlap, Vec2 characterToTile);
void player_gave_up(PhysicsSim& sim);
void player_teleport(PhysicsSim& sim);
void player_end_game_return_to_surface(PhysicsSim& sim);
void player_teleport_go_down(PhysicsSim& sim);
void player_ignore_teleporter(PhysicsSim& sim);
// PlatformerCharacter.Move: X then Y sweep against World.IsTouchingSolidForPlayer.
void player_move(PhysicsSim& sim, Vec2* origin, Vec2 size, Vec2 movement, Vec2 velocity, bool* hitX, bool* hitY,
                 float* forceHorizontal);

// Queries (C# properties)
bool player_is_above_ground(const Player& p);
int player_depth(const Player& p);
bool player_is_standing_on_something(const Player& p);
bool player_is_fall_speed_fatal(const Player& p);
bool player_is_over_teleporter_go_down(const PhysicsSim& sim);
void player_cell_location(const Player& p, int* cx, int* cy);

} // namespace phys
} // namespace mdd
