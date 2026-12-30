// Minor (D360 Minor.cs): the 360 game core. Update/Draw at the XNA fixed 16 ms step, the GameState machine with a
// menu dispatch table (K9/K11 fill it; K8 registers stubs), input edge detection, updateGame (depth table, tutorials,
// ropes, scenery, shop/save points), drawGame (camera, lantern render target, layers), drawGUI (HUD), music by depth,
// save v8 / load v1..v8 / trial map. All logic in 360 screen pixels; the view matrix scales to the back buffer.
#pragma once
#include <atomic>
#include <thread>
#include <memory>
#include <string>
#include <vector>
#include "x360/pad_chord.h"
#include "x360/menus/menu_base.h"
#include "x360/particle.h"
#include "x360/player.h"
#include "x360/rope.h"
#include "x360/scenery.h"
#include "x360/shaders/shaders360_ref.h"
#include "x360/shaders/lantern_split.h"
#include "x360/world.h"
#include "x360/world_draw.h"
#include <xna/content.h>
#include <xna/effect.h>
#include <xna/gamepad.h>
#include <xna/sound.h>
#include <xna/sprite_batch.h>
#include <xna/sprite_font.h>
#include <xna/texture.h>

namespace x360 {

enum class GameState : int {
    GameLoop, MainMenu, OptionsMenu, InventoryMenu, ShopMenu, SaveMenu, LoadMenu, ExitGame, SplashScreen, TutorialScreen,
    Credits, HelpScreen, TeleporterMenu, FoundCrystalMenu, PlayerUnconsciousMenu, PlayerResetMenu, Count
};
const char* gameStateName(GameState s);

// Menu dispatch (Minor.Update's "new XMenu(this, previousGameState)" chain): K9/K11 set their entries; a null entry gets
// the K8 stub (menus/menus_slice.cpp).
typedef MenuBase* (*MenuFactory)(Minor& game, GameState previous);
extern MenuFactory menuDispatch[(int)GameState::Count];
// K11 camera hooks, set next to registerMenus2() (pointers, so Minor links without the K11 files):
// tutorialScreenNumber (-1 = not the tutorial -> Minor.tutorialScreen) and foundCrystalMovesCamera.
extern int (*tutorialPageHook)(const MenuBase* m);
extern bool (*crystalCameraHook)(const MenuBase* m);

struct MinorConfig {
    int screenW = 1280, screenH = 720;  // getScreenWidth/Height: logic pixels (360: 1280x720)
    float viewScale = 1.0f;             // logic -> back buffer (Vita: 0.75 = 36 px tiles, 2/3 = native 32 px)
    float screenScale = 1.2f;           // Minor.screenScale = 720 / 600 (HUD and font sizes)
    bool lantern = true;                // lantern render target + shader (off: lit layer drawn directly)
    bool parallax = true;               // empty_parallax effect on the cave background
    bool grassSway = true;
    bool hud = true;
    bool rtFlipV = false;               // invert the backend's render-target orientation (GL FBOs are bottom-up)
    // K16 speed-ups, all exact (tests in tests/x360_minor); false = the K8 draw path for A/B.
    bool mergeBatches = true;           // join consecutive same-state batches (grass tufts, layers)
    bool groupTiles = true;             // tile layers grouped by texture (WorldGfx::groupTiles)
    bool tileSort = true;               // GAME: perf2 item 1: allocation-free stable tile sort (WorldGfx::tileSortFast)
    bool maskReuse = true;              // GAME: perf2 item 6: lantern mask passes / disc rects reuse their storage
    bool lightClip = true;              // lantern pass + lit layer only inside the lit discs' bounding box
    // K17: false = the light goes into the render target's alpha as disc geometry (fixed-function blends, no per-pixel
    // lantern loop; host test: within 2 LSB of lantern.fxo); true = the lantern.frag.cg pass (switch_360_lightexact).
    bool lightExact = false;
    // K22 (all exact; host tests k22 in tests/x360_minor, k22_checks in tests/x360_shaders):
    //  lightFirst: in GameLoop the lantern target is drawn before the back buffer's black clear, so a frame has one
    //              back-buffer scene instead of two (vitaGL ends/starts a GXM scene on every target switch; the second
    //              back-buffer scene reloads the whole screen). false = switch_360_litlate.
    //  litLean:    mask path: the target cleared only over the box (and its mirror), the lit layer drawn without alpha
    //              writes (alpha stays 0), so no "alpha := 0" box pass; the 0.4 cap only over the placed discs.
    //              false = switch_360_litk17 (the K17 pass structure).
    //  rtDouble:   two lantern targets used alternately (a frame never draws into the target the previous frame's
    //              scene still samples). switch_360_rt2; off by default (A/B: whether vitaGL waits on that).
    bool lightFirst = true;
    bool litLean = true;
    bool rtDouble = false;
    // K23 GPU fill (host test k23 in tests/x360_minor):
    //  litRects:  lean mask path: the target clear, the lit layer's tiles and the composite cover only the discs' own
    //             boxes (disjoint rects, x360fx::lantern_disc_rects) instead of their common bounding box (a placed
    //             lantern up the shaft + the player = most of the screen). Exact: the light is 0 outside them.
    //             false = switch_360_onebox.
    //  dirtAtlas: weak-dirt sprites drawn from the presampled atlas (WorldGfx::dirtAtlas, world_draw.h). main360 keeps it
    //             only when the device self-check (checkDirtAtlas) finds 0 differing pixels. false = switch_360_noatlas.
    bool litRects = true;
    bool dirtAtlas = true;
    // K24 skyCull: Dirt / Full layer tiles (and boulders) lying wholly under the sky rect are not drawn when the sky
    //   texture is opaque (checked at load): the sky is drawn over them later in the frame with alpha 255, so they never
    //   reach the screen. Above ground and in the menus (camera in the sky) that is up to a screen of dirt per frame.
    //   false = the original draws (main360 switch_360_noskycull).
    bool skyCull = true;
    // GAME: cost-map test only (main360 switch_360_skip*): 1 dirt, 2 composite, 4 sky, 8 scenery, 16 DL_Empty layer,
    // 32 objects/player/particles. 0 = the normal picture.
    int costSkip = 0;
    bool drawTiming = true;           // "x360 draw_ms" line every 60 frames (CPU time per drawGame section)
    // GAME: X1 (objectives/X1_report.md) routes of the exact lantern shader (rung 4 / lightExact only; all bit-exact on
    // host, vita/tests/x1_lantern): 0 = one box (the original port path), 1 = E1 K23 disc rects, 2 = E2 + per-rect
    // lantern cull, 3 = E3 + constant regions (alpha 1 / 0.4 copies, the shader only on the rims). main360 switches
    // switch_lantern_rects / _cull / _split. lightNoFx: E3's constant regions through lantern.frag.cg with culled
    // uniforms instead of the built-in constant shaders (switch_lantern_nofx). lightBand: E3 band height in px.
    int lightRoute = 0;
    bool lightNoFx = false;
    int lightBand = 4;
    bool helpOnce = false;  // S2: Help screen draws the world once (update twice, render once)
    bool lightNoShade = false;  // X1 diagnostic: E3/E4 without the rim draws (timing only)
    bool music = true;
    // K12 prompt glyphs (x360::GlyphStyle): 1 = Xbox (original textures, the tests' default); main360 picks Vita (0).
    int glyphStyle = 1;
    std::string saveDir = "Minor";      // the StorageContainer "Minor" folder
    std::string trialMap;               // Resources/trial_map.sav (full path), for loadTrialGame
    // FW: saveGame serialises on the caller and writes the file on a thread (pollSave/joinSave give the result).
    bool asyncSave = false;
};

enum class SaveWrite { Busy, Ok, Failed };  // FW: state of the last save's file write

// One SoundEffectInstance of the music (the 360 plays music as looping SoundEffects with volume fades); the port
// routes the loudest one to the audio module's music stream (Backend::PlayMusic).
struct MusicVoice {
    const xna::SoundEffect* fx = nullptr;
    float volume = 0.0f, pitch = 0.0f;
    bool loop = false, active = false;
    int generation = 0;  // bumped per Play (a new instance)
};

class Minor : public SceneryHost {
public:
    Minor(xna::ContentManager& content, const MinorConfig& cfg);
    ~Minor();
    bool LoadContent(std::string* err);  // false = an essential asset (world/player/item textures, fonts) is missing
    void Initialize();                   // cameraSize, SplashScreen state (the K8 boot goes straight to newGame)

