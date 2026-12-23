/* Midnight Club 3's particle values and rain, as PC Settings options. Our own table and our own drawing loop: no file of another game is
   read or shipped. DESIGN.md "Particles" has the comparison these numbers come from.
   Read and written guest memory is effect data only: nothing here reaches physics. */
#include "kernel.h"
#include <math.h>
#include <string.h>
#define GP 0x08c30eb0u
int g_ptx_props, g_ptx_rain;      /* 0 PSP. Rain: 1 MC3 (splashes only), 2 MC3's splashes with the PSP's drops */

/* ---- prop break effects ----
   Remix bakes each prop's emitter into its pack, at ptx + the offsets below [verified: f_08a0e7a4, f_08994298 register them; values read
   from the packs line up]. Its name sits at +0x1c0. Tokyo's 13 match MC3's files number for number [verified: work/ptx/pck2.py]. Most of LA's
   were baked with no tune file: radius 1, life 1, tile 0, no velocity. Those get MC3's values for the same kind of prop. Tiles are for
   l_shared_particle (and t_shared_particle for the flare), chosen by looking at the atlas, as MC3's tile numbers index its own atlases. */
enum { GLASS, STEAM, LEAVES, SPLINTERS, TRASH, FIRE, SPARKS, GASSMOKE, FLARE, KINDS };
typedef struct {
    u16 tile0, tile1; float life, lifevar, posvar[3], vel[3], velvar[3], damp[3], radius[2], deathpct, gravity, col0[4], col1[4], rot, radvar, rotvar, minforce, emissive, pos[3], spew, rate;
    u8 flags[8];        /* RotatePtx, BlendSet, inherit matrix, spray after broken, inherit collision velocity, ambient, impact scales rate, always on */
} PtxValues;
static const PtxValues KIND[KINDS] = {
    [GLASS] = {32, 35, 2.0f, 1.2f, {1.8f, 1.5f, 0.0f}, {0.0f, 1.2f, 0.0f}, {1.4f, 1.4f, 4.9f}, {0.2f, 0.2f, 0.2f}, {0.09f, 0.0857f}, 1.0f, -9.8f, {1.0f, 1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, 16.3725f, 0.14f, 1.0f, 2086.08f, 0.0f, {0.0f, 1.5f, 0.0f}, 0.0f, 131.46f, {1, 1, 1, 0, 1, 0, 0, 0}},
    /* LA's steam vents (l_prop_steam_01x) with MC2's LA steam [MC2: tune/effects/particle_steam_0.ptx]. These never run: f_089929cc only runs the
       emitters of props being drawn, and a vent has no model [verified: logs of farm runs, 2026-11-18]. The steam is drawn instead (glow.c, steam_update). */
    [STEAM] = {40, 43, 2.757f, 1.0f, {0.0f, 0.0f, 0.0f}, {0.0f, 0.2f, 0.0f}, {0.0f, 0.6f, 0.1f}, {0.2f, 2.2f, 0.3f}, {0.21f, 0.21f}, 6.3f, 1.809f, {0.383f, 0.387f, 0.383f, 0.127f}, {0.359f, 0.359f, 0.359f, 0.0f}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, {0.0f, 0.1f, 0.0f}, 0.0f, 1.1f, {0, 0, 1, 0, 0, 0, 0, 1}},
    [LEAVES] = {2, 2, 3.0f, 0.0f, {1.5f, 1.5f, 1.5f}, {0.0f, 3.4f, 0.0f}, {5.9f, 1.9f, 5.7f}, {1.0f, 1.0f, 1.0f}, {0.62f, 0.66f}, 1.0f, -11.0f, {0.7f, 0.7f, 0.7f, 1.0f}, {0.7f, 0.7f, 0.7f, 1.0f}, 3.5f, 0.6f, 0.67f, 0.0f, 0.0f, {0.0f, 4.1f, 0.0f}, 0.0f, 80.0f, {1, 1, 1, 0, 1, 1, 0, 0}},
    [SPLINTERS] = {44, 44, 2.0f, 0.0f, {0.0f, 1.4f, 0.0f}, {0.0f, 2.1f, 0.0f}, {3.5f, 1.0f, 3.5f}, {1.0f, 0.0f, 1.0f}, {0.36f, 0.5f}, 5.0f, -9.8f, {0.7f, 0.7f, 0.7f, 1.0f}, {0.7f, 0.7f, 0.7f, 0.0f}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, {0.0f, 1.2f, 0.0f}, 0.0f, 30.0f, {0, 1, 1, 0, 1, 1, 0, 0}},
    [TRASH] = {16, 23, 1.0f, 0.0f, {0.6f, 0.1f, 0.6f}, {0.1f, 4.0f, 0.1f}, {4.4f, 1.9f, 4.4f}, {0.999f, 0.999f, 0.999f}, {0.13f, 0.13f}, 1.0f, -9.8f, {0.6f, 0.6f, 0.6f, 1.0f}, {0.6f, 0.6f, 0.6f, 1.0f}, 8.3f, 0.11f, 0.82f, 2404.76f, 0.0f, {0.0f, 0.4f, 0.0f}, 0.0f, 25.0f, {1, 1, 1, 0, 1, 1, 0, 0}},
    /* the gas pump's three have no MC3 namesake: fire and sparks are MC3's burning prop, smoke its dust with a smoke tile. Burning on for 6 s after the break is our own [guess: untested in play] */
    [FIRE] = {28, 31, 0.5f, 0.3f, {0.2f, 0.2f, 0.2f}, {0.0f, 2.6f, 0.0f}, {0.7f, 0.1f, 0.7f}, {0.0f, 0.0f, 0.0f}, {0.15f, 0.37f}, 3.6f, 0.0f, {1.0f, 1.0f, 0.1953f, 0.8125f}, {1.0f, 1.0f, 0.1914f, 0.0f}, 0.4f, 0.0f, 1.0f, 0.0f, 0.0f, {0.0f, 0.0f, 0.0f}, 6.0f, 1.0f, {1, 2, 1, 1, 0, 0, 0, 0}},
    [SPARKS] = {36, 39, 1.5f, 1.4f, {0.0f, 0.4f, 0.0f}, {0.0f, 2.9f, 0.0f}, {1.0f, 0.6f, 1.0f}, {0.0f, 0.0f, 0.0f}, {0.21f, 0.21f}, 1.0f, 0.0f, {1.0f, 0.7695f, 0.1649f, 1.0f}, {1.0f, 0.0f, 0.0f, 0.0f}, 5.9f, 0.0f, 1.0f, 0.0f, 0.0f, {0.0f, 0.3f, 0.0f}, 6.0f, 1.0f, {1, 2, 1, 1, 0, 0, 0, 0}},
    [GASSMOKE] = {54, 54, 1.0f, 0.8f, {0.2f, 0.3f, 0.3f}, {0.0f, 0.0f, 0.0f}, {1.1137f, 0.9124f, 1.1941f}, {0.5f, 0.5f, 0.5f}, {0.6f, 0.6f}, 6.2621f, 0.8f, {0.7f, 0.7f, 0.7f, 1.0f}, {0.9f, 0.9f, 0.9f, 0.0f}, 0.0f, 0.0f, 0.0f, 0.0f, 0.2f, {0.0f, 1.2f, 0.0f}, 6.0f, 6.0f, {0, 1, 1, 1, 1, 1, 0, 0}},
    /* the race flare stays off until hit: Remix's flare class (tune/flare) already makes its standing smoke */
    [FLARE] = {28, 31, 0.2f, 0.0f, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.3f, 0.3f, 0.3f}, {0.0f, 0.0f, 0.0f}, {0.06f, 0.2789f}, 0.5f, 0.0f, {1.0f, 0.3828f, 0.3828f, 0.7266f}, {1.0f, 0.3867f, 0.3867f, 0.5508f}, 0.0f, 0.13f, 0.0f, 0.0f, 0.0f, {0.0f, 0.0f, -0.1f}, 0.0f, 1.0f, {0, 2, 1, 0, 0, 0, 0, 0}},
};
static const struct { const char *name; int kind; } EMIT[] = {
    {"l_prop_breakdoor_01x_particle_glass", GLASS}, {"l_prop_breakdoor_02x_particle_glass", GLASS}, {"l_prop_breakglass_01x_particle_glass", GLASS},
    {"l_prop_breakglass_04x_particle_glass", GLASS}, {"l_prop_breakglass_05x_particle_glass", GLASS}, {"l_prop_steam_01x_particle_steam", STEAM},
    {"l_prop_tree_street_01x_particle_leaf_tree02", LEAVES}, {"l_prop_alpha_tree_04x_particle_leaf_tree", LEAVES}, {"l_prop_tree_street_01x_particle_splinter_tree", SPLINTERS},
    {"l_prop_dumpster_01x_particle_trash", TRASH}, {"l_prop_trashcan_01x_particle_trash02", TRASH},
    {"l_prop_gaspump_01x_particle_gas_light", FIRE}, {"l_prop_gaspump_01x_particle_gas_spark", SPARKS}, {"l_prop_gaspump_01x_particle_gas_smoke", GASSMOKE},
    {"l_prop_race_flare_01x_particle_flare_smoke", FLARE}, {"t_prop_race_flare_01x_particle_flare_smoke", FLARE},
};
#define NEMIT (sizeof EMIT / sizeof *EMIT)
#define PTX_SIZE 0x1c0
static u8 s_orig[NEMIT][PTX_SIZE];      /* each name's own baked values, the same in every pack [verified: pck2.py] */
static u8 s_have[NEMIT];
static void wf(u32 a, float v) { memcpy(HP(a), &v, 4); }
static void wfn(u32 a, const float *v, int n) { for (int i = 0; i < n; i++) wf(a + i * 4, v[i]); }
static void put_values(u32 p, const PtxValues *v) {
    wf(p + 0x50, v->life); wf(p + 0x54, v->lifevar); wfn(p + 0x60, v->posvar, 3); wfn(p + 0x70, v->vel, 3); wfn(p + 0x80, v->velvar, 3); wfn(p + 0x90, v->damp, 3);
    WR16(p + 0xa0, v->tile0); WR16(p + 0xa2, v->tile1); wfn(p + 0xb0, v->radius, 2); wf(p + 0xb8, v->deathpct); wf(p + 0xc4, v->gravity);
    wfn(p + 0xd0, v->col0, 4); wfn(p + 0xe0, v->col1, 4); wf(p + 0xf0, v->rot); wf(p + 0x120, v->radvar); wf(p + 0x124, v->rotvar);
    wf(p + 0x188, v->minforce); wf(p + 0x18c, v->emissive); wfn(p + 0x1a0, v->pos, 3); wf(p + 0x1b0, v->spew); wf(p + 0x1b4, v->rate);
    WR8(p + 0x4c, v->flags[0]); WR32(p + 0x164, v->flags[1]);
    WR8(p + 0x180, v->flags[2]); WR8(p + 0x181, v->flags[3]); WR8(p + 0x182, v->flags[4]); WR8(p + 0x183, v->flags[5]); WR8(p + 0x184, v->flags[6]); WR8(p + 0x190, v->flags[7]);
}
/* A small map from emitter address to table row, so the per-frame call on a visible prop is a lookup and one compare. */
static struct { u32 addr; short row; u8 on; } s_map[64];
static void one(u32 p) {
    if (!p || p < 0x08800000u || p >= 0x0a000000u) return;
    unsigned h = (p >> 4) * 2654435761u >> 26;
    if (s_map[h].addr != p) {
        const char *n = (const char *)HP(p + PTX_SIZE);
        int row = -1;
        if (n[0] && n[1] == '_') for (unsigned i = 0; i < NEMIT; i++) if (!strncmp(n, EMIT[i].name, 63)) { row = i; break; }
        s_map[h].addr = p; s_map[h].row = row; s_map[h].on = 0;
        { extern int g_dbg; static int nl; if (g_dbg && nl < 40) { nl++; LOG("prop fx: new emitter %#x '%.40s' row %d", p, n, row); } }
        if (row >= 0 && !s_have[row]) { memcpy(s_orig[row], HP(p), PTX_SIZE); s_have[row] = 1; }
    }
    int row = s_map[h].row;
    if (row < 0) return;
    { extern int g_dbg; static u32 n[KINDS]; if (g_dbg && ++n[EMIT[row].kind] % 300 == 1) LOG("prop fx: %s seen %u times", EMIT[row].name, n[EMIT[row].kind]); }
    /* a pack loaded over the same address starts as baked: these fields show it. Pointers in the object (+0x174, +0x178) are never touched */
    const u8 *o = s_orig[row];
    int baked = !memcmp(HP(p + 0x50), o + 0x50, 8) && !memcmp(HP(p + 0xb0), o + 0xb0, 4) && !memcmp(HP(p + 0x1b4), o + 0x1b4, 4);
    if (g_ptx_props) { if (baked) put_values(p, &KIND[EMIT[row].kind]); }
    else if (!baked) {
        static const u16 R[][2] = {{0x4c, 0x4d}, {0x50, 0x58}, {0x60, 0xa4}, {0xb0, 0xbc}, {0xc4, 0xc8}, {0xd0, 0xf4}, {0x120, 0x128}, {0x164, 0x168}, {0x180, 0x185}, {0x188, 0x191}, {0x1a0, 0x1b8}};
        for (unsigned i = 0; i < sizeof R / sizeof *R; i++) memcpy(HP(p + R[i][0]), o + R[i][0], R[i][1] - R[i][0]);
    }
}
/* entry of f_08995948 (a prop was hit) and f_089929cc (a visible prop's always-on emitters): r4 is the prop */
void mclr_prop_fx(CPU *c) {
    u32 type = RD32(c->r[4] + 16);
    if (type < 0x08800000u || type >= 0x0a000000u) return;
    u32 part = RD32(type + 56);
    if (!part) return;
    int n = RD32(part + 168);
    if (n > 8) n = 8;
    for (int i = 0; i < n; i++) one(RD32(part + 132 + i * 4));
    one(RD32(part + 164));
}

