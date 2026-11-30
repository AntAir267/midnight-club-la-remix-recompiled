/* City lighting and the city's coloured lights. See DESIGN.md, "City lighting".
   The city's light is baked: every block vertex holds an RGB565 colour, and every instance holds one byte per vertex into a 256-colour palette
   [verified: f_08a2412c, and decoded colours against MC3's at the same vertices]. citylight.bin holds those colours for each city, time and weather,
   worked out from MC3's (Tokyo) and MC2's (LA) values at the nearest surface. Only colours: no positions, textures or other data from those games.
   They're swapped into the loaded city in guest memory, once, so drawing costs nothing extra. Instances get their own palette, as props share the
   game's: f_08a20e90 points the game at one or the other per geom. */
#include "kernel.h"
#include "vk.h"
#include <stdlib.h>
#include <time.h>
void ge_sync(void);
int mclr_inflate(const u8 *in, int n, u8 *out, int cap);
int g_city_light, g_city_flares;
u32 g_cl_flare_tex;
/* (AntStation v0.5.0: the blob is the committed game/citylight.bin, copied into the build folder; the Makefile names it) */
__asm__(".section .rodata\n.balign 16\n.global cl_blob\ncl_blob:\n.incbin \"" CITYLIGHT_BIN "\"\n.global cl_blob_end\ncl_blob_end:\n.text\n");
extern const u8 cl_blob[], cl_blob_end[];
#define GP_PAL (-19776)     /* the game's pointer to the palette block: 256 float colours, then 256 RGB565 at +4096 [verified: f_08a263cc] */
#define GP_CITY (-30896)
typedef struct { u32 key, off, zsize, raw; } Ent;  /* LA then Tokyo, 3 times by 3 weathers */
static u8 *s_buf;           /* while applied: the game's own colours; swapped back to turn the option off */
static u32 s_ct, s_key, s_shadow, s_pal, s_lo, s_hi, s_rawn;
static int s_on;
static u32 s_probe[8]; static u16 s_probev[8]; static int s_nprobe;
/* Which entry: city by its section count (13 LA, 6 Tokyo [verified: CITY-STUDY.md, the walk then has to fit to the byte]), time and weather as read by glow.c from the game's own settings name.
   Data can't say: LA's midnight clear and cloudy have the same baked colours, and root settings and palette are rewritten at load. */
