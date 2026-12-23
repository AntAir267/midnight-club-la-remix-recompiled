/* Midnight Club: L.A. Remix's game-thread code from mclr-native 9d73e4c's runtime/disp.c, moved unchanged: frame rate in races,
   draw distance, the expanded city, vertex cache, traffic fade, road table, second city draw's lists, prop and glow limits, Xbox
   control layout, camera orbit, text fixes; then (rewritten only where the toolkit now asks through a hook, game.h) its controller
   mapping, the vblank work and the race timing. */
#define _GNU_SOURCE
#include <math.h>
#include "kernel.h"
#include "vk.h"
#include "ui.h"
#include "dbg.h"
#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
u64 ge_ndraws(void); u64 ge_nlists(void); void ge_sync(void);
extern int g_pad_triggers;
enum { B_SEL = 1, B_START = 8, B_UP = 0x10, B_RIGHT = 0x20, B_DOWN = 0x40, B_LEFT = 0x80, B_L = 0x100, B_R = 0x200,
       B_TRI = 0x1000, B_CIR = 0x2000, B_CRO = 0x4000, B_SQU = 0x8000 };
static float cam_stick_x, cam_stick_y;
/* Races run on the game's real-time clock, so they can draw faster than the PSP: time manager mode 1 takes its step
   from the clock, mode 0 (menus, loading) a fixed 1/60 per frame [verified: f_08900c78 and f_08901cb4 set them], so only
   mode 1 gets the faster tick. 120 is the limit: from a standing start 50 mph takes 2.42 s at 60 and 2.43 s at 120, but
   2.50 at 144, 2.77 at 240 and 3.11 uncapped [verified: the HUD's speed float at 0x08ce6b3c, logged in test runs]. */
int g_race_hz = 120;
/* Draw distance, a matter of what the game draws and nothing it simulates [verified: same speed and path, frame for frame,
   at 350 and 1500]. Its cameras' far plane is 350 in a table of tunings at 0x08c28ed0..0x08c2bcd0, reloaded with each
   city; the fog widens with it, so the same haze reaches further, and props and street light glows follow. */
float g_draw_far = 350;
#define CAM_TUNE_LO 0x08c28000
#define CAM_TUNE_HI 0x08c2c000
#define GUEST_GP_ 0x08c30eb0u
/* Sits among those tunings but is the street props' search radius, in a grid that f_089920f4 limits to 21 cells of 40 m. Past that
   props are cut off at cell edges, with no fade, and pop as the camera moves: so 400 at most, for this and for each type's cull. */
#define PROP_REACH 0x08c2a38cu     /* gp - 27428 */
#define PROP_MAX 400.f
static void draw_far_tick(void) {
    if (g_draw_far > 350.f) { float g = 250.f; u32 b; memcpy(&b, &g, 4); WR32(0x08c30eb0u - 19760, b); }
    /* a margin past the draw distance: objects are kept by centre, and anything past the far plane is flattened onto it, losing its order */
    float tune = g_draw_far > 350.f ? g_draw_far + 500.f : g_draw_far;
    static float now = 350;
    for (u32 a = CAM_TUNE_LO; a < CAM_TUNE_HI; a += 4) {
        float f; memcpy(&f, HP(a), 4);
        if (a == PROP_REACH) continue;
        if (f == 350.f || f == now) memcpy(HP(a), &tune, 4);
    }
    now = tune;
    { float r = g_draw_far > 350.f ? PROP_MAX : 350.f; memcpy(HP(PROP_REACH), &r, 4); }
}
/* The city draws only what its grid cell's precomputed list names (built in f_088a9f74, read through f_088adcf4 and f_088adce4
   by the renderer at f_08bb52a4). The whole city is in memory, so past the original distance everything else in range and in
   view joins the list: sections at *(city+24), 20 bytes each, +4 count, +8 objects of 28 bytes; f_089cb4c8 is the game's own
   frustum test. A list entry is the object, then (distance << 1) | fully-in-view. Draw-only: nothing simulated reads this. */
#define CITY_EXTRA 6000
static u32 city_buf, city_n;
/* The player's car, as the game's boost overlay finds it (f_0892c0e0): the boost objects at +0x1f4 and +0x1f8 */
static void car_boost(CPU *c) {
    extern float g_nitro_a, g_nitro_b, g_car_mph;
    u32 s4 = c->r[4], s5 = c->r[5], s2 = c->r[2], s31 = c->r[31], pl = RD32(GUEST_GP_ - 32296);
    g_nitro_a = g_nitro_b = 0; g_car_mph = 0;
    if (pl >= 0x08800000 && pl < 0x0a000000) {
        c->r[4] = pl; c->r[5] = RD32(pl + 4); guest_fn(0x088301a0)(c);
        u32 o = c->r[2], h = o >= 0x08800000 && o < 0x0a000000 ? RD32(o + 20) : 0, car = h >= 0x08800000 && h < 0x0a000000 ? RD32(h + 4) : 0;
        if (car >= 0x08800000 && car < 0x0a000000) {
            { u32 w = RD32(car + 0xe0); float v; memcpy(&v, &w, 4); g_car_mph = fabsf(v) * 2.237f; }
            if (g_dbg_cam) dbg_car(c, car);     /* m/s [verified: tracks the speedometer] */
            u32 a = RD32(car + 0x1f4), b = RD32(car + 0x1f8), v;
            if (a >= 0x08800000 && a < 0x0a000000) { v = RD32(a + 0x18); memcpy(&g_nitro_a, &v, 4); }
            if (b >= 0x08800000 && b < 0x0a000000) { v = RD32(b + 0x14); memcpy(&g_nitro_b, &v, 4); }
        }
        /* For MC3's headlight cones [work/mc3/spec_round2.md A.2, A.3; verified: decompiles, not yet read at run time]: R = the car's render
           object (h + 8); R+0x1a4 eases 0..1 while HEADLIGHTS (control row 9) is held, Remix's high-beam flash; the camera director
           RD32(o + 0x6c) keeps the camera index at +0x48, 0 the POV (bumper) camera, as MC3's camera-mode word 0. */
        { extern float g_hibeam; extern int g_cam_pov; g_hibeam = 0; g_cam_pov = 0;
          u32 R = h >= 0x08800000 && h < 0x0a000000 ? RD32(h + 8) : 0;
          if (R >= 0x08800000 && R < 0x0a000000) { u32 w = RD32(R + 0x1a4); float f; memcpy(&f, &w, 4); g_hibeam = f >= 0 && f <= 1 ? f : 0; }
          u32 D = o >= 0x08800000 && o < 0x0a000000 ? RD32(o + 0x6c) : 0;
          if (D >= 0x08800000 && D < 0x0a000000) g_cam_pov = RD32(D + 0x48) == 0; }
    }
    c->r[4] = s4; c->r[5] = s5; c->r[2] = s2; c->r[31] = s31;
}
/* The city's other half: instances at section +12 (count) and +16 (array), 112 bytes each, most of its buildings, road pieces and trees
   [from CITY-STUDY.md, 9,409 in LA]. Positions don't change, so they're read once a city. Those the lists leave out nearer than the lists reach
   are hidden from this spot, so instances start at 300 m, and only the big ones (radius over 20, about 1,200: the roads and buildings), which looks
   the same as all of them from far off and draws less. Dead end: from 150 m, with smaller ones to 700 m, more than doubled draws. */
