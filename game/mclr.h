/* Midnight Club: L.A. Remix's own declarations: what mclr-native 9d73e4c had added to the shared runtime/cpu.h and runtime/vk.h,
   moved here unchanged (the guest hooks' prototypes are also in config/patches.py HOOKS, for the generated code). */
#pragma once
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "cpu.h"
#include "vk.h"
#include "vk_game.h"
/* (was: cpu.h) */
void mclr_prop_fx(CPU *c); void mclr_rain_update(CPU *c); void mclr_rain_ring(CPU *c); int mclr_rain_draw(CPU *c);
void mclr_options_row(CPU *c);
void mclr_prop_cull(CPU *c);
int mclr_test_weather(CPU *c); void mclr_par_probe(CPU *c); void mclr_bloom_name(CPU *c); int mclr_bloom(CPU *c);
void mclr_city_more(CPU *c);
int mclr_vpool_alloc(CPU *c); int mclr_vpool_free(CPU *c); void mclr_vcache_more(CPU *c); void mclr_vcache_note(int k); void mclr_vcache_tick(CPU *c); void mclr_vcache_limit(CPU *c);
void mclr_new_in(CPU *c); void mclr_new_out(CPU *c); void mclr_new_free(CPU *c);
void citylight_tick(CPU *c); void mclr_cl_geom(CPU *c); void mclr_cl_pass(CPU *c); void mclr_cl_walk(CPU *c); void mclr_cl_inst(CPU *c); void mclr_test_city(CPU *c);
void mclr_traffic_l(CPU *c);
void mclr_traffic_alpha(CPU *c);
void mclr_glow_store(CPU *c);
struct FadeCar { float pos[3], hide; };
extern struct FadeCar g_fade_cars[64];
extern int g_fade_n;
void mclr_list_grow(CPU *c);
void mclr_menu_quit_row(CPU *c);
void mclr_pause_quit_row(CPU *c);
int mclr_pause_action(CPU *c);
void mclr_cam_orbit(CPU *c);
int mclr_env_pass(CPU *c); int mclr_city_count(CPU *c);
int mclr_city_entry(CPU *c);
void mclr_glow_size(CPU *c);
void mclr_cone_note(CPU *c);
void mclr_glow_count(CPU *c);
void mclr_prop_count(CPU *c);
void mclr_glow_far(CPU *c);
int mclr_options_action(CPU *c);
/* (was: vk.h) */
void vk_glow(const float *levels, const float (*taps)[2], int n);
void vk_glow_over(void);
void glow_run(void);
extern VkTexRef *g_detail_tex;
extern float g_sun[12]; extern int g_sun_on, g_fx_sun;
void vk_scene_note(const float *world, const float *view, const float *proj, const float *vps, const float *vpc, const float *rt, const float *fogc, const GeVert *v, int nv, int is_env);
enum { ENV2_FB = 0x04340000 };
extern float g_env2_view[16], g_env2_rel[3], g_env2_a, g_env2_b; extern int g_env2_w, g_env2_rel_ok;
int vk_env2_begin(void);
void vk_env2_end(void);
VkTexRef *vk_env_swap(VkTexRef *t, u32 addr, const float *view, const float *pos0, const float *pos1);
void vk_scene_pass(const float *mist, int nmist);
extern int g_fx_mc3glow;   /* "Light glows: MC3's" (glow.c glowtune_update, two fade patches in config/patches.py) */
extern int g_fx_env, g_fx_mirror, g_fx_lamps, g_fx_mist, g_fx_flash, g_fx_shadow, g_fx_aa, g_fx_ao;
void vk_shadow_note(const float *world, const GeVert *v, int nv);
extern float g_fx_night, g_fx_rain, g_fx_dawn, g_fx_flash_level, g_fx_bolt_x, g_fx_bolt_seed;
int vk_scene_camera(float *out);
void vk_scene_time_glow(void);
/* the road detail texture is ge.frag's binding 2 (vk_game.h) */
#define g_detail_tex g_vk_tex2
