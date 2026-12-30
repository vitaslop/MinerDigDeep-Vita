// Hand port of D360 Minor.cs (game core): constructor/LoadContent, newGame/newMine, Update (input, state machine),
// updateGame, Draw/drawGame/drawGUI, drawString, save v8 / load v1..v8 / loadTrialGame. Line order of every Minor.rnd
// draw is kept (scenery setup, particles, camera shake, cave-in boulders, music choice): the K3 goldens check it.
// Ropes/elevators: rope.cpp (K10). Menus: K9/K11 (menus_slice.cpp stubs remain as a fallback).
#include "x360/minor.h"
#include "x360/devtune.h"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#ifdef __vita__
#include <psp2/kernel/processmgr.h>
#else
#include <chrono>
#endif
#include "safe_file.h"
#include "x360/glyphs.h"
#include "x360/menus/help_screen.h"
#include "x360/menus/menus_slice.h"
#include "x360/random360.h"
#include "x360/shaders/shaders360_ref.h"

namespace x360 {

MenuFactory menuDispatch[(int)GameState::Count] = {};
int (*tutorialPageHook)(const MenuBase*) = nullptr;
bool (*crystalCameraHook)(const MenuBase*) = nullptr;
float Minor::generalFader = 0.0f;
const xna::SoundEffect* Minor::boulderImpactSound = nullptr;
Minor* Minor::instance_ = nullptr;

static const int kRopeBytes = Rope::kSaveBytes;  // Rope.saveData: 4+4+8+4+4+1 + Elevator (Obj 49 + bool + double)

const char* gameStateName(GameState s) {
    static const char* n[] = {"GameLoop", "MainMenu", "OptionsMenu", "InventoryMenu", "ShopMenu", "SaveMenu", "LoadMenu",
                              "ExitGame", "SplashScreen", "TutorialScreen", "Credits", "HelpScreen", "TeleporterMenu",
                              "FoundCrystalMenu", "PlayerUnconsciousMenu", "PlayerResetMenu"};
    int i = (int)s;
    return i >= 0 && i < (int)GameState::Count ? n[i] : "?";
}

static void boulderImpact() {
    if (Minor::boulderImpactSound) Minor::boulderImpactSound->Play();
}

static int itemValue(int item) { return Item((Items)item).value; }

static bool rectangleCollision(int x1, int y1, int w1, int h1, int x2, int y2, int w2, int h2) {  // Collision.cs
    return x1 < x2 + w2 && x2 < x1 + w1 && y1 < y2 + h2 && y2 < y1 + h1;
}

// XNA Color(float r, g, b, a) packs value * 255 clamped (the C# passes 255f and alpha * 255f, i.e. "too big").
static uint8_t packF(float v) {
    float f = v * 255.0f;
    if (!(f > 0.0f)) return 0;
    if (f > 255.0f) return 255;
    return (uint8_t)(f + 0.5f);
}

static double nowMs() {
#ifdef __vita__
    return (double)sceKernelGetProcessTimeWide() / 1000.0;
#else
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
}

Minor::Minor(xna::ContentManager& content, const MinorConfig& cfg) : content_(content), cfg_(cfg) {
    // Minor(): gameScale 1.5, screenScale = PreferredBackBufferHeight / 600, setTileProperties.
    setTileProperties();
    if (cfg_.viewScale != 1.0f) {
        view_ = xna::Matrix::CreateScale(cfg_.viewScale, cfg_.viewScale);
        hasView_ = true;
    }
    instance_ = this;
}

Minor::~Minor() {
    joinSave();
    if (instance_ == this) instance_ = nullptr;
    if (worldGfx.dirtAtlas == dirtAtlas_.get()) worldGfx.dirtAtlas = nullptr;
    playerEnv.addTextParticle = nullptr;
}

void Minor::logf(const char* fmt, ...) {
    if (!log) return;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    log("%s", buf);
}

void Minor::begin(xna::SpriteBatch& sb, xna::BlendMode blend, xna::Effect* fx) {
    sb.Begin(xna::SpriteSortMode::Deferred, blend, viewMatrix(), fx);
}

void Minor::addTextParticle(xna::Vector2 pos, xna::Vector2 minVel, xna::Vector2 maxVel, xna::Vector2 gravity, int minLife,
                            int maxLife, const std::string& text, xna::Color colour) {
    Particle p(pos, minVel, maxVel, gravity, minLife, maxLife, PR_NONE, text, colour);  // draws rnd even without a game
    if (instance_) instance_->partSys.addParticle(p);
}

// FW: runtime quality rung (mixed with game logic); levels in minor.h. Only flips draw-time flags, no reloads.
void Minor::setQuality(int level) {
    if (level < 0) level = 0;
    if (level > maxQuality()) level = maxQuality();
    quality_ = level;
    cfg_.lantern = level >= 1 && (maskTex_ || lanternEffect_) && shaderRenderTarget_;
    cfg_.lightExact = level >= 4;
    cfg_.parallax = level >= 2;
    cfg_.grassSway = level >= 3;
    sceneryEnv.grassEffect = cfg_.grassSway;
    worldGfx.emptyParallax = cfg_.parallax ? emptyParallax_ : nullptr;
}

bool Minor::LoadContent(std::string* err) {
    xna::ContentManager& c = content_;
    int missing = 0;
    std::string firstMissing;
    auto tex = [&](const char* p) {
        const xna::Texture2D* t = c.LoadTexture(p);
        if (!t) { missing++; if (firstMissing.empty()) firstMissing = p; }
        return t;
    };
    auto snd = [&](const char* p) {
        const xna::SoundEffect* s = c.LoadSoundEffect(p);
        if (s) {
            bool seen = false;
            for (const std::string& x : sfxStems) seen = seen || x == s->Stem();
            if (!seen) sfxStems.push_back(s->Stem());
        } else {
            logf("x360: sound missing: %s", p);
        }
        return s;
    };
    double lt[8] = {nowMs()};  // K19 load_ms phases: effects, glyphs+fonts, world, items+rope+player, misc, sounds, xml
    emptyParallax_ = c.LoadEffect("shaders/empty_parallax");
    grassSway_ = c.LoadEffect("shaders/grass_sway");
    lanternEffect_ = c.LoadEffect("shaders/lantern");
    treeReveal_.reset(new xna::Effect("tree_reveal", treefade::kVertSrc, treefade::kFragSrc));  // K27 (built in)
    if (!treeReveal_->Handle()) treeReveal_.reset();
    logf("x360: effect tree_reveal=%u (0 = not compiled: trees drawn as the original)",
         treeReveal_ ? treeReveal_->Handle() : 0);
    logf("x360: effects empty_parallax=%u grass_sway=%u lantern=%u (0 = not compiled: plain fallback)",
         emptyParallax_ ? emptyParallax_->Handle() : 0, grassSway_ ? grassSway_->Handle() : 0,
         lanternEffect_ ? lanternEffect_->Handle() : 0);
    // texRect / texRect1 = the whole texture (no atlas). Set explicitly: a uniform never written is not reliably 0 on
    // vitaGL (K16); the shaders read 0 as "whole" as well, so the result is the same.
    const std::vector<float> wholeTex = {0.0f, 0.0f, 1.0f, 1.0f};
    if (emptyParallax_) {
        emptyParallax_->SetValue("offset", xna::Vector2(0.0f, 0.0f));
        emptyParallax_->SetValue("texRect", wholeTex);
        emptyParallax_->SetValue("texRect1", wholeTex);
    }
    if (grassSway_) {
        grassSway_->SetValue("time", 0.0f);
        grassSway_->SetValue("texRect", wholeTex);
    }
    xna::SetBatchMerge(cfg_.mergeBatches);
    worldGfx.groupTiles = cfg_.groupTiles;
    worldGfx.tileSortFast = cfg_.tileSort;
    if (lanternEffect_) {
        lanternEffect_->SetValue("size", 0.3f);
        lanternEffect_->SetValue("aspectRatio", (float)getScreenWidth() / (float)getScreenHeight());
        lanternEffect_->SetValue("lanternPosition", xna::Vector2(0.5f, 0.5f));
        lanternEffect_->SetValue("lanterns", std::vector<float>(40, 0.0f));
    }
    if (lanternEffect_ && cfg_.lightRoute >= 3 && !cfg_.lightNoFx) {  // X1 E3: compile at load, not in a frame
        ensureLanternConstFx();
        logf("x360: x1 lantern_one=%u lantern_cap=%u (0 = not compiled: E3 uses the lantern program for them)",
             lanternOne_ ? lanternOne_->Handle() : 0, lanternCap_ ? lanternCap_->Handle() : 0);
    }
    if (lanternEffect_ && cfg_.lightRoute >= 4) {  // X1 E4: same, the five rim programs
        const double t0 = nowMs();
        ensureLanternRimFx();
        logf("x360: x1 rim programs=%d compile_ms=%u", lanternRimFx() ? 5 : 0,
             (unsigned)(nowMs() - t0));
    }
    if (cfg_.lantern && !cfg_.lightExact) {  // K17 mask path: needs no CG program, only a white texel
        const uint8_t white[4] = {255, 255, 255, 255};
        maskTex_.reset(new xna::Texture2D(1, 1, white));
    }
    if (cfg_.lantern && (lanternEffect_ || maskTex_)) {
        shaderRenderTarget_.reset(new xna::RenderTarget2D(xna::GraphicsDevice::BackBufferWidth(),
                                                          xna::GraphicsDevice::BackBufferHeight()));
        if (cfg_.rtDouble)
            shaderRenderTarget2_.reset(new xna::RenderTarget2D(xna::GraphicsDevice::BackBufferWidth(),
                                                               xna::GraphicsDevice::BackBufferHeight()));
    }
    lt[1] = nowMs();
    if (int bm = loadButtons()) {
        missing += bm;
        if (firstMissing.empty()) firstMissing = "button glyphs";
    }
    static const char* fonts[8] = {"fonts/GUI_10", "fonts/GUI_12", "fonts/GUI_14", "fonts/GUI_16",
                                   "fonts/GUI_18", "fonts/GUI_20", "fonts/GUI_22", "fonts/GUI_24"};
    int fontMissing = 0;
    for (int i = 0; i < 8; i++) {
        guiFonts[i] = c.LoadFont(fonts[i]);
        if (!guiFonts[i]) fontMissing++;
    }
    lt[2] = nowMs();
    int wm = worldGfx.LoadContent(c);
    lt[3] = nowMs();
    bool itemsOk = Item::LoadContent(c);
    Rope::LoadContent(c);
    playerTex_ = PlayerTextures::Load(c);
    lt[4] = nowMs();
    dark = tex("gui/tint");
    menuTexture = tex("gui/menu");
    meter = tex("gui/meter");
    oil = tex("items/oil");
    fuel = tex("items/fuel");
    whiteTexture = tex("gui/white");
    skyTexture = tex("misc/sky");
    fireworkImage = tex("scenery/spark");
    sceneryEnv.treeTrunk = tex("scenery/tree_stump");
    sceneryEnv.treeLeaves = tex("scenery/leaves");
    sceneryEnv.textures[3] = tex("scenery/cloud_light");
    sceneryEnv.textures[2] = tex("scenery/grass_long");
    sceneryEnv.textures[0] = tex("scenery/shop");
    sceneryEnv.textures[1] = tex("scenery/tree_stump");
    sceneryEnv.textures[4] = tex("scenery/savePoint");
    sceneryEnv.textures[5] = tex("scenery/steel");
    sceneryEnv.textures[6] = tex("scenery/glow");
    sceneryEnv.textures[7] = tex("scenery/cloud_dark");
    sceneryEnv.textures[8] = tex("scenery/crystal");
    sceneryEnv.textures[9] = tex("scenery/mountains");
    sceneryEnv.textures[10] = tex("scenery/hills");
    sceneryEnv.grassSway = grassSway_;
    sceneryEnv.grassEffect = cfg_.grassSway;
    sceneryEnv.view = viewMatrix();
    swirlSprite_ = Sprite();
    swirlAnim_ = Animation(tex("scenery/swirl"), 80.0f, true, 64);
    swirlSprite_.play(&swirlAnim_);
    worldGfx.swirlSprite = &swirlSprite_;
    worldGfx.view = viewMatrix();
    worldGfx.emptyParallax = cfg_.parallax ? emptyParallax_ : nullptr;
    {  // K23 dirt atlas (after the world textures; the view scale fixes the tiles' sub-pixel phases)
        worldGfx.dirtAtlas = nullptr;
        dirtAtlas_.reset();
        int aw = 0, ah = 0;
        float cw = 0.0f;
        const bool sized = cfg_.dirtAtlas && dirtAtlasSize(cfg_.viewScale, &aw, &ah, &cw);
        if (sized) {
            dirtAtlas_.reset(new xna::RenderTarget2D(aw, ah));
            if (!buildDirtAtlas(dirtAtlas_.get(), cw)) dirtAtlas_.reset();
        }
        logf("x360: dirt atlas %s (%dx%d, cell %.0f px, %d cells)",
             dirtAtlas_ ? "built" : !cfg_.dirtAtlas ? "off (switch)" : !sized ? "off (view scale)" : "off (textures)", aw, ah,
             cw, (int)kDirtCells);
    }
    if (emptyParallax_ && worldGfx.tileTextures[1]) emptyParallax_->SetTexture1(worldGfx.tileTextures[1]->Handle());
    ParticleSystem::dirtParticleTexture = worldGfx.dirtParticleTexture;
    // Sounds (clickSounds == false branch).
    lt[5] = nowMs();
    sellSound = snd("sound/sell single");
    sellAllSound = snd("sound/sell all");
    buySound = snd("sound/buy single");
    clickSound = snd("sound/click");
    errorSound = snd("sound/error");
    affirmSound = snd("sound/success");
    playerEnv.pickSwingSound = snd("sound/pick_air_swing");
    walkGrassSound = snd("sound/Walking Sounds");
    walkDirtSound = walkGrassSound;
    for (int i = 0; i < 5; i++) playerEnv.digDirtSound[i] = snd("sound/pick_hit_5");
    playerEnv.drillSound = snd("sound/click");
    playerEnv.jumpSound = snd("sound/jump_3");
    landingSound = snd("sound/click");
    playerEnv.deathSound = snd("sound/oh_no_2");
    boulderImpactSound = snd("sound/fall_thud_3");
    playerEnv.launchGrabHookSound = snd("sound/click");
    playerEnv.grabHookMoveSound = snd("sound/click");
    playerEnv.newResourceFoundSound = snd("sound/woo_who_1");
    playerEnv.resourceFoundSound = snd("sound/yay_1");
    playerEnv.buildSound = snd("sound/fall_thud_3");
    playerEnv.equipItemSound = snd("sound/equipItem");
    playerEnv.teleporterSound = snd("sound/teleport sounds");
    aboveMusic_ = c.LoadSoundEffect("sound/above_ground_music_0");
    belowMusic_[0] = c.LoadSoundEffect("sound/music_under_2");
    belowMusic_[1] = c.LoadSoundEffect("sound/music_under_7");
    belowMusic_[2] = c.LoadSoundEffect("sound/music_under_4");
    belowMusic_[3] = c.LoadSoundEffect("sound/music_under_3");
    finalMusic_ = c.LoadSoundEffect("sound/music_final");
    introMusic_ = c.LoadSoundEffect("sound/music_intro");
    playerEnv.whiteTexture = whiteTexture;
    playerEnv.addTextParticle = &Minor::addTextParticle;
    Boulder::onImpact = &boulderImpact;
    Particle::font = guiFonts[getFontSize(16)];
    lt[6] = nowMs();
    std::vector<uint8_t> xml;
    std::string xerr;
    // Packs converted by the old converter list it as resources/scenery.xml, the framework's xvc as data/scenery.xml.
    bool xmlRead = c.ReadResource("Resources/scenery.xml", &xml) || c.ReadResource("data/scenery.xml", &xml);
    bool xmlOk = xmlRead && Scenery::LoadXml(std::string(xml.begin(), xml.end()), &xerr);
    lt[7] = nowMs();
    logf("x360 load_ms content effects=%.0f glyphs_fonts=%.0f world=%.0f items_player=%.0f misc=%.0f sounds=%.0f xml=%.0f "
         "total=%.0f", lt[1] - lt[0], lt[2] - lt[1], lt[3] - lt[2], lt[4] - lt[3], lt[5] - lt[4], lt[6] - lt[5],
         lt[7] - lt[6], lt[7] - lt[0]);
    logf("x360: content textures_missing=%d (first %s) world_missing=%d fonts_missing=%d items=%d scenery_xml=%d sfx=%d",
         missing, firstMissing.c_str(), wm, fontMissing, (int)itemsOk, (int)xmlOk, (int)sfxStems.size());
    if (wm || fontMissing || !itemsOk || !xmlOk || !playerTex_.still) {
        if (err) {
            char b[256];
            snprintf(b, sizeof b, "content incomplete: world textures missing %d, fonts missing %d, items %s, scenery.xml %s",
                     wm, fontMissing, itemsOk ? "ok" : "missing", xmlOk ? "ok" : "missing");
            *err = b;
        }
        return false;
    }
    return true;
}

void Minor::Initialize() {
    cameraSize.X = (float)getScreenWidth();
    cameraSize.Y = (float)getScreenHeight();
    setGameState(GameState::SplashScreen);
    gameRunning = false;
}

void Minor::forceState(GameState s) {
    gameState = s;
    previousGameState = s;
    currentMenu.reset();
}

void Minor::setGameState(GameState s) {
    if (gameState != s && currentMenu) currentMenu->setTransitionOut();
    gameState = s;
}

int Minor::getFontSize(int size) const {
    size = (int)((float)size * cfg_.screenScale);
    if (size < 10) return 0;
    if (size < 12) return 1;
    if (size < 14) return 2;
    if (size < 16) return 3;
    if (size < 18) return 4;
    if (size < 20) return 5;
    if (size < 22) return 6;
    return 7;
}

int Minor::loadButtons() {
    int missing = 0;
    for (int i = 0; i < 16; i++) {
        buttonImages[i] = LoadGlyph(content_, (PromptButton)i, cfg_.glyphStyle == GlyphXbox ? GlyphXbox : GlyphVita);
        if (!buttonImages[i]) missing++;
    }
    buttonsLoaded_ = true;
    return missing;
}

// GAME: decode the other glyph set ahead, one texture per call (the content manager keeps them), so a switch decodes nothing.
void Minor::preloadOtherGlyphs() {
    if (!buttonsLoaded_ || glyphPreload_ >= 16) return;
    LoadGlyph(content_, (PromptButton)glyphPreload_++, cfg_.glyphStyle == GlyphXbox ? GlyphVita : GlyphXbox);
}

void Minor::setGlyphStyle(int style) {
    style = style == GlyphXbox ? GlyphXbox : GlyphVita;
    if (style == cfg_.glyphStyle) return;
    cfg_.glyphStyle = style;
    if (buttonsLoaded_) loadButtons();
    logf("x360: button glyphs %s", style == GlyphXbox ? "xbox" : "vita");
}

xna::Vector2 Minor::stringMeasure(int fontHeight, const std::string& text) const {
    const xna::SpriteFont* f = guiFonts[getFontSize(fontHeight)];
    return f ? f->MeasureString(text) : xna::Vector2();
}

void Minor::drawString(xna::SpriteBatch& sb, int fontHeight, const std::string& text, xna::Vector2 position,
                       xna::Color colour) {
    const xna::SpriteFont* font = guiFonts[getFontSize(fontHeight)];
    if (!font) return;
    xna::Vector2 val = position;
    int num = (int)font->MeasureString("W").Y;
    xna::Rectangle val2((int)position.X, (int)position.Y, num, num);
    static const struct { const char* key; int img; } kSyms[] = {
        {"bl", 0}, {"br", 1}, {"back", 5}, {"a", 2}, {"b", 3}, {"x", 6}, {"y", 7}, {"start", 4}, {"ddown", 9},
        {"dleft", 10}, {"dright", 11}, {"dup", 8}, {"sl", 12}, {"sr", 13}, {"tl", 14}, {"tr", 15}};
    const int len = (int)text.size();
    for (int i = 0; i < len; i++) {
        char ch = text[i];
        std::string text2(1, ch);
        if (ch == '\n') {
            position.X = val.X;
            position.Y += (float)num;
        } else if (ch == '{') {
            i++;
            int num3 = i;
            while (i < len && num3 < len && text[num3] != '}') num3++;
            std::string text3 = text.substr(i, num3 - i);
            i = num3 + 1;  // sic: the for loop's i++ then skips the character after '}'
            val2.X = (int)position.X;
            val2.Y = (int)position.Y;
            int img = -1;
            for (const auto& s : kSyms)
                if (text3 == s.key) img = s.img;
            if (img < 0) {
                logf("x360: drawString unknown symbol {%s}", text3.c_str());  // C# throws
            } else if (cfg_.glyphStyle != GlyphXbox && (img == PB_TriggerLeft || img == PB_TriggerRight)) {
                // Vita: the 360's LT + RT chord is Select + L + R (K12 ComboLTRT): {tl} -> Select L, {tr} -> R.
                PromptButton combo[3];
                int n = ComboLTRT(GlyphVita, combo);
                int from = img == PB_TriggerLeft ? 0 : n - 1, to = img == PB_TriggerLeft ? n - 1 : n;
                for (int k = from; k < to; k++) {
                    if (k > from) {
                        position.X += (float)(int)font->MeasureString(text2).Y;
                        val2.X = (int)position.X;
                    }
                    sb.Draw(buttonImages[combo[k]], val2, xna::Color::White());
                }
            } else {
                sb.Draw(buttonImages[img], val2, xna::Color::White());
            }
            position.X += (float)(int)font->MeasureString(text2).Y;
        } else {
            sb.DrawString(font, text2, position, colour);
            position.X += (float)(int)font->MeasureString(text2).X;
        }
    }
}

void Minor::drawMessage(xna::SpriteBatch& sb, xna::Vector2 size, const std::string& message, float alpha) {
    xna::Color menuColour(0, 0, 0, (uint8_t)(int)((float)192 * alpha));
    xna::Rectangle val((int)(0.5f * (float)getScreenWidth() - size.X / 2.0f * (float)getScreenHeight()),
                       (int)((0.5f - size.Y / 2.0f) * (float)getScreenHeight()), (int)(size.X * (float)getScreenHeight()),
                       (int)(size.Y * (float)getScreenHeight()));
    sb.Draw(menuTexture, val, menuColour);
    drawString(sb, 16, message, xna::Vector2((float)val.X, (float)val.Y),
               xna::Color(packF(255.0f), packF(255.0f), packF(255.0f), packF(alpha * 255.0f)));
}

// ---------------- scenery host (World.newMap) ----------------

xna::Vector2 Minor::create(int sceneryType, bool inFront) {
    scenery.push_back(std::unique_ptr<Scenery>(new Scenery((SceneryType)sceneryType, inFront)));
    lastHostScenery_ = scenery.back().get();
    return lastHostScenery_->size;
}

void Minor::place(const xna::Vector2& position) {
    if (lastHostScenery_) lastHostScenery_->position = position;
}

void Minor::updateScenery(float deltaTime) {
    for (size_t i = 0; i < scenery.size(); i++) scenery[i]->update(deltaTime * g_dev.scen);  // GAME: dev scenery speed
}

// ---------------- new game / new mine ----------------

void Minor::newMine() {
    bool flag = false;
    for (size_t i = 0; i < scenery.size(); i++) {
        if (scenery[i]->getSceneryType() == ST_Crystal) flag = true;
        if (scenery[i]->position.Y > (float)(earthTop * tileSize) && scenery[i]->getSceneryType() != ST_Crystal) {
            scenery.erase(scenery.begin() + (long)i);
            i--;
        }
    }
    if (!flag) {
        Scenery* s = new Scenery(ST_Crystal, true);
        s->position.X = (float)(worldWidth / 2) * (float)tileSize;
        s->position.Y = (float)(worldHeight - 17) * (float)tileSize;
        scenery.push_back(std::unique_ptr<Scenery>(s));
    }
    ropes.clear();
    player->teleport();
    world->newMap(*this);
    foundCrystal = false;
}

void Minor::resetFlags() {
    playerUsedDrill = false; playerUsedPick = true; playerUsedLadder = false; playerUsedElevator = false;
    playerUsedGrabHook = false; playerUsedTeleporter = false; playerFoundBluePrint = false;
    playerCompletedBluePrint1 = false; playerCompletedBluePrint2 = false; playerFoundBarrier = false;
    playerReachedTeleporter = false; playerReachedTeleporterA = false; playerReachedTeleporterB = false;
    playerReachedTeleporterC = false; playerReachedTeleporterD = false; playerFirstDeathPitWarning = false;
    playerNoElevatorWarning = false; playerFoundBarrierB = false; playerEnterMine = false;
}

void Minor::newGame() {
    resetFlags();
    foundCrystal = false;
    tutorialScreen = 0;
    startGameInProgress++;
    if (startGameInProgress >= 2 && isTrialMode) {
        if (!loadTrialGame(cfg_.trialMap)) logf("x360: newGame: trial map load failed (%s)", cfg_.trialMap.c_str());
        return;
    }
    if (startGameInProgress == 2) return;  // sic: the second call (main menu "New Game") keeps the splash map
    if (startGameInProgress > 1) stopMusic(introMusicInstance_);
    stopMusic(aboveMusicInstance_);
    stopMusic(belowMusicInstance_);
    const double ng0 = nowMs();  // K19: map generation time in the log
    worldWidth = 64;
    worldHeight = 1500;
    earthTop = 50;
    partSys.clear();
    world.reset(new World(worldWidth, worldHeight));
    world->particles = &partSys;
    gameName = "";
    scenery.clear();
    lastHostScenery_ = nullptr;
    world->newMap(*this);
    player.reset(new Player(playerTex_));
    player->position.X = (float)((int)((float)(worldWidth / 2) - 5.0f * kGameScale) * tileSize);
    player->position.Y = (float)(earthTop * tileSize) + 8.0f * kGameScale;
    player->addItem(Items::LanternSmall);
    player->addItem(Items::OilRefill);
    player->addItem(Items::PickAxeSmall);
    player->setCurrentDigItem(player->getItem(Items::PickAxeSmall));
    camera = player->position - cameraSize / 2.0f;
    ropes.clear();
    const xna::Texture2D* const* st = sceneryEnv.textures;
    auto th = [&](int i) { return st[i] ? (float)st[i]->Height() : 0.0f; };
    for (int i = 0; i < worldWidth / 2; i++) {
        Scenery* s = new Scenery(ST_Cloud, false);
        s->position.X = (float)rnd.NextDouble() * (float)tileSize * (float)worldWidth * 2.0f;
        s->position.Y = (float)rnd.NextDouble() * (float)earthTop * (float)tileSize;
        s->position.Y -= th(3) * Sprite::scale - 1.0f;
        scenery.push_back(std::unique_ptr<Scenery>(s));
    }
    static const float kXs[3] = {0.0f, 845.0f, 1690.0f};
    for (int k = 0; k < 2; k++) {  // mountains, then hills
        SceneryType t = k == 0 ? ST_Mountains : ST_Hills;
        for (int i = 0; i < 3; i++) {
            Scenery* s = new Scenery(t, false);
            s->position.X = kXs[i];
            s->position.Y = (float)(earthTop + 1) * (float)tileSize;
            s->position.Y -= th(t) * Sprite::scale * 0.5f - 1.0f;
            scenery.push_back(std::unique_ptr<Scenery>(s));
        }
    }
    std::unique_ptr<Scenery> scenery4(new Scenery(ST_Shop, false));
    scenery4->position.X = 15.0f * (float)tileSize;
    scenery4->position.Y = (float)(earthTop + 1) * (float)tileSize;
    scenery4->position.Y -= th(0) * Sprite::scale * 0.5f - 1.0f;
    std::unique_ptr<Scenery> scenery5(new Scenery(ST_SavePoint, false));
    scenery5->position.X = 35.0f * (float)tileSize;
    scenery5->position.Y = (float)(earthTop + 1) * (float)tileSize;
    scenery5->position.Y -= th(4) * Sprite::scale * 0.5f - 1.0f;
    for (int j = 0; j < worldWidth / 3; j++) {
        bool flag = false;
        if (rnd.NextDouble() > 0.5) flag = true;
        Scenery* s = new Scenery(ST_Grass, flag);
        s->position.X = (float)rnd.NextDouble() * (float)tileSize * (float)worldWidth * 1.0f;
        s->position.Y = (float)(earthTop + 1) * (float)tileSize;
        s->position.Y -= th(2) * Sprite::scale - 1.0f;
        s->position.Y += (float)(tileSize / 2);
        while (world->objectMapOverlap(*s, 1)) s->position.X = (float)rnd.NextDouble() * (float)tileSize * (float)worldWidth;
        s->position.Y -= (float)(tileSize / 2);
        if (player->getRectangle().Intersects(s->getRectangle())) s->setInFront(false);
        scenery.push_back(std::unique_ptr<Scenery>(s));
    }
    scenery5->size.X *= 2.0f;
    rnd = Random360();  // sic: newGame reseeds Minor.rnd with a time seed here (golden harness: seed + 1)
    int num = worldWidth / 16 + (int)(rnd.NextDouble() * 3.0);
    const float trunkH = sceneryEnv.treeTrunk ? (float)sceneryEnv.treeTrunk->Height() : 0.0f;
    for (int n2 = 0; n2 < num; n2++) {
        bool flag = false;
        if (rnd.NextDouble() > 0.2) flag = true;
        Scenery* s7 = new Scenery(ST_Tree, flag);
        std::unique_ptr<Scenery> own(s7);
        s7->position.X = (float)rnd.NextDouble() * (float)tileSize * (float)(worldWidth - 4);
        s7->position.Y = (float)(earthTop + 1) * (float)tileSize;
        s7->position.Y -= trunkH - 1.0f;
        s7->position.Y += (float)(tileSize / 2);
        if (world->objectMapOverlap(*s7, 1)) s7->setInFront(false);
        s7->position.Y -= (float)(tileSize / 2);
        if (scenery4->getRectangle().Intersects(s7->getRectangle()) || scenery5->getRectangle().Intersects(s7->getRectangle()) ||
            player->getRectangle().Intersects(s7->getRectangle()))
            s7->setInFront(false);
        for (size_t k = 0; k < scenery.size(); k++) {
            if (scenery[k]->isInFront() != s7->isInFront() || scenery[k]->getSceneryType() != s7->getSceneryType()) continue;
            int num3 = 0;
            do {
                if (!s7->getRectangle().Intersects(scenery[k]->getRectangle())) break;
                s7->position.X = (float)rnd.NextDouble() * (float)tileSize * (float)(worldWidth - 4);
                num3++;
            } while (num3 <= 64);
        }
        scenery.push_back(std::move(own));
    }
    scenery5->size.X /= 2.0f;
    scenery.push_back(std::move(scenery4));
    scenery.push_back(std::move(scenery5));
    Scenery* s8 = new Scenery(ST_Crystal, true);
    s8->position.X = (float)(worldWidth / 2) * (float)tileSize;
    s8->position.Y = (float)(worldHeight - 17) * (float)tileSize;
    scenery.push_back(std::unique_ptr<Scenery>(s8));
    logf("x360: newGame rnd=%lld scenery=%d ms=%.0f", (long long)Random360::totalCalls, (int)scenery.size(),
         nowMs() - ng0);
}

// ---------------- Update ----------------

static void edge(bool down, bool& pressed, bool& hit) {
    if (down) pressed = true;
    hit = false;
    if (pressed && !down) {
        hit = true;
        pressed = false;
    }
}

void Minor::readPad(const xna::GamePadState& s) {
    const bool chord = chordLatch_.update((double)s.LeftTrigger() > 0.1 && (double)s.RightTrigger() > 0.1, s.Back(),
                                          s.LeftShoulder(), s.RightShoulder());
    if (chord) keyEscapePressed = keyBackPressed = keyTRPressed = keyTLPressed = false;
    edge(s.DPadUp(), keyUpPressed, keyUpHit);
    edge(s.DPadDown(), keyDownPressed, keyDownHit);
    edge(s.DPadLeft(), keyLeftPressed, keyLeftHit);
    edge(s.DPadRight(), keyRightPressed, keyRightHit);
    edge(s.A(), keyEnterPressed, keyEnterHit);
    edge(s.Back() && !chord, keyEscapePressed, keyEscapeHit);
    edge(s.Y(), keyInventoryPressed, keyInventoryHit);
    edge(s.Start(), keyStartPressed, keyStartHit);
    edge(s.RightShoulder() && !chord, keyTRPressed, keyTRHit);
    edge(s.LeftShoulder() && !chord, keyTLPressed, keyTLHit);
    edge(s.Y(), keyYPressed, keyYHit);
    edge(s.X(), keyXPressed, keyXHit);
    edge(s.Back() && !chord, keyBackPressed, keyBackHit);
    edge(s.B(), keyBPressed, keyBHit);
}

// Minor.Update 1226-1500 (the goto chain): pad -> player.controls / horizontalAmount.
void Minor::mapPlayerControls(const xna::GamePadState& s) {
    Player& p = *player;
    for (int i = 0; i < 9; i++) p.controls[i] = false;
    float num2 = 0.2f;
    const xna::Vector2 ls = s.LeftThumbstick(), rs = s.RightThumbstick();
    if (s.DPadUp() || ls.Y > num2 || rs.Y > num2) p.controls[0] = true;
    if (s.DPadDown() || ls.Y < 0.0f - num2 || rs.Y < 0.0f - num2) p.controls[1] = true;
    if (p.controls[0] || p.controls[1]) num2 = 0.4f;
    if (s.DPadLeft() || ls.X < 0.0f - num2) {
        p.horizontalAmount = 1.0f;
        if (std::fabs(ls.X) > 0.0f) p.horizontalAmount = std::fabs(ls.X);
        if (s.DPadLeft()) p.horizontalAmount = 1.0f;
        p.controls[2] = true;
    }
    if (s.DPadRight() || ls.X > num2) {
        p.horizontalAmount = 1.0f;
        if (std::fabs(ls.X) > 0.0f) p.horizontalAmount = std::fabs(ls.X);
        if (s.DPadRight()) p.horizontalAmount = 1.0f;
        p.controls[3] = true;
    }
    if (s.A()) p.controls[4] = true;
    if (s.X() && !p.isOverShop && !p.isOverSavePoint) p.controls[5] = true;
    p.controls[8] = false;
    if (s.LeftShoulder()) p.controls[8] = true;
    if (keyBHit) p.controls[6] = true;
    p.controls[7] = false;
    if (keyInventoryHit) p.controls[7] = true;
}

void Minor::createMenuFor(GameState s) {
    if (s == GameState::ExitGame || s == GameState::GameLoop) {
        currentMenu.reset();
    } else {
        MenuFactory f = menuDispatch[(int)s];
        MenuBase* m = f ? f(*this, previousGameState) : makeStubMenu(*this, s, previousGameState);
        currentMenu.reset(m);
        logf("x360: state %s (from %s) menu %s", gameStateName(s), gameStateName(previousGameState), m ? m->name() : "-");
    }
}

void Minor::Update(int elapsedMs) {
    float num = (float)elapsedMs;
    float deltaTime = num / 1000.0f;
    if (gameState == GameState::SplashScreen && !scenery.empty()) {
        updateScenery(deltaTime);
        camera.Y = (float)(15 * tileSize);
    }
    xna::GamePadState state = xna::GamePad::GetState(xna::PlayerIndex::One);
    if (!state.IsConnected() && gameState != GameState::SplashScreen) return;
    if (previousGameState != gameState) {
        bool flag = true;
        if (currentMenu && !currentMenu->isTransitionOver()) flag = false;
        if (flag) {
            createMenuFor(gameState);
            previousGameState = gameState;
        }
    }
    if (gameState != GameState::GameLoop) {
        xna::GamePad::SetVibration(xna::PlayerIndex::One, 0.0f, 0.0f);
        if (generalFader > 0.0f) generalFader -= (float)elapsedMs / 1000.0f * 0.8f;
        if (gameState == GameState::MainMenu) updateScenery(deltaTime);
        if (player) pauseAllSounds();
    }
    if (gameState == GameState::GameLoop && player) {
        if (player->isDead) {
            if (generalFader < 1.0f) generalFader += (float)elapsedMs / 1000.0f;
        } else if (generalFader > 0.0f) {
            generalFader -= (float)elapsedMs / 1000.0f;
        }
    }
    grassTime_ += num;
    if (grassSway_) grassSway_->SetValue("time", grassTime_);
    if (state.IsConnected()) readPad(state);
    if (gameRunning && player &&
        (gameState == GameState::GameLoop || gameState == GameState::InventoryMenu || gameState == GameState::ShopMenu))
        mapPlayerControls(state);
    if (currentMenu) {
        xna::GamePad::SetVibration(xna::PlayerIndex::One, 0.0f, 0.0f);
        currentMenu->update(deltaTime);
        applyMusic();  // GAME: menus start the intro / final music themselves; without this the one music stream never played it (sound is per-instance on the 360)
        return;
    }
    switch (gameState) {
    case GameState::GameLoop:
        if (player && world) updateGame(deltaTime, num);
        break;
    case GameState::ExitGame:
        exit_ = true;
        break;
    default: {
        static bool once = false;  // C#: throw "Game is in a state that has not been handled."
        if (!once) logf("x360: Update in unhandled state %s", gameStateName(gameState));
        once = true;
        break;
    }
    }
    applyMusic();
}

// ---------------- music (SoundEffectInstance volumes -> one music stream) ----------------

void Minor::playMusic(MusicVoice& v, const xna::SoundEffect* fx, float vol, float pitch, bool loop) {
    v.fx = fx;
    v.volume = vol;
    v.pitch = pitch;
    v.loop = loop;
    v.active = fx != nullptr;
    v.generation = ++musicGen_;
}

bool Minor::musicStopped(const MusicVoice& v) const {  // SoundState.Stopped (2) of a non-looping instance
    return v.active && playing_ == &v && playingGeneration_ == v.generation && !v.loop && !xna::GetBackend()->MusicPlaying();
}

std::string Minor::currentTrack() const { return playing_ && playing_->fx ? playing_->fx->Stem() : std::string("-"); }

void Minor::applyMusic() {
    if (!cfg_.music) return;
    const MusicVoice* v[3] = {&aboveMusicInstance_, &belowMusicInstance_, &introMusicInstance_};
    const MusicVoice* want = nullptr;
    for (const MusicVoice* m : v)
        if (m->active && m->fx && (!want || m->volume > want->volume)) want = m;
    xna::Backend* b = xna::GetBackend();
    if (!want) {
        if (playing_) b->StopMusic(500);
        playing_ = nullptr;
        playingGeneration_ = -1;
        return;
    }
    if (want != playing_ || want->generation != playingGeneration_) {
        b->SetMusicPitch(xna::SoundEffect::PitchToRatio(want->pitch));
        b->PlayMusic(want->fx->Stem(), want->loop);
        playing_ = want;
        playingGeneration_ = want->generation;
        musicSwitches++;
        sentVolume_ = -1.0f;
    }
    float vol = want->volume < 0.0f ? 0.0f : want->volume;
    if (std::fabs(vol - sentVolume_) >= 0.02f) {
        b->SetMusicVolume(vol);
        sentVolume_ = vol;
    }
}

// ---------------- updateGame (Minor.cs 1517-2067) ----------------

void Minor::updateGame(float deltaTime, float deltaMS) {
    Player& p = *player;
    World& w = *world;
    if (!gameRunning) gameRunning = true;
    if (playerEnv.callElevators) elevatorsCall();
    swirlSprite_.update(deltaMS);
    xna::GamePad::SetVibration(xna::PlayerIndex::One, playerEnv.rumbleAmount, playerEnv.rumbleAmount);
    if (p.position.Y < (float)((earthTop + 1) * tileSize)) {
        p.AboveGround = true;
        if (!aboveMusicInstance_.active) {
            playMusic(aboveMusicInstance_, aboveMusic_, 0.0f, 0.25f, true);
        } else {
            aboveMusicInstance_.volume += musicVolume * 2.0f * deltaTime;
            if (aboveMusicInstance_.volume > musicVolume) aboveMusicInstance_.volume = musicVolume;
        }
        if (belowMusicInstance_.active) {
            belowMusicInstance_.volume -= musicVolume * 2.0f * deltaTime;
            if (belowMusicInstance_.volume <= 0.0f) {
                stopMusic(belowMusicInstance_);
                belowCurrentMusic_ = (int)(rnd.NextDouble() * 4.0);
                if (belowCurrentMusic_ == 4) belowCurrentMusic_ = 0;
                belowMusicLoopCount_ = 0;
            }
        }
    } else {
        p.AboveGround = false;
        if (aboveMusicInstance_.active) {
            aboveMusicInstance_.volume -= musicVolume * 2.0f * deltaTime;
            if (aboveMusicInstance_.volume <= 0.0f) stopMusic(aboveMusicInstance_);
        }
        if (!belowMusicInstance_.active) {
            playMusic(belowMusicInstance_, belowMusic_[belowCurrentMusic_], 0.0f, 0.0f, false);
        } else {
            belowMusicInstance_.volume += musicVolume * 2.0f * deltaTime;
            if (belowMusicInstance_.volume >= musicVolume) {
                belowMusicInstance_.volume = musicVolume;
                if (musicStopped(belowMusicInstance_)) {
                    belowMusicLoopCount_++;
                    int num = 5;
                    if (belowCurrentMusic_ == 1 || belowCurrentMusic_ == 2) num = 2;
                    if (belowMusicLoopCount_ >= num) {
                        belowCurrentMusic_ = (int)(rnd.NextDouble() * 4.0);
                        if (belowCurrentMusic_ == 4) belowCurrentMusic_ = 0;
                        belowMusicLoopCount_ = 0;
                    }
                    playMusic(belowMusicInstance_, belowMusic_[belowCurrentMusic_], musicVolume, 0.0f, false);
                }
            }
        }
    }
    if (keyBackHit || keyStartHit || keyEscapeHit) setGameState(GameState::MainMenu);
    if (!p.AboveGround) {
        xna::GamePadState st = xna::GamePad::GetState(xna::PlayerIndex::One);
        if ((double)st.LeftTrigger() > 0.1 && (double)st.RightTrigger() > 0.1) setGameState(GameState::PlayerResetMenu);
    }
    tileData[8].maxDamage = 60.0f;
    const double depth = (double)(p.position.Y / (float)(worldHeight * tileSize));
    if (depth < 0.1) { tileData[2].maxDamage = 3.0f; tileData[8].maxDamage = 6.0f; }
    else if (depth < 0.2) { tileData[2].maxDamage = 6.0f; tileData[8].maxDamage = 6.0f; }
    else if (depth < 0.3) tileData[2].maxDamage = 12.0f;
    else if (depth < 0.4) tileData[2].maxDamage = 24.0f;
    else if (depth < 0.5) tileData[2].maxDamage = 48.0f;
    else if (depth < 0.6) tileData[2].maxDamage = 100.0f;
    else if (depth < 0.7) tileData[2].maxDamage = 150.0f;
    tileData[3].maxDamage = tileData[2].maxDamage * 3.0f;
    const bool loop = gameState == GameState::GameLoop;
    auto tut = [&](bool& seen, bool cond, int screen) {
        if (!seen && gameState == GameState::GameLoop && cond) {
            setGameState(GameState::TutorialScreen);
            tutorialScreen = screen;
            seen = true;
        }
    };
    (void)loop;
    const Item* dig = p.getCurrentDigItem();
    const Item* cur = p.getCurrentItem();
    tut(playerUsedDrill, dig && dig->itemType == ItemType::Drill, 8);
    cur = p.getCurrentItem();
    tut(playerUsedLadder, cur && cur->itemType == ItemType::Ladder, 10);
    tut(playerUsedElevator, cur && cur->itemType == ItemType::Elevator, 11);
    tut(playerUsedGrabHook, cur && cur->itemType == ItemType::GrabHook, 12);
    tut(playerUsedTeleporter, cur && cur->type == Items::Teleporter, 13);
    tut(playerFoundBluePrint, p.getItem(Items::BluePrint_1_1) != -1 || p.getItem(Items::BluePrint_2_1) != -1, 14);
    tut(playerCompletedBluePrint1, p.getItem(Items::BluePrint_1_5) != -1, 15);
    tut(playerCompletedBluePrint2, p.getItem(Items::BluePrint_2_5) != -1, 16);
    tut(playerFoundBarrier, p.getLanternOilPercent() > 0.2f && p.position.Y > (float)(248 * tileSize), 17);
    tut(playerFoundBarrierB, p.getLanternOilPercent() > 0.2f && p.position.Y > (float)(598 * tileSize), 21);
    tut(playerEnterMine, p.position.Y > (float)((earthTop + 1) * tileSize), 22);
    tut(playerFirstDeathPitWarning, p.position.Y > (float)(296 * tileSize), 18);
    tut(playerReachedTeleporter, p.position.Y > (float)(300 * tileSize), 19);
    tut(playerReachedTeleporterA, p.position.Y > (float)(650 * tileSize), 19);
    tut(playerReachedTeleporterB, p.position.Y > (float)(900 * tileSize), 19);
    tut(playerReachedTeleporterC, p.position.Y > (float)(1200 * tileSize), 19);
    tut(playerReachedTeleporterD, p.position.Y > (float)(1400 * tileSize), 19);
    tut(playerNoElevatorWarning, p.position.Y >= (float)((worldHeight - 400) * tileSize), 20);
    tileData[36].isDrillable = false;
    int item = p.getItem(ItemType::PickAxe);
    if (item > -1 && p.getItems()[item].level >= 2) tileData[36].isDrillable = true;
    tileData[37].isDrillable = false;
    dig = p.getCurrentDigItem();
    if (dig && dig->itemType == ItemType::Drill && dig->level >= 2) tileData[37].isDrillable = true;
    if (gameState != GameState::InventoryMenu && p.controls[7]) {
        p.controls[7] = false;
        setGameState(GameState::InventoryMenu);
    }
    if (keyXHit && p.TouchingTeleporter) setGameState(GameState::TeleporterMenu);
    p.update(deltaTime, (int)deltaMS, w);
    if (p.isDead) setGameState(GameState::PlayerUnconsciousMenu);
    xna::Rectangle near((int)(camera.X - cameraSize.X), (int)(camera.Y - cameraSize.Y), (int)(cameraSize.X * 3.0f),
                        (int)(cameraSize.Y * 3.0f));
    p.TouchRope = false;
    p.OnElevator = false;
    for (size_t i = 0; i < ropes.size(); i++) {  // Minor.cs 2134-2216
        Rope& rope = *ropes[i];
        bool flag = rope.getRectangle().Intersects(near) || rope.PlayerCalling || rope.PlayerOn ||
                    rope.getRectangle().Intersects(p.getRectangle());
        if (!flag) continue;
        if (rope.getRectangle().Intersects(p.getRectangle())) p.TouchRope = true;
        xna::Rectangle r4 = p.getRectangle();
        r4.X -= tileSize;
        r4.Y -= tileSize;
        r4.Width += tileSize * 2;
        r4.Height += tileSize * 2;
        if (rope.getRectangle().Intersects(r4)) rope.PlayerCalling = true;
        rope.TopPlatformExist = false;
        if (!rope.PlayerOn) {
            xna::Rectangle r6 = rope.getRectangle();
            r6.Y += tileSize;
            r6.Height = tileSize / 2;
            if (p.getRectangle().Intersects(r6)) {
                p.position.Y = (float)r6.Y - p.size.Y;
                if (w.objectMapSolidOverlap(p)) p.position.X = (float)(r6.X + 1);
                p.touchingFloor = true;
                if (p.velocity.Y > Player::maxFallSpeed) {
                    p.DiedByFall = true;
                    p.kill();
                    elevatorsCall();
                }
                p.velocity.Y = 0.0f;
            }
            rope.TopPlatformExist = true;
        }
        rope.move(0.5f);
        rope.update(deltaTime);
        if (rope.playerElevatorCollision(p)) p.OnElevator = true;
        std::vector<Boulder>& bl = w.getBoulders();
        for (int j = 0; j < (int)bl.size(); j++) {
            if (bl[j].type == BoulderType_Dirt && rope.getRectangle().Intersects(bl[j].getRectangle())) {
                bl.erase(bl.begin() + j);
                j--;
            }
        }
    }
    if (p.position.X < 0.0f) {
        p.position.X += (float)((worldWidth - 1) * tileSize);
        camera.X += (float)((worldWidth - 1) * tileSize);
    }
    if (p.position.X > (float)(worldWidth * tileSize)) {
        p.position.X -= (float)((worldWidth - 1) * tileSize);
        camera.X -= (float)(worldWidth * tileSize);  // sic: worldWidth, not worldWidth - 1
    }
    if (p.AddRope) {
        p.AddRope = false;
        ropes.push_back(std::unique_ptr<Rope>(new Rope((int)(p.position.X + p.size.X / 2.0f) / tileSize,
                                                       (int)(p.position.Y + p.size.Y / 2.0f) / tileSize, p.AddRopeLength, &w)));
        logf("x360: rope at %d,%d length %d", ropes.back()->topX(), ropes.back()->topY(), p.AddRopeLength);
    }
    w.uncoverUnknown(xna::Vector2(p.position.X + p.size.X / 2.0f, p.position.Y + p.size.Y / 2.0f));
    p.isOverShop = false;
    p.isOverSavePoint = false;
    for (size_t k = 0; k < scenery.size(); k++) {
        Scenery& s = *scenery[k];
        s.update(deltaTime * g_dev.scen);  // GAME: dev scenery speed also in play (R5)
        if (p.AboveGround) {
            if (s.getSceneryType() == ST_Shop) {
                if (s.getRectangle().Intersects(p.getRectangle())) {
                    p.isOverShop = true;
                    if (keyXHit) {
                        keyXHit = false;
                        keyYHit = false;
                        keyBHit = false;
                        setGameState(GameState::ShopMenu);
                        bool flag2 = false, flag3 = false;
                        const Item* d = p.getCurrentDigItem();
                        if (d && (d->itemType == ItemType::Drill || (d->itemType == ItemType::PickAxe && d->level >= 2))) {
                            flag2 = true;
                            int item3 = p.getItem(ItemType::Drill);
                            if (item3 > -1 && p.getItems()[item3].level >= 2) flag3 = true;
                        }
                        if (!flag2 || !flag3) {  // the 360's "never stuck" money top-up
                            const std::vector<Item>& items = p.getItems();
                            int num4 = 0;
                            for (size_t l = 0; l < items.size(); l++)
                                if ((items[l].usage & ItemUse::Sellable) > 0) num4 += items[l].value / 2;
                            num4 += p.getMoney();
                            if (!flag2) num4 += w.getTotalResourceValue(earthTop, 250, itemValue);
                            else if (!flag3) num4 += w.getTotalResourceValue(250, 600, itemValue);
                            if (!flag2) {
                                for (; num4 < 25000; num4 += 200) p.increaseMoney(200);
                            } else if (!flag3) {
                                for (; num4 < 500000; num4 += 5000) p.increaseMoney(5000);
                            }
                        }
                    }
                }
            } else if (s.getSceneryType() == ST_SavePoint) {
                xna::Rectangle r = s.getRectangle();
                r.X = (int)((float)r.X / 0.96f);
                if (r.Intersects(p.getRectangle())) {
                    p.isOverSavePoint = true;
                    if (keyXHit) {
                        keyXHit = false;
                        keyYHit = false;
                        keyBHit = false;
                        setGameState(GameState::SaveMenu);
                    }
                }
            }
        }
        if (s.getSceneryType() == ST_Tree) {
            s.position.Y = (float)(earthTop + 1) * (float)tileSize;
            s.position.Y -= (float)((sceneryEnv.treeTrunk ? sceneryEnv.treeTrunk->Height() : 0) - 1);
        } else if (s.getSceneryType() == ST_Crystal) {
            xna::Rectangle r = s.getRectangle();
            r.Width = (int)((double)r.Width * 1.5);
            r.Height = (int)((double)r.Height * 1.5);
            if (r.Intersects(p.getRectangle()) && !foundCrystal) {
                foundCrystal = true;
                setGameState(GameState::FoundCrystalMenu);
            }
        }
    }
    w.isBoulderHittingPlayer(p);
    w.update(deltaTime);
    if (keyTRHit) p.setCurrentItem(-1);
    partSys.update(deltaTime, &w);
}

void Minor::elevatorsCall() {
    for (size_t i = 0; i < ropes.size(); i++) ropes[i]->PlayerCalling = true;
    playerEnv.callElevators = false;
}

// ---------------- Draw ----------------

void Minor::Draw(int elapsedMs) {
    cameraSize.X = (float)getScreenWidth();
    cameraSize.Y = (float)getScreenHeight();
    xna::GamePadState state = xna::GamePad::GetState(xna::PlayerIndex::One);
    // K19: CPU ms of this Draw's parts (world, menu, fader, final flush) for main360's slow-frame lines.
    const double d0 = nowMs();
    double d1 = d0, d2 = d0;
    if (!state.IsConnected() && gameState != GameState::SplashScreen) {
        xna::GraphicsDevice::Clear(xna::Color::Black());
        begin(sb_);
        drawMessage(sb_, xna::Vector2(3.0f, 1.0f), "", 1.0f);
        if (guiFonts[getFontSize(18)])
            sb_.DrawString(guiFonts[getFontSize(18)], "Controller 1 has been disconnected...",
                           xna::Vector2((float)(getScreenWidth() / 2) - 196.0f * cfg_.screenScale,
                                        (float)(getScreenHeight() / 2)),
                           xna::Color::White());
        sb_.End();
    } else if (currentMenu) {
        GameState s = gameState;
        if ((s == GameState::LoadMenu || s == GameState::MainMenu || s == GameState::OptionsMenu ||
             s == GameState::SaveMenu || s == GameState::HelpScreen || s == GameState::SplashScreen) &&
            player)
            drawGame(elapsedMs, false, cfg_.helpOnce && s == GameState::HelpScreen);
        d1 = nowMs();
        currentMenu->draw(sb_, elapsedMs);
        d2 = nowMs();
    } else if (gameState == GameState::GameLoop) {
        if (cfg_.lightFirst && player && world) {
            drawGame(elapsedMs, true);  // K22: the black clear comes after the lantern target pass (same pixels)
        } else {
            xna::GraphicsDevice::Clear(xna::Color::Black());
            if (player && world) drawGame(elapsedMs);
        }
        d1 = d2 = nowMs();
    } else {
        d1 = d2 = nowMs();
    }
    if (generalFader > 0.0f) {
        begin(sb_);
        if (player && !player->isDead)
            sb_.Draw(dark, xna::Rectangle(0, 0, getScreenWidth(), getScreenHeight()),
                     xna::Color(255, 255, 255, (uint8_t)(int)(255.0f * generalFader)));
        sb_.End();
    }
    const double d3 = nowMs();
    xna::FlushDraws();  // merged batches go out before the frame is shown
    const double d4 = nowMs();
    lastDrawPartMs[0] = d1 - d0;
    lastDrawPartMs[1] = d2 - d1;
    lastDrawPartMs[2] = d3 - d2;
    lastDrawPartMs[3] = d4 - d3;
}

// K17: the lantern light into rt's alpha inside box (x360fx::lantern_mask_passes): alpha 0, + placed discs, min 0.4,
// + the player's disc. Target pixels, y down, like the Full layer drawn into rt just before.
void Minor::drawLightMask(xna::RenderTarget2D* rt, const xna::Vector2& lp, float size, const float* lanterns,
                          float aspect, const xna::Rectangle& box) {
    const int b[4] = {box.X, box.Y, box.Width, box.Height};
    if (cfg_.maskReuse) {  // perf2 item 6: pass storage reused, quads turned into vertices straight from the pool
        x360fx::lantern_mask_passes_reuse(lp.X, lp.Y, size, lanterns, aspect, rt->Width(), rt->Height(), b, maskPool_,
                                          cfg_.litLean, cfg_.litLean);
        xna::BatchInfo bi2;
        bi2.texture = maskTex_->Handle();
        bi2.target = rt->TargetHandle();
        bi2.effect = nullptr;
        for (size_t pi = 0; pi < maskPool_.count; pi++) {
            const x360fx::MaskPass& p = maskPool_.passes[pi];
            bi2.blend = p.op == x360fx::kMaskSet ? xna::BlendMode::AlphaSet
                      : p.op == x360fx::kMaskMin ? xna::BlendMode::AlphaMin : xna::BlendMode::AlphaAdd;
            maskVerts_.resize(p.quads.size() * 4);
            xna::Vertex* out = maskVerts_.data();
            for (size_t q = 0; q < p.quads.size(); q++) {
                const x360fx::MaskQuad& mq = p.quads[q];
                for (int k = 0; k < 4; k++, out++) {
                    out->x = mq.x[k];
                    out->y = mq.y[k];
                    out->u = 0.5f;
                    out->v = 0.5f;
                    const float a = mq.a[k];
                    const uint32_t a8 = (uint32_t)std::lround((a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a) * 255.0f);
                    out->rgba = 0x00FFFFFFu | (a8 << 24);
                }
            }
            xna::SubmitQuads(bi2, maskVerts_.data(), (int)p.quads.size());
            lastMaskQuads += (int)p.quads.size();
        }
        return;
    }
    x360fx::lantern_mask_passes(lp.X, lp.Y, size, lanterns, aspect, rt->Width(), rt->Height(), b, maskPasses_,
                                cfg_.litLean, cfg_.litLean);
    xna::BatchInfo bi;
    bi.texture = maskTex_->Handle();
    bi.target = rt->TargetHandle();
    bi.effect = nullptr;
    for (const x360fx::MaskPass& p : maskPasses_) {
        bi.blend = p.op == x360fx::kMaskSet ? xna::BlendMode::AlphaSet
                 : p.op == x360fx::kMaskMin ? xna::BlendMode::AlphaMin : xna::BlendMode::AlphaAdd;
        maskVerts_.resize(p.quads.size() * 4);
        for (size_t q = 0; q < p.quads.size(); q++)
            for (int k = 0; k < 4; k++) {
                xna::Vertex& v = maskVerts_[q * 4 + k];
                v.x = p.quads[q].x[k];
                v.y = p.quads[q].y[k];
                v.u = 0.5f;
                v.v = 0.5f;
                const float a = p.quads[q].a[k];
                const uint32_t a8 = (uint32_t)std::lround((a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a) * 255.0f);
                v.rgba = 0x00FFFFFFu | (a8 << 24);
            }
        xna::SubmitQuads(bi, maskVerts_.data(), (int)p.quads.size());
        lastMaskQuads += (int)p.quads.size();
    }
}

DirtAtlasCheck Minor::checkDirtAtlas(bool backBuffer) {
    DirtAtlasCheck sum;
    if (!dirtAtlasOn()) return sum;
    xna::RenderTarget2D* targets[2] = {shaderRenderTarget_.get(), nullptr};
    sum.ran = true;
    int runs = 0;
    for (int i = 0; i < 2; i++) {
        if (i == 0 && !targets[0]) continue;
        if (i == 1 && !backBuffer) continue;
        const DirtAtlasCheck c = x360::checkDirtAtlas(sb_, viewMatrix(), targets[i]);
        runs++;
        sum.ran = sum.ran && c.ran;
        sum.px += c.px;
        sum.covered += c.covered;
        sum.diff += c.diff;
        sum.maxDiff = std::max(sum.maxDiff, c.maxDiff);
        sum.tiles += c.tiles;
    }
    if (!runs) sum.ran = false;
    return sum;
}

void Minor::dropDirtAtlas() {
    if (worldGfx.dirtAtlas == dirtAtlas_.get()) worldGfx.dirtAtlas = nullptr;
    dirtAtlas_.reset();
}

// ---------------- X1: cheaper exact routes of the lantern shader (objectives/X1_report.md) ----------------

namespace {
// GAME: X1 E3 constant-alpha programs: the lit texel with alpha 1 (inside the player's inner ellipse the shader's
// saturate(light) is 1) or 0.4 (inside a placed inner ellipse outside the player's reach: min(..., 0.4) = 0.4). Same
// vertex outputs as lantern.vert.cg; the 0.4 literal is lantern.frag.cg's own (the boot self-check compares them).
const char* const kLanternConstVert = R"CG(// lantern_one / lantern_cap (port's own, X1): plain sprite transform.
void main(float2 aPos, float2 aUv, float4 aCol,
          uniform float4 uXform,
          out float4 vPos : POSITION, out float2 vUv : TEXCOORD0) {
    float2 ndc = aPos * uXform.xy + uXform.zw;
    vPos = float4(ndc.x, ndc.y, 0.0, 1.0);
    vUv = aUv;
}
)CG";
const char* const kLanternOneFrag = R"CG(// lantern_one (port's own, X1): lit texel, alpha 1.
float4 main(float2 vUv : TEXCOORD0, uniform sampler2D uTex) : COLOR {
    float4 lit = tex2D(uTex, vUv);
    return float4(lit.x, lit.y, lit.z, 1.0);
}
)CG";
const char* const kLanternCapFrag = R"CG(// lantern_cap (port's own, X1): lit texel, alpha 0.4 (lantern.frag.cg's placed cap).
float4 main(float2 vUv : TEXCOORD0, uniform sampler2D uTex) : COLOR {
    float4 lit = tex2D(uTex, vUv);
    return float4(lit.x, lit.y, lit.z, 0.4);
}
)CG";
// GAME: X1 E4 vertex side = shaders/lantern.vert.cg verbatim (vScreen must be computed the same way).
const char* const kLanternRimVert = R"CG(// lantern.fxo vertex side for the K6 shim (aPos in target pixels, uXform maps them to NDC). vScreen = top-left-origin
// screen uv, which the light math uses, so the lit render target may be sampled with any v orientation through vUv.
void main(float2 aPos, float2 aUv, float4 aCol,
          uniform float4 uXform,
          out float4 vPos : POSITION, out float2 vUv : TEXCOORD0, out float2 vScreen : TEXCOORD1) {
    float2 ndc = aPos * uXform.xy + uXform.zw;
    vPos = float4(ndc.x, ndc.y, 0.0, 1.0);
    vUv = aUv;
    vScreen = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
}
)CG";
// GAME: X1 E4 rim programs: lantern.frag.cg with only the terms that can be non-zero in the rect. Same statements, same
// order, same literals as lantern.frag.cg for every kept term; `base` = placed before the first kept lantern (0, or 0.4
// when the rect lies inside a placed inner ellipse). Vertex side = lantern.vert.cg unchanged (same vScreen as E3).
static std::string lanternRimFrag(int n, bool player) {
    std::string s = "float4 main(float2 vUv : TEXCOORD0, float2 vScreen : TEXCOORD1,\n"
                    "            uniform sampler2D uTex, uniform float aspectRatio, uniform float base";
    if (player) s += ", uniform float size, uniform float2 lanternPosition";
    if (n > 0) s += ", uniform float4 lanterns[" + std::to_string(n) + "]";
    s += ") : COLOR {\n"
         "    float4 lit = tex2D(uTex, vUv);\n"
         "    float ua = vScreen.x * aspectRatio;\n"
         "    float placed = base;\n";
    for (int i = 0; i < n; i++) {
        const std::string k = std::to_string(i);
        s += "    {\n        float4 l = lanterns[" + k + "];\n"
             "        float dy = l.y - vScreen.y;\n"
             "        float dx = l.x * aspectRatio - ua;\n"
             "        float len = sqrt(abs(dx * dx + dy * dy));\n"
             "        float f = min(max(1.0 - (len - l.z) * 100.0, 0.0) + placed, 0.4);\n"
             "        if (l.z + 0.01 > len) placed = f;\n    }\n";
    }
    s += "    float light = placed;\n";
    if (player)
        s += "    float py = lanternPosition.y - vScreen.y;\n"
             "    float px = lanternPosition.x * aspectRatio - ua;\n"
             "    float plen = sqrt(abs(px * px + py * py));\n"
             "    if (size + 0.01 >= plen) light = max(1.0 - (plen - size) * 100.0, 0.0) + placed;\n";
    s += "    return float4(lit.x, lit.y, lit.z, saturate(light));\n}\n";
    return s;
}
}  // namespace