typedef struct { u32 o; float x, y, z, r; } CityInst;
static CityInst *city_inst; static int city_ninst; static u32 city_inst_of;
float g_cam_pos[3];
/* A new city can load at the same address, so a sample of the data is the test for whether the scan still holds */
static u32 city_sig(u32 ct) {
    u32 secs = RD32(ct + 24), nsec = RD32(ct + 20), h = 2166136261u;
    if (nsec > 64) return 0;
    for (u32 s = 0; s < nsec; s++) {
        u32 n = RD32(secs + s * 20 + 12), base = RD32(secs + s * 20 + 16);
        h = (h ^ n ^ base) * 16777619u;
        for (u32 i = 0; i < n; i += 37) h = (h ^ RD32(base + i * 112) ^ RD32(base + i * 112 + 0x50)) * 16777619u;
    }
    return h;
}
static void city_scan(CPU *c, u32 ct) {
    free(city_inst); city_inst = NULL; city_ninst = 0;
    u32 secs = RD32(ct + 24), nsec = RD32(ct + 20), total = 0;
    for (u32 s = 0; s < nsec; s++) total += RD32(secs + s * 20 + 12);
    if (!total || total > 40000) return;
    city_inst = malloc(total * sizeof *city_inst);
    for (u32 s = 0; s < nsec; s++) {
        u32 n = RD32(secs + s * 20 + 12), base = RD32(secs + s * 20 + 16);
        for (u32 i = 0; i < n; i++) {
            u32 o = base + i * 112, vt = RD32(o);
            c->r[4] = o + (s32)(s16)RD16(vt + 24); guest_fn(RD32(vt + 28))(c);
            u32 p = c->r[2]; CityInst *e = &city_inst[city_ninst++]; e->o = o;
            u32 b; b = RD32(p); memcpy(&e->x, &b, 4); b = RD32(p + 4); memcpy(&e->y, &b, 4); b = RD32(p + 8); memcpy(&e->z, &b, 4);
            vt = RD32(o);
            c->r[4] = o + (s32)(s16)RD16(vt + 32); guest_fn(RD32(vt + 36))(c);
            e->r = c->f[0];
        }
    }
    LOG("city %x: %d instances", ct, city_ninst);
}
/* f_08aad1c4(a, b, size) sets the game's pair of display lists. Dense far views wrote past the end of them, onto whatever followed, which
   came back as a wild pointer in the GE signal handler [verified: seed 41 crashed at one vblank every run, none at 350 m, none with this]. */
void mclr_list_grow(CPU *c) {
    if (c->r[6] < 0x30000) return;
    c->r[4] = 0x0c000000; c->r[5] = 0x0c800000; c->r[6] = 0x00800000;
}
/* The vertex cache (f_08a23cd4 and on, at 0x08c60c28): model vertices are packed, and each mesh drawn is unpacked into a block held while it stays in use. The blocks came from
   613 KB of VRAM (pool *(gp-19660), set up by f_08af70cc) and past that the main heap (f_08af4278), and there are 1151 entries. A mesh that can't get one is simply not drawn that
   frame (f_08a2125c sets flag 0x01000000 in the draw state; f_08a20e90 then skips it) and tries again next frame. The far city fills all of it, and since the player's car and much else draw after
   the city they went missing, for seconds at a time. So the blocks come from 32 MB of their own past the PSP's RAM, and entries are added to the list. Draw-only. MCLR_VPOOL=0 for the old way. */
#define VP_BASE 0x0d000000u
#define VP_SIZE 0x02000000u
#define VP_CACHE 0x08c60c28u        /* +0 made this frame, +8 entries in use, +12 buckets, +24060 free list */
#define VP_MAXCLS 8192
#define VP_MORE 16000
static u32 vp_next = VP_BASE, vp_free[VP_MAXCLS + 1], vp_more_at; static int vp_off = -1;
static u32 vc_peak, vc_made, vc_nofail, vc_nofull, vp_peak_used; u32 g_vc_frame_fail;
int mclr_vpool_alloc(CPU *c) {
    if (c->r[31] != 0x08a241c4u) return 0;       /* the vertex cache's own call; the pool also holds targets and textures */
    if (vp_off < 0) { const char *e = getenv("MCLR_VPOOL"); vp_off = e && !atoi(e); }
    if (vp_off) return 0;
    u32 cls = (c->r[5] + 15) >> 4, a;
    if (cls <= VP_MAXCLS && vp_free[cls]) { a = vp_free[cls]; vp_free[cls] = RD32(a - 8); V0 = a; return 1; }
    u32 need = cls * 16 + 16;
    if (vp_next + need > VP_BASE + VP_SIZE - VP_MORE * 20) { V0 = 0; return 1; }       /* the game then frees what's unused and asks again */
    a = vp_next + 16; WR32(a - 16, cls); vp_next += need; V0 = a;
    return 1;
}
int mclr_vpool_free(CPU *c) {
    u32 a = c->r[5];
    if (a < VP_BASE || a >= VP_BASE + VP_SIZE) return 0;
    u32 cls = RD32(a - 16);
    if (cls <= VP_MAXCLS) { WR32(a - 8, vp_free[cls]); vp_free[cls] = a; }
    return 1;
}
/* After the cache sets up its free list: more entries of 20 bytes, from the end of our block, on the same list */
void mclr_vcache_more(CPU *c) {
    if (vp_off < 0) { const char *e = getenv("MCLR_VPOOL"); vp_off = e && !atoi(e); }
    if (vp_off) return;
    u32 cache = c->r[4], base = VP_BASE + VP_SIZE - VP_MORE * 20;
    u32 head = RD32(cache + 24060);
    /* the game's own list ends in a null at its last entry: ours go in front */
    for (u32 i = 0; i < VP_MORE; i++) { u32 e = base + i * 20; for (int k = 4; k < 20; k += 4) WR32(e + k, 0); WR32(e, i + 1 < VP_MORE ? e + 20 : head); }
    WR32(cache + 24060, base);
    (void)vp_more_at;
}
/* A second limit: only so many new blocks a frame (32 seen in races [verified: refusals stop at made = 32 per frame]), with the rest of the meshes left out until their turn comes.
   It spares a PSP the unpacking, and with the far city it made a view fill in over many frames. */
