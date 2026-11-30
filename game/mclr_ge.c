/* Midnight Club: L.A. Remix's GE-side renderer additions, moved unchanged from mclr-native 9d73e4c's runtime/ge.c into the
   toolkit's hooks (AntStation v0.5.0, game.h): the Xbox prompts on its own icons, the sea, soft focus, far haze, second city draw,
   road detail, haze, traffic fade, city lights, car shadow, the scene note, its display list markers, MC3's speed blur and the
   per-list camera/car state for the GE's own thread. Each block keeps its original comment; "was:" names where it sat in ge.c. */
#define _GNU_SOURCE
#include "kernel.h"
#include "vk.h"
#include "ge_game.h"
#include "mclr.h"
#include "dbg.h"
#include <stdlib.h>
#include <string.h>
#define GUEST_GP 0x08c30eb0u
extern u64 g_ge_frame;
extern int g_world_sharp;
static inline void col3(float *o, u32 d, float a) { o[0] = (d & 255) / 255.f; o[1] = ((d >> 8) & 255) / 255.f; o[2] = ((d >> 16) & 255) / 255.f; o[3] = a; }

/* ---- the Xbox prompts (was: xbox_glyphs, called after decoding a texture) */
extern int g_xbox_layout;
void game_texture(u64 hs, u32 *t, int w, int h, int f) {
    if (!g_xbox_prompts) return;
    int tw = w * f;
    if (hs == 0x77d5c2c118b1443cull && w == 32) paint_button(t, tw, 1, 1, 30, 30, "A", XB_GREEN, f);
    else if (hs == 0xbfbbf1820682ca88ull && w == 32) paint_button(t, tw, 1, 1, 30, 30, "B", XB_RED, f);
    /* the GPS and mission log screens' prompt bar [verified: seen on screen, shapes as these sizes] */
    else if (hs == 0x65ec72eca2215b35ull && w == 32) paint_button(t, tw, 1, 1, 30, 30, "X", XB_BLUE, f);
    else if (hs == 0xa7339a90c83d0ab6ull && w == 32) paint_button(t, tw, 1, 1, 30, 30, "Y", XB_YELLOW, f);
    else if (hs == 0x812f10a0813d43b2ull && w == 32) paint_bar(t, tw, 1, 7, 30, 18, "BACK", f);
    else if (hs == 0x96c8401dd711a48full && w == 128) {
        /* a small font's icons [verified: bounding boxes measured on a dump of this page] */
        paint_button(t, tw, 64, 67, 25, 25, "A", XB_GREEN, f);
        paint_button(t, tw, 61, 97, 25, 25, "X", XB_BLUE, f);
        paint_button(t, tw, 87, 97, 25, 25, "B", XB_RED, f);
        paint_bar(t, tw, 1, 97, 58, 26, g_xbox_layout ? "LT" : "LB", f);
    } else if (hs == 0x8c17e7ad72367ca7ull && w == 128) {
        /* the Controls font's icons [verified: bounding boxes measured on a dump of this page] */
        paint_button(t, tw, 39, 58, 15, 15, "A", XB_GREEN, f);
        paint_button(t, tw, 101, 58, 15, 15, "X", XB_BLUE, f);
        paint_button(t, tw, 1, 76, 15, 15, "B", XB_RED, f);
        paint_button(t, tw, 79, 94, 15, 15, g_xbox_layout ? "L3" : "Y", g_xbox_layout ? 0xffffffu : XB_YELLOW, f);
        paint_bar(t, tw, 56, 58, 24, 15, g_xbox_layout ? "LT" : "LB", f);
        paint_bar(t, tw, 86, 39, 36, 16, "BACK", f);
    } else if (hs == 0x80e387dc9ebb0513ull && w == 128) {
        /* the popups' font [verified: bounding boxes measured on a dump of this page] */
        paint_button(t, tw, 39, 93, 15, 15, "A", XB_GREEN, f);
        paint_button(t, tw, 103, 93, 15, 15, "X", XB_BLUE, f);
        paint_button(t, tw, 1, 111, 15, 15, "B", XB_RED, f);
        paint_bar(t, tw, 56, 93, 24, 15, g_xbox_layout ? "LT" : "LB", f);
        paint_bar(t, tw, 71, 75, 36, 16, "BACK", f);
    } else if (hs == 0x84283fd39d9db44cull && w == 32) paint_bar(t, tw, 1, 7, 30, 18, g_xbox_layout ? "LT" : "LB", f);
    else if (hs == 0x1a716524cb38cc6cull && w == 32) paint_bar(t, tw, 1, 7, 30, 18, g_xbox_layout ? "RT" : "RB", f);
    else if (hs == 0x5acd055abc56dfe9ull && w == 128) paint_bar(t, tw, 1, 77, 24, 15, g_xbox_layout ? "RT" : "RB", f);
}