    // One XNA frame: Update then Draw with ElapsedGameTime.Milliseconds (16 at the fixed step).
    void Update(int elapsedMs);
    void Draw(int elapsedMs);

    void newGame();
    void newMine();
    bool saveGame(const std::string& fileName);  // asyncSave: true = write started
    SaveWrite pollSave();  // FW: never blocks; reaps and logs a finished write
    bool joinSave();       // FW: waits for a pending write; false = the last write failed
    bool loadGame(const std::string& fileName);
    // GAME: parses one save file; changes nothing unless the whole of it parsed
    bool applySave(const std::string& fileName, const std::string& path, const std::vector<uint8_t>& data);
    bool loadTrialGame(const std::string& filenameFull);
    void elevatorsCall();
    void setGameState(GameState s);
    GameState getGameState() const { return gameState; }
    bool isGameRunning() const { return gameRunning; }
    void shutDownGame() { gameRunning = false; }
    int getScreenWidth() const { return cfg_.screenW; }
    int getScreenHeight() const { return cfg_.screenH; }
    xna::Vector2 getCamera() const { return camera; }
    xna::Vector2 getCameraSize() const { return cameraSize; }
    bool isCameraAbove() const { return camera.Y + cameraSize.Y < (float)(earthTop * tileSize); }
    // clearBackBuffer (K22 lightFirst): clear the back buffer to black after the lantern target pass, right before the
    // first back-buffer draw (also when nothing is drawn).
    void drawGame(int elapsedMs, bool clearBackBuffer = false, bool updateOnly = false);
    void drawMessage(xna::SpriteBatch& sb, xna::Vector2 size, const std::string& message, float alpha);
    void begin(xna::SpriteBatch& sb, xna::BlendMode blend = xna::BlendMode::Alpha, xna::Effect* fx = nullptr);
    void pauseAllSounds() { if (player) player->pauseAllSounds(); }
    void forceState(GameState s);  // harness: state + previous state, no menu (as the K3 golden harness)
    bool exitRequested() const { return exit_; }
    // Button prompt glyphs (K12): Vita symbols or the original Xbox ones; reloads buttonImages once content is loaded.
    void setGlyphStyle(int style);
    void preloadOtherGlyphs();  // GAME: one texture of the other glyph set per call
    int glyphStyle() const { return cfg_.glyphStyle; }
    MenuBase* menu() const { return currentMenu.get(); }
    // Intro track (Splash/MainMenu start it, "New game" stops it: K9's MenuHooks call these).
    bool introPlaying() const { return introMusicInstance_.active; }
    void startIntroMusic() { if (introMusic_ && !introMusicInstance_.active) playMusic(introMusicInstance_, introMusic_, 1.0f, 0.0f, true); }
    void stopIntroMusic() { stopMusic(introMusicInstance_); }
    // End scenes (K11 crystalHooks): FoundCrystalMenu stops the game music and plays the final track once.
    void stopAboveBelowMusic() { stopMusic(belowMusicInstance_); stopMusic(aboveMusicInstance_); }
    void startFinalMusic() { if (finalMusic_) playMusic(aboveMusicInstance_, finalMusic_, 1.0f, 0.0f, false); }
    void stopFinalMusic() { stopMusic(aboveMusicInstance_); }