// GAME: X1 E4: compile the five rim programs once (at load); all or nothing, false = E3 is used.
bool Minor::ensureLanternRimFx() {
    if (lanternRimTried_) return lanternRim_[1] != nullptr;
    lanternRimTried_ = true;
    for (int n = 0; n <= 2; n++)
        for (int p = 0; p <= 1; p++) {
            if (n == 0 && p == 0) continue;
            const std::string name = "lantern_rim" + std::to_string(n) + (p ? "p" : "");
            std::unique_ptr<xna::Effect> fx(new xna::Effect(name.c_str(), kLanternRimVert, lanternRimFrag(n, p != 0).c_str()));
            if (!fx->Handle()) { for (auto& e : lanternRim_) e.reset(); return false; }
            lanternRim_[n * 2 + p] = std::move(fx);
        }
    return true;
}

bool Minor::ensureLanternConstFx() {
    if (lanternOne_ && lanternCap_) return true;
    lanternOne_.reset(new xna::Effect("lantern_one", kLanternConstVert, kLanternOneFrag));
    lanternCap_.reset(new xna::Effect("lantern_cap", kLanternConstVert, kLanternCapFrag));
    if (!lanternOne_->Handle() || !lanternCap_->Handle()) {
        lanternOne_.reset();
        lanternCap_.reset();
        return false;
    }
    return true;
}