extern int g_fx_env;
void mclr_vcache_limit(CPU *c) { if (g_draw_far > 350.f || g_fx_env == 2) c->r[4] = 0x7fffffff; }
void mclr_vcache_note(int k) { if (k == 1) vc_nofail++; else vc_nofull++; g_vc_frame_fail++; }
/* Once a frame, before the cache's counters clear */
void mclr_vcache_tick(CPU *c) {
    u32 made = RD32(VP_CACHE), used = RD32(VP_CACHE + 8);
    if (used > vc_peak) vc_peak = used;
    if (made > vc_made) vc_made = made;
    if (vp_next - VP_BASE > vp_peak_used) vp_peak_used = vp_next - VP_BASE;
    if (g_dbg & DBG_CITY) dbg_vcache(RD32(0x08c50000u - 20048 + 68), made, used, vc_nofail, vc_nofull, vp_next - VP_BASE);
    if (g_dbg & DBG_CAR) dbg_vcache(RD32(0x08c50000u - 20048 + 68), made, used, vc_nofail, vc_nofull, vp_next - VP_BASE);
    g_vc_frame_fail = 0;
}
static int g_traffic_alpha = 255;
struct CE { u32 o, v; };
static int cmp_ce(const void *a, const void *b) { u32 x = ((const struct CE *)a)->v >> 1, y = ((const struct CE *)b)->v >> 1; return x < y ? 1 : x > y ? -1 : 0; }
/* Traffic fade, MC3's (0x73ff0): opaque to 0.75 L, gone at L, with L from the car's own DrawDistance and MC3's base of 250. The PSP build computes
   L (f_08b1bd90) and ignores it, always using 255, so cars popped at the edge of where they're simulated. Lights cut off at 500 m, past the longest L. */
void mclr_traffic_l(CPU *c) {
    extern float g_draw_far;
    if (g_draw_far <= 350.f) return;
    float d, L = c->f[0]; u32 w = RD32(c->r[29] + 32); memcpy(&d, &w, 4);
    g_traffic_alpha = d <= 0.75f * L ? 255 : d >= L ? 0 : (int)((L - d) * 255.f / (0.25f * L));
    }
/* The game never reads that alpha when drawing, so the fade is the renderer's: each fading car's position goes in a table, and ge.c screens out that share of the
   pixels of every draw placed on it (body, wheels, glass and driver have their own matrices, all close to the car's position at +112 [verified: 2026-11-01 frames]). */
struct FadeCar g_fade_cars[64]; int g_fade_n;
void mclr_traffic_alpha(CPU *c) {
    extern float g_draw_far;
    static const char *force; static int init; if (!init) { init = 1; force = getenv("MCLR_TFADE"); }
    if (g_draw_far <= 350.f) return;
    u32 p = c->r[16] + c->r[18];
    int a = force ? atoi(force) : g_traffic_alpha;
    WR8(p + 222, a);
    if (!a) WR8(p + 412, 1);
    else if (a < 255 && g_fade_n < 64) {
        struct FadeCar *f = &g_fade_cars[g_fade_n++];
        u32 w[3] = { RD32(c->r[16] + 112), RD32(c->r[16] + 116), RD32(c->r[16] + 120) };
        memcpy(f->pos, w, 12); f->hide = 1.f - a / 255.f;
    }
}
/* Road and ground materials: class 0x47, city_road, in the city's own material tables (root +8 count, +12 table of {vt, list, n}) [verified: class set at 0x08b79a2c; pack layout: work/parity1/mats*.py].
   A material holds a reference at +0x10, directly or through a wrapper (low byte of +4 is 2, then +0x1c, then +0xc), to a texture object with its palette at +0x20 [verified: runtime log, the CLUT the GE loads is there, pixels 0x60 after it].
   The renderer knows only the addresses it's told to draw from, so a small table of those palettes goes to it. */