    int getFontSize(int size) const;
    xna::Vector2 stringMeasure(int fontHeight, const std::string& text) const;
    void drawString(xna::SpriteBatch& sb, int fontHeight, const std::string& text, xna::Vector2 position, xna::Color colour);

    // SceneryHost (World.newMap teleporter lights): adds a real Scenery to the list.
    xna::Vector2 create(int sceneryType, bool inFront) override;
    void place(const xna::Vector2& position) override;

    // ---- the C# fields (public where menus/tests read them) ----
    std::unique_ptr<World> world;
    std::unique_ptr<Player> player;
    std::vector<std::unique_ptr<Rope> > ropes;  // the Elevator points back at its Rope: never copied
    std::vector<std::unique_ptr<Scenery> > scenery;
    ParticleSystem partSys;
    xna::Vector2 camera, cameraSize;
    GameState previousGameState = GameState::GameLoop;
    GameState gameState = GameState::GameLoop;
    bool gameRunning = false;
    std::unique_ptr<MenuBase> currentMenu;

    bool keyUpPressed = false, keyDownPressed = false, keyLeftPressed = false, keyRightPressed = false;
    bool keyEnterPressed = false, keyEscapePressed = false, keyInventoryPressed = false, keyBackPressed = false;
    bool keyBPressed = false, keyXPressed = false, keyYPressed = false, keyTLPressed = false, keyTRPressed = false;
    bool keyStartPressed = false;
    bool keyStartHit = false, keyTRHit = false, keyTLHit = false, keyYHit = false, keyXHit = false, keyBHit = false;
    bool keyBackHit = false, keyInventoryHit = false, keyEscapeHit = false, keyEnterHit = false, keyUpHit = false;
    bool keyDownHit = false, keyLeftHit = false, keyRightHit = false;
    static float generalFader;