// GAME: X1 composite (see minor.h). Every rect is drawn exactly like the original one-box composite (same source
// rect rule, same blend), so a pixel's texel and vScreen come from the same mapping; the rects are disjoint.
void Minor::drawLightComposite(xna::SpriteBatch& sb, const xna::Texture2D* tex, int texH, bool flipV, int route,
                               const xna::Vector2& lp, float size, const float* lanterns, float aspect, int W, int H,
                               const std::vector<xna::Rectangle>& rects) {
    const bool count = cfg_.drawTiming && log;
    auto quad = [&](const xna::Rectangle& r) {
        const xna::Rectangle src(r.X, flipV ? texH - r.Y - r.Height : r.Y, r.Width, r.Height);
        sb.Draw(tex, r, &src, xna::Color::White(), 0.0f, xna::Vector2(),
                flipV ? xna::SpriteEffects_FlipVertically : xna::SpriteEffects_None, 0.0f);
    };
    auto begin = [&](xna::Effect* fx) { sb.Begin(xna::SpriteSortMode::Deferred, xna::BlendMode::Alpha, nullptr, fx); };
    if (route < 0 || !lanternEffect_ || route <= 1) {  // mask path (plain alpha) / rung 4 / E1: one program, all rects
        begin(route < 0 ? nullptr : lanternEffect_);
        for (const xna::Rectangle& r : rects) quad(r);
        sb.End();
        return;
    }
    lanBuf_.resize(4 * x360fx::kLanterns);
    // SetValue flushes the framework's batches, not the SpriteBatch queue: every uniform change sits between End/Begin.
    auto setMask = [&](unsigned mask) {
        x360fx::lantern_masked(lanterns, mask, lanBuf_.data());
        lanternEffect_->SetValue("lanterns", lanBuf_);
    };
    // Shade rects grouped by cull mask (stable: the order inside a group does not matter, rects are disjoint).
    auto drawGroups = [&]() {
        std::stable_sort(groupBuf_.begin(), groupBuf_.end(),
                         [](const std::pair<unsigned, xna::Rectangle>& a, const std::pair<unsigned, xna::Rectangle>& b) {
                             return a.first < b.first;
                         });
        for (size_t i = 0; i < groupBuf_.size();) {
            const unsigned m = groupBuf_[i].first;
            setMask(m);
            begin(lanternEffect_);
            for (; i < groupBuf_.size() && groupBuf_[i].first == m; i++) quad(groupBuf_[i].second);
            sb.End();
            if (count) x1Groups_++;
        }
    };
    groupBuf_.clear();
    bool split = route >= 3;
    const bool e4 = route >= 4 && ensureLanternRimFx();
    if (split) {
        splitIn_.clear();
        for (const xna::Rectangle& r : rects) {
            splitIn_.push_back(r.X); splitIn_.push_back(r.Y); splitIn_.push_back(r.Width); splitIn_.push_back(r.Height);
        }
        split = x360fx::lantern_split(lp.X, lp.Y, size, lanterns, aspect, W, H, splitIn_.data(), (int)rects.size(),
                                      cfg_.lightBand, splitBuf_, splitScratch_, 2.0, e4);
        if (!split && count) x1Fallback_++;
    }
    if (!split) {  // E2: per K23 rect, the placed lanterns whose box reaches it
        for (const xna::Rectangle& r : rects)
            groupBuf_.push_back(std::make_pair(x360fx::lantern_cull_mask(lanterns, aspect, W, H, r.X, r.Y, r.Width,
                                                                         r.Height), r));
        drawGroups();
    } else {
        const bool fx = !cfg_.lightNoFx && ensureLanternConstFx();
        long px[3] = {};
        int nOne = 0;
        unsigned capLanterns = 0;
        for (const x360fx::SplitRect& q : splitBuf_) {
            px[q.cls] += (long)q.w * q.h;
            if (q.cls == x360fx::kSplitOne) nOne++;
            else if (q.cls == x360fx::kSplitCap) capLanterns |= 1u << q.lantern;
            else groupBuf_.push_back(std::make_pair(q.mask, xna::Rectangle(q.x, q.y, q.w, q.h)));
        }
        if (count) {
            for (int k = 0; k < 3; k++) x1Px_[k] += px[k];
            x1Rects_ += (long)splitBuf_.size();
        }
        // Alpha 1: lantern_one, or the lantern program with every placed lantern off (light >= 1 -> saturate 1).
        if (nOne) {
            if (!fx) setMask(0);
            begin(fx ? lanternOne_.get() : lanternEffect_);
            for (const x360fx::SplitRect& q : splitBuf_)
                if (q.cls == x360fx::kSplitOne) quad(xna::Rectangle(q.x, q.y, q.w, q.h));
            sb.End();
        }
        // Alpha 0.4: lantern_cap, or per lantern i the program with only i on and size -1 (the player never inside).
        if (capLanterns && fx) {
            begin(lanternCap_.get());
            for (const x360fx::SplitRect& q : splitBuf_)
                if (q.cls == x360fx::kSplitCap) quad(xna::Rectangle(q.x, q.y, q.w, q.h));
            sb.End();
        } else if (capLanterns) {
            lanternEffect_->SetValue("size", -1.0f);
            for (int i = 0; i < x360fx::kLanterns; i++) {
                if (!(capLanterns & (1u << i))) continue;
                setMask(1u << i);
                begin(lanternEffect_);
                for (const x360fx::SplitRect& q : splitBuf_)
                    if (q.cls == x360fx::kSplitCap && q.lantern == i) quad(xna::Rectangle(q.x, q.y, q.w, q.h));
                sb.End();
            }
            lanternEffect_->SetValue("size", size);
        }
        if (cfg_.lightNoShade) {
            // diagnostic (switch_lantern_noshade): rims not drawn, for timing only (wrong picture)
        } else if (!e4) {
            drawGroups();  // the rims: lantern.frag.cg, culled uniforms
        } else {
            // GAME: X1 E4: rim rects sorted by (placed count, player, base, mask); each run uses its own small program.
            std::vector<const x360fx::SplitRect*> rim;
            for (const x360fx::SplitRect& q : splitBuf_)
                if (q.cls != x360fx::kSplitOne && q.cls != x360fx::kSplitCap) rim.push_back(&q);
            auto key = [](const x360fx::SplitRect* q) {
                return ((unsigned long long)q->mask << 4) | (q->player ? 2u : 0u) | (q->base ? 1u : 0u);
            };
            std::stable_sort(rim.begin(), rim.end(), [&](const x360fx::SplitRect* a, const x360fx::SplitRect* b) {
                return key(a) < key(b);
            });
            for (size_t i = 0; i < rim.size();) {
                const x360fx::SplitRect& f = *rim[i];
                const unsigned long long k = key(rim[i]);
                int N = 0;
                for (int b = 0; b < x360fx::kLanterns; b++) N += (f.mask >> b) & 1u;
                const int p = f.player ? 1 : 0;
                xna::Effect* prog = (N <= 2 && (N || p)) ? lanternRim_[N * 2 + p].get() : nullptr;
                if (!prog) {
                    setMask(f.mask);
                    prog = lanternEffect_;
                } else {
                    prog->SetValue("aspectRatio", aspect);
                    prog->SetValue("base", f.base ? x360fx::kPlacedCap : 0.0f);
                    if (p) { prog->SetValue("size", size); prog->SetValue("lanternPosition", lp); }
                    if (N) {
                        rimBuf_.clear();
                        for (int b = 0; b < x360fx::kLanterns; b++)
                            if (f.mask & (1u << b))
                                rimBuf_.insert(rimBuf_.end(), {lanterns[4 * b], lanterns[4 * b + 1], lanterns[4 * b + 2], 0.0f});
                        prog->SetValue("lanterns", rimBuf_);
                    }
                }
                begin(prog);
                for (; i < rim.size() && key(rim[i]) == k; i++)
                    quad(xna::Rectangle(rim[i]->x, rim[i]->y, rim[i]->w, rim[i]->h));
                sb.End();
                if (count) x1Groups_++;
            }
        }
    }
    lanBuf_.assign(lanterns, lanterns + 4 * x360fx::kLanterns);  // back to the frame's full uniforms
    lanternEffect_->SetValue("lanterns", lanBuf_);
}