#define ROAD_N 2048
static u32 road_tab[ROAD_N]; static int road_used;
int mclr_road_is(u32 a) { if (!road_used || !a) return 0; for (u32 h = (a * 2654435761u) >> 21;; h = (h + 1) & (ROAD_N - 1)) { if (!road_tab[h]) return 0; if (road_tab[h] == a) return 1; } }
static void road_add(u32 a) { for (u32 h = (a * 2654435761u) >> 21;; h = (h + 1) & (ROAD_N - 1)) { if (road_tab[h] == a) return; if (!road_tab[h]) { road_tab[h] = a; road_used++; return; } } }
static void road_scan(u32 ct) {
    static u32 of; extern int g_fx_detail;
    if (!g_fx_detail) return;
    u32 n = RD32(ct + 8), tab = RD32(ct + 12);
    if (n != 18) return;
    u32 sig = city_sig(ct); if (sig == of) return; of = sig;
    { extern void ge_sync(void); ge_sync(); }
    memset(road_tab, 0, sizeof road_tab); road_used = 0;
    int mats = 0;
    for (u32 b = 0; b < n; b++) {
        u32 list = RD32(tab + b * 16 + 4), cnt = RD32(tab + b * 16 + 8) & 0xffff;
        for (u32 i = 0; i < cnt; i++) {
            u32 e = RD32(list + i * 4);
            if (!e || (RD32(e + 4) & 0x7f) != 0x47) continue;
            u32 x = RD32(e + 0x1c);
            if ((RD32(e + 0x14) & 0xff) == 2) x = RD32(x + 0xc);
            if (x < 0x08800000 || x >= 0x0a000000 || road_used > ROAD_N / 2 - 2) continue;
            road_add(x + 0x20); mats++;
        }
    }
    LOG("road detail: %d materials", mats);
}
/* Which instances join past the lists: from this distance, all above this radius, and smaller ones while r/d is above k */
static float inst_near = 300, inst_rmin = 20, inst_k = 0.02f;
void mclr_city_more(CPU *c) {
    { static int init; if (!init) { init = 1; const char *e = getenv("MCLR_INST"); if (e) sscanf(e, "%f,%f,%f", &inst_near, &inst_rmin, &inst_k); } }
    citylight_tick(c);
    city_n = 0;
    { u32 r0 = RD32(c->r[28] - 30896); if (r0) road_scan(r0); }
    if ((g_dbg & DBG_CITY) && RD32(c->r[28] - 30896)) dbg_city_frame(c, c->r[4], RD32(c->r[28] - 30896));
    if (g_draw_far <= 350.f) { if (g_dbg & DBG_CITY) dbg_city_stats(RD32(c->r[4] + 64), RD32(c->r[4] + 68), 0, 1); return; }
    u32 self = c->r[4], ct = RD32(c->r[28] - 30896);
    if (!ct) return;
    if (!city_buf) city_buf = k_alloc(CITY_EXTRA * 8, 1, "city-extra");
    u32 ra = c->r[31], sp = c->r[29], na = RD32(self + 64), nb = RD32(self + 68);
    static u32 seen[16384];
    if (na + nb > 3500) { if (g_dbg & DBG_CITY) dbg_city_stats(na, nb, 0, 2); return; }
    memset(seen, 0, sizeof seen);
    for (u32 i = 0; i < na + nb; i++) {
        u32 o = i < na ? RD32(self + 72 + i * 8) : RD32(self + 3272 + (i - na) * 8), h = o >> 2;
        while (seen[h & 16383]) h++;
        seen[h & 16383] = o;
    }
    c->r[29] = sp - 96;
    c->r[4] = 0; guest_fn(0x089cb48c)(c);
    u32 secs = RD32(ct + 24), nsec = RD32(ct + 20);
    for (u32 s = 0; s < nsec; s++) {
        u32 n = RD32(secs + s * 20 + 4), base = RD32(secs + s * 20 + 8);
        for (u32 i = 0; i < n && city_n < CITY_EXTRA; i++) {
            u32 o = base + i * 28, h = o >> 2, dup = 0;
            while (seen[h & 16383]) { if (seen[h & 16383] == o) { dup = 1; break; } h++; }
            if (dup) continue;
            u32 vt = RD32(o);
            c->r[4] = o + (s32)(s16)RD16(vt + 24); guest_fn(RD32(vt + 28))(c);
            u32 pos = c->r[2], x = RD32(pos), y = RD32(pos + 4), z = RD32(pos + 8);
            vt = RD32(o);
            c->r[4] = o + (s32)(s16)RD16(vt + 32); guest_fn(RD32(vt + 36))(c);
            u32 ss = c->r[29] + 32;
            WR32(ss, x); WR32(ss + 4, y); WR32(ss + 8, z); WR32(ss + 12, c->fi[0]);
            c->r[4] = 0; c->r[5] = ss; c->r[6] = ss + 16; guest_fn(0x089cb4c8)(c);
            u32 vis = c->r[2], db = RD32(ss + 16); float d; memcpy(&d, &db, 4);
            if (!vis || d > g_draw_far) continue;
            WR32(city_buf + city_n * 8, o);
            WR32(city_buf + city_n * 8 + 4, (((u32)(s32)d & 0x7fffffffu) << 1) | (vis == 5));
            city_n++;
        }
    }
    { u32 sig = city_sig(ct); if (city_inst_of != sig) { city_inst_of = sig; city_scan(c, ct); } }
    { for (int i = 0; i < city_ninst && city_n < CITY_EXTRA; i++) {
        CityInst *e = &city_inst[i];
        float dx = e->x - g_cam_pos[0], dy = e->y - g_cam_pos[1], dz = e->z - g_cam_pos[2], d2 = dx * dx + dy * dy + dz * dz, far = g_draw_far + e->r;
        if (d2 > far * far || d2 < inst_near * inst_near || (e->r <= inst_rmin && e->r * e->r <= d2 * inst_k * inst_k)) continue;
        u32 o = e->o, h = o >> 2, dup = 0;
        while (seen[h & 16383]) { if (seen[h & 16383] == o) { dup = 1; break; } h++; }
        if (dup) continue;
        u32 ss = c->r[29] + 32, b;
        memcpy(&b, &e->x, 4); WR32(ss, b); memcpy(&b, &e->y, 4); WR32(ss + 4, b); memcpy(&b, &e->z, 4); WR32(ss + 8, b); memcpy(&b, &e->r, 4); WR32(ss + 12, b);
        c->r[4] = 0; c->r[5] = ss; c->r[6] = ss + 16; guest_fn(0x089cb4c8)(c);
        u32 vis = c->r[2], db = RD32(ss + 16); float d; memcpy(&d, &db, 4);
        if (!vis) continue;
        WR32(city_buf + city_n * 8, o);
        WR32(city_buf + city_n * 8 + 4, (((u32)(s32)d & 0x7fffffffu) << 1) | (vis == 5));
        city_n++;
      } }
    /* These come before the game's own entries, drawn in this order: far to near, so what doesn't write depth still overlaps properly */
    { static struct CE ce[CITY_EXTRA];
      for (u32 i = 0; i < city_n; i++) { ce[i].o = RD32(city_buf + i * 8); ce[i].v = RD32(city_buf + i * 8 + 4); }
      qsort(ce, city_n, sizeof *ce, cmp_ce);
      for (u32 i = 0; i < city_n; i++) { WR32(city_buf + i * 8, ce[i].o); WR32(city_buf + i * 8 + 4, ce[i].v); } }
    c->r[4] = self; c->r[29] = sp; c->r[31] = ra;
    if (g_dbg & DBG_CITY) dbg_city_stats(na, nb, city_n, 0);
}
/* The second city draw for car reflections (vk_scene.h has the camera). After the frame's own passes, the pass loop f_0893e534 runs once more over a copy of
   its class table holding only the city and the sky, between two markers the GE turns into a change of target and camera; the walker f_08bb52a4 gets its own
   list, since the game's has only what's ahead of the camera. Entries say "fully inside", which leaves out the game's clipper: Vulkan clips. Nothing is
   read back: this only adds to the display list. */
