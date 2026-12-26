// 120 FPS for Hyper Light Drifter ([Framerate] Fps=120).
//
// The game's logic was written for 30 FPS and ported to 60 by a factor system: juju_60fps_set()
// switches between 30 (room_speed 30, dt_factor 1, dt_alarm_factor 1) and 60 (60, 0.5, 2), and
// 318 gml functions scale their timers and motion by dt_factor. While the game is in its 60 mode
// this file runs it at 120 with dt_factor 0.25 / dt_alarm_factor 4 (exact binary fractions, so
// "t == 15" style checks still hit) and fixes the code that only knows the two states
// (static analysis 2026-12-09, see the game note):
//   - IsFirstFrame / enemy Step: "first frame" = t == 0.5 in 60 mode -> t == 0.25
//   - juju_framerate_adjust_image: image_index -= image_speed / 2 -> / (4/3)
//   - juju_framerate_adjust_position: x -= hspeed * dt_factor (right at 60 only because
//     0.5 == 1 - 0.5) -> run with dt_factor = 1 - dt_factor
//   - char Step: oldpos_update (dash trail) when roomT is fractional -> only at roomT = n + 0.5 (30 Hz)
//   - weather/dust makers + Scythe: a toggle var gates 30 Hz work every other 60 FPS frame ->
//     set it so the gate opens every 4th frame
//   - BlackRainMaker / SickArea / Spawner: per-step spawns tuned for 60 -> their Step runs every
//     other frame with dt_factor 0.5 (= exactly their 60 FPS behaviour; alarms keep factor 4)
//   - Menus Step: held-direction repeat timers count frames -> +0.5 per frame (60 FPS repeat rate)
//   - 1.2.1: frame counters in events that never read dt_* (phase platforms, time-slow fields, flame jets,
//     turret lasers, mines, enemy hit flash, ...) -> +-0.5 per frame (static review 2026-12-13)
//   - 1.2.0.1: more of the same found by the second static pass (2026-12-26): g_ctr rows + g_half, the
//     constants of single unscaled statements (gravity of tossed enemies, dodge timers, ...) halved in place
// Every part checks its bytes first; a part that does not match stays off and logs "NOT".
#include "ultrawide.h"
#include "gmrt.h"
#include "log.h"
#include <windows.h>
#include <cmath>
#include <cstring>

typedef void (*FnEvent)(void* self, void* other);
typedef RValue* (*FnScript)(void* self, void* other, RValue* res, int argc, RValue** args);

static const char kPrologue[] = "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC ?? ?? 00 00";
static const char kPrologueAdjPos[] = "55 56 57 53 48 81 EC ?? ?? 00 00 48 8D AC 24 ?? ?? 00 00";   // push x4, sub rsp, lea rbp

static bool g_ready = false;   // hooks + ids resolved
bool g_frOn = false;           // running at 120 now
static unsigned g_frame = 0;   // frames (SCREEN pre-draw), phase for the 30 Hz gates
static int idF = -1, idA = -1, id60 = -1, idAlt = -1, idSpin = -1, idRoomT = -1;
static TRoutine fSetSpeed = nullptr, fGetSpeed = nullptr;

// patched constants
static uint8_t* g_immFirst[2] = {};      // imm64 of "mov rcx, 0.5" in IsFirstFrame and enemy Step
static double* g_adjDiv = nullptr;       // divisor read by juju_framerate_adjust_image (2.0 vanilla)

static void SetHalf(bool on);
static void SetConsts(bool on) {
    double first = on ? 0.25 : 0.5;
    for (uint8_t* p : g_immFirst) if (p) WriteGameCode(p, &first, 8);
    if (g_adjDiv) *g_adjDiv = on ? 4.0 / 3.0 : 2.0;
    SetHalf(on);
}

static bool Phase30() { return (g_frame & 3) == 0; }   // one frame in four at 120 = 30 Hz

// ---- toggle-var objects: pre-set the var so the game's own toggle leaves it open on 30 Hz frames
static void SetVar(void* self, int id, double v) {
    RValue* r = InstVar(self, id);
    if (!r) return;
    uint32_t k = rv_kind(*r);
    if (k == VALUE_REAL || k == VALUE_BOOL || k == VALUE_INT32 || k == VALUE_INT64 || k == VALUE_UNDEFINED) rv_set_real(*r, v);
}