    float screenShake = 0.0f;
    int totalTimeMS = 0;  // static in the C#; one game per process
    float musicVolume = 0.5f;
    int startGameInProgress = 0;
    bool firstCameraPan = true;
    std::string gameName;

    bool playerUsedDrill = false, playerUsedPick = true, playerUsedLadder = false, playerUsedElevator = false;
    bool playerUsedGrabHook = false, playerUsedTeleporter = false, playerFoundBluePrint = false;
    bool playerCompletedBluePrint1 = false, playerCompletedBluePrint2 = false, playerFoundBarrier = false;
    bool playerReachedTeleporter = false, playerReachedTeleporterA = false, playerReachedTeleporterB = false;
    bool playerReachedTeleporterC = false, playerReachedTeleporterD = false, playerFirstDeathPitWarning = false;
    bool playerNoElevatorWarning = false, playerFoundBarrierB = false, playerEnterMine = false;
    int tutorialScreen = 0;
    bool borderVisibleFix = false;
    // GAME: K27 tree reveal circle near the tent / shop + background trees behind the buildings (always on, no option;
    // tests set false for the original draw).
    bool treeFade = true;
    float rumbleScale = 1.0f, shakeScale = 1.0f;  // GAME: Options sliders (1 = original)
    bool foundCrystal = false;

    // Textures / fonts / sounds (owned by the ContentManager).
    const xna::Texture2D *dark = nullptr, *meter = nullptr, *menuTexture = nullptr, *skyTexture = nullptr;
    const xna::Texture2D *oil = nullptr, *fuel = nullptr, *whiteTexture = nullptr, *fireworkImage = nullptr;
    const xna::Texture2D* buttonImages[16] = {};
    const xna::SpriteFont* guiFonts[8] = {};
    const xna::SoundEffect *sellSound = nullptr, *sellAllSound = nullptr, *clickSound = nullptr, *errorSound = nullptr;
    const xna::SoundEffect *affirmSound = nullptr, *buySound = nullptr, *landingSound = nullptr;
    const xna::SoundEffect *walkGrassSound = nullptr, *walkDirtSound = nullptr;
    static const xna::SoundEffect* boulderImpactSound;
    std::vector<std::string> sfxStems;  // every sound loaded (for the audio module's preload)