/* ---- state (was: statics before bind_texture) */
static u32 sea_tex[2];
static int g_cl_in_lights;
static struct FadeCar g_fade_now[64]; static int g_fade_now_n;
static int g_env2, env2_drew;       /* inside the second city draw: 1 drawing, 2 skipping (see disp.c mclr_env_pass) */
static int env2_n; static u64 env2_sum, env2_frames;
static void vk_env2_end_if(void) {
    if (env2_drew) { vk_env2_end(); env2_sum += env2_n; if (++env2_frames % 600 == 0 && g_dbg) { LOG("env2: %.0f draws a frame", env2_sum / 600.0); env2_sum = 0; } }
    env2_drew = 0; env2_n = 0;
}
static float r_cam[3], r_car[3], r_mph, r_nitro; static u64 r_vb;     /* what the game thread had set when this list was handed over */
void ge_cam_pos(float *out) { memcpy(out, r_cam, 12); }      /* the game camera's world position for the list being drawn */
int g_soft_focus_off = 1;
extern int g_motion_blur;
static u32 shadow_tex;
/* (was: in bind_texture, after decoding) */
void game_texture_at(u64 hs, u32 addr) {
    if (hs == 0x44605bcd51ec544eull) shadow_tex = addr; else if (shadow_tex == addr) shadow_tex = 0;   /* vp_shadow [verified: dump] */
    if (hs == 0xa30097808ec8d1f4ull) sea_tex[0] = addr; else if (sea_tex[0] == addr) sea_tex[0] = 0;
    if (hs == 0xf11d08c7fb0cc792ull) sea_tex[1] = addr; else if (sea_tex[1] == addr) sea_tex[1] = 0;
}