template <int N> struct AltStep {      // alternating_timer = !alternating_timer; if (alternating_timer) ...
    static FnEvent orig;
    static void Detour(void* s, void* o) {
        if (g_frOn) SetVar(s, idAlt, Phase30() ? 0.0 : 1.0);
        orig(s, o);
    }
};
template <int N> FnEvent AltStep<N>::orig = nullptr;

static FnEvent oScythe;                // if (spin_scythe) image_angle += 90; then the toggle
static void D_Scythe(void* s, void* o) {
    if (g_frOn) SetVar(s, idSpin, Phase30() ? 1.0 : 0.0);
    oScythe(s, o);
}

// ---- 60 Hz objects: their Step every other frame, as in the game's 60 mode
template <int N> struct Step60 {
    static FnEvent orig;
    static void Detour(void* s, void* o) {
        if (!g_frOn) { orig(s, o); return; }
        if (g_frame & 1) return;
        SetGlobalNum(idF, 0.5);
        orig(s, o);
        SetGlobalNum(idF, 0.25);
    }
};
template <int N> FnEvent Step60<N>::orig = nullptr;

// ---- juju_framerate_adjust_position: undo the runner's builtin motion by (1 - dt_factor)
static FnScript oAdjPos;
static RValue* D_AdjPos(void* s, void* o, RValue* r, int n, RValue** a) {
    if (!g_frOn) return oAdjPos(s, o, r, n, a);
    SetGlobalNum(idF, 0.75);
    RValue* res = oAdjPos(s, o, r, n, a);
    SetGlobalNum(idF, 0.25);
    return res;
}

// ---- char Step: oldpos_update at 30 Hz
static FnScript oOldpos;
static RValue* D_Oldpos(void* s, void* o, RValue* r, int n, RValue** a) {
    if (g_frOn) {
        double t = GlobalNum(idRoomT, 0);
        if (std::fabs(t - std::floor(t) - 0.5) > 1e-6) return r;
    }
    return oOldpos(s, o, r, n, a);
}

// ---- Menus Step (title/options/pause menus): held stick/d-pad repeat counts frames
// (upTimer += 1 per step; move when timer > holdLength(10) && timer mod holdMod(3) == 0) -> at 120 the
// repeat ran twice as fast as at 60. Each step that raised a timer by 1 gets it back to +0.5, so the
// game's checks see integers every other frame = the 60 FPS repeat rate.
static FnEvent oMenusStep;
static int idMenuT[4] = { -1, -1, -1, -1 };
static void D_MenusStep(void* s, void* o) {
    if (!g_frOn) { oMenusStep(s, o); return; }
    double before[4]; bool have[4];
    for (int i = 0; i < 4; i++) {
        RValue* r = idMenuT[i] >= 0 ? InstVar(s, idMenuT[i]) : nullptr;
        have[i] = r && rv_is_number(*r);
        before[i] = have[i] ? rv_num(*r) : 0;
    }
    oMenusStep(s, o);
    for (int i = 0; i < 4; i++) {
        if (!have[i]) continue;
        RValue* r = InstVar(s, idMenuT[i]);
        if (r && rv_is_number(*r) && rv_num(*r) == before[i] + 1) rv_set_real(*r, before[i] + 0.5);
    }
}