/* ---- rain ----
   MC3's rain is splashes on the ground, plus the car's rainParticle. Its drop fields (m_emitSpeed, m_randVel, m_length) are parsed and read by nothing:
   the addresses appear only in its parser and constructor [verified: byte search of mc3.elf]. So its look is the splash ring, 255 slots (0x3347c0, 0x334510),
   against 100 inline in Remix's object (f_089238fc, f_089232b0). Same formula in both: quad size, height size x y scale, colour m_color.rgb, alpha the slot's
   [verified: 0x334590.. against f_089232b0]. MC3's values from its .mcrain and constructor 0x3350f0. A longer ring of our own takes the slots the game writes. */
/* Same art, but fx_splash's alpha peaks at 0.40 on the PSP against 0.91 on Xbox (233 of 255, its DXT5 end points) [verified: both files read]: slot alpha is scaled so the product is MC3's */
#define SPLASH_TEX (233.0f / 102.0f)
static const struct { u32 off; float v; } RAINV[] = {
    {0x40, 0.75f}, {0x44, 0.75f}, {0x48, 0.79f},                                                /* m_color rgb */
    {0x260c, 22.0f}, {0x32c4, 1.0f}, {0x34, 1.0f},                                              /* uniform across the emit radius, as MC3's square: radius 22, bias 1, exponent 1 */
    {0x30, 5.0f}, {0x5c, 15.0f}, {0x58, 100.0f},                                                /* forward offset, move forward, camera speed limit */
    {0x32c8, 20.0f}, {0x32cc, 0.04f}, {0x32d0, 0.84f}, {0x32d4, 0.35f}, {0x32dc, -0.225f * SPLASH_TEX}, {0x32d8, 0.155f * SPLASH_TEX}, {0x32e0, 0.5f},   /* splash rate, sizes, size rate, alpha rate, start alpha, y scale */
};
#define NRAIN (sizeof RAINV / sizeof *RAINV)
#define RING 255
static struct { u32 obj; u32 keep[NRAIN + 1]; int mode; } s_rain;
static struct { float pos[3], size, alpha; } s_ring[RING];
static int s_ring_at, s_ring_last, s_ring_used, s_gate;
static void rain_apply(u32 o) {
    int mode = g_ptx_rain;
    /* a new object, or one rebuilt at the same address with the file's values again */
    if (o != s_rain.obj || (s_rain.mode && RD32(o + RAINV[0].off) != *(const u32 *)&RAINV[0].v)) {
        s_rain.obj = o; s_rain.mode = 0;
        for (unsigned i = 0; i < NRAIN; i++) s_rain.keep[i] = RD32(o + RAINV[i].off);
        s_rain.keep[NRAIN] = RD32(o + 0x2608);
        s_ring_at = s_ring_used = 0; s_ring_last = RD32(o + 13028);
    }
    if (mode == s_rain.mode) return;
    for (unsigned i = 0; i < NRAIN; i++) { if (mode) wf(o + RAINV[i].off, RAINV[i].v); else WR32(o + RAINV[i].off, s_rain.keep[i]); }
    if (mode == 1) wf(o + 0x2608, 0); else WR32(o + 0x2608, s_rain.keep[NRAIN]);
    s_rain.mode = mode;
    s_ring_at = s_ring_used = 0; s_ring_last = RD32(o + 13028);
}
/* entry of f_08924994, the rain's update */
void mclr_rain_update(CPU *c) {
    if (!RD8(c->r[4] + 12)) return;
    rain_apply(c->r[4]);
    /* Splashes are a PSP cut: f_08936914 clears this byte on the PSP, and only the rain's draw and update read it [verified: every reader in gen/], so the slots stayed empty */
    if (s_rain.mode) { WR8(GP - 28759, 1); s_gate = 1; } else if (s_gate) { WR8(GP - 28759, 0); s_gate = 0; }
}
/* entry of f_089238fc, once a frame before it emits: take what it wrote last time and age the ring, by the game's own rule */
void mclr_rain_ring(CPU *c) {
    if (!s_rain.mode) return;
    u32 o = c->r[4];
    int now = RD32(o + 13028);
    if (now < 0 || now >= 100) return;
    float rate, dt, end, srate; memcpy(&rate, HP(o + 0x32dc), 4); memcpy(&dt, HP(GP - 23140), 4); memcpy(&end, HP(o + 0x32d0), 4); memcpy(&srate, HP(o + 0x32d4), 4);
    for (int i = s_ring_last; i != now; i = (i + 1) % 100) {
        memcpy(s_ring[s_ring_at].pos, HP(o + 9792 + i * 32), 12);
        memcpy(&s_ring[s_ring_at].size, HP(o + 9808 + i * 32), 4);
        memcpy(&s_ring[s_ring_at].alpha, HP(o + 9812 + i * 32), 4);
        s_ring_at = (s_ring_at + 1) % RING;
        if (s_ring_used < RING) s_ring_used++;
    }
    s_ring_last = now;
    float lerp = 1.0f - powf(1.0f - srate, dt * 30.0f);    /* a per-update rate in both games; here per 1/30 s, so 120 Hz races grow as slowly [guess: MC3 steps at 30, the splash rate's own factor] */
    for (int i = 0; i < s_ring_used; i++) {
        float a = s_ring[i].alpha + rate * dt;
        s_ring[i].alpha = a < 0 ? 0 : a > 1 ? 1 : a;
        s_ring[i].size += (end - s_ring[i].size) * lerp;
    }
}
/* entry of f_089232b0, the splash draw: the same calls for the longer ring. 0x00010000 is the same scratch space the game fills. f_08ab9830 gives a whole batch the
   size and colour of its first slot [verified: reads them once, before its loop], where MC3 sets them per quad, so the ring is drawn oldest first in batches of near equal age. */
