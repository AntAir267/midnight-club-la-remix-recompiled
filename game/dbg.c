/* Test aids: nothing here runs unless its environment variable is set. See DESIGN.md Testing and tools/testrun.sh.
   Driving: MCLR_AUTODRIVE="frame;x,z;x,z", MCLR_AUTOMPH, MCLR_AUTOCRASH="frame[,seed]".
   Teleport: MCLR_TP="frame;x,y,z,heading[;frame;x,y,z,heading]".
   Watchers: MCLR_WATCH=<dir>, logs and PNGs of flagged frames there; MCLR_WATCH_ON=car,city,img,draw (default all); MCLR_WATCH_SHOTS=max PNGs. */
#define _GNU_SOURCE
#include "kernel.h"
#include "dbg.h"
#include "vk.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>

int g_dbg, g_dbg_cam;
static char w_dir[512];
static FILE *f_ev, *f_car, *f_city, *f_img, *f_draw;
static int shots_left = 150;
static volatile u32 want_shot; static const char *volatile want_why;
static volatile u64 g_vb_ge;
static int race_on(void) { u32 tm = RD32(0x08c29da0); return tm >= 0x08800000 && tm < 0x0a000000 && RD32(tm + 68) == 1; }
extern float g_car_mph, g_draw_far;

static void shot_req(const char *why, int frames) { want_why = why; if (frames > (int)want_shot) want_shot = frames; }
#define EV(...) do { if (f_ev) { fprintf(f_ev, __VA_ARGS__); fputc('\n', f_ev); fflush(f_ev); } } while (0)

/* ---- driving: from a worktree aid, steering by the camera's position and axes */
static float cam_m[16], car_pos[3]; static u32 car_ptr;
const float *dbg_car_pos(void) { return car_pos; }
static float pts[32][2]; static int npts, pt; static u64 drive_from, crash_from; static float auto_mph = 45; static u32 crash_rng = 1;
static u32 action_bits(u32 entry, u32 fallback) {
    switch (RD32(entry)) { case 0x04: return 0x100; case 0x08: return 0x200; case 0x10: return 0x1000; case 0x20: return 0x2000; case 0x40: return 0x4000; case 0x80: return 0x8000; }
    return fallback;
}
#define ACT_GAS 0x08c3ce28
#define ACT_BRAKE 0x08c3ce34
static u32 rnd(void) { crash_rng ^= crash_rng << 13; crash_rng ^= crash_rng >> 17; crash_rng ^= crash_rng << 5; return crash_rng; }
u32 dbg_drive(u8 *mx, u8 *my) {
    if (!race_on()) return 0;
    if (crash_from && g_vblanks >= crash_from) {
        /* Hold gas with a slight steer until stuck, back off, turn, go again: a wall hit every few seconds wherever it is */
        static int back; static u64 until, next_steer, stuck_since; static float steer;
        u64 now = k_now();
        if (back) {
            if (now >= until) { back = 0; stuck_since = 0; next_steer = 0; LOG("autocrash: forward at vb %llu", (unsigned long long)g_vblanks); }
            *mx = (u8)(128 + steer * 127);
            return action_bits(ACT_BRAKE, 0x100);
        }
        if (now >= next_steer) { next_steer = now + 500000 + rnd() % 2000000; steer = ((int)(rnd() % 200) - 100) / 100.f * 0.35f; }
        if (g_car_mph < 3) { if (!stuck_since) stuck_since = now; else if (now - stuck_since > 1500000) { back = 1; until = now + 1200000; steer = rnd() & 1 ? 1 : -1; LOG("autocrash: back at vb %llu", (unsigned long long)g_vblanks); } }
        else stuck_since = 0;
        *mx = (u8)(128 + steer * 127);
        return action_bits(ACT_GAS, 0x200);
    }
    if (!npts || g_vblanks < drive_from) return 0;
    float dx = pts[pt][0] - cam_m[12], dz = pts[pt][1] - cam_m[14];
    if (dx * dx + dz * dz < 25 * 25) { pt = (pt + 1) % npts; LOG("autodrive: next point %d at vb %llu", pt, (unsigned long long)g_vblanks); }
    float right = dx * cam_m[0] + dz * cam_m[2], fwd = -(dx * cam_m[8] + dz * cam_m[10]);
    float a = atan2f(right, fwd), s = a * 3.0f; if (s > 1) s = 1; if (s < -1) s = -1;
    *mx = (u8)(128 + s * 127);
    if (g_vblanks % 240 == 0) LOG("autodrive: vb %llu cam %.1f,%.1f to %.1f,%.1f angle %.2f %.1f mph", (unsigned long long)g_vblanks, cam_m[12], cam_m[14], pts[pt][0], pts[pt][1], a, g_car_mph);
    float lim = fabsf(a) > 0.5f ? auto_mph * 0.5f : auto_mph;
    return g_car_mph < lim ? action_bits(ACT_GAS, 0x200) : 0;
}
void dbg_cam(CPU *c) { for (int i = 0; i < 16; i++) { u32 b = RD32(c->r[5] + i * 4); memcpy(&cam_m[i], &b, 4); } }