// ---- frame counters the 60 FPS port missed (static review 2026-12-13, recon\static_review_2026-12-13.md):
// events that never read dt_* and count "v += 1" / "v -= 1" per Step or Draw, so at 120 their timers ran
// twice as fast as at 60 (phase platforms, time-slow fields, flame jets, turret lasers, mines, enemy hit
// flash, ...). After the event, a counter that moved by exactly +-1 is set back to +-0.5: the game's own
// comparisons still meet every integer (every other frame) = the 60 FPS timing. Any other change (a reset,
// a new value) is left alone. Not verified in game yet.
// bullet trailTimer counts 1 -> 0 and spawns a trail sprite at 0 (every 2nd step); a half step would give
// every 3rd frame, so its reset to 1 becomes 3 instead (every 4th frame = 30 per second, as at 60).
enum CtrMode { CTR_HALF, CTR_TRAIL };
struct CtrSpec { const char* fn; bool script; CtrMode mode; const char* vars[2]; double step = 1; int ids[2] = { -1, -1 }; };
static CtrSpec g_ctr[] = {
    { "Object_PhasePlatform_Step_0",     false, CTR_HALF,  { "t" } },
    { "Object_TimeSlower_Step_2",        false, CTR_HALF,  { "t" } },
    { "Object_FlameJet_Step_0",          false, CTR_HALF,  { "t" } },
    { "Object_TurretLaser_Step_0",       false, CTR_HALF,  { "t" } },
    { "Object_Mine_Step_0",              false, CTR_HALF,  { "t" } },
    { "Object_OtterBody_Step_0",         false, CTR_HALF,  { "pause", "t" } },
    { "Object_WarpBlockTrap_Step_2",     false, CTR_HALF,  { "delay" } },
    { "Object_Turret_Other_15",          false, CTR_HALF,  { "ht" } },
    { "Script_Enemy_Draw",               true,  CTR_HALF,  { "hurtFlashTimer" } },
    { "Object_RoomDoor_Draw_0",          false, CTR_HALF,  { "failT" } },
    { "Object_Televator_Draw_0",         false, CTR_HALF,  { "failT" } },
    { "Object_DrifterBones_Draw_0",      false, CTR_HALF,  { "collectScatterT" } },
    { "Object_bullet_Step_0",            false, CTR_TRAIL, { "trailTimer" } },
    // 1.2.0.1
    { "Script_Char_SUpdateDiamondShotgun", true, CTR_HALF, { "shootQueue" } },      // shot buffer (11 frames)
    { "Object_AlphaWolf_Other_15",       false, CTR_HALF,  { "seenTimer" } },
    { "Object_rocket_Other_15",          false, CTR_HALF,  { "minspd" }, 0.1 },     // rockets speed up over time
    { "Object_ModuleSocket_Step_2",      false, CTR_HALF,  { "vibePulse" } },
    { "Object_AlucardModuleSocket_Step_2", false, CTR_HALF, { "vibePulse" } },
    { "Object_AbyssDoor_Step_2",         false, CTR_HALF,  { "vibePulse" } },
    { "Object_char_Draw_0",              false, CTR_HALF,  { "healthPickupT" } },
    { "Script_DrawHologramGridMenu",     true,  CTR_HALF,  { "hologramGridT" } },
};
static const int kCtrN = (int)(sizeof g_ctr / sizeof g_ctr[0]);

struct CtrSnap { bool have[2]; double v[2]; };
static CtrSnap CtrBefore(const CtrSpec& c, void* s) {
    CtrSnap b{};
    for (int i = 0; i < 2; i++) {
        RValue* r = c.ids[i] >= 0 ? InstVar(s, c.ids[i]) : nullptr;
        b.have[i] = r && rv_is_number(*r);
        b.v[i] = b.have[i] ? rv_num(*r) : 0;
    }
    return b;
}
static void CtrAfter(const CtrSpec& c, void* s, const CtrSnap& b) {
    for (int i = 0; i < 2; i++) {
        if (!b.have[i]) continue;
        RValue* r = InstVar(s, c.ids[i]);
        if (!r || !rv_is_number(*r)) continue;
        double now = rv_num(*r);
        if (c.mode == CTR_HALF) {
            double d = now - b.v[i];
            if (std::fabs(std::fabs(d) - c.step) < 1e-9) rv_set_real(*r, b.v[i] + d / 2);
        } else if (b.v[i] == 0 && now == 1) rv_set_real(*r, 3);
    }
}
template <int N> struct CtrEvent {
    static FnEvent orig;
    static void Detour(void* s, void* o) {
        if (!g_frOn) { orig(s, o); return; }
        CtrSnap b = CtrBefore(g_ctr[N], s);
        orig(s, o);
        CtrAfter(g_ctr[N], s, b);
    }
};
template <int N> FnEvent CtrEvent<N>::orig = nullptr;
template <int N> struct CtrScript {
    static FnScript orig;
    static RValue* Detour(void* s, void* o, RValue* r, int n, RValue** a) {
        if (!g_frOn) return orig(s, o, r, n, a);
        CtrSnap b = CtrBefore(g_ctr[N], s);
        RValue* res = orig(s, o, r, n, a);
        CtrAfter(g_ctr[N], s, b);
        return res;
    }
};
template <int N> FnScript CtrScript<N>::orig = nullptr;