// GAME: X1 boot self-check (switch_lantern_check). Six game-like light scenes; the lit target holds a fixed rgb pattern
// (and rung 3's mask in its alpha), the destination a fixed dirt pattern; every variant composites into an FBO and the
// back buffer, which are read back and compared per channel with rung 4 (one box). Expect 0 for E1/E2/E3, <= 2 LSB
// for rung 3. The caller clears the back buffer afterwards.
std::vector<Minor::LightCheck> Minor::checkLanternRoutes() {
    std::vector<LightCheck> out;
    if (!lanternEffect_ || !shaderRenderTarget_) return out;
    const int W = shaderRenderTarget_->Width(), H = shaderRenderTarget_->Height();
    const float aspect = (float)getScreenWidth() / (float)getScreenHeight();
    const bool flipV = cfg_.rtFlipV != xna::GetBackend()->RenderTargetFlipsV();
    const bool haveFx = ensureLanternConstFx();
    struct Variant { const char* name; int route; bool noFx, k23; };
    const Variant vars[7] = {{"rung4", 0, false, false}, {"e1", 1, false, true},  {"e2", 2, false, true},
                             {"e3", 3, false, true},     {"e3nofx", 3, true, true}, {"e4", 4, false, true}, {"rung3", -1, false, true}};
    out.resize(7);
    for (int v = 0; v < 7; v++) out[v].name = vars[v].name;
    if (!haveFx) out[3].name = "e3(nofx: fx not compiled)";
    // Patterns: lit rgb changes slowly (a sub-texel uv difference cannot round differently), dirt is unlike it.
    std::vector<uint8_t> a((size_t)W * H * 4), b((size_t)W * H * 4);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint8_t* p = &a[((size_t)y * W + x) * 4];
            uint8_t* q = &b[((size_t)y * W + x) * 4];
            p[0] = (uint8_t)(x * 255 / W); p[1] = (uint8_t)(y * 255 / H); p[2] = (uint8_t)(255 - (x + y) * 255 / (W + H));
            p[3] = 255;
            q[0] = (uint8_t)(40 + ((x / 16 + y / 16) & 1) * 120); q[1] = (uint8_t)(200 - y * 160 / H); q[2] = 30;
            q[3] = 255;
        }
    std::unique_ptr<xna::Texture2D> litPat(new xna::Texture2D(W, H, a.data()));
    std::unique_ptr<xna::Texture2D> dirtPat(new xna::Texture2D(W, H, b.data()));
    std::unique_ptr<xna::RenderTarget2D> litRt(new xna::RenderTarget2D(W, H));
    std::unique_ptr<xna::RenderTarget2D> dst(new xna::RenderTarget2D(W, H));
    if (!litPat->Handle() || !dirtPat->Handle() || !litRt->TargetHandle() || !dst->TargetHandle()) return out;
    // Saved uniforms and state (restored at the end).
    std::vector<float> savedLan, savedSize, savedPos, savedAsp;
    if (const std::vector<float>* g = lanternEffect_->GetValue("lanterns")) savedLan = *g;
    if (const std::vector<float>* g = lanternEffect_->GetValue("size")) savedSize = *g;
    if (const std::vector<float>* g = lanternEffect_->GetValue("lanternPosition")) savedPos = *g;
    if (const std::vector<float>* g = lanternEffect_->GetValue("aspectRatio")) savedAsp = *g;
    const bool savedNoFx = cfg_.lightNoFx;
    const bool savedTiming = cfg_.drawTiming;
    cfg_.drawTiming = false;  // no draw_ms counters from the check
    const int savedMaskQuads = lastMaskQuads;
    xna::RenderTarget2D* prev = xna::GraphicsDevice::GetRenderTarget();
    const double t0 = nowMs();
    // Scenes: size = (oil tiles * 48 + 20) / 725 as the host test's game-like set; placed lanterns 5 / 4.5 tiles.
    struct Scene { float tiles, px, py; float l[2][3]; };
    const float D5 = 240.0f / 725.0f, D45 = 216.0f / 725.0f;
    const Scene scenes[6] = {{2.0f, 0.5f, 0.5f, {{0, 0, 0}, {0, 0, 0}}},
                             {4.0f, 0.48f, 0.55f, {{0.3f, 0.35f, D5}, {0, 0, 0}}},
                             {7.0f, 0.52f, 0.45f, {{0.3f, 0.35f, D5}, {0.78f, 0.62f, D45}}},
                             {3.0f, 0.5f, 0.5f, {{0.56f, 0.5f, D5}, {0, 0, 0}}},
                             {5.0f, 0.5f, 0.52f, {{0.98f, 0.1f, D45}, {0.05f, 0.9f, D5}}},
                             {-1.0f, 0.5f, 0.5f, {{0.3f, 0.35f, D5}, {0.62f, 0.55f, D45}}}};
    std::vector<uint8_t> ref, pix;
    std::vector<int> rbuf;
    double sum[7][4] = {};
    for (int s = 0; s < 6; s++) {
        const Scene& sc = scenes[s];
        std::vector<float> lan(4 * x360fx::kLanterns, 0.0f);
        for (int i = 0; i < 2; i++) { lan[4 * i] = sc.l[i][0]; lan[4 * i + 1] = sc.l[i][1]; lan[4 * i + 2] = sc.l[i][2]; }
        const float size = sc.tiles < 0.0f ? 0.0f : (sc.tiles * 48.0f + 20.0f) / 725.0f;  // -1 = above ground (0)
        const xna::Vector2 lp(sc.px, sc.py);
        lanternEffect_->SetValue("lanterns", lan);
        lanternEffect_->SetValue("lanternPosition", lp);
        lanternEffect_->SetValue("size", size);
        lanternEffect_->SetValue("aspectRatio", aspect);
        int bx[4];
        x360fx::lantern_box(lp.X, lp.Y, size, lan.data(), aspect, W, H, bx);
        const xna::Rectangle box(bx[0], bx[1], bx[2], bx[3]);
        std::vector<xna::Rectangle> boxRects, k23;
        if (box.Width > 0 && box.Height > 0) boxRects.push_back(box);
        x360fx::lantern_disc_rects(lp.X, lp.Y, size, lan.data(), aspect, W, H, rbuf);
        for (size_t i = 0; i + 3 < rbuf.size(); i += 4) k23.push_back(xna::Rectangle(rbuf[i], rbuf[i + 1], rbuf[i + 2], rbuf[i + 3]));
        // Lit target: the rgb pattern with alpha 0 (lean), then rung 3's mask into its alpha (rgb untouched).
        xna::GraphicsDevice::SetRenderTarget(litRt.get());
        xna::GraphicsDevice::Clear(xna::Color::Transparent());
        sb_.Begin(xna::SpriteSortMode::Deferred, xna::BlendMode::AlphaRgb, nullptr, nullptr);
        sb_.Draw(litPat.get(), xna::Rectangle(0, 0, W, H), xna::Color::White());
        sb_.End();
        if (maskTex_ && box.Width > 0) drawLightMask(litRt.get(), lp, size, lan.data(), aspect, box);
        for (int t = 0; t < 2; t++) {  // FBO, then the back buffer (the game's composite target)
            xna::RenderTarget2D* target = t == 0 ? dst.get() : nullptr;
            for (int v = 0; v < 7; v++) {
                const Variant& vr = vars[v];
                if (vr.route < 0 && !maskTex_) continue;
                xna::GraphicsDevice::SetRenderTarget(target);
                sb_.Begin(xna::SpriteSortMode::Deferred, xna::BlendMode::None, nullptr, nullptr);
                sb_.Draw(dirtPat.get(), xna::Rectangle(0, 0, W, H), xna::Color::White());
                sb_.End();
                cfg_.lightNoFx = vr.noFx;
                drawLightComposite(sb_, litRt.get(), H, flipV, vr.route, lp, size, lan.data(), aspect, W, H,
                                   vr.k23 ? k23 : boxRects);
                xna::FlushDraws();
                if (!xna::GetBackend()->ReadTargetPixels(target ? target->TargetHandle() : 0, 0, 0, W, H, &pix)) continue;
                if (v == 0) { ref = pix; out[0].ran = true; out[0].px += (long)W * H; continue; }
                if (ref.size() != pix.size()) continue;
                LightCheck& c = out[v];
                c.ran = true;
                for (size_t i = 0; i < pix.size(); i += 4) {
                    c.px++;
                    bool any = false;
                    for (int k = 0; k < 4; k++) {
                        const int d = std::abs((int)pix[i + k] - (int)ref[i + k]);
                        if (d) any = true;
                        if (d > c.maxDiff[k]) c.maxDiff[k] = d;
                        sum[v][k] += d;
                    }
                    if (any) c.diffPx++;
                }
            }
        }
    }
    for (int v = 0; v < 7; v++)
        for (int k = 0; k < 4; k++) out[v].meanDiff[k] = out[v].px ? sum[v][k] / (double)out[v].px : 0.0;
    const double ms = nowMs() - t0;
    for (LightCheck& c : out) c.ms = ms;
    xna::GraphicsDevice::SetRenderTarget(prev);
    if (!savedLan.empty()) lanternEffect_->SetValue("lanterns", savedLan);
    if (!savedSize.empty()) lanternEffect_->SetValue("size", savedSize[0]);
    if (savedPos.size() >= 2) lanternEffect_->SetValue("lanternPosition", xna::Vector2(savedPos[0], savedPos[1]));
    if (!savedAsp.empty()) lanternEffect_->SetValue("aspectRatio", savedAsp[0]);
    cfg_.lightNoFx = savedNoFx;
    cfg_.drawTiming = savedTiming;
    lastMaskQuads = savedMaskQuads;
    xna::FlushDraws();
    return out;
}