static u32 env_buf, env_tab; static u32 env_n; static int env_on, env_inside;
static void env_add(u32 o, float x, float y, float z, float r, const float *eye, const float *dir, float far, int small) {
    float dx = x - eye[0], dy = y - eye[1], dz = z - eye[2], d2 = dx * dx + dy * dy + dz * dz, lim = far + r;
    if (d2 > lim * lim || dx * dir[0] + dy * dir[1] + dz * dir[2] + r < 0) return;
    if (small && r <= 20.f && r * r <= d2 * 0.03f * 0.03f) return;
    if (env_n >= CITY_EXTRA) return;
    WR32(env_buf + env_n * 8, o); WR32(env_buf + env_n * 8 + 4, (((u32)(s32)sqrtf(d2) & 0x7fffffffu) << 1) | 1);
    env_n++;
}
static void env_list(CPU *c, u32 ct) {
    float eye[3] = {g_cam_pos[0] + g_env2_rel[0], g_cam_pos[1] + g_env2_rel[1] + 1.f, g_cam_pos[2] + g_env2_rel[2]};
    float dir[3] = {-g_env2_rel[0], -g_env2_rel[1] - 1.f, -g_env2_rel[2]}, far = g_draw_far < 1000.f ? g_draw_far : 1000.f;
    env_n = 0;
    u32 secs = RD32(ct + 24), nsec = RD32(ct + 20);
    for (u32 s = 0; s < nsec; s++) {
        u32 n = RD32(secs + s * 20 + 4), base = RD32(secs + s * 20 + 8);
        for (u32 i = 0; i < n; i++) {
            u32 o = base + i * 28, vt = RD32(o);
            c->r[4] = o + (s32)(s16)RD16(vt + 24); guest_fn(RD32(vt + 28))(c);
            u32 pos = c->r[2], wb[3] = {RD32(pos), RD32(pos + 4), RD32(pos + 8)};
            vt = RD32(o);
            c->r[4] = o + (s32)(s16)RD16(vt + 32); guest_fn(RD32(vt + 36))(c);
            float w[3]; memcpy(w, wb, 12);
            env_add(o, w[0], w[1], w[2], c->f[0], eye, dir, far, 0);
        }
    }
    { u32 sig = city_sig(ct); if (city_inst_of != sig) { city_inst_of = sig; city_scan(c, ct); } }
    for (int i = 0; i < city_ninst; i++) { CityInst *e = &city_inst[i]; env_add(e->o, e->x, e->y, e->z, e->r, eye, dir, far, 1); }
    static struct CE ce[CITY_EXTRA];
    for (u32 i = 0; i < env_n; i++) { ce[i].o = RD32(env_buf + i * 8); ce[i].v = RD32(env_buf + i * 8 + 4); }
    qsort(ce, env_n, sizeof *ce, cmp_ce);
    for (u32 i = 0; i < env_n; i++) { WR32(env_buf + i * 8, ce[i].o); WR32(env_buf + i * 8 + 4, ce[i].v); }
}
static u32 g_env_mask = 0xfa; static int g_env_traffic = 1;      /* passes 2, 8, 0x10, 0x20 (traffic bodies [verified: frames of a farm run, 2026-11-18]), 0x40, 0x80 */
/* Traffic in the second draw. Cars are class 7's list (see env_cars_show); a traffic car's draw f_08b1c3cc decides in pass 1
   whether the game's camera sees it, keeping the answer at +0x19c (1 hidden), and registers its glows and lights there and in pass 4 [verified: reading].
   The second draw skips passes 1 and 4, and for its length shows the cars it can see, leaving the player's car out; each car's flag is put back after. */