template <int N> static int HookCounters() {
    int ok = HookCounters<N - 1>();
    CtrSpec& c = g_ctr[N - 1];
    bool ids = false;
    for (int i = 0; i < 2; i++) { c.ids[i] = c.vars[i] ? VarId(c.vars[i]) : -1; ids |= c.ids[i] >= 0; }
    if (!ids) { LogLine("framerate: NOT hooked: counters of %s (vars missing)", c.fn); return ok; }
    uint8_t* f = (uint8_t*)GmlFuncAddr(c.fn);
    void* o = c.script ? InlineHook(f, kPrologue, 19, (void*)CtrScript<N - 1>::Detour, c.fn)
                       : InlineHook(f, kPrologue, 19, (void*)CtrEvent<N - 1>::Detour, c.fn);
    if (c.script) CtrScript<N - 1>::orig = (FnScript)o; else CtrEvent<N - 1>::orig = (FnEvent)o;
    return ok + (o ? 1 : 0);
}
template <> int HookCounters<0>() { return 0; }

// SCREEN Draw GUI (hooked in ultrawide.cpp): counters of the enemy bar / map module pop-ups
static CtrSpec g_ctr64 = { "Object_SCREEN_Draw_64", false, CTR_HALF, { "hpShowEnemyCounter", "mapModuleShowCounter" } };
static CtrSnap g_snap64;
void FrDraw64Before(void* self) { if (g_frOn) g_snap64 = CtrBefore(g_ctr64, self); }
void FrDraw64After(void* self) { if (g_frOn) CtrAfter(g_ctr64, self, g_snap64); }

// Drop platforms: t counts like above; strength goes down 1 per frame under the player, comes back 1 per
// frame, and strengthMax / offTime per frame while the platform is gone (= when it returns).
static FnEvent oDropPlat;
static int idDrop[4] = { -1, -1, -1, -1 };   // t, strength, strengthMax, offTime
static void D_DropPlat(void* s, void* o) {
    if (!g_frOn) { oDropPlat(s, o); return; }
    double b[4]; bool have[4];
    for (int i = 0; i < 4; i++) {
        RValue* r = InstVar(s, idDrop[i]);
        have[i] = r && rv_is_number(*r);
        b[i] = have[i] ? rv_num(*r) : 0;
    }
    oDropPlat(s, o);
    double back = have[2] && have[3] && b[3] > 0 ? b[2] / b[3] : 0;
    for (int i = 0; i < 2; i++) {
        if (!have[i]) continue;
        RValue* r = InstVar(s, idDrop[i]);
        if (!r || !rv_is_number(*r)) continue;
        double d = rv_num(*r) - b[i];
        if (std::fabs(std::fabs(d) - 1) < 1e-9 || (i == 1 && back > 0 && std::fabs(d - back) < 1e-9)) rv_set_real(*r, b[i] + d / 2);
    }
}