int Minor::warmUp() {
    xna::FlushDraws();
    const xna::Effect* fx[5] = {nullptr, emptyParallax_, grassSway_, lanternEffect_, treeReveal_.get()};
    const xna::Texture2D* tex[5] = {whiteTexture, worldGfx.tileTextures[1], sceneryEnv.textures[2], whiteTexture,
                                    sceneryEnv.treeLeaves};
    const uint32_t rt = shaderRenderTarget_ ? shaderRenderTarget_->TargetHandle() : 0;
    xna::Vertex v[4];
    const float xs[4] = {0, 1, 1, 0}, ys[4] = {0, 0, 1, 1};
    for (int k = 0; k < 4; k++) {
        v[k].x = xs[k]; v[k].y = ys[k]; v[k].u = xs[k]; v[k].v = ys[k];
        v[k].rgba = 0;  // alpha 0: Alpha and Additive blends leave the pixel unchanged
    }
    int n = 0;
    auto draw = [&](const xna::Texture2D* t, const xna::Effect* e, xna::BlendMode b, uint32_t target) {
        if (!t) return;
        xna::BatchInfo bi;
        bi.texture = t->Handle();
        bi.effect = e;
        bi.blend = b;
        bi.target = target;
        xna::SubmitQuads(bi, v, 1);
        xna::FlushDraws();
        n++;
    };
    for (int i = 0; i < 5; i++) {
        if (i > 0 && !fx[i]) continue;
        for (int targetKind = 0; targetKind < 2; targetKind++) {
            if (targetKind == 1 && !rt) continue;
            draw(tex[i], fx[i], xna::BlendMode::Alpha, targetKind ? rt : 0);
            draw(tex[i], fx[i], xna::BlendMode::Additive, targetKind ? rt : 0);
        }
    }
    // GAME: X1 E3 constant-alpha programs (back buffer, Alpha: the composite's only use). They write one texel of
    // the lit target at (0, 0) with alpha 1 / 0.4: the caller clears the back buffer afterwards.
    if (cfg_.lightRoute >= 3 && lanternOne_ && lanternCap_ && shaderRenderTarget_) {
        draw(shaderRenderTarget_.get(), lanternOne_.get(), xna::BlendMode::Alpha, 0);
        draw(shaderRenderTarget_.get(), lanternCap_.get(), xna::BlendMode::Alpha, 0);
    }
    if (cfg_.lightRoute >= 4 && shaderRenderTarget_)  // X1 E4 rim programs
        for (auto& fx : lanternRim_)
            if (fx) draw(shaderRenderTarget_.get(), fx.get(), xna::BlendMode::Alpha, 0);
    if (rt && maskTex_) {  // the K17 mask blends (alpha channel only, render target)
        draw(maskTex_.get(), nullptr, xna::BlendMode::AlphaSet, rt);
        draw(maskTex_.get(), nullptr, xna::BlendMode::AlphaAdd, rt);
        draw(maskTex_.get(), nullptr, xna::BlendMode::AlphaMin, rt);
        draw(maskTex_.get(), nullptr, xna::BlendMode::AlphaRgb, rt);  // K22 lit layer blend
    }
    return n;
}