static u32 envcar_o[96]; static u8 envcar_hid[96]; static int envcar_n;
static void env_cars_show(u32 tab) {
    float eye[3] = {g_cam_pos[0] + g_env2_rel[0], g_cam_pos[1] + g_env2_rel[1] + 1.f, g_cam_pos[2] + g_env2_rel[2]};
    float dir[3] = {-g_env2_rel[0], -g_env2_rel[1] - 1.f, -g_env2_rel[2]}, far = g_draw_far < 1000.f ? g_draw_far : 1000.f;
    envcar_n = 0;
    int nitems = 0, nvt = 0, ncls = 0;
    /* Traffic cars hang off class 7 (class draw f_08b13900, list at +0xc, next at +0x18); a traffic car's draw is f_08b1c3cc [verified: its function tables 0x08c1e5dc and 0x08c1e68c; class 12 holds only
       the racers' cars, f_0897e400, log]. */
    for (int i = 0; i < 20; i++) {
        u32 p = RD32(tab + i * 4);
        if (!p || RD32(RD32(p) + 0x24) != 0x08b13900) continue;
        ncls++;
        /* its list holds managers (draw f_0893ec3c) whose own lists, at +0x1c with next at +8, hold the cars, drawn through vt+0x2c with the adjust at vt+0x28 [verified: log, decompile] */
        for (u32 m = RD32(p + 0xc), mk = 0; m >= 0x08800000 && m < 0x0a000000 && mk < 32; m = RD32(m + 0x18), mk++)
        for (u32 it = RD32(RD32(m) + 0x1c) == 0x0893ec3c ? RD32(m + 0x1c) : 0, k = 0; it >= 0x08800000 && it < 0x0a000000 && k < 512 && envcar_n < 96; it = RD32(it + 8), k++) {
            u32 vt = RD32(it), o = it + (s32)(s16)RD16(vt + 0x28); nitems++;
            { static u32 seen[16]; static int ns; if (g_dbg && ns < 16) { int f = 0; for (int q = 0; q < ns; q++) f |= seen[q] == vt; if (!f) { seen[ns++] = vt; LOG("env cars: car vt %#x draw %#x adj %d", vt, RD32(vt + 0x2c), (s16)RD16(vt + 0x28)); } } }
            if (RD32(vt + 0x2c) != 0x08b1c3cc) continue;
            nvt++;
            float w[3]; for (int j = 0; j < 3; j++) { u32 bb = RD32(o + 0x70 + j * 4); memcpy(&w[j], &bb, 4); }
            float dx = w[0] - eye[0], dy = w[1] - eye[1], dz = w[2] - eye[2], d2 = dx * dx + dy * dy + dz * dz;
            if (d2 < 4.f * 4.f || d2 > far * far || dx * dir[0] + dy * dir[1] + dz * dir[2] < -4.f) continue;     /* the player's car is the one at the eye */
            envcar_o[envcar_n] = o; envcar_hid[envcar_n] = RD8(o + 0x19c); envcar_n++;
            WR8(o + 0x19c, 0);
        }
    }
    { static u32 n; if (g_dbg && ++n % 600 == 1) LOG("env cars: classes %d, items %d, traffic draws %d, shown %d", ncls, nitems, nvt, envcar_n); }
}
static void env_cars_log(void) { static u32 n; if (g_dbg && ++n % 600 == 1) LOG("env cars: %d shown", envcar_n); }
static void env_list_log(u32 tab) {
    static int done; if (done || !g_dbg) return; done = 1;
    for (int i = 0; i < 20; i++) { u32 p = RD32(tab + i * 4); if (!p || RD32(RD32(p) + 0x24) != 0x08b13900) continue;
        int k = 0; for (u32 o = RD32(p + 0xc); o >= 0x08800000 && o < 0x0a000000 && k < 6; o = RD32(o + 0x18), k++)
            LOG("env cars: class %d item %#x vt %#x adj %d draw %#x", i, o, RD32(o), (s16)RD16(RD32(o) + 0x18), RD32(RD32(o) + 0x1c)); }
}
static void env_cars_restore(void) { for (int i = 0; i < envcar_n; i++) WR8(envcar_o[i] + 0x19c, envcar_hid[i]); envcar_n = 0; }
int mclr_env_pass(CPU *c) {
    if (g_fx_env != 2 || env_inside || !g_env2_rel_ok) return 0;
    u32 tm = RD32(0x08c29da0);
    if (tm < 0x08800000 || tm >= 0x0a000000 || RD32(tm + 68) != 1) return 0;
    u32 gp = c->r[28], ct = RD32(gp - 30896), tabp = gp - 0x6e28, tab = RD32(tabp);
    if (!ct || !tab) return 0;
    /* The frame's own passes first: run before them, it took trees and lamp posts near the camera out of the frame [verified: frames against option 1].
       So the reflection is a frame old, which at these rates doesn't show. */
    if (!env_buf) { env_buf = k_alloc(CITY_EXTRA * 8, 1, "env-list"); env_tab = k_alloc(20 * 4, 1, "env-classes"); }
    /* test aid: MCLR_MAIN_DROP leaves classes out of the frame's own passes, to see what each one draws */
    { static u32 drop = 1; if (drop == 1) { const char *e = getenv("MCLR_MAIN_DROP"); drop = e ? strtoul(e, NULL, 0) : 0; }
      if (drop) { for (int i = 0; i < 20; i++) WR32(env_tab + i * 4, (drop >> i & 1) ? 0 : RD32(tab + i * 4)); WR32(tabp, env_tab); } }
    env_inside = 1; guest_fn(0x0893e534)(c); env_inside = 0;
    WR32(tabp, tab);
    if (!env_buf) { env_buf = k_alloc(CITY_EXTRA * 8, 1, "env-list"); env_tab = k_alloc(20 * 4, 1, "env-classes"); }
    { static int logged; if (!logged) { logged = 1; for (int i = 0; i < 20; i++) { u32 p = RD32(tab + i * 4); if (p) LOG("pass class %d at %#x mask %#x draw %#x on %d", i, p, RD32(p + 4), RD32(RD32(p) + 0x24), RD8(p + 16)); } } }
    /* class 1 the city's blocks (walker f_08bb52a4), 2 the roads and ground, 3 the sky [verified: each drawn alone, MCLR_ENV_SHOW]. 6 and 7 aren't safe twice: they crashed a run */
    static u32 want = 0x0c; { static int init; if (!init) { init = 1; const char *e = getenv("MCLR_ENV_CLASSES"); if (e) want = strtoul(e, NULL, 0); } }
    { static int init; if (!init) { init = 1; const char *e = getenv("MCLR_ENV_MASK"); if (e) g_env_mask = strtoul(e, NULL, 0); e = getenv("MCLR_ENV_TRAFFIC"); if (e) g_env_traffic = atoi(e); } }
    u32 save[32]; memcpy(save, c->r, sizeof save);
    c->r[29] -= 96;
    env_list(c, ct);
    for (int i = 0; i < 20; i++) {
        u32 p = RD32(tab + i * 4), keep = p && (RD32(RD32(p) + 0x24) == 0x08bb52a4 || (want >> i & 1) || (g_env_traffic && RD32(RD32(p) + 0x24) == 0x08b13900));
        WR32(env_tab + i * 4, keep ? p : 0);
    }
    /* Only the world's passes: 0x100 and 2 can also add the bloom (f_08ab2e98), which must stay in the frame's own, and 4 the light flares
       (f_088a1d2c, through gp-0x78d0). That pointer used to be cleared instead, and class 6 writes through it: the crash with 6 and 7 [likely].
       Pass 1 stays out too: there cars test the game's camera and register their glows (see env_cars_show). */
    u32 bloom = RD8(gp - 0x5d18), mask = RD16(gp - 0x6e24);
    WR32(tabp, env_tab); WR8(gp - 0x5d18, 0); WR16(gp - 0x6e24, g_env_mask);
    { u32 lp = RD32(0x08c4bf78); WR32(lp, 0x4d4335); WR32(0x08c4bf78, lp + 4); }
    if (g_env_traffic) { env_list_log(tab); env_cars_show(tab); env_cars_log(); }
    env_inside = env_on = 1;
    guest_fn(0x0893e534)(c);
    env_inside = env_on = 0;
    env_cars_restore();
    { u32 lp = RD32(0x08c4bf78); WR32(lp, 0x4d4336); WR32(0x08c4bf78, lp + 4); }
    WR32(tabp, tab); WR8(gp - 0x5d18, bloom); WR16(gp - 0x6e24, mask);
    memcpy(c->r, save, sizeof save);
    return 1;
}
int mclr_city_count(CPU *c) { if (env_on) { c->r[2] = env_n; return 1; } c->r[2] = RD32(c->r[5] + 68) + city_n; return 1; }
int mclr_city_entry(CPU *c) {
    if (env_on) { c->r[2] = env_buf + c->r[6] * 8; return 1; }
    if (g_dbg & DBG_CITY) dbg_city_seen(c->r[6] < city_n ? RD32(city_buf + c->r[6] * 8) : RD32(c->r[5] + 3272 + (c->r[6] - city_n) * 8), c->r[6] < city_n, c->r[17]);
    if (c->r[6] < city_n) { c->r[2] = city_buf + c->r[6] * 8; return 1; }
    c->r[6] -= city_n;
    return 0;
}
void mclr_prop_cull(CPU *c) {       /* loading a prop type: f12 is its cull distance, the game's clamp already applied */
    float cull = c->f[12] * g_draw_far / 350.f;
    c->f[12] = cull < PROP_MAX ? cull : c->f[12] > PROP_MAX ? c->f[12] : PROP_MAX;
    WR32(c->r[19] + 152, c->fi[12]);
}
/* Street light glows fade out at this distance, and the pool holds 500 a frame: past that, whichever come last vanish, which
   shows as lights popping as the camera moves. So the distance eases down when the pool is nearly full. The glow's size goes as
   d * (1 - d / limit): scaled so that its peak stays the original's. */
static float glow_limit = 350; static u32 glow_peak;
void mclr_glow_far(CPU *c) { memcpy(&c->r[5], &glow_limit, 4); }
void mclr_glow_size(CPU *c) { float v = c->f[12] * 350.f / glow_limit; u32 b; memcpy(&b, &v, 4); WR32(c->r[5] + 12, b); }
void mclr_glow_count(CPU *c) { if (c->r[5] > glow_peak) glow_peak = c->r[5]; }
/* MC3 holds 500 far glows to Remix's 150 (MC3 0x95790, Remix f_088a43c4). The pool lives inline at +0xab40 with other data after it, so ours is apart:
   writer and drawer both take their slot's 20-byte offset from the owner in r4 - r16 [verified: 0x088a47c0, 0x088a3eb4]. */