/* ---- the car: impacts, position, teleport */
#define F32(a) ({ u32 b_ = RD32(a); float f_; memcpy(&f_, &b_, 4); f_; })
static void wr_f(u32 a, float f) { u32 b; memcpy(&b, &f, 4); WR32(a, b); }
static struct { u64 vb; float x, y, z, h; } tps[8]; static int ntp, tp_i;
static void teleport(u32 car, float x, float y, float z, float h);
/* Where the game keeps the pointer to the biggest body part's vertices, and each change near it */
static volatile u32 trace_v; static u32 traced, refs[8], ref_snap[8][32]; static int nrefs;
static void refs_scan(void) {
    traced = trace_v; nrefs = 0;
    for (u32 a = 0x08000000; a < 0x0a000000 && nrefs < 8; a += 4) if (RD32(a) == traced) { refs[nrefs] = a; for (int k = 0; k < 32; k++) ref_snap[nrefs][k] = RD32(a - 64 + k * 4); nrefs++; }
    fprintf(f_car, "vb %llu vertices %x referenced at", (unsigned long long)g_vblanks, traced);
    for (int i = 0; i < nrefs; i++) fprintf(f_car, " %x", refs[i]);
    fprintf(f_car, "\n");
    for (int i = 0; i < nrefs; i++) { fprintf(f_car, " at %x:", refs[i] - 64); for (int k = 0; k < 32; k++) fprintf(f_car, " %08x", ref_snap[i][k]); fprintf(f_car, "\n"); }
}
static void refs_tick(void) {
    if (trace_v != traced && (g_vblanks & 7) == 0) refs_scan();
    for (int i = 0; i < nrefs; i++) for (int k = 0; k < 32; k++) { u32 v = RD32(refs[i] - 64 + k * 4); if (v != ref_snap[i][k]) { fprintf(f_car, "vb %llu ref %x+%d: %08x -> %08x\n", (unsigned long long)g_vblanks, refs[i], k * 4 - 64, ref_snap[i][k], v); ref_snap[i][k] = v; } }
}
/* Coverage: tools/covgen.py counts calls per guest function here; MCLR_COV="vb,vb" saves the counts at each of those vblanks, into MCLR_WATCH's folder */
u32 g_cov[0x200000], g_cov_ra[0x200000];
static void cov_tick(void) {
    static const char *e; static int init; static u64 next = ~0ull;
    if (!init) { init = 1; e = getenv("MCLR_COV"); if (e) next = strtoull(e, NULL, 10); }
    if (g_vblanks < next) return;
    char pth[700]; snprintf(pth, sizeof pth, "%s/cov_%llu.bin", w_dir, (unsigned long long)next);
    FILE *f = fopen(pth, "wb"); if (f) { fwrite(g_cov, 4, 0x200000, f); fclose(f); }
    snprintf(pth, sizeof pth, "%s/ra_%llu.bin", w_dir, (unsigned long long)next);
    f = fopen(pth, "wb"); if (f) { fwrite(g_cov_ra, 4, 0x200000, f); fclose(f); }
    if (car_ptr) { snprintf(pth, sizeof pth, "%s/car_%llu.bin", w_dir, (unsigned long long)next); f = fopen(pth, "wb"); if (f) { u32 hdr[2] = {car_ptr, 0x4000}; fwrite(hdr, 4, 2, f); fwrite(HP(car_ptr), 1, 0x4000, f); fclose(f); } }
    e = strchr(e, ','); if (e) { e++; next = strtoull(e, NULL, 10); } else { next = ~0ull; e = ""; }
}
void dbg_car(CPU *c, u32 car) {
    car_ptr = car;
    cov_tick();
    if ((g_dbg & DBG_CAR) && getenv("MCLR_TRACE_REFS")) refs_tick();
    /* The car's world matrix [verified: see DESIGN.md] */
    car_pos[0] = F32(car + 0x1e0); car_pos[1] = F32(car + 0x1e4); car_pos[2] = F32(car + 0x1e8);
    { static const char *e; static int init; static u64 at; if (!init) { init = 1; e = getenv("MCLR_CAR_PROBE"); if (e) at = strtoull(e, NULL, 10); }
      if (e && g_vblanks >= at) {
        at += 1200;
        LOG("car probe vb %llu car %#x mph %.1f cam %.2f %.2f %.2f", (unsigned long long)g_vblanks, car, g_car_mph, cam_m[12], cam_m[13], cam_m[14]);
        for (u32 o = 0; o < 0x1000; o += 4) { float f = F32(car + o), g = F32(car + o + 4), k = F32(car + o + 8);
            if (fabsf(f - cam_m[12]) < 25 && fabsf(g - cam_m[13]) < 25 && fabsf(k - cam_m[14]) < 25) LOG("  +%#x: %.3f %.3f %.3f", o, f, g, k); } } }
    while (tp_i < ntp && g_vblanks >= tps[tp_i].vb) { teleport(car, tps[tp_i].x, tps[tp_i].y, tps[tp_i].z, tps[tp_i].h); tp_i++; }
    /* an impact: speed falling fast over a tenth of a second */
    static float hist[16]; static u64 histt[16]; static int hi; static u64 last_imp;
    u64 now = k_now();
    if (now - histt[(hi + 15) % 16] >= 12000) {
        float old = hist[(hi + 8) % 16];
        hist[hi] = g_car_mph; histt[hi] = now; hi = (hi + 1) % 16;
        if (g_dbg && old - g_car_mph > 8 && now - last_imp > 500000) {
            last_imp = now;
            float dc = sqrtf((car_pos[0] - cam_m[12]) * (car_pos[0] - cam_m[12]) + (car_pos[1] - cam_m[13]) * (car_pos[1] - cam_m[13]) + (car_pos[2] - cam_m[14]) * (car_pos[2] - cam_m[14]));
            EV("impact vb %llu mph %.1f -> %.1f car %.1f %.1f %.1f cam dist %.2f", (unsigned long long)g_vblanks, old, g_car_mph, car_pos[0], car_pos[1], car_pos[2], dc);
            { static int n; if (n++ < 20) shot_req("impact", 2); }
        }
    }
}