void Minor::drawGame(int elapsedMs, bool clearBackBuffer, bool updateOnly) {
    if ((!gameRunning && gameState == GameState::GameLoop) || !player || !world) {
        if (clearBackBuffer) xna::GraphicsDevice::Clear(xna::Color::Black());
        return;
    }
    Player& p = *player;
    World& w = *world;
    xna::SpriteBatch& sb = sb_;
    float num = (float)elapsedMs;
    float num2 = num / 1000.0f;
    xna::Vector2 val = camera - (p.position - cameraSize / 2.0f);
    int num3 = 10;
    if (firstCameraPan) {
        p.AboveGround = true;
        num3 = 100;
        if (val.Y > (float)(-4 * tileSize)) firstCameraPan = false;
    } else {
        num3 = 7;
    }
    xna::Vector2 val2 = p.position - cameraSize / 2.0f;
    if (!firstCameraPan) {
        if (p.AboveGround) {
            if (val2.Y + cameraSize.Y > (float)((earthTop + 6) * tileSize)) {
                val2.Y = (float)((earthTop + 6) * tileSize) - cameraSize.Y;
                num3 = 50;
            }
        } else if (val2.Y < (float)((earthTop - 1) * tileSize)) {
            val2.Y = (float)((earthTop - 1) * tileSize);
            num3 = 50;
        }
    }
    if (gameState == GameState::MainMenu) val2.Y = (float)(15 * tileSize);
    if (gameState == GameState::SaveMenu) { val2.Y = (float)(10 * tileSize); val2.X += (float)(5 * tileSize); }
    if (gameState == GameState::LoadMenu) { val2.Y = (float)(18 * tileSize); val2.X -= (float)(10 * tileSize); }
    if (gameState == GameState::OptionsMenu) { val2.Y = (float)(12 * tileSize); val2.X += (float)(20 * tileSize); }
    auto screenCam = [&](int n) {  // TutorialScreen / HelpScreen fly-over spots (screen numbers 2..6)
        if (n == 2) { val2.Y = (float)(38 * tileSize); val2.X -= (float)(7 * tileSize); }
        if (n == 3) { val2.Y = (float)(38 * tileSize); val2.X += (float)(13 * tileSize); }
        if (n == 4) val2.Y = (float)(41 * tileSize);
        if (n == 5) val2.Y = (float)(38 * tileSize);
        if (n == 6) { val2.Y = (float)(42 * tileSize); val2.X += (float)(25 * tileSize); }
    };
    if (gameState == GameState::TutorialScreen && currentMenu) {
        int screenNumber = tutorialPageHook ? tutorialPageHook(currentMenu.get()) : -1;  // the page shown (C# getScreenNumber)
        if (screenNumber < 0) screenNumber = tutorialScreen;
        num3 = 40;
        if (screenNumber < 7) {
            val2.Y = (float)(25 * tileSize);
            val2.X += (float)tileSize;
            screenCam(screenNumber);
        }
    }
    if (gameState == GameState::HelpScreen && currentMenu && currentMenu->getState() == GameState::HelpScreen) {
        num3 = 40;
        val2.X = (float)((int)((float)(worldWidth / 2) - 5.0f * kGameScale) * tileSize);
        val2.Y = (float)(25 * tileSize);
        val2.X -= (float)(9 * tileSize);
        screenCam(helpScreenNumber(currentMenu.get()));
    }
    if (gameState == GameState::Credits) { val2.Y = (float)(7 * tileSize); val2.X -= (float)(10 * tileSize); }
    if (gameState == GameState::FoundCrystalMenu && currentMenu && crystalCameraHook && crystalCameraHook(currentMenu.get())) {
        val2.Y = (float)(7 * tileSize);
        val2.X -= (float)(10 * tileSize);
    }
    {
        double num4 = camera.X, num5 = camera.Y;
        num4 = num4 * (double)(num3 - 1) + (double)val2.X;
        num4 /= (double)num3;
        num5 = num5 * (double)(num3 - 1) + (double)val2.Y;
        num5 /= (double)num3;
        xna::Vector2 val3((float)num4 - camera.X, (float)num5 - camera.Y);
        camera += val3;
    }
    totalTimeMS += (int)num;
    sceneryEnv.totalTimeMS = totalTimeMS;
    float num6 = (float)std::sin((double)totalTimeMS * 0.01) + 1.0f;
    if (p.position.Y < (float)((earthTop + 1) * tileSize) || gameState != GameState::GameLoop) num6 = 0.0f;
    if (num6 > 0.0f && screenShake > 0.0f) {  // GAME: rumbleScale / shakeScale = Options sliders (1 = original)
        playerEnv.rumbleAmount = screenShake / 15.0f * rumbleScale;
        if (playerEnv.rumbleAmount > 1.0f) playerEnv.rumbleAmount = 1.0f;
    }
    const float shk = screenShake * shakeScale;
    camera.X += num6 * shk * (float)rnd.NextDouble() - num6 * shk / 2.0f;
    camera.Y += num6 * shk * (float)rnd.NextDouble() - num6 * shk / 2.0f;
    if (borderVisibleFix) {
        if (camera.X < 24.0f) camera.X = 24.0f;
        if (camera.X + cameraSize.X > (float)((worldWidth - 1) * tileSize - 8))
            camera.X = (float)((worldWidth - 1) * tileSize) - cameraSize.X - 8.0f;
    } else {
        if (camera.X < (float)(2 * tileSize)) camera.X = (float)(2 * tileSize);
        if (camera.X + cameraSize.X > (float)((worldWidth - 2) * tileSize))
            camera.X = (float)((worldWidth - 2) * tileSize) - cameraSize.X;
    }
    // GAME: S2 helpOnce: the first of the Help screen's two drawGame calls only advances camera/time/rnd (same sequence as
    // the original), the second draws; two full world passes a frame made help page 2 cost 21 ms.
    if (updateOnly) return;
    static std::vector<float> lanterns;  // R9: reused, no per-frame allocation
    lanterns.assign(40, 0.0f);  // lanternPositions + lanternDistances packed (x, y, dist, 0)
    for (int i = 0; i < 10; i++) {
        xna::Vector2 a = lanternsPos[i] - camera;
        a = a / cameraSize;
        if (gameState == GameState::GameLoop && lanternsDist[i] <= 4.5f * (float)tileSize) {
            lanternsDist[i] -= num2 * (float)tileSize;
            if (lanternsDist[i] < 0.0f) lanternsDist[i] = -1.0f;
        }
        lanterns[4 * i] = a.X;
        lanterns[4 * i + 1] = a.Y;
        lanterns[4 * i + 2] = lanternsDist[i] / (float)getScreenHeight();
    }
    xna::Vector2 lp((p.position.X + p.size.X / 2.0f - camera.X) / cameraSize.X,
                    (p.position.Y + p.size.Y / 2.0f - camera.Y) / cameraSize.Y);
    float value = (p.getLanternDistance() * p.getLanternOilPercent() * (float)tileSize + p.size.X / 2.0f) /
                  (float)getScreenHeight();
    if (p.position.Y < (float)((earthTop + 1) * tileSize)) value = 0.0f;
    if (p.getLanternOilPercent() <= 0.0f) value = 0.0f;
    value *= g_dev.light;  // GAME: dev light radius scale (1 = original)
    // K24: the sky rect drawn below (same expressions); dirt wholly under it is never seen (skyCull, minor.h).
    xna::Rectangle skyRect;
    const xna::Rectangle* skyCover = nullptr;
    if (cfg_.skyCull && skyTexture && skyTexture->Opaque()) {
        skyRect.Y = (int)(0.0f - camera.Y);
        skyRect.Height = (earthTop + 1) * tileSize;
        skyRect.X = (int)(0.0f - camera.X);
        skyRect.Width = worldWidth * tileSize;
        if (skyRect.Y + skyRect.Height >= 0) skyCover = &skyRect;
    }
    const bool timing = cfg_.drawTiming && log;
    double t0 = timing ? nowMs() : 0.0, t1 = t0, t2 = t0, t3 = t0;
    const bool exactLight = cfg_.lightExact || !maskTex_;
    lastMaskQuads = 0;
    std::fill(lastLitMs, lastLitMs + 6, 0.0);
    if (cfg_.lantern && shaderRenderTarget_ && (exactLight ? lanternEffect_ != nullptr : true)) {
        const float aspect = (float)getScreenWidth() / (float)getScreenHeight();
        if (lanternEffect_) {  // the shader's uniforms (also read by the tests on the mask path)
            lanternEffect_->SetValue("lanterns", lanterns);
            lanternEffect_->SetValue("lanternPosition", lp);
            lanternEffect_->SetValue("size", value);
            lanternEffect_->SetValue("aspectRatio", aspect);
        }
        // Full layer into the render target, unlit Dirt layer on the back buffer, the target through the lantern mask
        // (Minor.cs 3009-3033: an Immediate SpriteBatch, so each part lands on the target current at its Draw).
        xna::RenderTarget2D* rt = shaderRenderTarget_.get();
        if (shaderRenderTarget2_ && (litFrames_ & 1u)) rt = shaderRenderTarget2_.get();  // K22 rtDouble
        const int W = rt->Width(), H = rt->Height();
        // The shader's alpha is 0 outside every disc and alpha 0 leaves the screen unchanged: drawing only the discs'
        // bounding box is exact, and the render target is only seen there (x360fx::lantern_box).
        xna::Rectangle box(0, 0, W, H);
        if (cfg_.lightClip) {
            int b[4];
            x360fx::lantern_box(lp.X, lp.Y, value, &lanterns[0], aspect, W, H, b);
            box = xna::Rectangle(b[0], b[1], b[2], b[3]);
        }
        lastLightBox = box;
        // GL render targets are stored bottom-up (Backend::RenderTargetFlipsV); switch_360_rtflip inverts it.
        const bool flipV = cfg_.rtFlipV != xna::GetBackend()->RenderTargetFlipsV();
        lastLightFlipV = flipV;
        const bool lit = box.Width > 0 && box.Height > 0;
        // K17: nothing lit (clip on) = the target is never sampled, so it is not bound or cleared at all: each bind is a
        // GXM scene switch on the Vita (the splash screen paid it every frame for a 0x0 box).
        // K22 lean mask path: the lit layer leaves the target's alpha alone, so the clear's alpha 0 is the mask's start.
        const bool lean = cfg_.litLean && !exactLight;
        // K23: the lit rects = the discs' own boxes (lean + clip), else the one box. Only they are cleared, drawn and
        // composited; the mask's alpha is 0 outside them, so the screen is the same.
        lastLightRects.clear();
        // GAME: X1 routes 1-3 (exact path only): the same K23 rects (the K23 proof holds for the shader's alpha too).
        const int route = exactLight ? cfg_.lightRoute : 0;
        if (lit && cfg_.lightClip && ((lean && cfg_.litRects) || route >= 1)) {
            if (cfg_.maskReuse) x360fx::lantern_disc_rects_reuse(lp.X, lp.Y, value, &lanterns[0], aspect, W, H, rectBuf_, rectScratch_);
            else x360fx::lantern_disc_rects(lp.X, lp.Y, value, &lanterns[0], aspect, W, H, rectBuf_);
            for (size_t i = 0; i + 3 < rectBuf_.size(); i += 4)
                lastLightRects.push_back(xna::Rectangle(rectBuf_[i], rectBuf_[i + 1], rectBuf_[i + 2], rectBuf_[i + 3]));
        } else if (lit) {
            lastLightRects.push_back(box);
        }
        double l0 = timing ? nowMs() : 0.0, l1 = l0, l2 = l0, l3 = l0, l4 = l0;
        if (lit || !cfg_.lightClip) {
            xna::GraphicsDevice::SetRenderTarget(rt);
            if ((lean || route >= 1) && lit) {
                // Only the rects are ever sampled (composite = rects). The cleared rows are each rect's and their
                // mirror (y -> H - y), so the clear covers it whichever way up the backend stores the target.
                // 1 px more on each side: the composite's filtered edge texels never see an older frame.
                for (const xna::Rectangle& r : lastLightRects) {
                    const int bx0 = std::max(r.X - 1, 0), bx1 = std::min(r.X + r.Width + 1, W);
                    const int by0 = std::max(r.Y - 1, 0), by1 = std::min(r.Y + r.Height + 1, H);
                    const int y0 = std::min(by0, H - by1), y1 = std::max(by1, H - by0);
                    xna::GraphicsDevice::ClearRect(xna::Color::Transparent(),
                                                   xna::Rectangle(bx0, y0, bx1 - bx0, y1 - y0));
                }
            } else {
                xna::GraphicsDevice::Clear(xna::Color::Transparent());
            }
            if (timing) l1 = nowMs();
            if (lit) {
                // The tiles that can reach a rect (logic px; the view matrix scales by viewScale).
                const float vs = cfg_.viewScale;
                clipBuf_.clear();
                for (const xna::Rectangle& r : lastLightRects)
                    clipBuf_.push_back(xna::Rectangle((int)std::floor((float)r.X / vs) - 1,
                                                      (int)std::floor((float)r.Y / vs) - 1,
                                                      (int)std::ceil((float)r.Width / vs) + 3,
                                                      (int)std::ceil((float)r.Height / vs) + 3));
                begin(sb, lean ? xna::BlendMode::AlphaRgb : xna::BlendMode::Alpha);
                drawWorld(w, sb, camera, cameraSize, DL_Full, cfg_.lightClip ? clipBuf_.data() : nullptr,
                          (int)clipBuf_.size(), skyCover);
                sb.End();
                if (timing) l2 = nowMs();
                if (!exactLight) drawLightMask(rt, lp, value, &lanterns[0], aspect, box);
                if (timing) l3 = nowMs();
            } else if (timing) {
                l2 = l3 = nowMs();
            }
            if (gpuSync) {  // FW: switch_360_gpufinish: this target scene's GPU time (glFinish ends it; in rt_flush)
                xna::FlushDraws();
                const double g0 = nowMs();
                gpuSync();
                rtGpuSum_ += nowMs() - g0;
            }
            xna::GraphicsDevice::SetRenderTarget(nullptr);  // the target's merged draws go out here
            if (timing) l4 = nowMs();
            lastLitTarget = rt->TargetHandle();
            litFrames_++;
        }
        if (clearBackBuffer) xna::GraphicsDevice::Clear(xna::Color::Black());  // K22 lightFirst
        const double l5 = timing ? nowMs() : 0.0;
        if (timing) {
            lastLitMs[0] = l1 - l0;
            lastLitMs[1] = l2 - l1;
            lastLitMs[2] = l3 - l2;
            lastLitMs[3] = l4 - l3;
            lastLitMs[4] = l5 - l4;
        }
        if (timing) t1 = nowMs();
        begin(sb);
        if (!(cfg_.costSkip & 1)) drawWorld(w, sb, camera, cameraSize, DL_Dirt, nullptr, 1, skyCover);
        sb.End();
        if (timing) t2 = nowMs();
        if (lit && !(cfg_.costSkip & 2)) {
            // Source = the same pixels of the target (rows mirrored when it is stored bottom-up). Mask path: the
            // target's alpha already is the light, so plain alpha blending gives the shader's (lit.rgb, light) blend.
            drawLightComposite(sb, rt, H, flipV, exactLight ? route : -1, lp, value, &lanterns[0], aspect, W, H,
                               lastLightRects);
        }
        if (timing) {
            t3 = nowMs();
            lastLitMs[5] = t3 - t2;
        }
    } else {  // switch_360_nolight / no shader: the lit layer straight to the screen
        if (clearBackBuffer) xna::GraphicsDevice::Clear(xna::Color::Black());
        begin(sb);
        drawWorld(w, sb, camera, cameraSize, DL_Full, nullptr, 1, skyCover);
        sb.End();
        if (timing) t1 = t2 = t3 = nowMs();
    }
    begin(sb);
    xna::Rectangle val5;
    val5.Y = (int)(0.0f - camera.Y);
    val5.Height = (earthTop + 1) * tileSize;
    if (val5.Y + val5.Height >= 0) {
        val5.X = (int)(0.0f - camera.X);
        val5.Width = worldWidth * tileSize;
        if (!(cfg_.costSkip & 4)) sb.Draw(skyTexture, val5, xna::Color::White());
    }
    // GAME: K27 reveal circle near the tent / shop (render only). Strength = alpha of the effect (the size is fixed).
    sceneryEnv.treeFade = TreeFade();
    if (treeFade && treeReveal_) {
        TreeFade& tf = sceneryEnv.treeFade;
        tf.center = xna::Vector2((float)((int)p.position.X - (int)camera.X) + p.size.X / 2.0f,
                                 (float)((int)p.position.Y - (int)camera.Y) + p.size.Y / 2.0f);
        int buildings = 0;
        for (size_t j = 0; j < scenery.size(); j++) {
            const SceneryType t = scenery[j]->getSceneryType();
            if (t != ST_Shop && t != ST_SavePoint) continue;
            const xna::Rectangle r = scenery[j]->screenRect(camera);
            if (buildings < 2) {
                float* c = tf.clip[buildings++];
                c[0] = (float)r.X + (float)r.Width * 0.5f;
                c[1] = (float)r.Y + (float)r.Height * 0.5f;
                c[2] = 0.5f * std::sqrt((float)r.Width * (float)r.Width + (float)r.Height * (float)r.Height) + treefade::kClipMargin;
                c[3] = treefade::kClipEdge;
            }
            const float d = treefade::distToRect(tf.center, (float)r.X, (float)r.Y, (float)r.Width, (float)r.Height);
            const float s = 1.0f - treefade::smooth(treefade::kTrigger, treefade::kTrigger + treefade::kTriggerBand, d);
            if (s > tf.strength) tf.strength = s;
        }
        tf.on = tf.strength > 0.0f;
        if (tf.on) {  // the effect works in target pixels: the sprite batch puts the view matrix on the vertices
            const xna::Matrix* vm = sceneryEnv.view;
            const xna::Vector2 c = vm ? vm->Transform(tf.center.X, tf.center.Y) : tf.center;
            const float k = vm ? std::sqrt(vm->m[0] * vm->m[0] + vm->m[1] * vm->m[1]) : 1.0f;
            const std::vector<float> rv = {c.X, c.Y, treefade::kRadius * k, treefade::kEdge * k};
            const std::vector<float>* old = treeReveal_->GetValue("reveal");
            if (!old || *old != rv) treeReveal_->SetValue("reveal", rv);  // SetValue flushes: only on a change
            const std::vector<float>* on = treeReveal_->GetValue("revealOn");
            for (int b = 0; b < 2; b++) {
                const float* s = tf.clip[b];
                const xna::Vector2 bc = vm ? vm->Transform(s[0], s[1]) : xna::Vector2(s[0], s[1]);
                const std::vector<float> bv = {bc.X, bc.Y, s[2] * k, s[3] * k};
                const char* name = b == 0 ? "clipA" : "clipB";
                const std::vector<float>* was = treeReveal_->GetValue(name);
                if (!was || *was != bv) treeReveal_->SetValue(name, bv);
            }
            const float clear = tf.strength * treefade::kMaxClear;
            if (!on || (*on)[0] != clear) treeReveal_->SetValue("revealOn", clear);
            tf.effect = treeReveal_.get();
        }
    }
    // K27: background scenery in list order, the tent and the shop last, so a background (gray) tree is never drawn
    // over a building whatever order a save left the list in (newGame's order already ends with them: same frame).
    const bool skipScenery = (cfg_.costSkip & 8) != 0, skipObjects = (cfg_.costSkip & 32) != 0;  // GAME: cost test only
    for (size_t j = 0; !skipScenery && j < scenery.size(); j++) {
        const SceneryType t = scenery[j]->getSceneryType();
        if (!scenery[j]->isInFront() && (!treeFade || (t != ST_Shop && t != ST_SavePoint)))
            scenery[j]->draw(sb, camera, cameraSize);
    }
    if (treeFade)
        for (size_t j = 0; !skipScenery && j < scenery.size(); j++) {
            const SceneryType t = scenery[j]->getSceneryType();
            if (!scenery[j]->isInFront() && (t == ST_Shop || t == ST_SavePoint)) scenery[j]->draw(sb, camera, cameraSize);
        }
    if (!(cfg_.costSkip & 16)) drawWorld(w, sb, camera, cameraSize, DL_Empty);  // ends and restarts the batch itself
    if (!skipObjects) drawWorld(w, sb, camera, cameraSize, DL_Objects);
    for (size_t k = 0; !skipObjects && k < ropes.size(); k++) {
        xna::Rectangle val6((int)(camera.X - cameraSize.X), (int)(camera.Y - cameraSize.Y), (int)(cameraSize.X * 3.0f),
                            (int)(cameraSize.Y * 3.0f));
        if (ropes[k]->getRectangle().Intersects(val6)) ropes[k]->draw(sb, camera, cameraSize);
    }
    if (!skipObjects) p.draw(sb, camera, cameraSize);
    if (!treeFade && !skipObjects) partSys.draw(sb, camera, cameraSize);
    for (size_t m = 0; !skipScenery && m < scenery.size(); m++)
        if (scenery[m]->isInFront()) scenery[m]->draw(sb, camera, cameraSize);
    if (treeFade && !skipObjects) partSys.draw(sb, camera, cameraSize);  // user 12-13: text ("Game Saved") draws in front of the trees
    sceneryEnv.treeFade.on = false;  // other draws of the scenery (menus) never fade
    if (borderVisibleFix) {
        xna::Rectangle val7;
        val7.Y = -32;
        val7.Height = getScreenHeight() + 32;
        if (camera.X < (float)(2 * tileSize)) {
            val7.X = 0;
            val7.Width = (int)std::ceil(std::fabs(camera.X - (float)(2 * tileSize)));
        }
        if (camera.X + cameraSize.X > (float)((worldWidth - 2) * tileSize)) {
            val7.Width = (int)std::ceil(std::fabs(camera.X + cameraSize.X - (float)((worldWidth - 2) * tileSize)));
            val7.X = getScreenWidth() - val7.Width;
        }
        sb.Draw(dark, val7, xna::Color::Black());
    }
    double t4 = timing ? nowMs() : 0.0;
    drawGUI();
    sb.End();
    if (timing) {
        xna::FlushDraws();
        double t5 = nowMs();
        const double d[6] = {t1 - t0, t2 - t1, t3 - t2, t4 - t3, t5 - t4, t5 - t0};
        for (int k = 0; k < 6; k++) { sectionMs_[k] += d[k]; lastSectionMs[k] = d[k]; litSum_[k] += lastLitMs[k]; }
        atlasTiles_ += worldGfx.dirtAtlasTiles - atlasTilesSeen_;
        atlasTilesSeen_ = worldGfx.dirtAtlasTiles;
        skyCulled_ += worldGfx.skyCulled - skyCulledSeen_;
        skyCulledSeen_ = worldGfx.skyCulled;
        if (++timedFrames_ == 60) {
            const double n = timedFrames_;
            logf("x360 draw_ms lit=%.2f dirt=%.2f lamp=%.2f scene=%.2f gui=%.2f total=%.2f box=%dx%d (CPU per frame, "
                 "60-frame average) litpass rt_clear=%.2f full=%.2f mask=%.2f rt_flush=%.2f bb_clear=%.2f comp=%.2f "
                 "mask_quads=%d | k23 rects=%d rect_px=%ld atlas_tiles=%d | k24 sky_culled=%d | x1 route=%d fx=%d "
                 "rt_gpu=%.2f split_rects=%ld groups=%ld one_px=%ld cap_px=%ld shade_px=%ld fallback=%ld",
                 sectionMs_[0] / n,
                 sectionMs_[1] / n,
                 sectionMs_[2] / n, sectionMs_[3] / n, sectionMs_[4] / n, sectionMs_[5] / n, lastLightBox.Width,
                 lastLightBox.Height, litSum_[0] / n, litSum_[1] / n, litSum_[2] / n, litSum_[3] / n, litSum_[4] / n,
                 litSum_[5] / n, lastMaskQuads, (int)lastLightRects.size(), rectPx(), (int)(atlasTiles_ / n),
                 (int)(skyCulled_ / n), (cfg_.lightExact || !maskTex_) ? cfg_.lightRoute : -1,
                 (int)(lanternConstFx() && !cfg_.lightNoFx), gpuSync ? rtGpuSum_ / n : -1.0, (long)(x1Rects_ / n),
                 (long)(x1Groups_ / n), (long)(x1Px_[0] / n), (long)(x1Px_[1] / n), (long)(x1Px_[2] / n), x1Fallback_);
            rtGpuSum_ = 0.0;
            x1Rects_ = x1Groups_ = x1Fallback_ = 0;
            for (long& v : x1Px_) v = 0;
            atlasTiles_ = 0;
            skyCulled_ = 0;
            for (double& s : sectionMs_) s = 0.0;
            for (double& s : litSum_) s = 0.0;
            timedFrames_ = 0;
        }
    }
}

