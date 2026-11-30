/* (AntStation v0.5.0: mclr-native 9d73e4c runtime/settings.c, moved unchanged: its own PC Settings page replaces the toolkit's (the
   four weak settings_* functions, game.h), and its Back menu on the main menu is game_buttons, at the end.) */
/* Port settings: a row in the game's Options menu opens this page. Saved beside the game's saves. */
#define _GNU_SOURCE
#include "kernel.h"
#include "ui.h"
#include "vk.h"
#include <stdlib.h>
#include <unistd.h>
#define OPT_ROW_ID 0x7e              /* a screen number the game doesn't use [verified: the switch ends below] */
extern float g_draw_far;
extern int g_soft_focus_off;
extern int g_glow, g_fx_light, g_fx_fog, g_fx_sun, g_fx_detail, g_ptx_props, g_ptx_rain;
extern int g_headless, g_scale, g_pad_triggers, g_xbox_prompts, g_ui_sharp, g_race_hz, g_xbox_layout, g_world_sharp, g_motion_blur;
void ge_textures_changed(void);
extern int g_city_light, g_city_flares;
static int s_clight, s_cflare;
static int s_thread = 1, s_focus = 1, s_scale = 0 /* match the screen */, s_aniso = 2, s_full, s_trig = 1, s_xbox = 1, s_sharp = 1, s_rate = 1, s_far = 2, s_layout = 1, s_wsharp = 1, s_blur = 2, s_glow, s_env, s_mirror, s_lamps, s_mist, s_flash, s_shadow, s_aa, s_ao, s_light, s_fog, s_sun, s_detail, s_props, s_rain, s_mc3glow;
static char s_path[600];
static const int ANISO[5] = {1, 2, 4, 8, 16};
static const float FARS[4] = {350, 700, 1500, 3000};
static const int RATES[2] = {60, 120};   /* faster changes the car physics: see vblank_period */
static void apply(void) {
    { extern void ge_sync(void); ge_sync(); }
    { int ui = s_scale ? s_scale : 6; if (g_scale != ui) { g_scale = ui; ge_textures_changed(); } }
    vk_set_native(!s_scale);
    if (s_scale) vk_set_scale(s_scale);
    vk_set_aniso(ANISO[s_aniso]);
    vk_set_fullscreen(s_full);
    g_pad_triggers = s_trig;
    if (g_xbox_layout != s_layout) { g_xbox_layout = s_layout; ge_textures_changed(); }
    g_race_hz = RATES[s_rate];
    g_soft_focus_off = s_focus;
    g_motion_blur = s_blur;
    g_draw_far = FARS[s_far];
    g_city_light = s_clight; g_city_flares = s_cflare;
    g_glow = s_glow; g_fx_env = s_env; g_fx_mirror = s_mirror; g_fx_lamps = s_lamps; g_fx_mist = s_mist; g_fx_flash = s_flash; g_fx_shadow = s_shadow; g_fx_aa = s_aa; g_fx_ao = s_ao; g_fx_light = s_light; g_fx_fog = s_fog; g_fx_sun = s_sun; g_fx_detail = s_detail; g_ptx_props = s_props; g_ptx_rain = s_rain; { extern int g_fx_mc3glow; g_fx_mc3glow = s_mc3glow; } { extern int g_ge_thread; g_ge_thread = s_thread; }
    if (g_xbox_prompts != s_xbox) { g_xbox_prompts = s_xbox; ge_textures_changed(); }
    if (g_world_sharp != s_wsharp) { g_world_sharp = s_wsharp; ge_textures_changed(); }
    if (g_ui_sharp != s_sharp) { g_ui_sharp = s_sharp; ge_textures_changed(); }
}
void settings_load(const char *dir, int scale_override) {
    snprintf(s_path, sizeof s_path, "%s/settings.ini", dir);
    FILE *f = fopen(s_path, "r");
    if (f) {
        char l[128]; int v;
        while (fgets(l, sizeof l, f)) {
            if (sscanf(l, "sharpscene=%d", &v) == 1) s_focus = !!v;
            if (sscanf(l, "resolution=%d", &v) == 1 && v >= 0 && v <= 6) s_scale = v;
            if (sscanf(l, "aniso=%d", &v) == 1 && v >= 0 && v <= 4) s_aniso = v;
            if (sscanf(l, "fullscreen=%d", &v) == 1) s_full = !!v;
            if (sscanf(l, "triggers=%d", &v) == 1) s_trig = !!v;
            if (sscanf(l, "prompts=%d", &v) == 1) s_xbox = !!v;
            if (sscanf(l, "sharpmenus=%d", &v) == 1) s_sharp = !!v;
            if (sscanf(l, "motionblur=%d", &v) == 1 && v >= 0 && v <= 4) s_blur = v;
            if (sscanf(l, "sharpworld=%d", &v) == 1) s_wsharp = !!v;
            if (sscanf(l, "xboxlayout=%d", &v) == 1) s_layout = !!v;
            if (sscanf(l, "drawfar=%d", &v) == 1 && v >= 0 && v <= 3) s_far = v;
            if (sscanf(l, "glow=%d", &v) == 1) s_glow = !!v;
            if (sscanf(l, "carreflect=%d", &v) == 1) s_env = v < 0 ? 0 : v > 2 ? 2 : v;
            if (sscanf(l, "roadreflect=%d", &v) == 1) s_mirror = !!v;
            if (sscanf(l, "headlights=%d", &v) == 1) s_lamps = v < 0 ? 0 : v > 2 ? 2 : v;
            if (sscanf(l, "mist=%d", &v) == 1) s_mist = !!v;
            if (sscanf(l, "lightning=%d", &v) == 1) s_flash = !!v;
            if (sscanf(l, "carshadow=%d", &v) == 1) s_shadow = !!v;
            if (sscanf(l, "antialias=%d", &v) == 1) s_aa = !!v;
            if (sscanf(l, "occlusion=%d", &v) == 1) s_ao = !!v;
            if (sscanf(l, "mc3light=%d", &v) == 1) s_light = !!v;
            if (sscanf(l, "mc3glow=%d", &v) == 1) s_mc3glow = !!v;
            if (sscanf(l, "citylight=%d", &v) == 1) s_clight = !!v;
            if (sscanf(l, "citylights=%d", &v) == 1) s_cflare = !!v;
            if (sscanf(l, "gethread=%d", &v) == 1) s_thread = !!v;
            if (sscanf(l, "haze=%d", &v) == 1 && v >= 0 && v <= 2) s_fog = v;
            if (sscanf(l, "sunglow=%d", &v) == 1) s_sun = !!v;
            if (sscanf(l, "roaddetail=%d", &v) == 1) s_detail = !!v;
            if (sscanf(l, "propfx=%d", &v) == 1) s_props = !!v;
            if (sscanf(l, "rainfx=%d", &v) == 1 && v >= 0 && v <= 2) s_rain = v;
            if (sscanf(l, "racerate=%d", &v) == 1 && v >= 0 && v <= 1) s_rate = v;
        }
        fclose(f);
    }
    if (scale_override) s_scale = scale_override;
    g_scale = s_scale ? s_scale : 6;
    vk_set_native(!s_scale);
}
void settings_apply_start(void) { apply(); }
static void store(void) {
    FILE *f = fopen(s_path, "w");
    if (!f) return;
    fprintf(f, "citylight=%d\ncitylights=%d\n", s_clight, s_cflare);
    fprintf(f, "sharpscene=%d\nresolution=%d\naniso=%d\nfullscreen=%d\ntriggers=%d\nprompts=%d\nsharpmenus=%d\nracerate=%d\ndrawfar=%d\nxboxlayout=%d\nsharpworld=%d\nmotionblur=%d\nglow=%d\ncarreflect=%d\nroadreflect=%d\nheadlights=%d\nmist=%d\nlightning=%d\ncarshadow=%d\nantialias=%d\nocclusion=%d\nmc3light=%d\ngethread=%d\npropfx=%d\nrainfx=%d\nhaze=%d\nsunglow=%d\nroaddetail=%d\nmc3glow=%d\n", s_focus, s_scale, s_aniso, s_full, s_trig, s_xbox, s_sharp, s_rate, s_far, s_layout, s_wsharp, s_blur, s_glow, s_env, s_mirror, s_lamps, s_mist, s_flash, s_shadow, s_aa, s_ao, s_light, s_thread, s_props, s_rain, s_fog, s_sun, s_detail, s_mc3glow);
    fclose(f);
}
enum { R_FOCUS, R_SCALE, R_ANISO, R_FULL, R_TRIG, R_RATE, R_FAR, R_PROMPTS, R_SHARP, R_WORLD, R_BLUR, R_GLOW, R_ENV, R_MIRROR, R_LAMPS, R_MIST, R_FLASH, R_SHADOW, R_AA, R_AO, R_LIGHT, R_MC3GLOW, R_CLIGHT, R_CFLARE, R_THREAD, R_FOG, R_SUN, R_DETAIL, R_PROPS, R_RAIN, R_N };
int settings_rows(char rows[][128]) {
    snprintf(rows[R_FOCUS], 128, "Picture: %s", s_focus ? "sharp" : "soft focus, the original");
    if (s_scale) snprintf(rows[R_SCALE], 128, "Resolution: %dx PSP (%dx%d)%s", s_scale, 480 * s_scale, 272 * s_scale, s_scale == 1 ? ", the original" : "");
    else snprintf(rows[R_SCALE], 128, "Resolution: match the screen (%dx%d)", vk_render_w(), vk_render_h());
    if (s_aniso) snprintf(rows[R_ANISO], 128, "Anisotropic filtering: %dx", ANISO[s_aniso]);
    else snprintf(rows[R_ANISO], 128, "Anisotropic filtering: off, the original");
    snprintf(rows[R_RATE], 128, "Frame rate in races: %s", s_rate ? "120" : "60, the original");
    { static const char *const fn[4] = {"350 m, the original", "700 m", "1500 m", "3000 m"}; snprintf(rows[R_FAR], 128, "Draw distance: %s", fn[s_far]); }
    snprintf(rows[R_FULL], 128, "Fullscreen: %s", s_full ? "on" : "off");
    if (s_layout) snprintf(rows[R_TRIG], 128, "Controls: Xbox, RT gas, LT brake, B function");
    else snprintf(rows[R_TRIG], 128, "Controls: the game's own%s", s_trig ? ", triggers as gas and brake" : "");
    snprintf(rows[R_PROMPTS], 128, "Button prompts: %s", s_xbox ? "Xbox" : "PSP, the original");
    snprintf(rows[R_SHARP], 128, "Menu text and icons: %s", s_sharp ? "sharp" : "PSP pixels, the original");
    snprintf(rows[R_WORLD], 128, "World textures: %s", s_wsharp ? "sharpened" : "plain, the original");
    { static const char *const bn[5] = {"off, the original", "low", "medium", "high", "very high"}; snprintf(rows[R_BLUR], 128, "Speed blur: %s", bn[s_blur]); }
    snprintf(rows[R_GLOW], 128, "Glow: %s", s_glow ? "Midnight Club 3" : "off, the original");
    snprintf(rows[R_ENV], 128, "Car reflections: %s", s_env == 2 ? "second city draw, as MC3" : s_env ? "from the frame" : "fixed images, the original");
    snprintf(rows[R_MIRROR], 128, "Road reflections: %s", s_mirror ? "on" : "off, the original");
    snprintf(rows[R_LAMPS], 128, "Headlights light the road: %s", s_lamps == 2 ? "MC3's cones" : s_lamps ? "our spot" : "off, the original");
    snprintf(rows[R_MIST], 128, "Mist and steam: %s", s_mist ? "MC3's strips, MC2's vents" : "off, the original");
    snprintf(rows[R_FLASH], 128, "Lightning in rain: %s", s_flash ? "on" : "off, the original");
    snprintf(rows[R_SHADOW], 128, "Car shadows: %s", s_shadow ? "on the ground" : "blob, the original");
    snprintf(rows[R_AA], 128, "Anti-aliasing: %s", s_aa ? "on" : "off, the original");
    snprintf(rows[R_AO], 128, "Ambient occlusion: %s", s_ao ? "on" : "off, the original");
    snprintf(rows[R_CLIGHT], 128, "City lighting: %s", s_clight ? "Midnight Club" : "PSP, the original");
    snprintf(rows[R_CFLARE], 128, "City lights in Tokyo: %s", s_cflare ? "Midnight Club 3" : "off, the original");
    snprintf(rows[R_MC3GLOW], 128, "Light glows: %s", s_mc3glow ? "MC3's sizes and fades" : "PSP, the original");
    snprintf(rows[R_LIGHT], 128, "Car and scene lighting: %s", s_light ? "Midnight Club 3" : "PSP, the original");
    snprintf(rows[R_THREAD], 128, "Separate drawing thread: %s", s_thread ? "on" : "off");
    { static const char *const hn[3] = {"thin, widened with draw distance", "Midnight Club 3, its colours", "Midnight Club 3, this game's colours"}; snprintf(rows[R_FOG], 128, "Haze: %s", hn[s_fog]); }
    snprintf(rows[R_SUN], 128, "Sun glow: %s", s_sun ? "Midnight Club 3" : "lens flare, the original");
    snprintf(rows[R_DETAIL], 128, "Road detail: %s", s_detail ? "Midnight Club 3" : "off, the original");
    snprintf(rows[R_PROPS], 128, "Prop break effects: %s", s_props ? "Midnight Club 3" : "PSP, the original");
    { static const char *const rn[3] = {"PSP, the original", "Midnight Club 3, splashes only", "Midnight Club 3 splashes, PSP drops"}; snprintf(rows[R_RAIN], 128, "Rain: %s", rn[s_rain]); }
    return R_N;
}
void settings_change(int row, int dir) {
    switch (row) {
    case R_FOCUS: s_focus = !s_focus; break;
    case R_SCALE: s_scale += dir; if (s_scale < 0) s_scale = 6; if (s_scale > 6) s_scale = 0; break;
    case R_ANISO: s_aniso = (s_aniso + dir + 5) % 5; break;
    case R_RATE: s_rate = !s_rate; break;
    case R_FAR: s_far = (s_far + dir + 4) % 4; break;
    case R_GLOW: s_glow = !s_glow; break;
    case R_ENV: s_env = (s_env + 1) % 3; break;
    case R_MIRROR: s_mirror = !s_mirror; break;
    case R_LAMPS: s_lamps = (s_lamps + 1) % 3; break;
    case R_MIST: s_mist = !s_mist; break;
    case R_FLASH: s_flash = !s_flash; break;
    case R_SHADOW: s_shadow = !s_shadow; break;
    case R_AA: s_aa = !s_aa; break;
    case R_AO: s_ao = !s_ao; break;
    case R_LIGHT: s_light = !s_light; break;
    case R_MC3GLOW: s_mc3glow = !s_mc3glow; break;
    case R_FOG: s_fog = (s_fog + dir + 3) % 3; break;
    case R_SUN: s_sun = !s_sun; break;
    case R_DETAIL: s_detail = !s_detail; break;
    case R_CLIGHT: s_clight = !s_clight; break;
    case R_CFLARE: s_cflare = !s_cflare; break;
    case R_THREAD: s_thread = !s_thread; break;
    case R_PROPS: s_props = !s_props; break;
    case R_RAIN: s_rain = (s_rain + dir + 3) % 3; break;
    case R_FULL: s_full = !s_full; break;
    case R_TRIG: if (s_layout) { s_layout = 0; s_trig = 1; } else if (s_trig) s_trig = 0; else s_layout = 1, s_wsharp = 1, s_blur = 2; break;
    case R_PROMPTS: s_xbox = !s_xbox; break;
    case R_SHARP: s_sharp = !s_sharp; break;
    case R_WORLD: s_wsharp = !s_wsharp; break;
    case R_BLUR: s_blur = (s_blur + dir + 5) % 5; break;
    }
    apply();
    store();
}
/* ---- the row in the game's General Options menu: the same calls the game makes for its own rows
   (f_0886cee0 ends with one per row): f_08acd654 fills the action, f_08af9884 adds the row, f_08af9bfc sets the text */