void mclr_glow_store(CPU *c) {
    static u32 buf;
    if (!buf) buf = k_alloc(500 * 20, 1, "far-glows");
    c->r[5] = buf + (c->r[4] - c->r[16]);
}
static void glow_tick(void) {
    if (g_draw_far <= 350.f) glow_limit = 350;
    else if (glow_peak >= 450) glow_limit *= 0.98f;
    else if (glow_peak < 400 && glow_limit < g_draw_far) glow_limit *= 1.005f;
    if (glow_limit > g_draw_far) glow_limit = g_draw_far;
    if (glow_limit < (g_draw_far > 350.f ? 500 : 350)) glow_limit = g_draw_far > 350.f ? 500 : 350;
    glow_peak = 0;
}
/* The Xbox layout: the game's own action table is set so that RT and LT (the PSP's R and L) are gas and brake. Menus keep A and B. */
int g_xbox_layout = 1;
#define ACT_TAB(i) (0x08c3ce04 + (i) * 12)
#define ACT_TAB2(i) (0x08c4bdb4 + (i) * 12)
static void layout_tick(void) {
    static const struct { u8 row, bit; } xb[] = {{0, 0x20}, {3, 0x08}, {4, 0x04}, {5, 0x40}, {6, 0x80}, {7, 0x10}, {13, 0x80}};    /* function, gas, brake, handbrake, nitro, ability, change camera (with function) */
    static u32 saved[7]; static int have, was;
    if (g_xbox_layout) {
        for (int i = 0; i < 7; i++) {
            u32 v = RD32(ACT_TAB(xb[i].row));
            if (v != xb[i].bit) { if (v && !was) saved[i] = v, have = 1; WR32(ACT_TAB(xb[i].row), xb[i].bit); WR32(ACT_TAB2(xb[i].row), xb[i].bit); }
        }
        was = 1;
    } else if (was) {
        for (int i = 0; i < 7 && have; i++) { WR32(ACT_TAB(xb[i].row), saved[i]); WR32(ACT_TAB2(xb[i].row), saved[i]); }
        was = 0;
    }
}
/* The game keeps 200 street props a frame (f_089920f4). That list is what gets drawn, though all can be hit: with more in range,
   the last cells' props vanish and come back as the camera moves. Their range multiplier at gp-27424 eases down to stay under. */
static float prop_k = 1; static u32 prop_peak, prop_gp;
void mclr_prop_count(CPU *c) { prop_gp = c->r[28]; if (c->r[4] > prop_peak) prop_peak = c->r[4]; }
static void prop_tick(void) {
    static float base;
    if (!prop_gp) return;
    u32 a = prop_gp - 27424; float now; u32 bits = RD32(a); memcpy(&now, &bits, 4);
    if (base == 0) base = now;
    if (g_draw_far <= 350.f) prop_k = 1;
    else if (prop_peak >= 190) prop_k *= 0.97f;
    else if (prop_peak < 160 && prop_k < 1) prop_k *= 1.005f;
    if (prop_k > 1) prop_k = 1;
    if (prop_k < 0.2f) prop_k = 0.2f;
    float v = base * prop_k; memcpy(&bits, &v, 4); WR32(a, bits);
    prop_peak = 0;
}
/* Right stick camera: f_088a54b0 takes the frame's camera matrix for the city, viewport and everything after; it gets a copy swung
   around a point in front of the camera, where the car is, by what the stick asks. Back to centre on release. Draw-only. */
static float cam_yaw, cam_pitch; static u32 cam_buf;
float g_cam_y;                      /* the frame's camera height, for ge.c */
extern float g_cam_pos[3];
static void car_boost(CPU *c);
void mclr_cam_orbit(CPU *c) {
    if (g_dbg_cam) dbg_cam(c);
    { u32 tm = RD32(0x08c29da0); if (tm >= 0x08800000 && tm < 0x0a000000 && RD32(tm + 68) == 1) car_boost(c); }
    { u32 b = RD32(c->r[5] + 52); memcpy(&g_cam_y, &b, 4); for (int i = 0; i < 3; i++) { b = RD32(c->r[5] + 48 + i * 4); memcpy(&g_cam_pos[i], &b, 4); } }
    static u64 last; u64 t = k_now(); float dt = (t - last) / 1e6f; last = t; if (dt > 0.1f) dt = 0.1f;
    { const char *e = getenv("MCLR_CAMPOS"); float x, y, z, h; if (e && sscanf(e, "%f,%f,%f,%f", &x, &y, &z, &h) == 4) {
        if (!cam_buf) cam_buf = k_alloc(64, 1, "cam-orbit");
        float ch = cosf(h), sh = sinf(h), o[16] = {ch, 0, -sh, 0, 0, 1, 0, 0, sh, 0, ch, 0, x, y, z, 1};
        for (int i = 0; i < 16; i++) { u32 b; memcpy(&b, &o[i], 4); WR32(cam_buf + i * 4, b); }
        g_cam_y = y; g_cam_pos[0] = x; g_cam_pos[1] = y; g_cam_pos[2] = z; c->r[5] = cam_buf; return; } }
    { const char *e = getenv("MCLR_CAMTEST"); if (e) sscanf(e, "%f,%f", &cam_stick_x, &cam_stick_y); }
    float ty = cam_stick_x * 3.14159f, tp = cam_stick_y * 0.7f, k = 1 - expf(-dt * 10);
    cam_yaw += (ty - cam_yaw) * k; cam_pitch += (tp - cam_pitch) * k;
    if (fabsf(cam_yaw) < 0.002f && fabsf(cam_pitch) < 0.002f) return;
    if (!cam_buf) cam_buf = k_alloc(64, 1, "cam-orbit");
    float m[16]; for (int i = 0; i < 16; i++) { u32 b = RD32(c->r[5] + i * 4); memcpy(&m[i], &b, 4); }
    const float D = 5.5f;
    float piv[3] = {m[12] - m[8] * D, m[13] - m[9] * D, m[14] - m[10] * D};
    float cy = cosf(cam_yaw), sy = sinf(cam_yaw), cp = cosf(cam_pitch), sp = sinf(cam_pitch);
    /* pitch about the camera's own x axis, then yaw about world up; the basis rows and the arm from the pivot all turn alike */
    float o[16]; memcpy(o, m, sizeof o);
    float *vecs[4] = {&o[0], &o[4], &o[8], &o[12]};
    float ax[3] = {m[0], m[1], m[2]};
    o[12] -= piv[0]; o[13] -= piv[1]; o[14] -= piv[2];
    for (int v = 0; v < 4; v++) {
        float *p = vecs[v], d = p[0] * ax[0] + p[1] * ax[1] + p[2] * ax[2];
        float cr[3] = {ax[1] * p[2] - ax[2] * p[1], ax[2] * p[0] - ax[0] * p[2], ax[0] * p[1] - ax[1] * p[0]};
        float q[3]; for (int i = 0; i < 3; i++) q[i] = p[i] * cp + cr[i] * sp + ax[i] * d * (1 - cp);
        p[0] = q[0] * cy + q[2] * sy; p[1] = q[1]; p[2] = -q[0] * sy + q[2] * cy;
    }
    o[12] += piv[0]; o[13] += piv[1]; o[14] += piv[2];
    if (o[13] < piv[1] - 2.0f) o[13] = piv[1] - 2.0f;
    for (int i = 0; i < 16; i++) { u32 b; memcpy(&b, &o[i], 4); WR32(cam_buf + i * 4, b); }
    c->r[5] = cam_buf;
}
/* Saving is to disk here: the game's messages about a Memory Stick and the PSP system get rewritten where they lie in memory. */
static void text_fix(char *s) {
    static const struct { const char *from, *to; } sub[] = {{"the Memory Stick Duo\xaf", "the disk"}, {"the Memory Stick\xaf", "the disk"}, {"Memory Stick Duo\xaf", "Disk"}, {"Memory Stick\xaf", "Disk"}, {"Memory Stick", "Disk"}};
    char *cut = strstr(s, " Do not remove");
    if (!cut) cut = strstr(s, "Do not remove");
    if (cut) *cut = 0;
    for (unsigned i = 0; i < sizeof sub / sizeof *sub; i++) {
        size_t fl = strlen(sub[i].from), tl = strlen(sub[i].to);
        for (char *p; (p = strstr(s, sub[i].from)); ) { memcpy(p, sub[i].to, tl); memmove(p + tl, p + fl, strlen(p + fl) + 1); }
    }
}
static void text_tick(void) {
    char *base = (char *)HP(0x08800000), *end = base + 0x1800000, *p = base;
    while ((p = memmem(p, end - p, "Memory Stick", 12))) {
        char *s = p; while (s > base && (u8)s[-1] >= 0x20) s--;
        if (s + 512 < end && memchr(s, 0, 512)) text_fix(s);
        p += 4;
    }
}