// ---------------- drawGUI (Minor.cs 2128-2348) ----------------

void Minor::drawGUI() {
    xna::SpriteBatch& sb = sb_;
    Player& p = *player;
    const float ss = cfg_.screenScale;
    int num = (int)(0.1f * (float)getScreenWidth());
    int num2 = (int)(0.1f * (float)getScreenHeight());
    if (gameState != GameState::GameLoop) return;
    const bool hud = cfg_.hud;
    xna::Rectangle val;
    num2 += (int)(16.0f * ss);
    float num3 = isTrialMode ? 2400.0f : 600.0f;
    xna::Color val2;
    if (p.getLanternOilMaximum() > 0) {
        float num4 = (float)p.getLanternOilMaximum() / (float)Item::getLanternCapacity(Items::LanternColossal) * num3;
        val = xna::Rectangle(num + (int)(32.0f * ss), num2, (int)(num4 * ss), (int)(16.0f * ss));
        val2 = xna::Color::Black();
        val2.A = 192;
        if (hud) sb.Draw(meter, val, val2);
        val.X = num + (int)(32.0f * ss);
        val.Y = num2;
        val.Width = (int)(178.0f * ss);
        val.Height = (int)(16.0f * ss);
        val2 = xna::Color::Blue();
        val2.R = 20;
        val2.G = 20;
        val.Width = (int)(num4 * p.getLanternOilPercent() * ss);
        if (hud) sb.Draw(meter, val, val2);
        num2 -= (int)(16.0f * ss);
        val = xna::Rectangle(num, num2, (int)(32.0f * ss), (int)(32.0f * ss));
        if (hud) sb.Draw(oil, val, xna::Color::White());
        num2 += (int)(16.0f * ss);
        num2 += (int)(0.05f * (float)getScreenHeight());
    }
    if (p.getFuelMaximum() > 0) {
        float num4 = (float)p.getFuelMaximum() / (float)Item::getFuelCapacity(Items::FuelTankColossal) * num3;
        val = xna::Rectangle(num + (int)(32.0f * ss), num2, (int)(num4 * ss), (int)(16.0f * ss));
        val2 = xna::Color::Black();
        val2.A = 192;
        if (hud) sb.Draw(meter, val, val2);
        val.Width = (int)(210.0f * ss);
        val2 = xna::Color::Green();
        val2.R = 20;
        val2.B = 20;
        val.Width = (int)(num4 * p.getFuelPercent() * ss);
        if (hud) sb.Draw(meter, val, val2);
        num2 -= (int)(16.0f * ss);
        val = xna::Rectangle(num, num2 + (int)(0.0f * ss), (int)(32.0f * ss), (int)(32.0f * ss));
        if (hud) sb.Draw(fuel, val, xna::Color::White());
        num2 += (int)(16.0f * ss);
        num2 += (int)(0.05f * (float)getScreenHeight());
    }
    int num5 = 16;
    float num6 = 0.047f;
    const xna::SpriteFont* f16 = guiFonts[getFontSize(num5)];
    int num7 = (int)(p.position.Y / (float)tileSize) - earthTop;
    char buf[96];
    if (num7 <= 0) {
        snprintf(buf, sizeof buf, "Money: $%d", p.getMoney());
        if (hud) sb.DrawString(f16, buf, xna::Vector2((float)num, (float)num2), xna::Color::White());
        num2 += (int)(num6 * (float)getScreenHeight());
    }
    if (num7 > 0) {
        snprintf(buf, sizeof buf, "Depth: %d", num7);
        if (hud) sb.DrawString(f16, buf, xna::Vector2((float)num, (float)num2), xna::Color::White());
        num2 += (int)(num6 * (float)getScreenHeight());
    }
    val = xna::Rectangle(num, num2, (int)(32.0f * ss), (int)(32.0f * ss));
    int num8 = -1;
    static const Items bags[6] = {Items::BagSmall, Items::BagMedium, Items::BagLarge, Items::BagHuge, Items::BagGigantic,
                                  Items::BagColossal};
    for (int b = 0; b < 6 && num8 < 0; b++)
        if (p.getItemMaximum() == Item::getBagCapacity(bags[b])) num8 = (int)bags[b];
    if (num8 != -1) {
        if (hud) sb.Draw(Item::itemTextures[num8], val, xna::Color::White());
        snprintf(buf, sizeof buf, "%d / %d", p.getItemCount(), p.getItemMaximum());
        if (hud) sb.DrawString(f16, buf, xna::Vector2((float)num + (float)val.Width * 1.3f, (float)num2), xna::Color::White());
    } else {
        snprintf(buf, sizeof buf, "Carrying: %d / %d", p.getItemCount(), p.getItemMaximum());
        if (hud) sb.DrawString(f16, buf, xna::Vector2((float)num, (float)num2), xna::Color::White());
    }
    num2 += (int)(num6 * (float)getScreenHeight() * 1.1f);
    if (p.getCurrentItem()) {
        val = xna::Rectangle(num, num2, (int)(32.0f * ss), (int)(32.0f * ss));
        if (hud) {
            sb.Draw(p.getCurrentItem()->image, val, xna::Color::White());
            drawString(sb, num5, "{b} Use    {br} Put Away", xna::Vector2((float)(num + (int)(32.0f * ss)), (float)num2),
                       xna::Color::White());
        }
        num2 += (int)(num6 * (float)getScreenHeight() * 1.1f);
    }
    if (p.getCurrentDigItem()) {
        val = xna::Rectangle(num, num2, (int)(32.0f * ss), (int)(32.0f * ss));
        if (hud) {
            sb.Draw(p.getCurrentDigItem()->image, val, xna::Color::White());
            drawString(sb, num5, "{x} Dig", xna::Vector2((float)(num + (int)(32.0f * ss)), (float)num2), xna::Color::White());
        }
        num2 += (int)(num6 * (float)getScreenHeight() * 1.1f);
    }
    if (gameState == GameState::GameLoop && hud) {
        const float W = (float)getScreenWidth(), H = (float)getScreenHeight();
        if (p.isOverShop) drawString(sb, num5, "{x} Enter Store", xna::Vector2((float)num + 0.5f * W, 0.85f * H), xna::Color::White());
        else if (p.isOverSavePoint)
            drawString(sb, num5, "{x} Save Game", xna::Vector2((float)num + 0.5f * W, 0.85f * H), xna::Color::White());
        float num9 = 0.0f;
        if (p.TouchingTeleporter) {
            drawString(sb, num5, "{x}  Use Teleporter", xna::Vector2((float)num + 0.5f * W, (0.85f - num9) * H), xna::Color::White());
            num9 -= 0.05f;
        }
        if (p.TouchRope && p.OnElevator)
            drawString(sb, num5, "{sr}  Move Up & Down", xna::Vector2((float)num + 0.5f * W, (0.85f - num9) * H), xna::Color::White());
        drawString(sb, num5, "{a} Jump", xna::Vector2((float)num, 0.85f * H), xna::Color::White());
        drawString(sb, num5, "{y} Inventory", xna::Vector2((float)num + 0.2f * W, 0.85f * H), xna::Color::White());
    }
    World& w = *world;
    float solidPercent = w.getSolidPercent((int)p.position.X - tileSize * 10, (int)p.position.Y - tileSize * 10,
                                           tileSize * 20, tileSize * 20);
    screenShake = 0.0f;
    if (solidPercent <= 0.6f) screenShake = 1.0f;
    if (solidPercent < 0.56f) screenShake = 3.0f;
    if (solidPercent < 0.53f) screenShake = 9.0f;
    if (solidPercent < 0.5f) {
        if (guiFonts[getFontSize(num5 + 2)])
            sb.DrawString(guiFonts[getFontSize(num5 + 2)], "Warning: Cave In",
                          xna::Vector2(0.4f * (float)getScreenWidth(), 0.4f * (float)getScreenHeight()), xna::Color::Red());
        int num10 = 0;
        for (int i = 0; i < 1; i++) {
            num10++;
            if (num10 > 64) break;
            float num11 = p.position.X - (float)(tileSize * 10);
            float num12 = p.position.Y - (float)(tileSize * 10);
            num11 += (float)rnd.NextDouble() * (float)tileSize * 20.0f;
            num12 += (float)rnd.NextDouble() * (float)tileSize * 20.0f;
            num11 /= (float)tileSize;
            num12 /= (float)tileSize;
            num11 *= (float)tileSize;
            num12 *= (float)tileSize;
            if (!w.isTileFilled((int)num11 / tileSize, (int)num12 / tileSize) &&
                !rectangleCollision((int)num11, (int)num12, tileSize, tileSize, (int)p.position.X,
                                    (int)p.position.Y - tileSize * 5, (int)p.size.X, (int)p.size.Y + tileSize * 5) &&
                num12 > (float)((earthTop + 2) * tileSize)) {
                Boulder boulder(BoulderType_Dirt);
                bool flag = false;  // sic: tested before the position is set (the boulder is still at 0,0)
                for (size_t j = 0; j < ropes.size(); j++)
                    if (ropes[j]->getRectangle().Intersects(boulder.getRectangle())) flag = true;
                if (!flag) {
                    boulder.position.X = num11;
                    boulder.position.Y = num12;
                    w.addBoulder(boulder);
                } else {
                    i--;
                }
            } else {
                i--;
            }
        }
    }
}

// ---------------- save / load (Minor.cs 3251-3812) ----------------

std::string Minor::savePath(const std::string& fileName) const {
    std::string d = cfg_.saveDir;
    if (!d.empty() && d[d.size() - 1] != '/') d += '/';
    return d + fileName;
}

// FW: temp file, fsync, rename, keeping one backup: a crash or power loss mid-write leaves the old save.
bool Minor::writeSaveFile(const std::string& path, const std::vector<uint8_t>& bytes) {
    std::string tmp = path + ".tmp", bak = path + ".bak";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    ok = ok && fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok = (fclose(f) == 0) && ok;
    if (!ok) {
        remove(tmp.c_str());
        return false;
    }
    if (safefile::present(path)) {  // with no current save, a lone backup is the only copy: leave it
        remove(bak.c_str());
        rename(path.c_str(), bak.c_str());
    }
    if (rename(tmp.c_str(), path.c_str()) != 0) {
        rename(bak.c_str(), path.c_str());
        remove(tmp.c_str());
        return false;
    }
    return true;
}

void Minor::addSavedParticle() {
    if (!player) return;
    partSys.addParticle(Particle(xna::Vector2(player->position.X, player->position.Y), xna::Vector2(0.0f, -100.0f),
                                 xna::Vector2(0.0f, -100.0f), xna::Vector2(0.0f, 0.0f), 1500, 1500, PR_NONE, "Game Saved",
                                 xna::Color(255, 255, 255, 190)));
}