/* ---- player car watcher: what is drawn at the car, part by part. A part is one mesh; the set of them is learnt in the race's first frames. */
typedef struct { u64 key; u32 vstart, count, vt, tex, state, nv; float off, ext, hide; int bad; } CarDraw;
typedef struct { u64 key; u32 seen, first, last, vt, tex, state, nv, vstart; float off, ext; int missing, core, wheel; } CarPart;
#define NPART 256
static CarDraw cd[NPART]; static int ncd;
static CarPart part[NPART]; static int npart; static u32 cframe; static u64 c_last_vb; static float c_dist;
/* Parts on the car's own matrix are body [verified: run log, off 0.00, the biggest meshes]; others 0.9 to 2.2 m out carry the wheel meshes and small parts [verified: same log] */
static int part_is_wheel(float off, float ext) { return off > 0.3f; }
static float body_lo[3], body_hi[3], cam_loc[3]; static int have_body;
static float frame_car[3];
static void car_draw(const struct DbgDraw *d) {
    memcpy(frame_car, d->car, sizeof frame_car);
    float wx = d->world[9] + d->cam[0], wy = d->world[10] + d->cam[1], wz = d->world[11] + d->cam[2];
    float dx = wx - d->car[0], dy = wy - d->car[1], dz = wz - d->car[2], off2 = dx * dx + dy * dy + dz * dz;
    float cdx = d->car[0] - d->cam[0], cdy = d->car[1] - d->cam[1], cdz = d->car[2] - d->cam[2];
    c_dist = sqrtf(cdx * cdx + cdy * cdy + cdz * cdz);
    int nan = !(off2 == off2);
    if (!nan && off2 > 6.f * 6.f) return;      /* wide: the car's matrix at +0x1b0 can lag what is drawn by several frames */
    if (ncd >= NPART) return;
    /* Not by address: the vertex cache moves a part's vertices whenever its block is made again [verified: f_08a2412c]. Not by distance: the car's position can lag a frame */
    u64 key = (u64)d->count << 40 | (u64)(d->vt & 0xffff) << 24 | (d->tex & 0xffffff);
    for (int i = 0; i < ncd; i++) if (cd[i].key == key) { cd[i].nv += d->nv; return; }
    /* size in world units */
    const GeVert *v = d->verts; float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f}; int bad = nan;
    for (u32 i = 0; i < d->nv; i++) {
        float x = v[i].x, y = v[i].y, z = v[i].z;
        float p[3] = {d->world[0] * x + d->world[3] * y + d->world[6] * z, d->world[1] * x + d->world[4] * y + d->world[7] * z, d->world[2] * x + d->world[5] * y + d->world[8] * z};
        for (int k = 0; k < 3; k++) { if (!(p[k] == p[k])) bad = 1; if (p[k] < lo[k]) lo[k] = p[k]; if (p[k] > hi[k]) hi[k] = p[k]; }
    }
    float ext = 0; for (int k = 0; k < 3; k++) if (hi[k] - lo[k] > ext) ext = hi[k] - lo[k];
    /* Parts on the car's own matrix give the body's box, in the car's axes, and where the camera is in them (the world matrix is camera-relative) */
    if (off2 < 0.04f && d->nv > 40 && ext < 6) {
        float sc[3];
        for (int k = 0; k < 3; k++) sc[k] = sqrtf(d->world[k * 3] * d->world[k * 3] + d->world[k * 3 + 1] * d->world[k * 3 + 1] + d->world[k * 3 + 2] * d->world[k * 3 + 2]);
        for (u32 i = 0; i < d->nv; i++) { const float *q = &v[i].x; for (int k = 0; k < 3; k++) { float l = q[k] * sc[k]; if (!have_body || l < body_lo[k]) body_lo[k] = l; if (!have_body || l > body_hi[k]) body_hi[k] = l; have_body = 1; } }
        for (int k = 0; k < 3; k++) cam_loc[k] = -(d->world[k * 3] * d->world[9] + d->world[k * 3 + 1] * d->world[10] + d->world[k * 3 + 2] * d->world[11]) / (sc[k] > 1e-4f ? sc[k] : 1);
    }
    cd[ncd++] = (CarDraw){key, d->vstart, d->count, d->vt, d->tex, d->state, d->nv, sqrtf(off2), ext, d->hide, bad};
}
static void car_frame_end(u64 vb) {
    /* Learn only once it's really driving: the intro has other cars parked close by */
    static int driving;
    if (!race_on()) { npart = 0; cframe = 0; ncd = 0; driving = 0; return; }
    if (!driving) { if (g_car_mph > 15) driving = 1; else { ncd = 0; return; } }
    /* The matrix at +0x1b0 stands still for some frames when the car leaves the ground, while what's drawn moves on, up to 5 m off [verified: frames at vb 27537 and 27574 of seed 3 show the car whole]. Nothing can be told from such a frame. */
    { static float lp[3]; int same = lp[0] == frame_car[0] && lp[1] == frame_car[1] && lp[2] == frame_car[2]; memcpy(lp, frame_car, sizeof lp);
      if (same && g_car_mph > 10) { ncd = 0; have_body = 0; return; } }
    cframe++;
    /* a new car: parts stop showing up for good */
    for (int i = 0; i < ncd; i++) {
        CarDraw *q = &cd[i]; CarPart *p = NULL;
        for (int k = 0; k < npart; k++) if (part[k].key == q->key) { p = &part[k]; break; }
        if (!p && npart < NPART) { p = &part[npart++]; *p = (CarPart){q->key, 0, cframe, cframe, q->vt, q->tex, q->state, q->nv, q->vstart, q->off, q->ext, 0, 0, part_is_wheel(q->off, q->ext)}; }
        if (!p) continue;
        p->seen++; p->last = cframe;
        if (p->core && q->nv >= 1000 && q->off < 0.2f && q->vstart != trace_v && (q->key >> 24 & 0xffff) == 0x0122) trace_v = q->vstart;
        if (q->vstart != p->vstart) { if (p->vstart && p->core) fprintf(f_car, "vb %llu moved part %016llx vertices %x -> %x ext %.2f was %.2f mph %.1f\n", (unsigned long long)vb, (unsigned long long)q->key, p->vstart, q->vstart, q->ext, p->ext, g_car_mph); p->vstart = q->vstart; }
        if (q->state != p->state || q->tex != p->tex) {
            if (p->core) fprintf(f_car, "vb %llu state part %016llx state %06x -> %06x tex %x -> %x off %.2f ext %.2f\n", (unsigned long long)vb, (unsigned long long)q->key, p->state, q->state, p->tex, q->tex, q->off, q->ext);
            p->state = q->state; p->tex = q->tex;
        }
        if (q->bad && !p->missing) { EV("car_nan vb %llu part %016llx", (unsigned long long)vb, (unsigned long long)q->key); shot_req("carnan", 1); }
        if (p->core && (q->ext < p->ext * 0.5f || q->ext > p->ext * 1.5f)) { fprintf(f_car, "vb %llu shrunk part %016llx ext %.2f was %.2f\n", (unsigned long long)vb, (unsigned long long)q->key, q->ext, p->ext); }
        if (q->hide > 0 && p->core) fprintf(f_car, "vb %llu fade %.2f on part %016llx\n", (unsigned long long)vb, q->hide, (unsigned long long)q->key);
        p->off += (q->off - p->off) * 0.05f;
    }
    int body = 0, wheel = 0, body_all = 0, wheel_all = 0;
    for (int k = 0; k < npart; k++) {
        CarPart *p = &part[k];
        /* in most frames for a good while: a part of this car */
        if (!p->core && p->ext < 6 && cframe - p->first > 240 && p->seen > (cframe - p->first) * 9 / 10) { p->core = 1; fprintf(f_car, "vb %llu core part %016llx vt %06x tex %x n %u off %.2f ext %.2f state %06x%s\n", (unsigned long long)vb, (unsigned long long)p->key, p->vt, p->tex, p->nv, p->off, p->ext, p->state, part_is_wheel(p->off, p->ext) ? " wheel" : ""); }
        if (p->core && cframe - p->last > 240 * 4) p->core = 0;      /* swapped for good: stop expecting it */
        if (!p->core) continue;
        int w = p->wheel, here = p->last == cframe;
        if (w) { wheel_all++; wheel += here; } else { body_all++; body += here; }
        if (here != !p->missing) {
            p->missing = !here;
            fprintf(f_car, "vb %llu %s part %016llx%s off %.2f ext %.2f n %u tex %x cam %.2f mph %.1f\n", (unsigned long long)vb, here ? "back" : "gone", (unsigned long long)p->key, w ? " wheel" : "", p->off, p->ext, p->nv, p->tex, c_dist, g_car_mph);
        }
    }
    static int was_gone; static u64 last_shot;
    int gone = body_all >= 5 && wheel && body * 2 <= body_all && c_dist < 15;      /* farther off it's a cutscene: other cars, other parts */
    if (gone != was_gone) {
        EV("car_body %s vb %llu body %d of %d wheels %d of %d draws here %d cam dist %.2f mph %.1f car %.1f %.1f %.1f", gone ? "GONE" : "back", (unsigned long long)vb, body, body_all, wheel, wheel_all, ncd, c_dist, g_car_mph, car_pos[0], car_pos[1], car_pos[2]);
        if (gone) { fprintf(f_car, "vb %llu body gone: this frame's draws at the car:\n", (unsigned long long)vb); for (int i = 0; i < ncd; i++) fprintf(f_car, "  %016llx vt %06x tex %x n %u off %.2f ext %.2f state %06x\n", (unsigned long long)cd[i].key, cd[i].vt, cd[i].tex, cd[i].nv, cd[i].off, cd[i].ext, cd[i].state); }
        was_gone = gone;
    }
    if (gone && vb - last_shot > 20) { last_shot = vb; shot_req("carbody", 1); }
    /* close-in camera: the car seen from inside looks empty, as its body is one-sided */
    static int was_close;
    int close = c_dist < 2.5f;
    if (close != was_close) { EV("cam_close %s vb %llu cam dist %.2f mph %.1f", close ? "IN" : "out", (unsigned long long)vb, c_dist, g_car_mph); was_close = close; }
    static int was_in; static u64 in_at; static float in_min;
    int inside = have_body && cam_loc[0] > body_lo[0] && cam_loc[0] < body_hi[0] && cam_loc[1] > body_lo[1] && cam_loc[1] < body_hi[1] && cam_loc[2] > body_lo[2] && cam_loc[2] < body_hi[2];
    if (inside != was_in) {
        if (inside) { in_at = vb; in_min = c_dist; shot_req("caminside", 1); }
        EV("cam_inside_car %s vb %llu cam dist %.2f in the car's axes %.2f %.2f %.2f, body box %.2f..%.2f %.2f..%.2f %.2f..%.2f mph %.1f%s", inside ? "IN" : "out", (unsigned long long)vb, c_dist, cam_loc[0], cam_loc[1], cam_loc[2], body_lo[0], body_hi[0], body_lo[1], body_hi[1], body_lo[2], body_hi[2], g_car_mph, inside ? "" : ({ static char t[40]; snprintf(t, sizeof t, " for %llu vb", (unsigned long long)(vb - in_at)); t; }));
        was_in = inside;
    }
    if (inside && c_dist < in_min - 0.2f) { in_min = c_dist; shot_req("caminside", 1); }
    have_body = 0;
    fflush(f_car);
    c_last_vb = vb; ncd = 0;
}

