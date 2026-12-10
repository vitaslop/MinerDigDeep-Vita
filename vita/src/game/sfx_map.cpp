#include "sfx_map.h"
#include "../audio/audio.h"
#include <math.h>

namespace mdd {
using namespace phys;

// Clip names are stem prefixes of the pack's audio dir (docs/REF_save_audio_i18n.md section 6).
#define C_JUMP "jump_3"
#define C_JUMP_LAND "footsteps-earth"
#define C_FALL_LAND "punch-flesh-hit"
#define C_FAINTED "oh_no_2"
#define C_GH_WORK "kitchen-timer"
#define C_GH_USE "grapple-gun"
#define C_PICK_USE "whip-whoosh"
#define C_PICK_HIT "impact-earth-dirt"
#define C_HAMMER "pick-axe-chop"
#define C_DRILL "jg-032316-sfx-power-drill"
#define C_LADDER "punch-flesh-hit"
#define C_LIFT_BUILT "jg-032316-sfx-elevator"
#define C_LIFT_LOOP "fast-metal-reel"
#define C_TELEPORT "magical-twinkle"
#define C_DIRT "debris-brick-hit"
#define C_ROCK "stone-falling"
#define C_NEW_RES "woo_who_1"
#define C_RES "yay_1"
#define C_LIGHT_EMPTY "match-extinguish"
#define C_CAVE_LOOP "earthquake-with-falling"
#define C_BAG_LOST "audioblocks-percussion-collect"
#define C_CONFIRM "audioblocks-accept"
#define C_CANCEL "oil-can-click"
#define C_SELECT "jdl-081816"
#define C_COIN "coin-drop-roll"
#define C_COINS "coins-drop-pirate"
#define C_EQUIP "machete-impact-metal-clank"
#define C_BAG_WARN "audioblocks-pop-plop-alert"

enum { MAX_CAVE = 4, MAX_RES = 128, MAX_LIFTS = 8 };
static bool g_resDug[MAX_RES];
static uint32_t g_playerLoop = 0;
static int g_playerLoopClip = SFX_LOOP_NONE;
struct LiftVoice { int id; uint32_t voice; };
static LiftVoice g_lift[MAX_LIFTS];   // GAME: voices follow the lift (id), not the list position
struct CaveVoice { bool used; int a, b, c, d; uint32_t voice; float gain, pan; };
static CaveVoice g_cave[MAX_CAVE];
static float g_lisX, g_lisY;
static bool g_paused;
static void lift_stop(LiftVoice& v) { if (v.voice) audio_stop_sfx(v.voice); v.voice = 0; }

// GAME: H7 Unity logarithmic rolloff: full to MinDistance 6, then 6/d, no further drop past MaxDistance 25
void sfx_cave_gain(float srcX, float srcY, float lisX, float lisY, float* gain, float* pan) {
    const float dx = srcX - lisX, dy = srcY - lisY, d = sqrtf(dx * dx + dy * dy + 100.0f);
    const float r = d > 25.0f ? 25.0f : d;
    *gain = r > 6.0f ? 6.0f / r : 1.0f;
    *pan = dx / d;   // sine of the source azimuth (spread 0, fully 3D)
}
static void cave_source(const CaveVoice& v, float* gain, float* pan) {
    // CaveInAudio: World.CalculatePositionOfCell(area.Center), int centre, no half-cell offset
    sfx_cave_gain((float)((v.a + v.c) / 2), (float)((v.b + v.d) / 2), g_lisX, g_lisY, gain, pan);
}
static void cave_update(void) {
    if (g_paused) return;
    for (int i = 0; i < MAX_CAVE; i++) {
        CaveVoice& v = g_cave[i];
        if (!v.used || !v.voice) continue;
        float g, p; cave_source(v, &g, &p);
        if (fabsf(g - v.gain) < 0.002f && fabsf(p - v.pan) < 0.01f) continue;
        v.gain = g; v.pan = p;
        audio_set_sfx_pan(v.voice, g, 1.0f, p);
    }
}

void sfx_reset(void) {
    if (g_playerLoop) audio_stop_sfx(g_playerLoop);
    g_playerLoop = 0; g_playerLoopClip = SFX_LOOP_NONE;
    for (int i = 0; i < MAX_LIFTS; i++) lift_stop(g_lift[i]);
    for (int i = 0; i < MAX_CAVE; i++) { if (g_cave[i].used && g_cave[i].voice) audio_stop_sfx(g_cave[i].voice); g_cave[i].used = false; }
}
// GAME: L2p gameplay loops (drill/grabhook, lifts, cave-in rumble) must not keep sounding under a pause menu
void sfx_set_paused(bool paused) {
    if (paused == g_paused) return;
    g_paused = paused;
    if (paused) {
        if (g_playerLoop) audio_stop_sfx(g_playerLoop);
        g_playerLoop = 0; g_playerLoopClip = SFX_LOOP_NONE;   // sfx_dispatch restarts it from the sim state
        for (int i = 0; i < MAX_LIFTS; i++) lift_stop(g_lift[i]);
    }
    for (int i = 0; i < MAX_CAVE; i++)
        if (g_cave[i].used && g_cave[i].voice)
            audio_set_sfx_pan(g_cave[i].voice, paused ? 0.0f : g_cave[i].gain, 1.0f, g_cave[i].pan);
}
void sfx_set_resource_dug(int r) { if (r >= 0 && r < MAX_RES) g_resDug[r] = true; }

static void cave_start(const SimEvent& e) {
    for (int i = 0; i < MAX_CAVE; i++) if (!g_cave[i].used) {
        g_cave[i].used = true; g_cave[i].a = e.a; g_cave[i].b = e.b; g_cave[i].c = e.c; g_cave[i].d = e.d;
        cave_source(g_cave[i], &g_cave[i].gain, &g_cave[i].pan);
        g_cave[i].voice = audio_play_sfx_pan(C_CAVE_LOOP, g_paused ? 0.0f : g_cave[i].gain, 1.0f, g_cave[i].pan, 1);
        return;
    }
}
static void cave_end(const SimEvent& e) {
    for (int i = 0; i < MAX_CAVE; i++)
        if (g_cave[i].used && g_cave[i].a == e.a && g_cave[i].b == e.b && g_cave[i].c == e.c && g_cave[i].d == e.d) {
            if (g_cave[i].voice) audio_stop_sfx(g_cave[i].voice);
            g_cave[i].used = false;
            return;
        }
}
static void cave_clear(void) {
    for (int i = 0; i < MAX_CAVE; i++) { if (g_cave[i].used && g_cave[i].voice) audio_stop_sfx(g_cave[i].voice); g_cave[i].used = false; }
}

// GameScreen: only a completed dig that gives an item; bag overflow plays "resource lost" instead.
static void on_dig(const SimEvent& e) {
    if (e.a != 2 /* DIG_COMPLETED */) return;
    int res = e.d;
    if (e.c) { audio_play_sfx(C_BAG_LOST, 1.0f); return; }
    if (res < 0) return;
    bool first = res < MAX_RES && !g_resDug[res];
    if (res < MAX_RES) g_resDug[res] = true;
    audio_play_sfx(first ? C_NEW_RES : C_RES, 1.0f);
}

void sfx_dispatch(const SimEvent* ev, int n, float dt, const SfxState* st) {
    (void)dt;
    if (st) { g_lisX = st->listenerX; g_lisY = st->listenerY; }
    for (int i = 0; i < n; i++) {
        const SimEvent& e = ev[i];
        switch (e.type) {
        case EV_SND_JUMP: audio_play_sfx(C_JUMP, 1.0f); break;
        case EV_SND_JUMP_LANDING: audio_play_sfx(C_JUMP_LAND, 1.0f); break;
        case EV_SND_FALL_LANDING: audio_play_sfx(C_FALL_LAND, 1.0f); break;
        case EV_SND_LADDER_RUNG: break; // LadderRungPassed has no clip assigned
        case EV_SND_PICKAXE_USE: audio_play_sfx(C_PICK_USE, 1.0f); break;
        case EV_SND_PICKAXE_DIG_IMPACT: audio_play_sfx(C_PICK_HIT, 1.0f); break;
        case EV_SND_HAMMER_IMPACT: audio_play_sfx(C_HAMMER, 1.0f); break;
        case EV_SND_ROCK_BREAKING: audio_play_sfx(C_ROCK, 1.0f); break;
        case EV_SND_DIRT_CRUMBLING: audio_play_sfx(C_DIRT, 1.0f); break;
        case EV_SND_LADDER_BUILT: audio_play_sfx(C_LADDER, 1.0f); break;
        case EV_SND_LIFT_BUILT: audio_play_sfx(C_LIFT_BUILT, 1.0f); break;
        case EV_SND_GRABHOOK_USE: audio_play_sfx(C_GH_USE, 1.0f); break;
        case EV_SND_FAINTED: audio_play_sfx(C_FAINTED, 1.0f); break;
        case EV_SND_TELEPORT: audio_play_sfx(C_TELEPORT, 1.0f); break;
        case EV_LIGHT_FUEL_EMPTY: audio_play_sfx(C_LIGHT_EMPTY, 1.0f); break;
        case EV_DIG: on_dig(e); break;
        case EV_CAVEIN_START: cave_start(e); break;   // SignData.CaveInStarted is unassigned: rumble only
        case EV_CAVEIN_END: cave_end(e); break;
        case EV_CAVEIN_CLEAR: cave_clear(); break;
        default: break;
        }
    }
    if (!st) return;
    cave_update();
    // Player looping AudioSource: drill (pitch/volume from the wind-up) or grabhook working.
    int want = st->loopPlaying ? st->loopClip : SFX_LOOP_NONE;
    if (g_playerLoop && (want != g_playerLoopClip || !audio_sfx_active(g_playerLoop))) {
        audio_stop_sfx(g_playerLoop); g_playerLoop = 0; g_playerLoopClip = SFX_LOOP_NONE;
    }
    if (!g_playerLoop && want != SFX_LOOP_NONE) {
        const char* nm = want == SFX_LOOP_DRILL ? C_DRILL : C_GH_WORK;
        g_playerLoop = audio_play_sfx_ex(nm, st->loopVolume, st->loopPitch, 1);
        g_playerLoopClip = want;
    } else if (g_playerLoop) {
        audio_set_sfx(g_playerLoop, st->loopVolume, st->loopPitch);
    }
    // LiftObject.OnPresentationUpdate: loop while |v| > 1.6 and not seeking silently; pitch |v|/8, volume 0.3.
    const int nl = st->liftCount < MAX_LIFTS ? st->liftCount : MAX_LIFTS;
    for (int s = 0; s < MAX_LIFTS; s++) {   // release the voices of lifts that stopped (or left the list)
        if (!g_lift[s].voice) continue;
        bool keep = false;
        for (int i = 0; i < nl; i++) if (st->liftId[i] == g_lift[s].id && sfx_lift_audible(st->liftVelocity[i], st->liftSilent[i])) keep = true;
        if (!keep) lift_stop(g_lift[s]);
    }
    for (int i = 0; i < nl; i++) {
        if (!sfx_lift_audible(st->liftVelocity[i], st->liftSilent[i])) continue;
        const float pitch = fabsf(st->liftVelocity[i]) / 8.0f;
        int at = -1, spare = -1;
        for (int s = 0; s < MAX_LIFTS; s++) {
            if (g_lift[s].voice && g_lift[s].id == st->liftId[i]) at = s;
            else if (!g_lift[s].voice && spare < 0) spare = s;
        }
        if (at >= 0 && audio_sfx_active(g_lift[at].voice)) { audio_set_sfx(g_lift[at].voice, 0.3f, pitch); continue; }
        if (at < 0) at = spare;
        if (at < 0) continue;
        g_lift[at].id = st->liftId[i];
        g_lift[at].voice = audio_play_sfx_ex(C_LIFT_LOOP, 0.3f, pitch, 1);
    }
}

void sfx_ui(mdd_ui::UiSound s) {
    using namespace mdd_ui;
    switch (s) {
    // options.prefab SoundTestClip = ChangeSelection; ShopSellNonResource = ShopPurchase = coin-drop-roll (SoundsGUI.asset)
    case SND_SELECT: case SND_SLIDER: case SND_SOUND_TEST: audio_play_sfx(C_SELECT, 1.0f); break;
    case SND_SCREEN_OPEN: case SND_SCREEN_CLOSE: audio_play_sfx(C_SELECT, 1.0f); break;   // GUIScreenOpen/Close
    case SND_SUBMIT: audio_play_sfx(C_CONFIRM, 1.0f); break;
    case SND_CANCEL: audio_play_sfx(C_CANCEL, 1.0f); break;
    case SND_PURCHASE: case SND_SELL_ITEM: audio_play_sfx(C_COIN, 1.0f); break;
    }
}

void sfx_clear_resources_dug(void) { for (int i = 0; i < MAX_RES; i++) g_resDug[i] = false; }
void sfx_equip(void) { audio_play_sfx(C_EQUIP, 1.0f); }
void sfx_rock_impact(float volume) { audio_play_sfx("fall_thud_3", volume); }
void sfx_new_discovery(void) { audio_play_sfx(C_NEW_RES, 1.0f); }
void sfx_bag_full_warning(void) { audio_play_sfx(C_BAG_WARN, 1.0f); }
void sfx_sell_cart(int n) { if (n > 0) audio_play_sfx(n > 1 ? C_COINS : C_COIN, 1.0f); }

} // namespace mdd