/* ---- draws (was: in draw(), before the merge check) */
int game_ge_draw_begin(GeDraw *g) {
    const u32 *R = g->reg; const float *m_world = g->world, *m_view = g->view, *m_proj = g->proj;
    int through = g->through, clear = g->clear, total_v = g->nv; GeVert *g_v = g->v;
    u32 prim = g->prim, count = g->count, vt = g->vt, fb = g->fb, dbg_vstart = g->vstart, dbg_istart = g->istart;
#define tex_addr(l) g->tex0
    if (g_env2) {               /* the second city draw: its own target, and only the world */
        if (g_env2 == 2 || through || clear) return 0;
        fb = g->fb = ENV2_FB; g->stride = 512; g->fmt = 3; g->nw = g->nh = g_env2_w; g->sx2 = g->sy2 = g_env2_w - 1;
        env2_n++;
    }
    /* Nothing changed since the last draw and the same kind of primitive: its state and texture still
       hold, and the back end may merge the two. */
    /* The sea's pieces are a seabed under translucent water, rising to a rim about 22 m above sea level some 650 m offshore [verified: heights logged
       at the beach]. The original's 350 m far plane never showed the rim; any further and it stands up as a wall, so it's held under the water. */
    int is_sea = 0;
    if (!through && (R[0x1e] & 1) && !(R[0x21] & 1)) { u32 ta = tex_addr(0); is_sea = ta == sea_tex[0] || ta == sea_tex[1]; }
    { extern float g_draw_far; if (is_sea && g_draw_far > 350.f && m_world[4] > 1.f) {
        float lim = (-1.f - r_cam[1] - m_world[10]) / m_world[4];
        for (int i = 0; i < total_v; i++) if (g_v[i].y > lim) g_v[i].y = lim;
    } }
    if (!g_world_sharp) is_sea = 0;      /* the seabed's patches of baked colour show through the water, so they share one under this option */
    if (is_sea) {
        static double acc[3], cur[3]; static u32 cnt; static u64 frame;
        if (frame != g_ge_frame) {
            frame = g_ge_frame;
            if (cnt) for (int k = 0; k < 3; k++) { double av = acc[k] / cnt; cur[k] = cur[k] ? cur[k] + (av - cur[k]) * 0.05 : av; acc[k] = 0; }
            cnt = 0;
        }
        u32 rep = (u32)cur[0] | (u32)cur[1] << 8 | (u32)cur[2] << 16;
        for (int i = 0; i < total_v; i++) {
            u32 col = g_v[i].color;
            for (int k = 0; k < 3; k++) acc[k] += col >> (k * 8) & 255;
            cnt++;
            if (cur[0]) g_v[i].color = (col & 0xff000000u) | rep;
        }
    }
    if (g_dbg && !through && !g_env2) {
        float h = 0;
        for (int i = 0; i < g_fade_now_n; i++) {
            float dx = m_world[9] + r_cam[0] - g_fade_now[i].pos[0], dy = m_world[10] + r_cam[1] - g_fade_now[i].pos[1], dz = m_world[11] + r_cam[2] - g_fade_now[i].pos[2];
            if (dx * dx + dy * dy + dz * dz < 16.f) { h = g_fade_now[i].hide; break; }
        }
        dbg_draw(&(struct DbgDraw){prim, count, (u32)total_v, vt, fb, (R[0x1e] & 1) ? tex_addr(0) : 0, dbg_vstart, dbg_istart, m_world, m_view, m_proj, r_cam, r_car, g_v, r_vb,
            (R[0x23] & 1) | (R[0xe7] & 1) << 1 | (R[0xde] & 7) << 2 | (R[0x1d] & 1) << 5 | (R[0x9b] & 1) << 6 | (R[0x21] & 1) << 7 | (R[0x22] & 1) << 8 | (R[0xc0] & 3) << 9 | (R[0x17] & 1) << 11 | (R[0x1e] & 1) << 12 | (R[0x24] & 1) << 13 | (R[0xe8] & 0xffffff ? 1 : 0) << 14 | (R[0x58] & 255) << 16 | (R[0x5d] & 255) << 24, h, 0});
    }
    (void)prim; (void)count; (void)vt; (void)m_view; (void)m_proj; (void)dbg_vstart; (void)dbg_istart; (void)fb;
    return 1;
#undef tex_addr
}
/* (was: in draw(), after bind_texture, and the far haze after the sampler) */
int game_ge_draw_texture(GeDraw *g) {
    const u32 *R = g->reg; int through = g->through, total_v = g->nv; GeVert *g_v = g->v;
    u32 prim = g->prim, vt = g->vt, fb = g->fb; int use_tex = g->use_tex;
#define tex_addr(l) g->tex0
        /* The game's picture is lit by adding a shrunken, blurred copy of itself over it, at about 1.2x in all (three layers, fixed strength,
           colour doubled): more than half the light on screen comes from it, which is the blur of the original [verified: frames with the
           layers on, off and swapped]. The same layers can add the sharp frame instead: same brightness, no blur. Only the layers, which are
           rectangles of vertex type 0x800102: rain drops on the screen sample the same copy, and stay on it [verified: draw dump, rainy frame]. */
        if (g_soft_focus_off && through && prim == 6 && vt == 0x800102 && fb == 0x04088000 && (tex_addr(0) & 0xffffff) == 0x156000 && !(R[0x23] & 1)) {
            static u64 frame; static VkTexRef *src; static float um[2];
            if (frame != g_ge_frame) { frame = g_ge_frame; src = vk_rt_texture(0x04088000, 480, 272, um); }
            if (src) {
                g->tex = src; g->tex_w = 480; g->tex_h = 272; g->uvmul[0] = um[0]; g->uvmul[1] = um[1];
                for (int i = 0; i < total_v; i++) { g_v[i].u = g_v[i].x; g_v[i].v = g_v[i].y; }
            }
        }
    /* The far haze: a mask made from the depth buffer (the VRAM mirror at 0x04710000, through a CLUT that is white but for z < 17)
       is laid over pixels with z <= 135. Depth isn't readable here, so the mask would come out black and hide the city past
       about 200 m behind a flat band. The true mask is all but clear, so these two draws are left out [verified: CLUT dump,
       z arithmetic, and the title scene showing the whole city without them]. */
    if (through && fb == 0x04088000 && use_tex && ((tex_addr(0) & 0xffffff) == 0x156000 || (tex_addr(0) & 0xffffff) == 0x15e000) && (R[0x23] & 1)) return 0;
    return 1;
#undef tex_addr
}
/* (was: in draw(), the uniforms and state: env2's camera after the viewport, road detail with the flags, the haze after the fog,
   the fade after the alpha test, env2's scissor; then city lights, the car shadow and the scene note just before vk_draw) */