// ---- single statements "v += c" / "v -= c" run every frame without a dt factor (static pass 2026-12-26):
// the constant of exactly that instruction is halved while running at 120. Two encodings:
//   mov r64, imm64 (the constant itself)  |  movsd/addsd xmm, [rip+disp] (pointed at an own slot)
struct HalfConst { uint32_t rva; const char* fn; double v; uint8_t* imm = nullptr; double* slot = nullptr; };
static HalfConst g_half[] = {
    { 0x094E1F3, "Object_BatteryCharger_Collision_char", 1.0 },          // loadtime -= 1
    { 0x11116D6, "Object_dirk_Other_15", 1.0 },                          // noDodgeTimer -= 1
    { 0x10E0C7D, "Object_AlphaWolf_Other_15", 0.9 },                     // zspd -= 0.9 (jump gravity)
    { 0x085CD74, "Object_enemy_Step_0", 0.5 },                           // zspd -= 0.5 (tossed enemy)
    { 0x01B9CEE, "Script_Char_SUpdateDiamondBlunderbuss", 1.0 },         // shootQueue -= 1
    { 0x0F73234, "Object_SoccerBall_Step_0", 0.9 },                      // zspd -= 0.9
    { 0x10D021D, "Object_deadHallucination_Step_0", 0.2 },               // accel += 0.2
    { 0x1208637, "Object_GhostBeamBird_Other_15", -1.0 },                // turnBackTime -= 1
    { 0x120864D, "Object_GhostBeamBird_Other_15", -1.0 },
    { 0x13B58AD, "Object_GunSlinger_Other_15", 1.0 },                    // zspd -= 1
    { 0x13B8F97, "Object_GunSlinger_Other_15", 1.0 },                    // nearCharTime += 1
    { 0x13B8FD9, "Object_GunSlinger_Other_15", 1.0 },
    { 0x13E8476, "Object_DiamondSpider_Other_15", 1.0 },                 // eyehold -= 1
    { 0x14EEB2C, "Object_BlackRain_Step_0", 0.5 },                       // yspd -= 0.5
    { 0x151C807, "Object_LeakyRainPart_Step_0", 0.9 },                   // yspd += 0.9
    { 0x14F6D03, "Object_RainbowGlitter_Step_0", 0.2 },                  // glitterYspd[] -= 0.2
    { 0x14F70FE, "Object_RainbowGlitter_Step_0", 0.02040816326530612 },  // glitterAlpha[] -= 1/49
    { 0x0C79EE5, "Object_Menus_Step_2", 1.0 },                           // menuBgFade += 1
    { 0x0C79F24, "Object_Menus_Step_2", 1.0 },
    { 0x0A9718B, "Object_SCREEN_Step_0", 1.0 },                          // fritzfadestall += 1
    { 0x0A97DB4, "Object_SCREEN_Step_0", 1.0 },
    { 0x005C946, "Script_Char_Control", -1.0 },                          // dyingBleedTimer -= 1
    { 0x005C97C, "Script_Char_Control", -1.0 },
    { 0x079C573, "Script_op_obj_deact", -1.0 },                          // deactTimeout -= 1
    { 0x055805D, "Script_DrawEffects", 0.25 },                           // addedEffects[] += 0.25 (water/acid sparkles)
};
static const int kHalfN = (int)(sizeof g_half / sizeof g_half[0]);
static void SetHalf(bool on) {
    for (HalfConst& h : g_half) {
        double v = on ? h.v / 2 : h.v;
        if (h.imm) WriteGameCode(h.imm, &v, 8);
        else if (h.slot) *h.slot = v;
    }
}
static int PatchHalf() {
    int ok = 0;
    for (HalfConst& h : g_half) {
        uint8_t* p = g_mod.base + h.rva;
        const char* own = GmlFuncOf(p);
        bool good = false;
        if (own && !strcmp(own, h.fn)) {
            if ((p[0] == 0x48 || p[0] == 0x49) && (p[1] & 0xF8) == 0xB8) {
                if (std::fabs(*(double*)(p + 2) - h.v) < 1e-12) { h.imm = p + 2; good = true; }
            } else if (p[0] == 0xF2) {
                int i = p[1] == 0x44 ? 2 : 1;   // REX.R: xmm8-15
                if (p[i] == 0x0F && (p[i + 1] == 0x10 || p[i + 1] == 0x58) && (p[i + 2] & 0xC7) == 0x05) {
                    uint8_t* next = p + i + 7;
                    uint8_t* c = next + *(int32_t*)(p + i + 3);
                    if (c > g_mod.base && g_mod.InRData((uintptr_t)c) && std::fabs(*(double*)c - h.v) < 1e-12 && (h.slot = (double*)AllocNearExe(8)) != nullptr) {
                        *h.slot = h.v;
                        int32_t disp = (int32_t)((intptr_t)h.slot - (intptr_t)next);
                        WriteGameCode(p + i + 3, &disp, 4);
                        good = true;
                    }
                }
            }
        }
        if (good) ok++; else LogLine("framerate: NOT patched: constant %g in %s (%X)", h.v, h.fn, h.rva);
    }
    return ok;
}

static bool Match(const uint8_t* p, const uint8_t* sig, size_t n) { return memcmp(p, sig, n) == 0; }

static void HookEvent(const char* name, void* detour, FnEvent* orig) {
    uint8_t* f = (uint8_t*)GmlFuncAddr(name);
    *orig = (FnEvent)InlineHook(f, kPrologue, 19, detour, name);
}