int mclr_condition(void);
static u32 keyof(u32 ct) {
    u32 nsec = RD32(ct + 20);
    return (nsec == 13 ? 1 : nsec == 6 ? 10 : 100) + mclr_condition();
}
static const Ent *find(u32 key) {
    const u8 *b = cl_blob;
    if (cl_blob_end - b < 8 || memcmp(b, "CLT1", 4)) return NULL;
    u32 n; memcpy(&n, b + 4, 4);
    const Ent *e = (const Ent *)(b + 8);
    return key >= 1 && key - 1 < n ? &e[key - 1] : NULL;
}
static void swap_mem(u32 addr, u8 *buf, u32 n) {
    u8 *m = HP(addr);
    for (u32 i = 0; i < n; i++) { u8 t = m[i]; m[i] = buf[i]; buf[i] = t; }
}
/* Same order as the tool that wrote the table: sections, blocks then instances, each model once, its five slots */
typedef struct { u32 m, n; } MC;
static MC s_mc[4096];
static MC *mc_of(u32 m) { u32 h = (m >> 3) * 2654435761u >> 20; while (s_mc[h].m && s_mc[h].m != m) h = (h + 1) & 4095; return &s_mc[h]; }
static u32 walk(u32 ct, u8 *buf, u32 cap) {
    u32 secs = RD32(ct + 24), nsec = RD32(ct + 20), pool = RD32(ct + 0x310), at = 0;
    memset(s_mc, 0, sizeof s_mc);
    for (u32 s = 0; s < nsec; s++) {
        u32 n = RD32(secs + s * 20 + 12), base = RD32(secs + s * 20 + 16);
        for (u32 i = 0; i < n; i++) { MC *e = mc_of(RD32(base + i * 112 + 16)); e->m = RD32(base + i * 112 + 16); e->n++; }
    }
    static u32 sm[4096]; memset(sm, 0, sizeof sm);
    s_lo = 0xffffffffu; s_hi = 0; s_nprobe = 0;
    for (u32 s = 0; s < nsec; s++) {
        for (int kind = 0; kind < 2; kind++) {
            u32 n = RD32(secs + s * 20 + (kind ? 12 : 4)), base = RD32(secs + s * 20 + (kind ? 16 : 8)), step = kind ? 112 : 28;
            for (u32 i = 0; i < n; i++) {
                u32 mo = RD32(base + i * step + 16), h = (mo >> 3) * 2654435761u >> 20;
                while (sm[h] && sm[h] != mo) h = (h + 1) & 4095;
                if (sm[h] == mo) continue;
                sm[h] = mo;
                for (int k = 0; k < 5; k++) {
                    u32 g = RD32(mo + 0x44 + k * 4);
                    if (!g) continue;
                    if (g < s_lo) s_lo = g;
                    if (g > s_hi) s_hi = g;
                    u32 vt = RD32(g + 0x1c) >> 8, st = RD32(g + 0x20) & 31, nv = RD32(g + 0x24) & 0x3fff, v = RD32(g + 0x10), cp = RD32(g + 12);
                    if (!v) v = pool + RD32(g + 0x14);
                    if (vt == 0x111) {
                        if (at + nv * 2 > cap) return 0;
                        for (u32 j = 0; j < nv; j++, at += 2) {
                            u32 a = v + j * st + 2; u16 o = RD16(a), w; memcpy(&w, buf + at, 2);
                            WR16(a, w); memcpy(buf + at, &o, 2);
                            if (w != o && s_nprobe < 8 && (j & 15) == 0) { s_probe[s_nprobe] = a; s_probev[s_nprobe++] = w; }
                        }
                    } else if ((vt & 0x1800) && cp) {
                        u32 rows = kind ? mc_of(mo)->n : 1, sz = nv * (rows ? rows : 1);
                        if (at + sz > cap) return 0;
                        swap_mem(cp, buf + at, sz); at += sz;
                    }
                }
            }
        }
    }
    return at;
}
/* Instances reach the GE through a cache of expanded vertices (colours included), kept while they're drawn: f_08a23fd8, f_08a24070, 257 buckets at +12, a node's age at +12 */
static void cache_flush(CPU *c) {
    u32 B = 0x08c60000u + 3112, n = 0, save[32];
    for (int i = 0; i < 0x101; i++) for (u32 e = RD32(B + 12 + i * 4); e; e = RD32(e)) { WR8(e + 12, 1); n++; }
    memcpy(save, c->r, sizeof save);
    for (u32 i = 0; i < n; i++) { c->r[4] = B; guest_fn(0x08a24070)(c); }
    memcpy(c->r, save, sizeof save);
}
static void revert(CPU *c) {
    if (!s_on) return;
    ge_sync();
    s_on = 0;
    walk(s_ct, s_buf + 512, s_rawn - 512);
    WR32(c->r[28] + GP_PAL, s_pal);
    cache_flush(c);
    free(s_buf); s_buf = NULL;
}
static void apply(CPU *c, u32 ct, u32 pal, u32 key) {
    const Ent *e = find(key);
    s_ct = ct; s_key = key; s_pal = pal;
    if (!e) return;
    struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);
    ge_sync();
    free(s_buf); s_buf = malloc(e->raw);
    if (mclr_inflate(cl_blob + e->off, e->zsize, s_buf, e->raw) != (int)e->raw) { LOG("city lighting: bad table entry"); return; }
    u32 used = walk(ct, s_buf + 512, e->raw - 512);
    if (used != e->raw - 512) { LOG("city lighting: table doesn't fit this city (%u of %u)", used, e->raw - 512); walk(ct, s_buf + 512, e->raw - 512); free(s_buf); s_buf = NULL; return; }
    if (!s_shadow) s_shadow = k_alloc(4096 + 512, 16, "city-palette");
    memcpy(HP(s_shadow + 4096), s_buf, 512);
    s_rawn = e->raw; s_on = 1;
    cache_flush(c);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    LOG("city lighting: entry %u applied in %.1f ms (%u bytes, geoms %x..%x)", key, (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6, e->raw, s_lo, s_hi);
}
/* Remix kept the geometry of MC3's slot 2 on 255 Tokyo blocks: quads of a soft white blob in pure colours, under the street, mirroring the signs above it: reflections of lights in the
   road. Its city walker skips pass 4 (f_08bb52a4), and its street writes depth, so here they go in just before the opaque pass 8 and ignore depth: anything opaque then covers them,
   which leaves them on the street, as MC3's order does [likely: MC3's depth state wasn't traced]. So the walker runs a second time just before that pass, with the object draw asked for slot 2 and instances for nothing. ge.c draws them additive. */