    // Port additions.
    // FW: quality ladder rung switch at run time (mixed with game logic). 0 cheapest .. maxQuality() = the original look:
    // 0 no lantern/parallax/grass, 1 lantern (mask), 2 +parallax, 3 +grass sway (the shipped default), 4 +exact lantern shader.
    void setQuality(int level);
    int quality() const { return quality_; }
    int maxQuality() const { return lanternEffect_ ? 4 : 3; }
    const MinorConfig& config() const { return cfg_; }
    const xna::Effect* lanternEffect() const { return lanternEffect_; }  // tests (K16)
    const xna::Effect* treeRevealEffect() const { return treeReveal_.get(); }  // tests (K27)
    const xna::Matrix* viewMatrix() const { return hasView_ ? &view_ : nullptr; }
    xna::SpriteBatch& spriteBatch() { return sb_; }
    void (*log)(const char* fmt, ...) = nullptr;
    // FW: diagnostic GPU sync (switch_360_gpufinish: glFinish). drawGame calls it right after the lit target's scene is
    // closed (back to the back buffer), so its time is that scene's GPU work (draw_ms rt_gpu=). nullptr = never.
    void (*gpuSync)() = nullptr;
    // GAME: X1 route at run time (0..3, see MinorConfig::lightRoute); only used on the exact path (quality 4).
    void setLightRoute(int route, bool noFx) { cfg_.lightRoute = route < 0 ? 0 : route > 4 ? 4 : route; cfg_.lightNoFx = noFx; }
    bool lanternConstFx() const { return lanternOne_ && lanternCap_; }
    bool lanternRimFx() const { return lanternRim_[1] != nullptr; }
    // GAME: X1 boot readback self-check: fixed scenes drawn by rung 4 (one box), E1, E2, E3 (built-in fx and fallback)
    // and rung 3 (mask) into an FBO over a fixed dirt / lit pattern, read back, compared per channel with rung 4.
    struct LightCheck {
        const char* name = "";
        bool ran = false;
        int maxDiff[4] = {};
        double meanDiff[4] = {};
        long px = 0, diffPx = 0;
        double ms = 0.0;
    };
    std::vector<LightCheck> checkLanternRoutes();
    int musicSwitches = 0;  // track changes sent to the audio module (heartbeat)
    std::string currentTrack() const;

private:
    void updateGame(float deltaTime, float deltaMS);
    void drawGUI();
    void updateScenery(float deltaTime);
    void readPad(const xna::GamePadState& s);
    PadChordLatch chordLatch_;  // SELECT+L+R opens the stuck screen
    void mapPlayerControls(const xna::GamePadState& s);
    void createMenuFor(GameState s);
    void resetFlags();
    void readFlags(xna::BinaryReader& r, int version, bool trial);
    void playMusic(MusicVoice& v, const xna::SoundEffect* fx, float vol, float pitch, bool loop);
    void stopMusic(MusicVoice& v) { v.active = false; }
    bool musicStopped(const MusicVoice& v) const;
    void applyMusic();
    static bool writeSaveFile(const std::string& path, const std::vector<uint8_t>& bytes);  // runs on the writer thread
    void finishSave(const std::string& path, size_t size);  // FW: game thread: log the write's result
    void addSavedParticle();
    // FW: the pending write; writeOk_/writeMs_ belong to the writer until it is joined.
    std::thread saveThread_;
    std::atomic<bool> writeDone_{false};
    bool writeOk_ = true;
    double writeMs_ = 0.0, serialiseMs_ = 0.0;
    std::string writePath_;
    size_t writeSize_ = 0;
    std::string savePath(const std::string& fileName) const;
    static void addTextParticle(xna::Vector2 pos, xna::Vector2 minVel, xna::Vector2 maxVel, xna::Vector2 gravity,
                                int minLife, int maxLife, const std::string& text, xna::Color colour);
    void logf(const char* fmt, ...);