/* ---- controllers (was: pump; the toolkit's pump asks game_pad_triggers per pad, game_stick_menus and game_right_stick) */
/* The game's table of control actions, 12 bytes an entry, holding its own button bits [verified: Controls page presets
   against a memory diff: function/gas/brake/handbrake changed as the page showed; same address in races]. */
#define ACT_GAS 0x08c3ce28
#define ACT_BRAKE 0x08c3ce34
extern int g_xbox_layout;
static u32 action_button(u32 entry, u32 fallback) {
    switch (RD32(entry)) {
    case 0x04: return B_L;
    case 0x08: return B_R;
    case 0x10: return B_TRI;
    case 0x20: return B_CIR;
    case 0x40: return B_CRO;
    case 0x80: return B_SQU;
    }
    return fallback;
}
u32 game_pad_triggers(struct SDL_Gamepad *pad, u32 b, int lt, int rt) {
        if (g_xbox_layout) {
            /* The shoulders' PSP buttons are the triggers'. RB shares X (nitro). Left stick click presses triangle (special ability), right
               stick click D-pad down (look back). The game's camera change is function + a button, so Y presses both; alone, X is nitro and B is function. */
            int lb = SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER), rb = SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
            b &= ~(u32)((lb ? B_L : 0) | (rb ? B_R : 0));
            if (rb) b |= B_SQU;
            if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_LEFT_STICK)) b |= B_TRI;
            if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_RIGHT_STICK)) b |= B_DOWN;
            /* Y: the camera while driving; in a paused screen, the PSP's triangle (the mission log's GPS prompt) */
            if (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_NORTH) && !RD8(RD32(0x08c30eb0u - 0x7110) + 9)) { b &= ~(u32)B_TRI; b |= B_CIR | B_SQU; }
            if (rt) b |= B_R;
            if (lt) b |= B_L;
        } else if (g_pad_triggers) {
            /* the triggers press whatever the current control configuration gives gas and brake */
            if (rt) b |= action_button(ACT_GAS, B_CRO);
            if (lt) b |= action_button(ACT_BRAKE, B_TRI);
        }
    return b;
}
/* the left stick also moves through menus when it's pushed hard: up and down, outside races */
int game_stick_menus(void) {
    u32 tm = RD32(0x08c29da0); int racing = tm >= 0x08800000 && tm < 0x0a000000 && RD32(tm + 68) == 1;
    return racing ? 0 : 1;
}
void game_right_stick(int cam_rx, int cam_ry) {
    { float sx = cam_rx / 32768.f, sy = cam_ry / 32768.f; cam_stick_x = fabsf(sx) < 0.15f ? 0 : sx; cam_stick_y = fabsf(sy) < 0.15f ? 0 : sy; }
}
/* the driving aids (was: ctrl_fill) */
u32 game_test_input(u8 *mx, u8 *my) { return g_dbg_cam ? dbg_drive(mx, my) : 0; }

/* ---- timing (was: vblank_period, race_fast, k_tick_deferrable, the pad read's delay) */
u64 game_vblank_period(void) {
    u32 tm = RD32(0x08c29da0);
    if (g_race_hz > 60 && tm >= 0x08800000 && tm < 0x0a000000 && RD32(tm + 68) == 1) return 1000000 / g_race_hz;
    return 16683;
}
static int race_fast(void) { u32 tm = RD32(0x08c29da0); return g_race_hz > 60 && tm >= 0x08800000 && tm < 0x0a000000 && RD32(tm + 68) == 1; }
int game_tick_deferrable(void) { return race_fast(); }
u32 game_pad_read_delay_us(void) { return race_fast() ? 100 : 2000; }
int game_ge_async(void) {     /* (was: ge.c ge_async; the toolkit checks the option and native screens first) */
    u32 tm = RD32(0x08c29da0);
    return tm >= 0x08800000 && tm < 0x0a000000 && RD32(tm + 68) == 1;
}

/* ---- each vblank (was: the top of disp_vblank) */
void game_vblank(void) {
    { static FILE *sf; static int si; if (!si) { si = 1; const char *e = getenv("MCLR_SPD"); if (e) sf = fopen(e, "w"); }
      if (sf) { float v; extern float g_car_mph; memcpy(&v, HP(0x08ce6b3c), 4); fprintf(sf, "%llu %.3f %llu %.3f %08x\n", (unsigned long long)k_now(), v, (unsigned long long)ge_nlists(), g_car_mph, RD32(0x08c30eb0u - 19872)); } }
    if (g_vblanks % 30 == 0) { draw_far_tick(); layout_tick(); }
    { const char *e = getenv("MCLR_TOD"); if (e) { u32 o = RD32(0x08c30eb0u - 28784); if (o >= 0x08800000 && o < 0x0a000000) WR32(o + 4, atoi(e)); } }
    glow_tick();
    /* outside races: a scan of guest memory is a visible hitch, and the strings are loaded by then */
    { u32 tm = RD32(0x08c29da0); if (g_vblanks % 240 == 0 && !(tm >= 0x08800000 && tm < 0x0a000000 && RD32(tm + 68) == 1)) text_tick(); }
    prop_tick();
}