static u32 row_text;
void mclr_options_row(CPU *c) {
    if (!row_text) {
        static const char t[] = "PC Settings";
        row_text = k_alloc(64, 1, "pc-row");
        strcpy(HP(row_text), t);
    }
    c->r[20]++;
    u32 buf = c->r[19], tab = 0x08bd0000u + 5000;
    c->r[4] = buf; c->r[5] = tab; c->r[6] = RD32(c->r[21] + 12); c->r[7] = OPT_ROW_ID; c->r[8] = 0;
    guest_fn(0x08acd654)(c);
    c->r[4] = RD32(c->r[21] + 208); c->r[6] = c->r[20]; c->r[7] = (u32)((s32)c->r[20] >> 31); c->r[8] = 0; c->r[9] = buf;
    guest_fn(0x08af9884)(c);
    u32 row = c->r[2];
    c->r[4] = RD32(c->r[21] + 208); c->r[5] = row; c->r[6] = 2; c->r[7] = row_text;
    guest_fn(0x08af9bfc)(c);
}
/* "Quit Game", the last row of the main menu: built as f_0886f768 builds its own rows, numbered after Options */
#define QUIT_ROW_ID 0x7f
void mclr_menu_quit_row(CPU *c) {
    static u32 text;
    if (!text) { text = k_alloc(64, 1, "quit-row"); strcpy(HP(text), "Quit Game"); }
    u32 buf = c->r[29], menu = RD32(c->r[19] + 208);
    c->r[4] = buf; c->r[5] = 0x08bd0000u + 5872; c->r[6] = RD32(c->r[19] + 12); c->r[7] = QUIT_ROW_ID; c->r[8] = 0;
    guest_fn(0x08acd654)(c);
    c->r[4] = menu; c->r[6] = 5; c->r[7] = 0; c->r[8] = 0; c->r[9] = buf;
    guest_fn(0x08af9884)(c);
    u32 row = c->r[2];
    c->r[4] = menu; c->r[5] = row; c->r[6] = 2; c->r[7] = text;
    guest_fn(0x08af9bfc)(c);
}
/* The same row at the bottom of the pause menu (f_08871ae4), whose rows act through the same call */
void mclr_pause_quit_row(CPU *c) {
    static u32 text;
    if (!text) { text = k_alloc(64, 1, "quit-row2"); strcpy(HP(text), "Quit Game"); }
    u32 buf = c->r[29] + 264, menu = RD32(c->r[19] + 208), s21 = c->r[21];
    c->r[4] = buf; c->r[5] = 0x08bd0000u + 6224; c->r[6] = RD32(c->r[19] + 12); c->r[7] = QUIT_ROW_ID; c->r[8] = 0;
    guest_fn(0x08acd654)(c);
    c->r[4] = menu; c->r[6] = 30; c->r[7] = 0; c->r[8] = 0; c->r[9] = buf;
    guest_fn(0x08af9884)(c);
    u32 row = c->r[2];
    c->r[4] = menu; c->r[5] = row; c->r[6] = 2; c->r[7] = text;
    guest_fn(0x08af9bfc)(c);
    c->r[21] = s21;
}
int mclr_pause_action(CPU *c) {     /* the pause menu's rows act through f_08892410 */
    if (c->r[5] != QUIT_ROW_ID || getenv("MCLR_MONKEY")) return 0;
    LOG("quit from the pause menu"); k_at_exit(); fflush(NULL); _exit(0);
}
/* Back on the main menu used to go straight to Manage Profile, the only way there. The game starts leaving the menu before it asks
   for the next screen, so the question comes before it sees the button: buttons as read by the game go through here. */