    xna::ContentManager& content_;
    MinorConfig cfg_;
    int quality_ = 3;
    bool buttonsLoaded_ = false;
    int glyphPreload_ = 0;
    int loadButtons();                  // buttonImages for cfg_.glyphStyle; returns the number missing
    xna::SpriteBatch sb_;
    xna::Matrix view_;
    bool hasView_ = false;
    PlayerTextures playerTex_;
    std::unique_ptr<xna::RenderTarget2D> shaderRenderTarget_;
    std::unique_ptr<xna::RenderTarget2D> shaderRenderTarget2_;  // K22 rtDouble: the other one, alternate frames
    unsigned litFrames_ = 0;
    std::unique_ptr<xna::Texture2D> maskTex_;  // 1x1 white: the lantern mask quads (K17)
    std::vector<x360fx::MaskPass> maskPasses_;
    std::vector<xna::Vertex> maskVerts_;
    std::vector<int> rectBuf_;              // K23 lantern_disc_rects output
    x360fx::MaskPassPool maskPool_;         // perf2 item 6: reused mask pass storage
    x360fx::DiscRectsScratch rectScratch_;  // perf2 item 6: lantern_disc_rects temporaries
    std::vector<xna::Rectangle> clipBuf_;   // K23 tile clips of the lit rects
    long atlasTiles_ = 0;                   // K23 atlas tiles in the timed frames (draw_ms line)
    long skyCulled_ = 0;                    // K24 tiles + boulders left out under the sky in the timed frames
    int skyCulledSeen_ = 0;
    int atlasTilesSeen_ = 0;
    void drawLightMask(xna::RenderTarget2D* rt, const xna::Vector2& lp, float size, const float* lanterns, float aspect,
                       const xna::Rectangle& box);
    // GAME: X1 composite of the lit target over the rects: route -1 = plain alpha (mask path, rung 3), 0/1 = lantern.frag.cg,
    // 2 = E2 culled uniforms per rect group, 3 = E3 split. Leaves lanternEffect_'s uniforms as they were.
    void drawLightComposite(xna::SpriteBatch& sb, const xna::Texture2D* tex, int texH, bool flipV, int route,
                            const xna::Vector2& lp, float size, const float* lanterns, float aspect, int W, int H,
                            const std::vector<xna::Rectangle>& rects);
    std::unique_ptr<xna::Effect> lanternOne_, lanternCap_;  // X1 E3 built-in constant-alpha shaders (null = fallback)
    std::vector<x360fx::SplitRect> splitBuf_;
    x360fx::SplitScratch splitScratch_;
    std::vector<int> splitIn_;
    std::vector<std::pair<unsigned, xna::Rectangle> > groupBuf_;
    long x1Px_[3] = {};      // E3 px drawn per class (one, cap, shade) in the timed frames
    long x1Rects_ = 0, x1Groups_ = 0, x1Fallback_ = 0;
    double rtGpuSum_ = 0.0;  // gpuSync ms in the timed frames
    std::vector<float> lanBuf_;  // X1: culled "lanterns" uniform values
    std::unique_ptr<xna::Effect> lanternRim_[6];  // GAME: X1 E4, index = placed * 2 + player
    bool lanternRimTried_ = false;
    std::vector<float> rimBuf_;
    bool ensureLanternRimFx();
    bool ensureLanternConstFx();  // X1: compile lanternOne_ / lanternCap_ once; false = not available
    xna::Effect *lanternEffect_ = nullptr, *emptyParallax_ = nullptr, *grassSway_ = nullptr;
    std::unique_ptr<xna::Effect> treeReveal_;  // K27 built-in shader (not in the pack); null handle = not compiled
    float grassTime_ = 0.0f;  // timeParam value
    const xna::SoundEffect* aboveMusic_ = nullptr;
    const xna::SoundEffect* belowMusic_[4] = {};
    const xna::SoundEffect *finalMusic_ = nullptr, *introMusic_ = nullptr;
    MusicVoice aboveMusicInstance_, belowMusicInstance_, introMusicInstance_;
    const MusicVoice* playing_ = nullptr;
    int playingGeneration_ = -1;
    float sentVolume_ = -1.0f;
    int musicGen_ = 0;
    int belowCurrentMusic_ = 0, belowMusicLoopCount_ = 0;
    Scenery* lastHostScenery_ = nullptr;
    Animation swirlAnim_{nullptr, 80.0f, true, 64};  // Minor.swirlAnim / swirlSprite (teleporters)
    Sprite swirlSprite_;
    bool exit_ = false;
    // K16 draw section timing (ms, summed over timedFrames_).
    double sectionMs_[6] = {};
    double litSum_[6] = {};  // K22: lastLitMs summed over the same frames
    int timedFrames_ = 0;
public:
    xna::Rectangle lastLightBox;        // back-buffer px of the last lantern pass; empty = skipped (nothing lit)
    bool lastLightFlipV = false;        // the render target was sampled flipped
    int lastMaskQuads = 0;              // K17: mask quads drawn last frame (0 = exact shader path or nothing lit)
    // K19 start-up diagnostics (CPU ms of the last frame): Draw = world, menu, fader, final flush; drawGame sections =
    // lit, dirt, lamp, scene, gui, total (only with drawTiming + log).
    double lastDrawPartMs[4] = {};
    double lastSectionMs[6] = {};
    // K22: CPU ms inside the last lantern pass: target bind + clear, lit layer queued, mask built + queued, target draws
    // issued (back to the back buffer: merged draws go out here), back-buffer clear (lightFirst), composite.
    double lastLitMs[6] = {};
    uint32_t lastLitTarget = 0;         // K22: target handle used by the last lit pass (rtDouble alternates)
    // K22 tests: texture handle of lantern target i (0 or 1; 0 = none).
    uint32_t lanternTargetTexture(int i) const {
        const xna::RenderTarget2D* t = i == 0 ? shaderRenderTarget_.get() : shaderRenderTarget2_.get();
        return t ? t->Handle() : 0;
    }
    // K19 warm-up (switch_360_warmup): one invisible 1-px draw per program x blend x target kind this game uses, so a
    // first-use cost lands at load instead of in the first frames. Returns the number of draws; the caller clears the
    // back buffer afterwards (the render target is cleared before every use anyway).
    int warmUp();
    // K23: the lantern pass's disjoint lit rects of the last frame (litRects; one rect = the box otherwise).
    std::vector<xna::Rectangle> lastLightRects;
    long rectPx() const {  // their area (the box's when one rect)
        long a = 0;
        for (const xna::Rectangle& r : lastLightRects) a += (long)r.Width * r.Height;
        return a;
    }
    // K23 dirt atlas: built in LoadContent (cfg dirtAtlas + opaque textures + quarter-pixel view scale).
    bool dirtAtlasOn() const { return worldGfx.dirtAtlas != nullptr && worldGfx.dirtAtlas == dirtAtlas_.get(); }
    // Device self-check on the lantern target (if any) and the back buffer; the caller clears the back buffer after.
    // ran = false when the backend cannot read pixels (host).
    DirtAtlasCheck checkDirtAtlas(bool backBuffer);
    void dropDirtAtlas();  // back to the original dirt draws (self-check failed)
private:
    std::unique_ptr<xna::RenderTarget2D> dirtAtlas_;
    static Minor* instance_;  // for the Player's static text-particle hook
};

}  // namespace x360