/* ---- the game's allocator: everything big, and every failure. MCLR_WATCH with car on. */
static u32 new_size, new_ra; static FILE *f_alloc; static u64 new_fail;
void mclr_new_in(CPU *c) { new_size = c->r[4]; new_ra = c->r[31]; }
void mclr_new_out(CPU *c) {
    if (!f_alloc) return;
    if (!c->r[2]) { new_fail++; fprintf(f_alloc, "vb %llu FAIL size %u ra %x\n", (unsigned long long)g_vblanks, new_size, new_ra); EV("alloc_fail vb %llu size %u ra %x", (unsigned long long)g_vblanks, new_size, new_ra); }
    else if (new_size >= 256) fprintf(f_alloc, "vb %llu new %u at %x ra %x\n", (unsigned long long)g_vblanks, new_size, c->r[2], new_ra);
    fflush(f_alloc);
}
void mclr_new_free(CPU *c) { if (f_alloc && c->r[4]) fprintf(f_alloc, "vb %llu free %x ra %x\n", (unsigned long long)g_vblanks, c->r[4], c->r[31]); }

/* ---- the vertex cache: its load, and meshes it refused */
void dbg_vcache(u32 limit, u32 made, u32 used, u32 fail_limit, u32 fail_full, u32 pool) {
    static u32 last_l, last_f, last_vb, peak_u, peak_m;
    if (used > peak_u) peak_u = used;
    if (made > peak_m) peak_m = made;
    if (fail_limit != last_l || fail_full != last_f) {
        EV("vcache_refused vb %llu limit %u full %u this frame; total %u %u, entries %u made %u limit %#x pool %u", (unsigned long long)g_vblanks, fail_limit - last_l, fail_full - last_f, fail_limit, fail_full, used, made, limit, pool);
        last_l = fail_limit; last_f = fail_full;
    }
    if (g_vblanks - last_vb >= 240) { last_vb = g_vblanks; if (f_img) { fprintf(f_img, "vcache vb %llu entries peak %u made peak %u limit %#x refused %u %u pool %u\n", (unsigned long long)g_vblanks, peak_u, peak_m, limit, fail_limit, fail_full, pool); fflush(f_img); } peak_u = peak_m = 0; }
}

