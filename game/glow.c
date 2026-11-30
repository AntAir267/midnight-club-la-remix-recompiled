/* Midnight Club 3's full-screen glow, added after the PSP's bloom. Its settings come from the player's own disc: Remix
   still ships tune/hdr/<city>_<time>_<weather>_hdrparam0.mcfbglowparams, which its program never reads. See MC3-UPGRADE.md. */
#define _GNU_SOURCE
#include "kernel.h"
#include "vk.h"
#include <math.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>
int io_archive(int i, s64 *base, s64 *size);
int g_glow;

/* ---- raw deflate */
typedef struct { const u8 *p, *end; u32 bits; int n; } Bits;
static int need(Bits *b, int k) {
    while (b->n < k) { if (b->p >= b->end) return 0; b->bits |= (u32)*b->p++ << b->n; b->n += 8; }
    return 1;
}
static u32 take(Bits *b, int k) {
    if (!k) return 0;
    if (!need(b, k)) return 0;
    u32 v = b->bits & ((1u << k) - 1); b->bits >>= k; b->n -= k; return v;
}
typedef struct { u16 count[16], sym[320]; } Huff;
static void build(Huff *h, const u8 *len, int n) {
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0;
    u16 off[16]; off[1] = 0;
    for (int i = 1; i < 15; i++) off[i + 1] = off[i] + h->count[i];
    for (int i = 0; i < n; i++) if (len[i]) h->sym[off[len[i]]++] = i;
}
static int decode(Bits *b, const Huff *h) {
    int code = 0, first = 0, idx = 0;
    for (int l = 1; l <= 15; l++) {
        code |= take(b, 1);
        int c = h->count[l];
        if (code - c < first) return h->sym[idx + code - first];
        idx += c; first += c; first <<= 1; code <<= 1;
    }
    return -1;
}
static int inflate_raw(const u8 *in, int insz, u8 *out, int cap) {
    static const u16 LB[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    static const u8 LX[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const u16 DB[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static const u8 DX[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    Bits b = {in, in + insz}; int o = 0, last;
    do {
        last = take(&b, 1);
        int type = take(&b, 2);
        if (type == 0) {
            b.bits = 0; b.n = 0;
            if (b.p + 4 > b.end) return -1;
            int n = b.p[0] | b.p[1] << 8; b.p += 4;
            if (o + n > cap || b.p + n > b.end) return -1;
            memcpy(out + o, b.p, n); o += n; b.p += n;
        } else if (type == 1 || type == 2) {
            Huff hl, hd; u8 len[320];
            if (type == 1) {
                int i = 0;
                for (; i < 144; i++) len[i] = 8;
                for (; i < 256; i++) len[i] = 9;
                for (; i < 280; i++) len[i] = 7;
                for (; i < 288; i++) len[i] = 8;
                build(&hl, len, 288);
                memset(len, 5, 30); build(&hd, len, 30);
            } else {
                static const u8 ORD[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
                int nl = take(&b, 5) + 257, nd = take(&b, 5) + 1, nc = take(&b, 4) + 4;
                memset(len, 0, 19);
                for (int i = 0; i < nc; i++) len[ORD[i]] = take(&b, 3);
                Huff hc; build(&hc, len, 19);
                for (int i = 0; i < nl + nd;) {
                    int s = decode(&b, &hc), rep = 1, v = 0;
                    if (s < 0) return -1;
                    if (s < 16) v = s;
                    else if (s == 16) { if (!i) return -1; v = len[i - 1]; rep = 3 + take(&b, 2); }
                    else if (s == 17) rep = 3 + take(&b, 3);
                    else rep = 11 + take(&b, 7);
                    if (i + rep > nl + nd) return -1;
                    while (rep--) len[i++] = v;
                }
                build(&hl, len, nl); build(&hd, len + nl, nd);
            }
            for (;;) {
                int s = decode(&b, &hl);
                if (s < 0) return -1;
                if (s == 256) break;
                if (s < 256) { if (o >= cap) return -1; out[o++] = s; continue; }
                s -= 257; if (s >= 29) return -1;
                int l = LB[s] + take(&b, LX[s]);
                int d = decode(&b, &hd); if (d < 0 || d >= 30) return -1;
                int dist = DB[d] + take(&b, DX[d]);
                if (dist > o || o + l > cap) return -1;
                while (l--) { out[o] = out[o - dist]; o++; }
            }
        } else return -1;
    } while (!last);
    return o;
}
int mclr_inflate(const u8 *in, int n, u8 *out, int cap) { return inflate_raw(in, n, out, cap); }

/* ---- the game's archive: an Angel "Dave" file. Names are packed in 6 bits, sharing a prefix with the name before. */
static const char NAMECH[] = "\0 #$()-./?0123456789_abcdefghijklmnopqrstuvwxyz~";
static int dave_read_one(int which, const char *want, char *out, int cap) {
    s64 base, size; int h = io_archive(which, &base, &size);
    if (h < 0) return -2;
    int got = -1;
    u32 hd[4];
    if (pread(h, hd, 16, base) == 16 && !memcmp(hd, "Dave", 4)) {
        u32 count = hd[1], nameoff = hd[2], namesz = hd[3];
        u8 *ent = malloc(count * 16), *names = malloc(namesz);
        if (pread(h, ent, count * 16, base + 0x800) == (ssize_t)(count * 16) && pread(h, names, namesz, base + 0x800 + nameoff) == (ssize_t)namesz) {
            char prev[300] = "", cur[300];
            for (u32 i = 0; i < count && got < 0; i++) {
                u32 e[4]; memcpy(e, ent + i * 16, 16);
                u32 o = e[0], bits = 0; int nb = 0, n = 0;
#define NEXT6(v) do { while (nb < 6) { bits |= (u32)names[o++] << nb; nb += 8; } v = bits & 63; bits >>= 6; nb -= 6; } while (0)
                for (;;) {
                    int v, w;
                    if (o >= namesz) break;
                    NEXT6(v);
                    if (!v) break;
                    if (v >= 56) { NEXT6(w); int k = (v & 7) | (w & 31) << 3; memcpy(cur + n, prev, k); n += k; }
                    else if (n < 290) cur[n++] = v < 48 ? NAMECH[v] : '_';
                }
                cur[n] = 0; memcpy(prev, cur, n + 1);
                if (strcmp(cur, want)) continue;
                u8 *z = malloc(e[3]);
                if (pread(h, z, e[3], base + e[1]) == (ssize_t)e[3]) {
                    if (e[3] == e[2] && (int)e[2] < cap) { memcpy(out, z, e[2]); got = e[2]; }
                    else got = inflate_raw(z, e[3], (u8 *)out, cap - 1);
                }
                free(z);
            }
        }
        free(ent); free(names);
    }
    close(h);
    if (got >= 0) out[got] = 0;
    return got;
}
static int dave_read(const char *want, char *out, int cap) {
    for (int i = 0;; i++) {
        int r = dave_read_one(i, want, out, cap);
        if (r != -1) return r < 0 ? -1 : r;
    }
}

/* The road detail map, fx_detail_map.tex on the player's disc: 128 square, 16 levels of alpha held in the second byte of a palette at +12, 4-bit indices at +76, not swizzled [likely: reads as
   even noise; swizzled shows block lines]. Colour is black, as in MC3's copy [verified: its DXT colour blocks hold 0 and 1], so the lerp darkens specks. Mip levels ours, averaged. */
static VkTexRef *detail_make(void) {
    enum { S = 128 };
    static char b[12000];
    int n = dave_read("texture_psp/fx_detail_map.tex", b, sizeof b);
    if (n < 76 + S * S / 2) { LOG("road detail: no map on the disc"); return NULL; }
    u8 *lv[8]; int sz = S, levels = 0;
    for (; sz >= 1; sz /= 2) lv[levels++] = calloc(sz * sz, 4);
    for (int i = 0; i < S * S; i++) { u8 v = (u8)b[76 + i / 2]; v = i & 1 ? v >> 4 : v & 15; lv[0][i * 4 + 3] = (u8)b[12 + v * 4 + 1]; }
    sz = S;
    for (int l = 1; l < levels; l++, sz /= 2) for (int y = 0; y < sz / 2; y++) for (int x = 0; x < sz / 2; x++) {
        const u8 *q = lv[l - 1]; int a = 0;
        for (int k = 0; k < 4; k++) a += q[((y * 2 + (k >> 1)) * sz + x * 2 + (k & 1)) * 4 + 3];
        lv[l][(y * sz / 2 + x) * 4 + 3] = a / 4;
    }
    VkTexRef *t = vk_tex_new(S, S, levels, lv);
    for (int l = 0; l < levels; l++) free(lv[l]);
    LOG("road detail: map loaded");
    return t;
}
/* Called by the renderer on a road draw, on its own thread */
void glow_detail_ready(void) { extern VkTexRef *g_detail_tex; static int tried; if (!tried) { tried = 1; g_detail_tex = detail_make(); } }
/* ---- settings for the current city, time and weather */
#include "mc3_light.h"
int g_fx_light;
static int g_tod, g_weather, g_fog_have; int mclr_condition(void) { return g_tod * 3 + g_weather; }
static u32 g_par; static u32 g_par_saved[0x150 / 4]; static int g_par_have;
extern int g_dbg;
static float g_mist[48][4]; static int g_nmist, g_mist_seed, g_city_tokyo;
/* Steam from LA's street vents, drawn in the mist pass: Remix places MC2's 13 vents but never emits from them (mc3_ptx.c), so the plume is ours with
   MC2's numbers [MC2: tune/effects/particle_steam_0.ptx; positions from losangeles.prop]: puffs live 2.76 s, rise to about 0.82 m/s, grow from
   0.21 to 1.32 m, grey 0.38 at alpha 0.13 fading out; MC2 emits within 160 m of the player. Up to 4 nearest. */
static const float LA_VENTS[13][3] = {{958.2f, 2.87f, 553.2f}, {820.6f, 5.15f, 564.1f}, {826.4f, 2.64f, 563.7f}, {463.1f, 2.33f, 404.2f}, {-71.3f, 2.84f, 319.7f},
    {-217.3f, 2.67f, 420.5f}, {112.9f, 2.57f, 711.6f}, {112.2f, 2.58f, 711.4f}, {373.6f, 4.44f, 663.5f}, {1330.8f, 3.85f, 290.0f}, {1330.9f, 3.89f, 270.1f},
    {1293.5f, 3.63f, -50.9f}, {1174.1f, 2.97f, -20.0f}};
/* Tokyo's steam: Remix's Tokyo packs carry no steam props [verified: spec_round2 C.1], so these are MC3's 34 vents, the same in all 9 conditions
   [MC3: tokyo_*_props; spec_round2 C.2; Remix's Tokyo shares MC3's coordinates], with MC3's t_prop_steam_01x numbers in the shader (0.41 to 1.27 m,
   about 3.3 m tall, white x ambient at alpha 0.23). MC3 emits within 66.7 m [likely]; drawn to 100 m. */
static const float TOKYO_VENTS[34][3] = {{15.47f, 0.015f, -1119.37f}, {-430.85f, 0.015f, -993.95f}, {-197.88f, 0.015f, -1023.24f}, {221.38f, 0.015f, -1212.44f}, {907.36f, 0.015f, -1006.25f}, {743.19f, 0.015f, -614.55f}, {1151.26f, 0.015f, -91.34f}, {832.19f, 0.015f, 30.38f}, {-565.87f, 0.015f, 343.00f}, {-453.62f, 0.015f, 952.69f}, {-444.53f, 0.015f, 565.28f}, {-296.06f, 0.015f, 545.37f}, {-93.55f, 0.015f, 496.47f}, {-295.47f, 0.015f, 869.75f}, {1.94f, 0.015f, -812.00f}, {411.23f, 0.015f, -291.34f}, {20.57f, 0.015f, -52.03f}, {-729.58f, 0.015f, -528.53f}, {-480.79f, 0.017f, -178.80f}, {-1868.13f, 0.015f, 435.93f}, {-1277.26f, 0.015f, 63.98f}, {-1518.04f, 0.015f, 267.73f}, {-1009.61f, 0.015f, 96.25f}, {-1576.76f, 0.015f, 629.73f}, {-1370.29f, 0.015f, 731.21f}, {-1096.07f, 0.015f, 496.47f}, {-1264.16f, 0.015f, -1122.79f}, {-798.81f, 0.015f, -1212.64f}, {-1027.88f, 0.015f, -625.09f}, {-1312.35f, 0.015f, -771.50f}, {-961.23f, 0.015f, -271.40f}, {-1851.84f, 0.015f, -60.57f}, {348.01f, 0.015f, 493.06f}, {435.57f, 0.015f, 787.96f}};
/* LA's rooftop smoke: MC2's 6 smokers (l_prop_smoker_01x) over the industrial smokestacks Remix kept in the same places; Remix dropped the emitter
   [verified: spec_round2 B.1]. MC2's smokestack numbers in the shader: 4.2 m wide at the stack to 23.9 m at 126 m up, grey 0.11-0.15 at alpha 0.5
   fading to 0, drifting +z 5.3 m/s. Drawn within 600 m (MC3's cull for its own smoke column) [ours]. */
static const float LA_SMOKERS[6][3] = {{-602.89f, 40.39f, 548.91f}, {-229.95f, 62.85f, 517.72f}, {-196.65f, 51.16f, 574.23f}, {221.07f, 40.71f, 825.05f},
    {552.02f, 62.85f, 855.89f}, {537.70f, 62.85f, 794.90f}};
/* slots: camera-relative base, type in w: index for LA steam, 100 + index Tokyo steam, 200 + index a smoker; slot 5 holds Tokyo steam's colour */
static float g_vent[6][4]; static int g_nvent;
#include "mist_strips.h"
static float g_levels[3], g_taps[64][2]; static int g_ntaps;
static char g_loaded[128];
static float field(const char *t, const char *name, float def) {
    const char *p = strstr(t, name);
    return p ? (float)atof(p + strlen(name)) : def;
}
static void glow_load(const char *city, const char *tod, const char *weather) {
    { extern void ge_sync(void); ge_sync(); }
    g_fx_night = !strcmp(tod, "midnight") ? 1.f : !strcmp(tod, "dusk") ? 0.45f : 0.f;
    g_fx_dawn = !strcmp(tod, "dawn");
    g_city_tokyo = !strncmp(city, "tokyo", 5) || getenv("MCLR_TOKYO"); /* MCLR_TOKYO: test aid, loads Tokyo under LA's name (citylight.c) */
    g_fx_rain = !strcmp(weather, "rainy");
    g_tod = !strcmp(tod, "dawn") ? 0 : !strcmp(tod, "dusk") ? 1 : 2;
    g_weather = !strcmp(weather, "clear") ? 0 : !strcmp(weather, "cloudy") ? 1 : 2;
    g_par_have = 0;
    char key[128]; snprintf(key, sizeof key, "%s_%s_%s", city, tod, weather);
    if (!strcmp(key, g_loaded)) return;
    snprintf(g_loaded, sizeof g_loaded, "%s", key);
    char t[2048], path[200];
    /* The sun's place in this game's own sky: the lens flare's m_LightSourcePos, from the player's disc [verified: la_dusk_clear -34000 3000 4500, the flare lies there in frames].
       No file, no sun: Remix has none for LA's clear midnight, and paints no moon for MC3's rotation and elevation to match. */
    {
        char ft[8192]; float x = 0, y = 0, z = 0; int active = 0;
        snprintf(path, sizeof path, "tune/flare/%s.mclensflare", key);
        if (dave_read(path, ft, sizeof ft) > 0) {
            active = (int)field(ft, "m_bActive", 0);
            const char *q = strstr(ft, "m_LightSourcePos");
            if (q && sscanf(q + 16, "%f %f %f", &x, &y, &z) != 3) active = 0;
        }
        float l = sqrtf(x * x + y * y + z * z);
        const __typeof__(MC3_SUN[0][0]) *m = &MC3_SUN[g_tod][g_weather];
        g_sun_on = active && l > 0;
        if (g_sun_on) {
            g_sun[0] = x / l; g_sun[1] = y / l; g_sun[2] = z / l;
            for (int i = 0; i < 3; i++) { g_sun[4 + i] = m->c1[i] * m->c1[3]; g_sun[8 + i] = m->c2[i] * m->c2[3]; }
            /* half-widths as tangents. Disc: its world size at MC3's 2000 m far plane. Wide layer: MC3 scales its size by a factor from a length at +0xdc, not traced [guess: 0.0075 a unit] */
            g_sun[3] = m->s1 * 0.0075f; g_sun[7] = m->s2 / 2000.f;
        }
        LOG("sun: %s %s", key, g_sun_on ? "on" : "none");
    }
    snprintf(path, sizeof path, "tune/hdr/%s_hdrparam0.mcfbglowparams", key);
    int n = dave_read(path, t, sizeof t);
    /* Remix ships LA only for clear midnights, with the same values as Tokyo's [verified: files compared]: Tokyo covers the rest */
    if (n < 0) { snprintf(path, sizeof path, "tune/hdr/tokyo_%s_%s_hdrparam0.mcfbglowparams", tod, weather); n = dave_read(path, t, sizeof t); }
    g_ntaps = 0;
    if (n < 0) { LOG("glow: no settings for %s", key); return; }
    const char *p = strstr(t, "m_minLevels");
    if (p) sscanf(p + 11, "%f %f %f", &g_levels[0], &g_levels[1], &g_levels[2]);
    int radius = (int)field(t, "m_blurRadius", 20), gauss = (int)field(t, "m_numGaussians", 2);
    float rs[2] = {field(t, "radius_scale0", 0), field(t, "radius_scale1", 0)}, amp[2] = {field(t, "amp0", 0), field(t, "amp1", 0)};
    float alpha = field(t, "m_horizAlpha", 0.1f);
    if (gauss > 2) gauss = 2;
    float mid = (radius - 1) * 0.5f;
    for (int i = 0; i < radius && g_ntaps < 64; i++) {
        float x = i - mid, w = 0;
        for (int k = 0; k < gauss; k++) w += exp(-(double)(x * x) / (mid * mid) * rs[k]) * amp[k];
        if (w > 0.01f) { g_taps[g_ntaps][0] = x; g_taps[g_ntaps][1] = w * alpha; g_ntaps++; }
    }
    LOG("glow: %s from %s, %d taps", key, path, g_ntaps);
}

/* ---- hooks in the game. f_08ab6638 names a bloom settings file: (this, city, time, weather, kind) [verified: log]. */
void mclr_bloom_name(CPU *c) {
    glow_load(HP(c->r[5]), HP(c->r[6]), HP(c->r[7]));
}
/* f_08ab68cc adds the PSP bloom to the display list. It stays: it also carries the game's colour grading, and without it
   the dusk loses its orange [verified: frames compared]. Picking bright parts after it blows out the frame [verified: frames
   compared], so one marker goes in the list before it, for the picking and blur, and one after, for laying the glow over. */
#define GLOW_PICK 0x4d4333
#define GLOW_OVER 0x4d4334
#define LIST_PTR 0x08c4bf78
static void mark(u32 v) { u32 p = RD32(LIST_PTR); WR32(p, v); WR32(LIST_PTR, p + 4); }
static void light_update(void); static void fog_update(void); static void glowtune_update(void);
int mclr_bloom(CPU *c) {
    static int inside;
    extern int g_motion_blur;
    light_update(); fog_update(); glowtune_update();
    if (inside || !(g_fx_light || g_motion_blur || g_glow || g_fx_env || g_fx_mirror || g_fx_lamps || g_fx_mist || g_fx_flash || g_fx_shadow || g_fx_aa || g_fx_ao || g_fx_sun)) return 0;
    u32 self = c->r[4], mode = RD32(self + 0x544);
    int on = RD32(self + mode * 0x70 + 0x10) & 0xff;
    mark(GLOW_PICK);
    inside = 1; guest_fn(0x08ab68cc)(c); inside = 0;
    if (on && g_glow) mark(GLOW_OVER);
    return 1;
}
/* Lightning follows MC2 [verified: 0x5202f0, 0x520570]: rain only, at random times, a bolt and a flicker. */
/* Mist strips: MC3's local fog patches, as strips on the ground (runtime/mist_strips.h, tools/mist/strips.py). Tokyo has MC3's own placements and
   looks for each time and weather; LA, which MC3 doesn't have, our own strips along the river channel, the shore, LAX and the industrial blocks,
   with MC3's look for the time and weather. As MC3, in every time and weather, and only within 500 m [MC3: 0x32820]. The 14 nearest go (the last slots hold steam vents). */
static void mist_update(const float *cam) {
    (void)cam;
    g_nmist = 0;
    if (!g_fx_mist) return;
    extern void ge_cam_pos(float *out);
    float c[3]; ge_cam_pos(c);
    int cond = g_tod * 3 + g_weather;
    if (cond < 0 || cond > 8) return;
    const MistStrip *S = g_city_tokyo ? MIST_TOKYO[cond] : MIST_LA[cond];
    int n = g_city_tokyo ? MIST_TOKYO_N[cond] : MIST_LA_N;
    g_nvent = 0;
    /* smokers first (few, big, seen from far), then the nearest vents, 5 slots in all */
    {   /* Test aid: MCLR_SMOKER_TEST=1 puts three smoker plumes 120 m from the camera (north, east, west), 2 m below it, to see their look anywhere */
        static int st = -1; if (st < 0) st = getenv("MCLR_SMOKER_TEST") != NULL;
        static const float O[3][2] = {{0, -120}, {120, 0}, {-120, 0}};
        if (st) for (int i = 0; i < 3; i++) { float *v = g_vent[g_nvent++]; v[0] = O[i][0]; v[1] = -2; v[2] = O[i][1]; v[3] = 200.f + i; }
    }
    if (!g_city_tokyo) for (int i = 0; i < 6 && g_nvent < 3; i++) {
        float dx = LA_SMOKERS[i][0] - c[0], dz = LA_SMOKERS[i][2] - c[2];
        if (dx * dx + dz * dz > 600.f * 600.f) continue;
        float *v = g_vent[g_nvent++]; v[0] = dx; v[1] = LA_SMOKERS[i][1] - c[1]; v[2] = dz; v[3] = 200.f + i;
    }
    {   const float (*P)[3] = g_city_tokyo ? TOKYO_VENTS : LA_VENTS; int np = g_city_tokyo ? 34 : 13; float rng = g_city_tokyo ? 100.f : 160.f;
        struct { float d; int i; } vb[5]; int nv = 0;
        for (int i = 0; i < np; i++) {
            float dx = P[i][0] - c[0], dz = P[i][2] - c[2], d = dx * dx + dz * dz;
            if (d > rng * rng) continue;
            int k; if (nv < 5) k = nv++; else { if (vb[4].d <= d) continue; k = 4; }
            vb[k].d = d; vb[k].i = i;
            while (k > 0 && vb[k - 1].d > vb[k].d) { __typeof__(vb[0]) t = vb[k]; vb[k] = vb[k - 1]; vb[k - 1] = t; k--; }
        }
        for (int j = 0; j < nv && g_nvent < 5; j++) { int i = vb[j].i; float *v = g_vent[g_nvent++];
            v[0] = P[i][0] - c[0]; v[1] = P[i][1] - c[1]; v[2] = P[i][2] - c[2]; v[3] = (g_city_tokyo ? 100.f : 0.f) + i; }
    }
    {   /* Tokyo steam is lit by ambient as MC2 and MC3 light particles: rgb = ambient x 1.5, clamped [spec_round2 C.3] */
        const float *am = MC3_LIGHT[g_tod < 3 ? g_tod : 0][g_weather < 3 ? g_weather : 0].amb;
        for (int k = 0; k < 3; k++) { float v = am[k] * 1.5f; g_vent[5][k] = v > 1 ? 1 : v; } g_vent[5][3] = 0; }
    struct { float d; int i; } best[14]; int nb = 0;
    for (int i = 0; i < n; i++) {
        float ax = S[i].x1 - S[i].x0, az = S[i].z1 - S[i].z0, l2 = ax * ax + az * az, t = l2 > 0 ? ((c[0] - S[i].x0) * ax + (c[2] - S[i].z0) * az) / l2 : 0;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        float dx = S[i].x0 + ax * t - c[0], dz = S[i].z0 + az * t - c[2], d = sqrtf(dx * dx + dz * dz) - S[i].w;
        if (d > 500.f) continue;
        int k;   /* full: replace the farthest kept, if this is nearer (once read best[13] before it was set: a crash in Tokyo) */
        if (nb < 14) k = nb++; else { if (best[13].d <= d) continue; k = 13; }
        best[k].d = d; best[k].i = i;
        while (k > 0 && best[k - 1].d > best[k].d) { __typeof__(best[0]) tmp = best[k]; best[k] = best[k - 1]; best[k - 1] = tmp; k--; }
    }
    for (int j = 0; j < nb; j++) {
        const MistStrip *m = &S[best[j].i]; float *v = g_mist[g_nmist * 3];
        v[0] = m->x0 - c[0]; v[1] = m->z0 - c[2]; v[2] = m->y - c[1]; v[3] = m->w;
        v[4] = m->x1 - c[0]; v[5] = m->z1 - c[2]; v[6] = m->k; v[7] = m->far;
        v[8] = m->r; v[9] = m->g; v[10] = m->b; v[11] = m->add ? -m->near : m->near;
        g_nmist++;
    }
    { static u32 calls; if (g_dbg && ++calls % 600 == 1) LOG("mist: %d strips in range, camera %.0f %.0f %.0f, %s condition %d; plumes %d, first %.0f %.0f %.0f type %.0f", g_nmist, c[0], c[1], c[2], g_city_tokyo ? "tokyo" : "la", cond, g_nvent, g_vent[0][0], g_vent[0][1], g_vent[0][2], g_vent[0][3]); }
}
static void flash_update(void) {
    static double next, start; struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    double t = ts.tv_sec + ts.tv_nsec * 1e-9;
    static u32 rng = 0x2f6e2b1u;
    const char *fx = getenv("MCLR_FLASH_TEST");
    if (fx) { g_fx_flash_level = (float)atof(fx); return; }
    g_fx_flash_level = 0;
    if (!g_fx_flash || g_fx_rain <= 0) return;
    /* MC2's timing [verified: 0x5202f0]: a strike every 10 to 20 s, and a fast flicker, (cos(40 t) + 1) / 2, for 0.2356 s */
    if (t >= next) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; start = t; next = t + 10 + (rng >> 8) % 1000 / 100.0; g_fx_bolt_x = 0.15f + (rng & 255) / 255.f * 0.7f; g_fx_bolt_seed = 1.f + ((rng >> 16) & 255) * 0.1f; }
    double d = t - start;
    if (d < 0.2356) g_fx_flash_level = (float)((cos(d * 40.0) + 1) * 0.5);
}
/* Lighting from MC3's tables. f_088ad234 reads the time and weather's settings into this object [verified: registration calls and
   offsets]; the game uses them each frame [verified: poke test]. Written here so the option can come and go. The original values are kept. */
void mclr_par_probe(CPU *c) { g_par = c->r[4]; g_par_have = 0; g_fog_have = 0; }
static void wf(u32 a, float v) { u32 b; memcpy(&b, &v, 4); WR32(g_par + a, b); }
/* "Light glows: MC3's" [work/mc3/spec_glow.md; MC3: 0x93840 .mcglow, 0x99920 lamps; Remix: mcGlow at *(0x08c295e0), lamp sizes in g_par]:
   - car light glows: MC3's Tokyo .mcglow values for the time and weather, both cities (MC3 has no LA), head glow x 0.85 as MC3 (0x96460);
   - street lamps in Tokyo: MC3's light_glow_size and flare_size, light_glow_intensity 1 (MC3 doesn't read it) [likely]; LA keeps Remix's own,
     as MC3's Tokyo lamps are about 5x smaller than Remix's LA ones;
   - lamps lit at dawn, as MC3 (Remix's dawn files set mbNightPropGlowsOn, G+0xf1, to 0);
   - fades: MC3's direction slope and near fade, two patches in config/patches.py (0x088a2b0c, 0x088a49b8).
   Originals kept and put back when the option goes off. */
#include "mc3_glow.h"
int g_fx_mc3glow;
/* Test aid: the glow cones' count each draw (f_088a2c78 at 0x088a3b78, r4 = G + view*4 + 44) [spec_glow 6.4], logged now and then */
void mclr_cone_note(CPU *c) { static u32 n, most; if (!g_dbg) return; if (c->r[4] > most) most = c->r[4];
    if (++n % 600 == 1) { LOG("glow cones: %u this draw, most %u", c->r[4], most); most = 0; } }
static void glowtune_update(void) {
    static u32 gG, gP; static u32 savG[0x260 / 4], savP[3]; static u8 savF1; static int haveG, haveP;
    u32 G = RD32(0x08c295e0);
    if (G < 0x08800000 || G >= 0x0a000000) G = 0;
    if (G != gG) { haveG = 0; gG = G; }
    if (g_par != gP) { haveP = 0; gP = g_par; }
    if (!g_fx_mc3glow) {
        if (haveG) { for (u32 i = 0; i < sizeof MC3_GLOW_N; i++) for (int j = 0; j < MC3_GLOW_N[i]; j++) WR32(G + MC3_GLOW_OFF[i] + 4 * j, savG[(MC3_GLOW_OFF[i] + 4 * j) / 4]);
                     WR8(G + 0xf1, savF1); haveG = 0; }
        if (haveP) { WR32(g_par + 0x88, savP[0]); WR32(g_par + 0x8c, savP[1]); WR32(g_par + 0x98, savP[2]); haveP = 0; }
        return;
    }
    int t = g_tod < 3 ? g_tod : 2, w = g_weather < 3 ? g_weather : 0;
    if (G) {
        if (!haveG) { for (u32 i = 0; i < sizeof MC3_GLOW_N; i++) for (int j = 0; j < MC3_GLOW_N[i]; j++) savG[(MC3_GLOW_OFF[i] + 4 * j) / 4] = RD32(G + MC3_GLOW_OFF[i] + 4 * j);
                      savF1 = RD8(G + 0xf1); haveG = 1;
                      if (g_dbg) LOG("mc3glow: mcGlow %08x, lamp settings %08x (via 0x08c29600: %08x)", G, g_par, RD32(0x08c29600) >= 0x08800000 ? RD32(RD32(0x08c29600) + 0x30) : 0); }
        const float *v = MC3_GLOW[t][w]; int k = 0;
        for (u32 i = 0; i < sizeof MC3_GLOW_N; i++) for (int j = 0; j < MC3_GLOW_N[i]; j++, k++) {
            float f = v[k]; if (MC3_GLOW_OFF[i] == 0x124) f *= 0.85f;
            u32 b; memcpy(&b, &f, 4); WR32(G + MC3_GLOW_OFF[i] + 4 * j, b); }
        if (t == 0) WR8(G + 0xf1, 1); else WR8(G + 0xf1, savF1);
    }
    if (g_par && g_city_tokyo) {
        if (!haveP) { savP[0] = RD32(g_par + 0x88); savP[1] = RD32(g_par + 0x8c); savP[2] = RD32(g_par + 0x98); haveP = 1; }
        wf(0x88, 1.f); wf(0x8c, MC3_LAMP[t][w][0]); wf(0x98, MC3_LAMP[t][w][1]);
    }
}
static void light_update(void) {
    if (!g_par) return;
    static const u32 OFF[] = {0x68, 0x120, 0xb0, 0xb4, 0xb8, 0xbc, 0xc0, 0xc4, 0xc8, 0xcc, 0xd0, 0xd4, 0x148};
    if (!g_par_have && g_fx_light) { for (u32 i = 0; i < sizeof OFF / sizeof *OFF; i++) g_par_saved[OFF[i] / 4] = RD32(g_par + OFF[i]); g_par_have = 1; }
    if (!g_fx_light) {
        if (g_par_have) { for (u32 i = 0; i < sizeof OFF / sizeof *OFF; i++) WR32(g_par + OFF[i], g_par_saved[OFF[i] / 4]); g_par_have = 0; }
        return;
    }
    const __typeof__(MC3_LIGHT[0][0]) *l = &MC3_LIGHT[g_tod][g_weather];
    wf(0x68, l->veh); wf(0x120, l->ascale);
    for (int i = 0; i < 4; i++) { wf(0xb0 + i * 4, l->amb[i]); wf(0xc0 + i * 4, l->dir[i]); }
    wf(0xd0, l->rot); wf(0xd4, l->elev); wf(0x148, l->glob);
}
/* Haze from MC3's table. Both games' fog is the same math: linear on camera depth, (end + z) / (end - start) [verified: 0x9b3f0 and 0xe3590 in MC3, f_088a5e6c and
   f_08a27588 in Remix]. fog_threshold and fog_clamp reach neither: MC3's setter ignores them and Remix's never reads them; lightfog_scale is only used when a flag is
   set that every caller in both games passes as 0. So only colour, start and end count. Written into the settings the game itself reads each frame, so it comes and goes
   with the option and the game's display list carries it; fog_clamp, as MC3's tuners wrote it, floors the fog so far towers keep some of their shading: see g_fog_floor. */
int g_fx_fog; float g_fog_floor;
static void fog_update(void) {
    enum { COL = 16, START = 32, END = 36 };
    static u32 saved[5];
    if (!g_par) return;
    if (!g_fx_fog) {
        g_fog_floor = 0;
        if (g_fog_have) { for (int i = 0; i < 3; i++) WR32(g_par + COL + i * 4, saved[i]); WR32(g_par + START, saved[3]); WR32(g_par + END, saved[4]); g_fog_have = 0; }
        return;
    }
    if (!g_fog_have) { for (int i = 0; i < 3; i++) saved[i] = RD32(g_par + COL + i * 4); saved[3] = RD32(g_par + START); saved[4] = RD32(g_par + END); g_fog_have = 1; }
    const __typeof__(MC3_FOG[0][0]) *f = &MC3_FOG[g_tod][g_weather];
    if (g_fx_fog == 1) { for (int i = 0; i < 3; i++) wf(COL + i * 4, f->col[i]); } else for (int i = 0; i < 3; i++) WR32(g_par + COL + i * 4, saved[i]);
    wf(START, 0.f); wf(END, f->end);
    static int noclamp = -1; if (noclamp < 0) noclamp = getenv("MCLR_FOG_NOCLAMP") != NULL;
    g_fog_floor = noclamp ? 0.f : 1.f - f->clamp;
}
/* Test aid: MCLR_WEATHER=0 clear, 1 cloudy, 2 rainy, through the weather getter f_088074e8 [verified: rainy files load, rain falls]. */
int mclr_test_weather(CPU *c) {
    static int w = -2;
    if (w == -2) { const char *e = getenv("MCLR_WEATHER"); w = e ? atoi(e) : -1; }
    if (w < 0) return 0;
    c->r[2] = w;
    return 1;
}
void glow_run(void) {
    float cam[3];
    if (vk_scene_camera(cam)) mist_update(cam);
    flash_update();
    { extern void vk_scene_vents(const float *v, int n); vk_scene_vents(&g_vent[0][0], g_fx_mist ? g_nvent : 0); }
    vk_scene_pass(&g_mist[0][0], g_nmist);
    if (g_glow && g_ntaps) vk_glow(g_levels, (const float (*)[2])g_taps, g_ntaps);
    vk_scene_time_glow();
}