int game_ge_draw(GeDraw *g, GeUBO *u, DrawState *d) {
    const u32 *R = g->reg; const float *m_world = g->world;
    int through = g->through, clear = g->clear, total_v = g->nv, use_tex = g->use_tex; GeVert *g_v = g->v; VkTexRef *tex = g->tex; u32 fb = g->fb;
#define tex_addr(l) g->tex0
    if (!g_vk_samp2) {
        /* as MC3's city_road: filtered, mip levels, anisotropic 4 (was: vk.c, the detail sampler for ge.frag's binding 2) */
        VkSamplerCreateInfo ci = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR, .mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
            .addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT, .addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT, .addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT, .maxLod = 16.0f,
            .anisotropyEnable = vkg_aniso_ok(), .maxAnisotropy = 4.0f};
        VKC(vkCreateSampler(vkg_device(), &ci, NULL, &g_vk_samp2));
    }
    if (g_env2) {
        float hw = g_env2_w * 0.5f;
        memcpy(u->view, g_env2_view, 64);
        memset(u->proj, 0, sizeof u->proj); u->proj[0] = u->proj[5] = 0.36397f; u->proj[11] = -1;
        u->vp_scale[0] = hw; u->vp_scale[1] = -hw; u->vp_center[0] = u->vp_center[1] = hw;
        u->vp_scale[3] = g_env2_a; u->vp_center[3] = g_env2_b;
        u->rt[0] = u->rt[1] = (float)g_env2_w; u->rt[2] = u->rt[3] = 0;
    }
    { extern int g_fx_detail, mclr_road_is(u32); extern void glow_detail_ready(void);
      if (g_fx_detail && tex && !through && !clear && mclr_road_is((R[0xb0] & 0xffffff) | ((R[0xb1] & 0xff0000) << 8))) { glow_detail_ready(); u->flags[0] |= 4096; } }
    { extern float g_draw_far, g_fog_floor; extern int g_fx_fog; if (!g_fx_fog && g_draw_far != 350.f && u->fog[1] != 0) { float k = g_draw_far / 350.f; u->fog[0] *= k; u->fog[1] /= k; } u->fog[2] = g_fx_fog ? g_fog_floor : 0.f; }
    for (int i = 0; i < g_fade_now_n; i++) {
        float dx = m_world[9] + r_cam[0] - g_fade_now[i].pos[0], dy = m_world[10] + r_cam[1] - g_fade_now[i].pos[1], dz = m_world[11] + r_cam[2] - g_fade_now[i].pos[2];
        if (dx * dx + dy * dy + dz * dz < 16.f) { u->game[0] = g_fade_now[i].hide; break; }
    }
    if (u->game[0] > 0) d->key.kill = 1;
    if (g_env2) { d->sc_x1 = d->sc_y1 = 0; }
    if (g_cl_in_lights && !through && !clear) {   /* MC3's lights mirrored in the street: added to what's there, unfogged, whatever the depth (citylight.c) */
        extern float g_cl_tint[3];
        d->key.blend = 1; d->key.src = VK_BLEND_FACTOR_SRC_ALPHA; d->key.dst = VK_BLEND_FACTOR_ONE; d->key.eq = VK_BLEND_OP_ADD; d->zwrite = 0; d->ztest = 0; d->cull = 0; d->stest = 0;
        u->ref[2] = -1; d->key.kill = u->game[0] > 0;
        col3(u->fogc, 0, 1);
        u->fixa[0] = g_cl_tint[0]; u->fixa[1] = g_cl_tint[1]; u->fixa[2] = g_cl_tint[2];
    }
    if (g_fx_shadow && !through && !clear && !g_env2 && use_tex && shadow_tex && tex_addr(0) == shadow_tex) {
        vk_shadow_note(u->world, g_v, total_v);      /* (the toolkit marks the state dirty and merges nothing with a dropped draw) */
        return 0;
    }
    if (!through && !clear && fb == 0x04088000) {
        int env = tex && u->flags[1] == 2 && (tex_addr(0) & 0x1f000000) != 0x04000000;
        if (env) tex = vk_env_swap(tex, tex_addr(0), u->view, u->l[u->ls[0]].pos, u->l[u->ls[3]].pos);
        vk_scene_note(u->world, u->view, u->proj, u->vp_scale, u->vp_center, u->rt, u->fogc, g_v, total_v, env);
    }
    g->tex = tex;
    return 1;
#undef tex_addr
}