u32 g_menu_mgr;
u32 settings_menu_back(u32 b) {
    static int waiting, pass;
    static const char *const rows[] = {"Manage Profile", "Quit Game", "Cancel"};
    if (waiting && !ui_active()) {
        waiting = 0;
        int r = ui_result();
        if (r == 1) { LOG("quit from the back menu"); k_at_exit(); fflush(NULL); _exit(0); }
        if (r == 0) pass = 6;
    }
    if (pass) { pass--; return b | 0x2000; }
    /* screen 21 is the main menu [verified: logged moves] */
    if (g_menu_mgr && !waiting && !ui_active() && (b & 0x2000) && RD32(g_menu_mgr + 216) == 21 && !getenv("MCLR_MONKEY")) {
        ui_menu("Midnight Club L.A. Remix", "", rows, 3, 1);
        waiting = 1;
        return b & ~0x2000u;
    }
    return b;
}
int mclr_options_action(CPU *c) {
    g_menu_mgr = c->r[4];
    if (c->r[5] == QUIT_ROW_ID && !getenv("MCLR_MONKEY")) { LOG("quit from the menu"); k_at_exit(); fflush(NULL); _exit(0); }
    if (c->r[5] != OPT_ROW_ID) return 0;
    ui_settings("PC Settings");
    return 1;
}

u32 game_buttons(u32 b) { return settings_menu_back(b); }