/* ---- city watcher: every city object and instance, whether it was read for drawing, whether the game's frustum test has it in view */
typedef struct { u32 o; float x, y, z, r; u8 inst, drawn, was_drawn, in, in2, seen_extra; u32 off_at; float last_d; } CW;
static CW *cw; static int ncw; static u32 cw_sig; static u32 *cw_hash; static u32 cw_mask;
static u32 cw_frame; static u32 st_na, st_nb, st_extra; static int st_ret; static u32 st_unknown, st_ret2;
static u32 h_popin[12], h_popout[12];
static inline u32 ohash(u32 o) { return (o >> 2) * 2654435761u; }
static int cw_find(u32 o) {
    if (!cw_hash) return -1;
    for (u32 h = ohash(o) & cw_mask;; h = (h + 1) & cw_mask) { u32 i = cw_hash[h]; if (!i) return -1; if (cw[i - 1].o == o) return i - 1; }
}
static u32 city_sig2(u32 ct) {
    u32 secs = RD32(ct + 24), nsec = RD32(ct + 20), h = 2166136261u;
    if (nsec > 64) return 0;
    for (u32 s = 0; s < nsec; s++) { u32 n = RD32(secs + s * 20 + 12), base = RD32(secs + s * 20 + 16), n2 = RD32(secs + s * 20 + 4); h = (h ^ n ^ base ^ n2) * 16777619u; for (u32 i = 0; i < n; i += 37) h = (h ^ RD32(base + i * 112) ^ RD32(base + i * 112 + 0x50)) * 16777619u; }
    return h;
}
static void cw_scan(CPU *c, u32 ct) {
    free(cw); free(cw_hash); cw = NULL; cw_hash = NULL; ncw = 0;
    u32 secs = RD32(ct + 24), nsec = RD32(ct + 20), total = 0;
    for (u32 s = 0; s < nsec; s++) total += RD32(secs + s * 20 + 12) + RD32(secs + s * 20 + 4);
    if (!total || total > 60000) return;
    cw = calloc(total, sizeof *cw);
    cw_mask = 1; while (cw_mask < total * 4) cw_mask <<= 1;
    cw_hash = calloc(cw_mask, 4); cw_mask--;
    for (u32 s = 0; s < nsec; s++) for (int kind = 0; kind < 2; kind++) {
        u32 n = RD32(secs + s * 20 + (kind ? 12 : 4)), base = RD32(secs + s * 20 + (kind ? 16 : 8));
        for (u32 i = 0; i < n; i++) {
            u32 o = base + i * (kind ? 112 : 28), vt = RD32(o);
            c->r[4] = o + (s32)(s16)RD16(vt + 24); guest_fn(RD32(vt + 28))(c);
            u32 p = c->r[2]; CW *e = &cw[ncw++]; e->o = o; e->inst = kind;
            e->x = F32(p); e->y = F32(p + 4); e->z = F32(p + 8);
            vt = RD32(o);
            c->r[4] = o + (s32)(s16)RD16(vt + 32); guest_fn(RD32(vt + 36))(c);
            e->r = c->f[0];
            u32 h = ohash(o) & cw_mask; while (cw_hash[h]) h = (h + 1) & cw_mask; cw_hash[h] = ncw;
        }
    }
    fprintf(f_city, "city %#x: %d watched\n", ct, ncw);
}
void dbg_city_seen(u32 o, int extra, u32 mask) {
    if (!(RD8(o + 15) & mask)) return;
    int i = cw_find(o);
    if (i < 0) { st_unknown++; return; }
    cw[i].drawn = 1; cw[i].seen_extra = extra;
}
void dbg_city_stats(u32 na, u32 nb, u32 extra, int ret) { st_na = na; st_nb = nb; st_extra = extra; st_ret = ret; if (ret == 2) st_ret2++; }
static int dist_bin(float d) { int b = (int)(d / 100); return b > 11 ? 11 : b; }
static const char *why_of(const CW *e, float d) {
    if (st_ret == 2) return "lists-over-3500";
    if (st_extra >= 6000) return "cap-6000";
    if (e->inst && d >= 300 && e->r <= 20) return "small-instance";
    if (e->inst && d < 300) return "lists";
    return "lists-or-extra";
}
void dbg_city_frame(CPU *c, u32 self, u32 ct) {
    u32 sig = city_sig2(ct);
    u32 r4 = c->r[4], r5 = c->r[5], r6 = c->r[6], r7 = c->r[7], sp = c->r[29], ra = c->r[31];
    if (sig != cw_sig) { cw_sig = sig; c->r[29] = sp - 96; cw_scan(c, ct); }
    c->r[29] = sp - 96;
    c->r[4] = 0; guest_fn(0x089cb48c)(c);
    cw_frame++;
    u32 ss = c->r[29] + 32;
    /* The objects' list (self+64, self+72) has a reader of its own [verified: emptying it changes the draw count]: last frame's entries were drawn */
    { static u32 a_prev[400]; static u32 na_prev;
      for (u32 i = 0; i < na_prev; i++) { int k = cw_find(a_prev[i]); if (k >= 0) { cw[k].drawn = 1; cw[k].seen_extra = 0; } }
      na_prev = RD32(self + 64); if (na_prev > 400) na_prev = 400;
      for (u32 i = 0; i < na_prev; i++) a_prev[i] = RD32(self + 72 + i * 8); }
    int in_view = 0, drawn = 0, missing = 0, missing_big = 0;
    float best_r = 0, best_d = 0; u32 best_o = 0;
    for (int i = 0; i < ncw; i++) {
        CW *e = &cw[i]; u32 b;
        memcpy(&b, &e->x, 4); WR32(ss, b); memcpy(&b, &e->y, 4); WR32(ss + 4, b); memcpy(&b, &e->z, 4); WR32(ss + 8, b); memcpy(&b, &e->r, 4); WR32(ss + 12, b);
        c->r[4] = 0; c->r[5] = ss; c->r[6] = ss + 16; guest_fn(0x089cb4c8)(c);
        u32 vis = c->r[2]; float vd = F32(ss + 16);
        float dx = e->x - cam_m[12], dy = e->y - cam_m[13], dz = e->z - cam_m[14], d = sqrtf(dx * dx + dy * dy + dz * dz);
        int in = vis && vd <= g_draw_far + e->r;
        if (in) in_view++;
        if (e->drawn) drawn++;
        float near = d - e->r; if (near < 5) near = 5;
        float px = e->r / near * 270;      /* its size on screen, in PSP pixels at this camera, roughly */
        if (in && !e->drawn) { missing++; if (px > 8) { missing_big++; if (px > best_r) { best_r = px; best_d = d; best_o = e->o; } } }
        /* e->drawn is the list of the frame before and e->was_drawn the one before that: the test is whether it was in view for both of those lists */
        if (cw_frame > 3 && e->in && e->in2 && e->drawn && !e->was_drawn) {
            int flick = e->off_at && cw_frame - e->off_at < 30;
            h_popin[dist_bin(d)]++;
            if (px > 2) fprintf(f_city, "vb %llu %s %#x %s r %.1f d %.1f px %.1f at %.0f %.0f %.0f via %s off %u frames\n", (unsigned long long)g_vblanks, flick ? "FLICKER" : "popin", e->o, e->inst ? "inst" : "obj", e->r, d, px, e->x, e->y, e->z, e->seen_extra ? "extra" : "list", e->off_at ? cw_frame - e->off_at : 0);
            if (px > 12) { EV("%s vb %llu %#x %s r %.1f d %.1f px %.1f at %.0f %.0f %.0f via %s", flick ? "city_flicker" : "city_popin", (unsigned long long)g_vblanks, e->o, e->inst ? "inst" : "obj", e->r, d, px, e->x, e->y, e->z, e->seen_extra ? "extra" : "list"); if (px > 40) shot_req(flick ? "cityflick" : "citypop", 1); }
        } else if (cw_frame > 3 && e->in && !e->drawn && e->was_drawn) {
            h_popout[dist_bin(d)]++; e->off_at = cw_frame;
            if (px > 2) fprintf(f_city, "vb %llu popout %#x %s r %.1f d %.1f px %.1f at %.0f %.0f %.0f why %s\n", (unsigned long long)g_vblanks, e->o, e->inst ? "inst" : "obj", e->r, d, px, e->x, e->y, e->z, why_of(e, d));
            if (px > 12) { EV("city_popout vb %llu %#x %s r %.1f d %.1f px %.1f at %.0f %.0f %.0f why %s", (unsigned long long)g_vblanks, e->o, e->inst ? "inst" : "obj", e->r, d, px, e->x, e->y, e->z, why_of(e, d)); if (px > 40) shot_req("cityout", 1); }
        }
        e->in2 = e->in;
        e->in = in; e->was_drawn = e->drawn; e->drawn = 0; e->last_d = d;
    }
    if (cw_frame % 120 == 0) {
        fprintf(f_city, "S vb %llu cam %.0f %.0f %.0f lists %u %u extra %u ret %d over3500 %u in-view %d read %d in-view-not-read %d of them big %d (biggest %#x px %.1f d %.0f) unknown %u\n", (unsigned long long)g_vblanks, cam_m[12], cam_m[13], cam_m[14], st_na, st_nb, st_extra, st_ret, st_ret2, in_view, drawn, missing, missing_big, best_o, best_r, best_d, st_unknown);
        fflush(f_city);
    }
    c->r[4] = r4; c->r[5] = r5; c->r[6] = r6; c->r[7] = r7; c->r[29] = sp; c->r[31] = ra;
}