#define RAIN_BATCH 16
int mclr_rain_draw(CPU *c) {
    if (!s_rain.mode) return 0;
    u32 o = c->r[4];
    c->r[4] = 0; c->r[5] = 0x80; guest_fn(0x08abb01c)(c);
    if (RD8(o + 80)) { c->r[4] = RD32(o + 9788); guest_fn(0x08aba7a8)(c); }
    float rgb[3], ys; memcpy(rgb, HP(o + 64), 12); memcpy(&ys, HP(o + 13024), 4);
    u32 col = 0;
    for (int k = 0; k < 3; k++) { int b = (int)(rgb[k] * 255.0f); col |= (u32)(b < 0 ? 0 : b > 255 ? 255 : b) << (k * 8); }
    guest_fn(0x08ab8f00)(c);
    int at = (s_ring_at - s_ring_used + RING) % RING;
    for (int left = s_ring_used; left > 0; ) {
        int n = left < RAIN_BATCH ? left : RAIN_BATCH;
        u32 v = 0x00010000u;
        for (int j = 0; j < n; j++, v += 24, at = (at + 1) % RING) {
            float size = s_ring[at].size, h = size * ys; int a = (int)(s_ring[at].alpha * 255.0f);
            wf(v, s_ring[at].pos[0]); wf(v + 4, s_ring[at].pos[1] + h); wf(v + 8, s_ring[at].pos[2]); wf(v + 12, size); wf(v + 16, h);
            WR32(v + 20, col | (u32)(a < 0 ? 0 : a > 255 ? 255 : a) << 24);
        }
        c->r[4] = 0; c->r[5] = 0x00010000u; c->r[6] = n; guest_fn(0x08ab9830)(c);
        left -= n;
    }
    guest_fn(0x08ab8fb4)(c);
    c->r[4] = o;
    return 1;
}