/* ---- the display list's markers (was: run_list, command 0x00) */
static void speed_blur(void);
int game_ge_marker(u32 data) {
    if (data == 0x4d4335 || data == 0x4d4336) { if (data == 0x4d4336) { g_env2 = 0; vk_env2_end_if(); } else { env2_drew = vk_env2_begin(); g_env2 = env2_drew ? 1 : 2; } return 1; }
    if ((data | 1) == 0xc17e01) { g_cl_in_lights = data & 1; return 1; }
    if (data == 0x4d4333) { g_fade_now_n = 0; glow_run(); { u32 tm = RD32(0x08c29da0); if (g_motion_blur && tm >= 0x08800000 && tm < 0x0a000000 && RD32(tm + 68) == 1) speed_blur(); } { extern void vk_scene_frame_end(void); vk_scene_frame_end(); } return 1; } else if (data == 0x4d4334) { vk_glow_over(); return 1; }
    return 0;   /* markers from mclr_bloom */
}

/* Speed blur, as Midnight Club 3's (MC3-UPGRADE.md, work/mc3/spec_blurmask.md): stretched copies of the finished 3D frame, more of
   them showing and further out as the car goes faster, masked so the far city and sky stay sharp. Runs before the first HUD draw. */
int g_motion_blur = 1;
float g_car_mph, g_nitro_a, g_nitro_b, g_hibeam; int g_cam_pov;           /* the car's boost state: car_boost in disp.c */
static void speed_blur(void) {
    /* The car's own speed: the HUD's float stays stale when that HUD isn't showing (197 at rest was seen) */
    float mph = r_mph;
    /* MC3's mcSenseOfSpeed: strength from 20 mph to 140; normal scale .03, alpha .209; nitro scale .09 and alpha .8625 by an envelope */
    float s = (mph - 20.f) / 120.f; s = s < 0 ? 0 : s > 1 ? 1 : s;
    float scale = 0.03f, alpha = 0.209f, env = (r_nitro - 5.f) / 10.f;     /* the game's overlay acts on this boost value above 5 (f_0892c0e0); /10 is a guess */
    { const char *nt = getenv("MCLR_NITRO_TEST"); if (nt) env = atof(nt); }
    if (env > 0.01f) { env = env > 1 ? 1 : env; if (env > s) s = env; scale = 0.03f + (0.09f - 0.03f) * env; alpha = 0.209f + (0.8625f - 0.209f) * env; }
    float k = g_motion_blur * 0.5f;       /* the setting: medium is MC3's own numbers */
    scale *= k > 1 ? 1 : k;
    if (alpha * s * k < 0.001f || RD8(RD32(GUEST_GP - 0x7110) + 9)) return;
    /* MC3's pass (work/mc3/spec_blurmask.md), in the scene passes: its depth mask when driving, its screen diamond in nitro. Each of the
       five iterations draws a copy pushed in and one pushed out; MC3 skips an iteration under 0.01. Tint 0.596, with MC3's x2 */
    float al[10];
    for (int i = 0; i < 10; i++) { float a0 = (1 - (i / 2) / 6.f) * alpha * s * 2 * k; al[i] = a0 < 0.01f ? 0 : a0 > 1 ? 1 : a0; }
    extern void vk_speed_blur(const float *alpha, float scale, int diamond, float cx, float cy, float tint);
    vk_speed_blur(al, scale, env > 0.01f, 240.f / 480, 130.f / 272, 0.596f);
}

/* ---- the GE's own thread: per-list camera, car and fade state (was: GeOp's fields, op_snap / op_apply); slot 16 is a list run on
   the game's own thread */
typedef struct { u64 vb; float cam[3], car[3], mph, nitro; int nfade; struct FadeCar fade[64]; } GeOp;
static GeOp ops[17];
void game_ge_snap(int slot) {
    GeOp *o = &ops[slot];
    extern float g_cam_pos[3];
    memcpy(o->cam, g_cam_pos, sizeof o->cam); if (g_dbg) { memcpy(o->car, dbg_car_pos(), sizeof o->car); o->vb = g_vblanks; } o->mph = g_car_mph; o->nitro = g_nitro_a;
    o->nfade = g_fade_n; memcpy(o->fade, g_fade_cars, g_fade_n * sizeof *o->fade); g_fade_n = 0;
}
void game_ge_apply(int slot) {
    const GeOp *o = &ops[slot];
    memcpy(r_cam, o->cam, sizeof r_cam); memcpy(r_car, o->car, sizeof r_car); r_vb = o->vb; r_mph = o->mph; r_nitro = o->nitro;
    if (o->nfade) { memcpy(g_fade_now, o->fade, o->nfade * sizeof *g_fade_now); g_fade_now_n = o->nfade; }
}
