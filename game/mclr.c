/* Midnight Club: L.A. Remix on the AntStation Toolkit's PSP layer: what the game gives the toolkit (game.h), and the hooks that
   aren't in the files moved from mclr-native 9d73e4c (mclr_disp.c, mclr_ge.c, mclr_settings.c, mclr_vk.c, glow.c, citylight.c,
   mc3_ptx.c, dbg.c). Each says where it sat in mclr-native's shared runtime. */
#define _GNU_SOURCE
#include "kernel.h"
#include "dbg.h"
#include <sys/mman.h>
#include <unistd.h>

const PspGame g_game = {
    .name = "Midnight Club: L.A. Remix",
    .share_dir = "mclr-native",
    .env_prefix = "MCLR_",
    .app_id = "mclr",
    .module_name = NULL,            /* the game never asks (sceKernelQueryModuleInfo isn't imported) */
};

/* (was: main.c mem_init, after the PSP's RAM) */
void game_mem_init(void) {
    /* room past the PSP's RAM for the game's display lists: the farther city overflows its own 358 KB (see mclr_list_grow) */
    int lists = memfd_create("display-lists", 0); if (ftruncate(lists, 0x01000000)) {}
    psp_map_ram(lists, 0x0c000000, 0x01000000); psp_map_ram(lists, 0x4c000000, 0x01000000);
    /* and for the unpacked vertices of what's drawn: see mclr_vpool_alloc */
    int vp = memfd_create("vertex-cache", 0); if (ftruncate(vp, 0x01000000 * 2)) {}
    psp_map_ram(vp, 0x0d000000, 0x02000000); psp_map_ram(vp, 0x4d000000, 0x02000000);
}
/* (was: main.c after the image loads, and disp_init's dbg_init: the test aids read only their environment variables) */
void game_init(void) {
    /* the main menu's Options row takes the place of the removed Multiplayer row (index 4, was 5) [f_0886f7xx reads it here] */
    if (RD32(0x08bd17e0) == 5) WR32(0x08bd17e0, 4);
    dbg_init();
}
/* (was: vk.c: the watchers' frame end at each present, the image watcher's read back) */
void game_present(void) { if (g_dbg) dbg_frame_end(); }
int game_frame_wanted(void) { extern int dbg_want_read(void); return g_dbg && dbg_want_read(); }
void game_frame(const u8 *rgba, int w, int h) { dbg_image(rgba, w, h); }
/* (was: vk.c rt_create: only the scene's target has a sampled depth; sampling can cost a target its depth compression) */
int game_target_depth(u32 addr) { return addr == 0x04088000; }