/* ---- draw watcher: every 3D draw on the main target, as a mesh at a world spot, seen from the GE's side. What the lists can't show: an object read but not drawn */
typedef struct { u64 key; u32 last, first, runs, area; float px; u8 used; } DW;
#define DW_N (1u << 18)
static DW *dw; static u32 dw_frame;
static u64 dw_key(u64 mesh, int wx, int wy, int wz) { return mesh ^ ((u64)(u32)wx * 0x9E3779B97F4A7C15ull) ^ ((u64)(u32)wy * 0xC2B2AE3D27D4EB4Full) ^ ((u64)(u32)wz * 0x165667B19E3779F9ull); }
static void draw_draw(const struct DbgDraw *d) {
    if (!dw) dw = calloc(DW_N, sizeof *dw);
    /* centre and radius of the vertices */
    const GeVert *v = d->verts; float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (u32 i = 0; i < d->nv; i++) { const float *p = &v[i].x; for (int k = 0; k < 3; k++) { if (p[k] < lo[k]) lo[k] = p[k]; if (p[k] > hi[k]) hi[k] = p[k]; } }
    float mc[3] = {(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2};
    const float *W = d->world, *V = d->view, *P = d->proj;
    float wp[3], ep[3];
    for (int k = 0; k < 3; k++) wp[k] = W[k] * mc[0] + W[3 + k] * mc[1] + W[6 + k] * mc[2] + W[9 + k];
    for (int k = 0; k < 3; k++) ep[k] = V[k] * wp[0] + V[3 + k] * wp[1] + V[6 + k] * wp[2] + V[9 + k];
    float cx = P[0] * ep[0] + P[4] * ep[1] + P[8] * ep[2] + P[12], cy = P[1] * ep[0] + P[5] * ep[1] + P[9] * ep[2] + P[13], cw_ = P[3] * ep[0] + P[7] * ep[1] + P[11] * ep[2] + P[15];
    if (!(cw_ > 1)) return;
    float sx = cx / cw_, sy = cy / cw_;
    float ws = fabsf(W[0]) + fabsf(W[1]) + fabsf(W[2]); if (ws < 0.0001f) return;
    float rad = 0; for (int k = 0; k < 3; k++) if (hi[k] - lo[k] > rad) rad = hi[k] - lo[k];
    float px = rad * ws * 0.5f * fabsf(P[0]) * 240 / cw_;
    if (px < 6) return;
    if (fabsf(sx) > 0.9f || fabsf(sy) > 0.9f) return;
    int wx = (int)floorf((wp[0] + d->cam[0]) / 2), wy = (int)floorf((wp[1] + d->cam[1]) / 2), wz = (int)floorf((wp[2] + d->cam[2]) / 2);
    u64 mesh = (u64)d->vstart << 32 | (u32)(d->istart ^ d->count * 2654435761u);
    u64 key = dw_key(mesh, wx, wy, wz);
    u32 h = (u32)(key ^ key >> 32) & (DW_N - 1);
    for (int tries = 0; tries < 16; tries++, h = (h + 1) & (DW_N - 1)) {
        DW *e = &dw[h];
        if (!e->used) { *e = (DW){key, dw_frame, dw_frame, 1, 0, px, 1}; return; }
        if (e->key != key) continue;
        if (e->last == dw_frame) return;
        u32 gap = dw_frame - e->last;
        /* gone a moment and back, when it had been there a while: flicker. Moving things never reach runs of 30 at one spot. Rounding can flip a spot to its neighbour, so one seen there in the gap doesn't count. */
        float ncx = wp[0] + d->cam[0] - d->car[0], ncy = wp[1] + d->cam[1] - d->car[1], ncz = wp[2] + d->cam[2] - d->car[2];
        if (gap > 1 && gap <= 20 && e->runs >= 30 && px > 8 && fabsf(sx) < 0.6f && fabsf(sy) < 0.6f && ncx * ncx + ncy * ncy + ncz * ncz > 64) {   /* well inside the screen, and not the car */
            int moved = 0;
            for (int ax = -1; ax <= 1 && !moved; ax++) for (int ay = -1; ay <= 1 && !moved; ay++) for (int az = -1; az <= 1 && !moved; az++) {
                if (!ax && !ay && !az) continue;
                u64 k2 = dw_key(mesh, wx + ax, wy + ay, wz + az); u32 h2 = (u32)(k2 ^ k2 >> 32) & (DW_N - 1);
                for (int t2 = 0; t2 < 16; t2++, h2 = (h2 + 1) & (DW_N - 1)) { if (!dw[h2].used) break; if (dw[h2].key == k2) { if (dw[h2].last > e->last) moved = 1; break; } }
            }
            if (!moved) {
                fprintf(f_draw, "vb %llu FLICKER vstart %x tex %x n %u vt %x px %.1f gap %u at %.0f %.0f %.0f screen %.2f %.2f\n", (unsigned long long)d->vb, d->vstart, d->tex, d->count, d->vt, px, gap - 1, wp[0] + d->cam[0], wp[1] + d->cam[1], wp[2] + d->cam[2], sx, sy);
                if (px > 16) { EV("draw_flicker vb %llu vstart %x tex %x px %.1f gap %u at %.0f %.0f %.0f", (unsigned long long)d->vb, d->vstart, d->tex, px, gap - 1, wp[0] + d->cam[0], wp[1] + d->cam[1], wp[2] + d->cam[2]); if (px > 60) shot_req("drawflick", 1); }
            }
        }
        if (gap > 1) e->runs = 0;
        e->runs++; e->last = dw_frame; e->px = px;
        return;
    }
}

void dbg_draw(const struct DbgDraw *d) {
    if (d->fb != 0x04088000) return;
    g_vb_ge = d->vb;
    if (g_dbg & DBG_CAR) car_draw(d);
    if ((g_dbg & DBG_DRAW) && d->nv >= 3) draw_draw(d);
}
void dbg_frame_end(void) {
    if (g_dbg & DBG_CAR) car_frame_end(g_vb_ge);
    dw_frame++;
}

/* ---- image watcher: a grid of screen tiles, comparing each frame with those before it */
enum { TW = 32, TH = 18 };
static float tile[3][TW * TH][3], tema[TW * TH]; static int tn; static u8 *prev_frame; static int prev_w, prev_h; static u64 prev_vb;
static int nshot;
static void png(const char *why, const u8 *rgba, int w, int h, u64 vb) {
    static int reserve = 40;       /* what the watchers exist for always gets its picture */
    if (shots_left <= 0 && !(!strcmp(why, "carbody") && reserve-- > 0)) return;
    shots_left--; nshot++;
    char p[700]; snprintf(p, sizeof p, "%s/v%07llu_%s.png", w_dir, (unsigned long long)vb, why);
    vk_png(p, rgba, w, h);
}
int dbg_want_read(void) { return want_shot || (g_dbg & DBG_IMG); }
void dbg_image(const u8 *rgba, int w, int h) {
    u64 vb = g_vb_ge;
    if (want_shot) { const char *why = want_why; want_shot--; png(why ? why : "shot", rgba, w, h, vb); }
    if (!(g_dbg & DBG_IMG) || !race_on()) { tn = 0; return; }
    float (*cur)[3] = tile[tn % 3];
    for (int ty = 0; ty < TH; ty++) for (int tx = 0; tx < TW; tx++) {
        int x0 = tx * w / TW, x1 = (tx + 1) * w / TW, y0 = ty * h / TH, y1 = (ty + 1) * h / TH; u64 s[3] = {0, 0, 0}; u32 n = 0;
        for (int y = y0; y < y1; y += 4) { const u8 *q = rgba + (size_t)y * w * 4 + x0 * 4; for (int x = x0; x < x1; x += 4, q += 16) { s[0] += q[0]; s[1] += q[1]; s[2] += q[2]; n++; } }
        for (int k = 0; k < 3; k++) cur[ty * TW + tx][k] = (float)s[k] / n;
    }
    if (tn >= 2) {
        float (*b)[3] = tile[(tn + 2) % 3], (*a)[3] = tile[(tn + 1) % 3];
        int spikes = 0, steps = 0; float mxs = 0, mxt = 0; int sx0 = TW, sy0 = TH, sx1 = -1, sy1 = -1, tx0 = TW, ty0 = TH, tx1 = -1, ty1 = -1;
        for (int i = 0; i < TW * TH; i++) {
            float ab = 0, bc = 0, ac = 0;
            for (int k = 0; k < 3; k++) { ab += fabsf(b[i][k] - a[i][k]); bc += fabsf(cur[i][k] - b[i][k]); ac += fabsf(cur[i][k] - a[i][k]); }
            ab /= 3; bc /= 3; ac /= 3;
            int x = i % TW, y = i / TW;
            /* one odd frame: away and straight back */
            if (ab > 25 && bc > 25 && ac < 0.35f * (ab < bc ? ab : bc)) { spikes++; if (ab > mxs) mxs = ab; if (x < sx0) sx0 = x; if (x > sx1) sx1 = x; if (y < sy0) sy0 = y; if (y > sy1) sy1 = y; }
            /* a sudden change against what this tile has been doing */
            if (bc > 35 && bc > tema[i] * 6) { steps++; if (bc > mxt) mxt = bc; if (x < tx0) tx0 = x; if (x > tx1) tx1 = x; if (y < ty0) ty0 = y; if (y > ty1) ty1 = y; }
            tema[i] += (bc - tema[i]) * 0.1f;
        }
        int all = TW * TH * 35 / 100;     /* a flash or a cut */
        if (spikes) {
            if (f_img) fprintf(f_img, "vb %llu spike tiles %d box %d,%d-%d,%d max %.0f%s\n", (unsigned long long)prev_vb, spikes, sx0, sy0, sx1, sy1, mxs, spikes > all ? " whole-screen" : "");
            if (spikes <= all) { EV("img_spike vb %llu tiles %d box %d,%d-%d,%d max %.0f", (unsigned long long)prev_vb, spikes, sx0, sy0, sx1, sy1, mxs); if (prev_frame && prev_w == w && prev_h == h && spikes >= 2) png("spike", prev_frame, w, h, prev_vb); }
        }
        if (steps) {
            if (f_img) fprintf(f_img, "vb %llu step tiles %d box %d,%d-%d,%d max %.0f%s\n", (unsigned long long)vb, steps, tx0, ty0, tx1, ty1, mxt, steps > all ? " whole-screen" : "");
            if (steps <= all && steps >= 2) { static u64 last; if (vb - last > 30) { last = vb; EV("img_step vb %llu tiles %d box %d,%d-%d,%d max %.0f", (unsigned long long)vb, steps, tx0, ty0, tx1, ty1, mxt); png("step", rgba, w, h, vb); } }
        }
        if (f_img) fflush(f_img);
    }
    tn++;
    if (prev_w != w || prev_h != h) { free(prev_frame); prev_frame = malloc((size_t)w * h * 4); prev_w = w; prev_h = h; }
    memcpy(prev_frame, rgba, (size_t)w * h * 4); prev_vb = vb;
}

static FILE *open_log(const char *name) { char p[700]; snprintf(p, sizeof p, "%s/%s", w_dir, name); return fopen(p, "w"); }
void dbg_init(void) {
    const char *e;
    if ((e = getenv("MCLR_AUTODRIVE"))) {
        drive_from = strtoull(e, NULL, 10);
        for (const char *s = strchr(e, ';'); s && npts < 32; s = strchr(s + 1, ';')) if (sscanf(s + 1, "%f,%f", &pts[npts][0], &pts[npts][1]) == 2) npts++;
        g_dbg_cam = 1;
    }
    if ((e = getenv("MCLR_AUTOMPH"))) auto_mph = atof(e);
    if ((e = getenv("MCLR_AUTOCRASH"))) { unsigned long long f = 1; unsigned sd = 1; sscanf(e, "%llu,%u", &f, &sd); crash_from = f ? f : 1; crash_rng = sd * 2654435761u + 1; g_dbg_cam = 1; }
    if ((e = getenv("MCLR_TP"))) {
        const char *s = e;
        while (ntp < 8) { unsigned long long f; float x, y, z, h; int n; if (sscanf(s, "%llu;%f,%f,%f,%f%n", &f, &x, &y, &z, &h, &n) != 5) break; tps[ntp].vb = f; tps[ntp].x = x; tps[ntp].y = y; tps[ntp].z = z; tps[ntp].h = h; ntp++; s += n; if (*s != ';') break; s++; }
        g_dbg_cam = 1;
    }
    if (getenv("MCLR_CAR_PROBE")) g_dbg_cam = 1;
    if ((e = getenv("MCLR_WATCH"))) {
        snprintf(w_dir, sizeof w_dir, "%s", e); mkdir(w_dir, 0777);
        const char *on = getenv("MCLR_WATCH_ON");
        g_dbg = !on ? DBG_CAR | DBG_CITY | DBG_IMG | DBG_DRAW : (strstr(on, "car") ? DBG_CAR : 0) | (strstr(on, "city") ? DBG_CITY : 0) | (strstr(on, "img") ? DBG_IMG : 0) | (strstr(on, "draw") ? DBG_DRAW : 0);
        if ((e = getenv("MCLR_WATCH_SHOTS"))) shots_left = atoi(e);
        g_dbg_cam = 1;
        f_ev = open_log("events.log"); f_car = open_log("car.log"); f_city = open_log("city.log"); f_img = open_log("img.log"); f_draw = open_log("draw.log");
        if (getenv("MCLR_TRACE_ALLOC")) f_alloc = open_log("alloc.log");
    }
}

/* ---- teleport: everything in guest RAM that holds a position right beside the car moves with it: the car's matrices, its physics state and the camera's.
   A scan, as the car's state is copied around several objects. Rows of a rotation just before such a position turn with it, for the heading (radians, 0 as the matrix's z). */
static void teleport(u32 car, float x, float y, float z, float h) {
    float dx = x - car_pos[0], dy = y - car_pos[1], dz = z - car_pos[2], from[3] = {car_pos[0], car_pos[1], car_pos[2]};
    float c0 = F32(car + 0x1d0), s0 = F32(car + 0x1d8);          /* the car's z row, for the heading it has now [verified: matrix at car+0x1b0, translation at +0x1e0] */
    float a = h == h ? h - atan2f(c0, s0) : 0, ca = cosf(a), sa = sinf(a);
    int n = 0, m = 0;
    float *q = HP(0x08800000);
    for (u32 i = 0; i + 3 < 0x1800000 / 4; i++) {
        float f = q[i];
        if (!(fabsf(f - from[0]) < 12.f) || !(fabsf(q[i + 1] - from[1]) < 12.f) || !(fabsf(q[i + 2] - from[2]) < 12.f)) continue;
        /* The offset from the car turns as well */
        float ox = f - from[0], oz = q[i + 2] - from[2];
        q[i] = from[0] + dx + ox * ca + oz * sa; q[i + 1] += dy; q[i + 2] = from[2] + dz - ox * sa + oz * ca;
        n++;
        if (i >= 12) {
            float *r = q + i - 12; int rot = 1;
            for (int k = 0; k < 3; k++) { float l = r[k * 4] * r[k * 4] + r[k * 4 + 1] * r[k * 4 + 1] + r[k * 4 + 2] * r[k * 4 + 2]; if (!(fabsf(l - 1) < 0.05f)) rot = 0; }
            if (rot) { for (int k = 0; k < 3; k++) { float u = r[k * 4], w = r[k * 4 + 2]; r[k * 4] = u * ca + w * sa; r[k * 4 + 2] = -u * sa + w * ca; } m++; }
        }
        i += 2;
    }
    { u32 v = RD32(car + 0xe0); (void)v; }
    LOG("teleport at vb %llu: %.1f %.1f %.1f -> %.1f %.1f %.1f, %d positions, %d matrices moved", (unsigned long long)g_vblanks, from[0], from[1], from[2], x, y, z, n, m);
}