float g_cl_tint[3] = {1, 1, 1};
static void flares(u32 ct) {
    u32 secs = RD32(ct + 24), nsec = RD32(ct + 20), tex = 0, buckets = RD32(ct + 12);
    for (u32 s = 0; s < nsec && !tex; s++) {
        u32 n = RD32(secs + s * 20 + 4), base = RD32(secs + s * 20 + 8);
        for (u32 i = 0; i < n && !tex; i++) {
            u32 o = base + i * 28, g = RD32(RD32(o + 16) + 0x44 + 2 * 4);
            if (!g) continue;
            u32 mat = RD16(RD32(g + 8)), tab = RD32(buckets + RD8(o + 14) * 16 + 4), mp = RD32(tab + mat * 4);
            if (mp) tex = RD32(RD32(mp + 0x1c) + 12) + 0x70;   /* where its texels start [verified: the address the GE draws it from] */
        }
    }
    float t[3];
    for (int i = 0; i < 3; i++) { u32 w = RD32(ct + 0x160 + i * 4); memcpy(&t[i], &w, 4); }     /* the strength the game keeps for this pass, per time and weather [likely] */
    if (tex == g_cl_flare_tex && !memcmp(t, g_cl_tint, sizeof t)) return;
    ge_sync();
    memcpy(g_cl_tint, t, sizeof t); g_cl_flare_tex = tex;
    LOG("city lights: texture %x, strength %.2f %.2f %.2f", tex, t[0], t[1], t[2]);
}
/* Once a frame from the city renderer. A new city or a reload at the same address overwrites what was changed, which is how it shows. */
void citylight_tick(CPU *c) {
    if (!g_city_light && !s_on && !g_city_flares && !g_cl_flare_tex) return;
    u32 ct = RD32(c->r[28] + GP_CITY);
    if (!ct || !RD32(ct + 40)) return;
    u32 pal = RD32(ct + 40);
    if (g_city_flares) {
        static int wait; static u32 of;
        if (of != ct || ++wait >= 60) { of = ct; wait = 0; flares(ct); }
    } else if (g_cl_flare_tex) { ge_sync(); g_cl_flare_tex = 0; }
    if (s_on) {
        int same = s_ct == ct;
        for (int i = 0; same && i < s_nprobe; i++) if (RD16(s_probe[i]) != s_probev[i]) same = 0;
        if (!same) { s_on = 0; free(s_buf); s_buf = NULL; s_key = 0; }
        else if (!g_city_light) { revert(c); s_key = 0; }
    }
    if (g_city_light && !s_on) {
        u32 key = keyof(ct);
        if (key != s_key || ct != s_ct) apply(c, ct, pal, key);
    }
}
void mclr_cl_geom(CPU *c) {
    if (!s_on) return;
    u32 g = c->r[4];
    WR32(c->r[28] + GP_PAL, g >= s_lo && g <= s_hi ? s_shadow : s_pal);
}
static int s_lights;
void mclr_cl_pass(CPU *c) { if (s_lights) c->r[6] = 4; }
void mclr_cl_inst(CPU *c) { if (s_lights) c->r[6] = 0; }
/* The lights share their texture with a few ordinary batches, so a NOP in the display list tells ge.c which draws these are. GE NOPs carry data the hardware ignores. */
static void list_mark(u32 v) { u32 cur = 0x08c50000u - 16528 + 8, p = RD32(cur); WR32(p, v); WR32(cur, p + 4); }
void mclr_cl_walk(CPU *c) {
    if (!g_cl_flare_tex || c->r[5] != 8 || s_lights) return;
    u32 a = c->r[4], ra = c->r[31];
    list_mark(0x00c17e01);
    s_lights = 1; guest_fn(0x08bb52a4)(c); s_lights = 0;
    list_mark(0x00c17e00);
    c->r[4] = a; c->r[5] = 8; c->r[31] = ra;
}
/* Test aid: MCLR_TOKYO=1 opens Tokyo Career on a fresh profile (f_0881bcb0 is the unlock question the main menu asks [verified: row turns on]), so frames of Tokyo can be made */
/* Test aid: MCLR_TOKYO=1 loads Tokyo's packs where the game asks for LA's, in the name it formats (f_08ad3a58). The car stays at LA's start, so frames need MCLR_CAMPOS.
   Tokyo Career itself needs an unlock, and its first garage wouldn't let a fresh profile leave. */
void mclr_test_city(CPU *c) {
    static int on = -1; if (on < 0) on = getenv("MCLR_TOKYO") != NULL;
    if (on && c->r[6] && !strncmp(HP(c->r[6]), "$/resources/city/", 17) && !strcmp(HP(c->r[7]), "la")) c->r[7] = 0x08bd0000u - 13852;
}