// FW: one line per save, always on the game thread.
void Minor::finishSave(const std::string& path, size_t size) {
    logf("x360: save serialise ms=%.2f write ms=%.2f async=%d ok=%d", serialiseMs_, writeMs_, (int)cfg_.asyncSave,
         (int)writeOk_);
    if (writeOk_) logf("x360: saveGame %s %d bytes", path.c_str(), (int)size);
    else logf("x360: saveGame %s failed", path.c_str());
}

bool Minor::joinSave() {
    if (saveThread_.joinable()) {
        saveThread_.join();
        finishSave(writePath_, writeSize_);
    }
    return writeOk_;
}

SaveWrite Minor::pollSave() {
    if (saveThread_.joinable()) {
        if (!writeDone_.load()) return SaveWrite::Busy;
        if (joinSave()) addSavedParticle();  // "Game Saved" only once the file is on the card
    }
    return writeOk_ ? SaveWrite::Ok : SaveWrite::Failed;
}

bool Minor::saveGame(const std::string& fileName) {
    joinSave();
    if (!player || !world) return false;
    const double start = nowMs();
    xna::BinaryWriter bw;
    int num = 8;
    bw.WriteInt32(num);
    world->saveData(bw);
    bw.WriteDouble((double)camera.X);
    bw.WriteDouble((double)camera.Y);
    bw.WriteDouble((double)cameraSize.X);
    bw.WriteDouble((double)cameraSize.Y);
    player->saveData(bw);
    bw.WriteInt32((int32_t)ropes.size());
    for (size_t i = 0; i < ropes.size(); i++) ropes[i]->saveData(bw);
    bw.WriteInt32((int32_t)scenery.size());
    for (size_t j = 0; j < scenery.size(); j++) scenery[j]->saveData(bw);
    bw.WriteInt32((int32_t)gameState);
    bw.Write(gameRunning);
    bw.WriteInt32(worldWidth);
    bw.WriteInt32(worldHeight);
    bw.WriteInt32(earthTop);
    bw.WriteDouble((double)screenShake);
    bw.WriteInt32(totalTimeMS);
    bw.Write(playerUsedDrill); bw.Write(playerUsedPick); bw.Write(playerUsedLadder); bw.Write(playerUsedElevator);
    bw.Write(playerUsedGrabHook); bw.Write(playerUsedTeleporter); bw.Write(playerFoundBluePrint);
    bw.Write(playerCompletedBluePrint1); bw.Write(playerCompletedBluePrint2); bw.Write(playerFoundBarrier);
    bw.Write(playerReachedTeleporter); bw.Write(playerFirstDeathPitWarning); bw.Write(foundCrystal);
    bw.Write(playerNoElevatorWarning);
    bw.Write(playerReachedTeleporterA); bw.Write(playerReachedTeleporterB); bw.Write(playerReachedTeleporterC);
    bw.Write(playerReachedTeleporterD);
    bw.Write(playerFoundBarrierB);
    bw.Write(borderVisibleFix);
    bw.Write(playerEnterMine);
    std::string path = savePath(fileName);
    serialiseMs_ = nowMs() - start;
    if (cfg_.asyncSave) {
        writePath_ = path;
        writeSize_ = (size_t)bw.size();
        writeDone_.store(false);
        saveThread_ = std::thread([this, path, bytes = std::vector<uint8_t>(bw.data())] {
            const double t = nowMs();
            writeOk_ = writeSaveFile(path, bytes);
            writeMs_ = nowMs() - t;
            writeDone_.store(true);
        });
        return true;
    }
    const double t = nowMs();
    writeOk_ = writeSaveFile(path, bw.data());
    writeMs_ = nowMs() - t;
    finishSave(path, (size_t)bw.size());
    if (writeOk_) addSavedParticle();
    return writeOk_;
}

void Minor::readFlags(xna::BinaryReader& r, int num, bool trial) {
    if (!trial) {  // loadGame clears every flag first; loadTrialGame keeps the old values for the version gaps
        resetFlags();
        foundCrystal = false;
        borderVisibleFix = false;
    }
    if (num >= 2) {
        playerUsedDrill = r.ReadBoolean(); playerUsedPick = r.ReadBoolean(); playerUsedLadder = r.ReadBoolean();
        playerUsedElevator = r.ReadBoolean(); playerUsedGrabHook = r.ReadBoolean(); playerUsedTeleporter = r.ReadBoolean();
        playerFoundBluePrint = r.ReadBoolean(); playerCompletedBluePrint1 = r.ReadBoolean();
        playerCompletedBluePrint2 = r.ReadBoolean(); playerFoundBarrier = r.ReadBoolean();
        if (num >= 3) {
            playerReachedTeleporter = r.ReadBoolean();
            playerFirstDeathPitWarning = r.ReadBoolean();
            foundCrystal = r.ReadBoolean();
            if (num >= 4) {
                playerNoElevatorWarning = r.ReadBoolean();
                if (num >= 5) {
                    playerReachedTeleporterA = r.ReadBoolean(); playerReachedTeleporterB = r.ReadBoolean();
                    playerReachedTeleporterC = r.ReadBoolean(); playerReachedTeleporterD = r.ReadBoolean();
                    if (num >= 6) {
                        playerFoundBarrierB = r.ReadBoolean();
                        if (num >= 7) {
                            borderVisibleFix = r.ReadBoolean();
                            if (num >= 8) playerEnterMine = r.ReadBoolean();
                        }
                    }
                } else {
                    playerReachedTeleporterA = playerReachedTeleporterB = false;
                    playerReachedTeleporterC = playerReachedTeleporterD = false;
                }
            } else {
                playerNoElevatorWarning = false;
            }
        } else {
            playerReachedTeleporter = true;
            playerFirstDeathPitWarning = true;
            foundCrystal = false;
        }
    } else {
        playerUsedDrill = false; playerUsedPick = true; playerUsedLadder = false; playerUsedElevator = false;
        playerUsedGrabHook = false; playerUsedTeleporter = false; playerFoundBluePrint = false;
        playerCompletedBluePrint1 = false; playerCompletedBluePrint2 = false; playerFoundBarrier = false;
    }
}

// GAME: falls back to the backup when the save is missing, unreadable or does not parse
bool Minor::loadGame(const std::string& fileName) {
    joinSave();
    const double t0 = nowMs();
    const std::string path = savePath(fileName), bak = path + ".bak";
    std::vector<uint8_t> data;
    const bool readOk = safefile::read_bytes(path, data);
    if (!readOk) logf("x360: loadGame %s: cannot read", path.c_str());
    double tRead = nowMs();  // read ms = file read(s), including the backup read below
    if (readOk && applySave(fileName, path, data)) {
        logf("x360: load read ms=%.1f build ms=%.1f", tRead - t0, nowMs() - tRead);
        return true;
    }
    const bool bakOk = safefile::read_bytes(bak, data);
    tRead = nowMs();
    if (!bakOk || !applySave(fileName, bak, data)) return false;
    logf("x360: loadGame %s: loaded the backup", path.c_str());
    if (readOk) {  // the bad file is kept aside, so the next save does not rotate it over the good copy
        // parked as .tmp first: a kill before the second rename then looks like a cut save (recoverSaveSlots)
        const std::string tmp = path + ".tmp", bad = path + ".bad";
        remove(tmp.c_str());
        if (rename(path.c_str(), tmp.c_str()) == 0) {
            rename(bak.c_str(), path.c_str());
            remove(bad.c_str());
            rename(tmp.c_str(), bad.c_str());
        }
    } else if (!safefile::present(path)) {
        rename(bak.c_str(), path.c_str());
    }
    logf("x360: load read ms=%.1f build ms=%.1f", tRead - t0, nowMs() - tRead);
    return true;
}

// GAME: everything is read into temporaries; the live game changes only once the whole file has parsed
bool Minor::applySave(const std::string& fileName, const std::string& path, const std::vector<uint8_t>& data) {
    xna::BinaryReader r(data);
    int num = r.ReadInt32();
    std::unique_ptr<World> nw(new World());
    if (!nw->loadData(r)) { logf("x360: loadGame %s: bad world block", path.c_str()); return false; }
    nw->particles = &partSys;
    const float camX = (float)r.ReadDouble(), camY = (float)r.ReadDouble();
    const float camW = (float)r.ReadDouble(), camH = (float)r.ReadDouble();
    std::unique_ptr<Player> np(new Player(playerTex_));
    if (!np->loadData(r)) { logf("x360: loadGame %s: bad player block", path.c_str()); return false; }  // R3
    int num2 = r.ReadInt32();
    if (r.fail() || num2 < 0 || (size_t)num2 * kRopeBytes > r.remaining()) { logf("x360: loadGame: bad rope count"); return false; }
    std::vector<std::unique_ptr<Rope> > newRopes;
    for (int i = 0; i < num2; i++) {
        newRopes.push_back(std::unique_ptr<Rope>(new Rope(0, 0, 0, nw.get())));
        newRopes.back()->loadData(r);
    }
    int num3 = r.ReadInt32();
    if (r.fail() || num3 < 0 || num3 > 100000) { logf("x360: loadGame: bad scenery count"); return false; }
    std::vector<std::unique_ptr<Scenery> > newScenery;
    for (int j = 0; j < num3 && !r.fail(); j++) newScenery.push_back(std::unique_ptr<Scenery>(new Scenery(r)));
    const int32_t state = r.ReadInt32();
    const bool running = r.ReadBoolean();
    const int32_t width = r.ReadInt32(), height = r.ReadInt32(), top = r.ReadInt32();
    const float shake = (float)r.ReadDouble();
    const int32_t timeMS = r.ReadInt32();
    // one byte per flag readFlags will read for this version
    const size_t flagBytes = num >= 8 ? 21 : num == 7 ? 20 : num == 6 ? 19 : num == 5 ? 18 : num == 4 ? 14 :
                             num == 3 ? 13 : num == 2 ? 10 : 0;
    if (r.fail() || r.remaining() < flagBytes) { logf("x360: loadGame %s: file too short", path.c_str()); return false; }
    // R2: the trailer sizes feed the globals every tile lookup uses: they must match the loaded map
    if (width != nw->width() || height != nw->height() || top < 0 || top >= height) {
        logf("x360: loadGame %s: size trailer mismatch", path.c_str());
        return false;
    }

    startGameInProgress = 3;
    firstCameraPan = false;
    stopMusic(introMusicInstance_);
    stopMusic(aboveMusicInstance_);
    stopMusic(belowMusicInstance_);
    gameName = fileName;
    world = std::move(nw);
    camera.X = camX;
    camera.Y = camY;
    cameraSize.X = camW;
    cameraSize.Y = camH;
    player = std::move(np);
    ropes.swap(newRopes);
    scenery.swap(newScenery);
    lastHostScenery_ = nullptr;
    partSys.clear();
    setGameState((GameState)state);
    if (gameState == GameState::SaveMenu) gameState = GameState::GameLoop;
    gameRunning = running;
    worldWidth = width;
    worldHeight = height;
    earthTop = top;
    screenShake = shake;
    totalTimeMS = timeMS;
    readFlags(r, num, false);
    if ((int)gameState < 0 || gameState >= GameState::Count) gameState = GameState::GameLoop;
    partSys.addParticle(Particle(xna::Vector2(player->position.X, player->position.Y), xna::Vector2(0.0f, -100.0f),
                                 xna::Vector2(0.0f, 0.0f), xna::Vector2(0.0f, 0.0f), 1500, 1500, PR_NONE, "Game Loaded",
                                 xna::Color(255, 255, 255, 190)));
    Player& p = *player;
    // Blueprint top-up (the map lost blueprint tiles): BluePrint_1 / _2 pieces until map + inventory make 5.
    for (int layer = 1; layer <= 2; layer++) {
        const bool have = layer == 1 ? (p.getItem(Items::PickAxeLarge) != -1 || p.getItem(Items::PickAxeHuge) != -1 ||
                                        p.getItem(Items::PickAxeGigantic) != -1 || p.getItem(Items::PickAxeColossal) != -1)
                                     : (p.getItem(Items::DrillFast) != -1 || p.getItem(Items::DrillLaser) != -1 ||
                                        p.getItem(Items::DrillGigantic) != -1 || p.getItem(Items::DrillColossal) != -1);
        if (have) continue;
        int count = world->getBlueprintCount(layer);
        int base = layer == 1 ? (int)Items::BluePrint_1_1 : (int)Items::BluePrint_2_1;
        int n = 0;
        for (int k = 0; k < 5 && n == 0; k++)
            if (p.getItem((Items)(base + k)) != -1) n = k + 1;
        Items piece = layer == 1 ? Items::BluePrint_1 : Items::BluePrint_2;
        while (count + n < 5) {  // the C# switch adds one piece per pass; case 4 adds it and stops
            p.addItem(piece);
            n++;
            if (n == 5) break;
        }
    }
    bool flag = false;
    for (size_t k = 0; k < scenery.size(); k++)
        if (scenery[k]->getSceneryType() == ST_Crystal) flag = true;
    if (!flag) {
        Scenery* s = new Scenery(ST_Crystal, true);
        s->position.X = (float)(worldWidth / 2) * (float)tileSize;
        s->position.Y = (float)(worldHeight - 17) * (float)tileSize;
        scenery.push_back(std::unique_ptr<Scenery>(s));
    }
    logf("x360: loadGame %s v%d %d bytes state %s depth %d", path.c_str(), num, (int)data.size(), gameStateName(gameState),
         (int)(p.position.Y / (float)tileSize) - earthTop);
    return true;
}

// GAME: R11/R25: everything is read into temporaries (as in applySave); the live game changes only after the file parsed
bool Minor::loadTrialGame(const std::string& filenameFull) {
    std::vector<uint8_t> data;
    if (!xna::ReadWholeFile(filenameFull.c_str(), data)) return false;
    xna::BinaryReader r(data);
    int num = r.ReadInt32();
    std::unique_ptr<World> nw(new World());
    if (!nw->loadData(r)) { logf("x360: loadTrialGame %s: bad world block", filenameFull.c_str()); return false; }
    nw->particles = &partSys;
    xna::Vector2 newCamSize;
    r.ReadDouble();  // the trial map's camera is replaced by one centred on the start position below
    r.ReadDouble();
    newCamSize.X = (float)r.ReadDouble();
    newCamSize.Y = (float)r.ReadDouble();
    std::unique_ptr<Player> np(new Player(playerTex_));
    // sic: uses the globals as the caller (newGame) left them, before the trailer below replaces them
    np->position.X = (float)((int)((float)(worldWidth / 2) - 5.0f * kGameScale) * tileSize);
    np->position.Y = (float)(earthTop * tileSize) + 8.0f * kGameScale;
    np->addItem(Items::LanternSmall);
    np->addItem(Items::OilRefill);
    np->addItem(Items::PickAxeSmall);
    np->setCurrentDigItem(np->getItem(Items::PickAxeSmall));
    const xna::Vector2 newCam = np->position - newCamSize / 2.0f;
    {
        Player saved(playerTex_);  // the trial map's own player block is read and dropped
        if (!saved.loadData(r)) { logf("x360: loadTrialGame: bad player block"); return false; }
    }
    int num2 = r.ReadInt32();
    if (r.fail() || num2 < 0 || (size_t)num2 * kRopeBytes > r.remaining()) return false;
    std::vector<std::unique_ptr<Rope> > newRopes;
    for (int i = 0; i < num2; i++) {
        newRopes.push_back(std::unique_ptr<Rope>(new Rope(0, 0, 0, nw.get())));
        newRopes.back()->loadData(r);
    }
    int num3 = r.ReadInt32();
    if (r.fail() || num3 < 0 || num3 > 100000) return false;
    std::vector<std::unique_ptr<Scenery> > newScenery;
    for (int j = 0; j < num3 && !r.fail(); j++) newScenery.push_back(std::unique_ptr<Scenery>(new Scenery(r)));
    r.ReadInt32();
    const bool running = r.ReadBoolean();
    const int32_t width = r.ReadInt32(), height = r.ReadInt32(), top = r.ReadInt32();
    const float shake = (float)r.ReadDouble();
    const int32_t timeMS = r.ReadInt32();
    const size_t flagBytes = num >= 8 ? 21 : num == 7 ? 20 : num == 6 ? 19 : num == 5 ? 18 : num == 4 ? 14 :
                             num == 3 ? 13 : num == 2 ? 10 : 0;
    if (r.fail() || r.remaining() < flagBytes) { logf("x360: loadTrialGame: file too short"); return false; }
    if (width != nw->width() || height != nw->height() || top < 0 || top >= height) {
        logf("x360: loadTrialGame: size trailer mismatch");
        return false;
    }

    firstCameraPan = false;
    stopMusic(introMusicInstance_);
    stopMusic(aboveMusicInstance_);
    stopMusic(belowMusicInstance_);
    gameName = filenameFull;
    world = std::move(nw);
    camera = newCam;
    cameraSize = newCamSize;
    player = std::move(np);
    ropes.swap(newRopes);
    scenery.swap(newScenery);
    lastHostScenery_ = nullptr;
    partSys.clear();
    gameRunning = running;
    worldWidth = width;
    worldHeight = height;
    earthTop = top;
    screenShake = shake;
    totalTimeMS = timeMS;
    readFlags(r, num, true);
    resetFlags();  // the tutorial flags start fresh on the trial map...
    setGameState(GameState::TutorialScreen);
    logf("x360: loadTrialGame %s v%d", filenameFull.c_str(), num);
    return true;
}

}  // namespace x360