void FrReady() {
    if (g_cfg.fps != 120) { LogLine("framerate: Fps=%d - game's own 30/60", g_cfg.fps); return; }
    idF = VarId("dt_factor"); idA = VarId("dt_alarm_factor"); id60 = VarId("dt_60fps");
    idAlt = VarId("alternating_timer"); idSpin = VarId("spin_scythe"); idRoomT = VarId("roomT");
    fSetSpeed = FindBuiltin("game_set_speed"); fGetSpeed = FindBuiltin("game_get_speed");
    if (idF < 0 || idA < 0 || id60 < 0 || !fSetSpeed || !fGetSpeed) {
        LogLine("framerate: NOT active (dt_factor %d dt_alarm_factor %d dt_60fps %d set %p get %p)", idF, idA, id60, fSetSpeed, fGetSpeed);
        return;
    }
    uint8_t* base = g_mod.base;
    // "first frame" constants: 48 B9 <0.5> (mov rcx, imm64)
    static const uint8_t movHalf[10] = { 0x48, 0xB9, 0, 0, 0, 0, 0, 0, 0xE0, 0x3F };
    const struct { uint32_t rva; const char* fn; } firsts[2] = { { 0x751FE0, "Script_IsFirstFrame" }, { 0x85BFB0, "Object_enemy_Step_0" } };
    for (int i = 0; i < 2; i++) {
        uint8_t* p = base + firsts[i].rva;
        const char* own = GmlFuncOf(p);
        if (own && !strcmp(own, firsts[i].fn) && Match(p, movHalf, 10)) g_immFirst[i] = p + 2;
        else LogLine("framerate: NOT patched: first-frame constant in %s", firsts[i].fn);
    }
    // adjust_image divisor: F2 0F 10 15 <disp32> (movsd xmm2, [2.0])
    {
        uint8_t* p = base + 0x74F440;
        static const uint8_t sig[8] = { 0xF2, 0x0F, 0x10, 0x15, 0xB8, 0x72, 0x23, 0x01 };
        const char* own = GmlFuncOf(p);
        g_adjDiv = (own && !strcmp(own, "Script_juju_framerate_adjust_image") && Match(p, sig, 8)) ? (double*)AllocNearExe(8) : nullptr;
        if (g_adjDiv) {
            *g_adjDiv = 2.0;
            int32_t disp = (int32_t)((intptr_t)g_adjDiv - (intptr_t)(p + 8));
            WriteGameCode(p + 4, &disp, 4);
        } else LogLine("framerate: NOT patched: adjust_image divisor");
    }
    // char Step: E8 call of oldpos_update -> near stub -> D_Oldpos
    {
        uint8_t* site = base + 0x8DAC2D;
        uint8_t* target = (uint8_t*)GmlFuncAddr("Script_oldpos_update");
        const char* own = GmlFuncOf(site);
        uint8_t* stub = nullptr;
        if (target && own && !strcmp(own, "Object_char_Step_0") && site[0] == 0xE8 && site + 5 + *(int32_t*)(site + 1) == target && idRoomT >= 0)
            stub = AllocNearExe(16);
        if (stub) {
            oOldpos = (FnScript)target;
            stub[0] = 0xFF; stub[1] = 0x25; *(int32_t*)(stub + 2) = 0; *(void**)(stub + 6) = (void*)D_Oldpos;   // jmp [rip+0]
            int32_t rel = (int32_t)(stub - (site + 5));
            WriteGameCode(site + 1, &rel, 4);
        } else LogLine("framerate: NOT patched: char oldpos_update call");
    }
    // toggle-var objects (alternating_timer gate after the toggle)
    if (idAlt >= 0) {
        HookEvent("Object_rainmaker_Step_0", (void*)AltStep<0>::Detour, &AltStep<0>::orig);
        HookEvent("Object_SnowMaker_Step_0", (void*)AltStep<1>::Detour, &AltStep<1>::orig);
        HookEvent("Object_SlowSnow_Step_0", (void*)AltStep<2>::Detour, &AltStep<2>::orig);
        HookEvent("Object_ScreenDust_Step_0", (void*)AltStep<3>::Detour, &AltStep<3>::orig);
        HookEvent("Object_TinyDust_Step_0", (void*)AltStep<4>::Detour, &AltStep<4>::orig);
        HookEvent("Object_RainbowBGDust_Step_0", (void*)AltStep<5>::Detour, &AltStep<5>::orig);
    } else LogLine("framerate: NOT hooked: alternating_timer objects (var missing)");
    if (idSpin >= 0) HookEvent("Object_Scythe_Step_0", (void*)D_Scythe, &oScythe);
    HookEvent("Object_BlackRainMaker_Step_0", (void*)Step60<0>::Detour, &Step60<0>::orig);
    HookEvent("Object_SickArea_Step_0", (void*)Step60<1>::Detour, &Step60<1>::orig);
    HookEvent("Object_Spawner_Step_0", (void*)Step60<2>::Detour, &Step60<2>::orig);
    {
        const char* names[4] = { "upTimer", "downTimer", "leftTimer", "rightTimer" };
        bool ok = true;
        for (int i = 0; i < 4; i++) ok &= (idMenuT[i] = VarId(names[i])) >= 0;
        if (ok) HookEvent("Object_Menus_Step_2", (void*)D_MenusStep, &oMenusStep);
        else LogLine("framerate: NOT hooked: menu repeat timers (var missing)");
    }
    {
        int n = HookCounters<kCtrN>();
        LogLine("framerate: frame counters at 60 FPS speed in %d of %d events, %d of %d constants", n, kCtrN, PatchHalf(), kHalfN);
    }
    {
        const char* names[4] = { "t", "strength", "strengthMax", "offTime" };
        bool ok = true;
        for (int i = 0; i < 4; i++) ok &= (idDrop[i] = VarId(names[i])) >= 0;
        if (ok) HookEvent("Object_PhaseDropPlatform_Step_0", (void*)D_DropPlat, &oDropPlat);
        else LogLine("framerate: NOT hooked: drop platforms (var missing)");
    }
    for (int i = 0; i < 2; i++) g_ctr64.ids[i] = VarId(g_ctr64.vars[i]);
    oAdjPos = (FnScript)InlineHook((uint8_t*)GmlFuncAddr("Script_juju_framerate_adjust_position"), kPrologueAdjPos, 19, (void*)D_AdjPos, "Script_juju_framerate_adjust_position");
    g_ready = true;
    LogLine("framerate: ready (120 while the game's FPS option is 60)");
}

static double GameSpeed() {
    RValue r = rv_real(0); RValue a[1] = { rv_real(0) };   // gamespeed_fps
    fGetSpeed(&r, nullptr, nullptr, 1, a);
    return rv_is_number(r) ? rv_num(r) : 0;
}
static void SetGameSpeed(double fps) {
    RValue r = rv_real(0); RValue a[2] = { rv_real(fps), rv_real(0) };
    fSetSpeed(&r, nullptr, nullptr, 2, a);
}

// Every frame from SCREEN pre-draw (main thread).
void FrTick() {
    g_frame++;
    if (!g_ready) return;
    RValue* v60 = GlobalVar(id60);
    bool want = v60 && rv_is_number(*v60) && rv_num(*v60) >= 0.5;
    if (!want) {
        if (g_frOn) { g_frOn = false; SetConsts(false); LogLine("framerate: game in 30 FPS mode - 120 off"); }
        return;
    }
    static unsigned applies = 0;
    if (!g_frOn || GlobalNum(idF, -1) != 0.25 || GlobalNum(idA, -1) != 4) {
        if (++applies <= 5 || applies % 100 == 0)
            LogLine("framerate: 120 on #%u (was dt_factor %g dt_alarm_factor %g)", applies, GlobalNum(idF, -1), GlobalNum(idA, -1));
        SetGameSpeed(120);
        SetGlobalNum(idF, 0.25);
        SetGlobalNum(idA, 4);
        if (!g_frOn) { g_frOn = true; SetConsts(true); }
    }
    if ((g_frame % 120) == 0) {   // the game sets room_speed itself in a few places (debug slow motion)
        double sp = GameSpeed();
        if (sp != 120) { static unsigned n = 0; if (++n <= 5) LogLine("framerate: game speed %g -> 120", sp); SetGameSpeed(120); }
    }
}
