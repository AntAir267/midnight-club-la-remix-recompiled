/* Test aids: scripted driving, teleport and per-frame watchers. Nothing here runs unless its environment variable is set; see DESIGN.md Testing. */
#pragma once
#include "cpu.h"
enum { DBG_CAR = 1, DBG_CITY = 2, DBG_IMG = 4, DBG_DRAW = 8 };
extern int g_dbg;                  /* which watchers are on: MCLR_WATCH=<dir>, MCLR_WATCH_ON=car,city,img,draw */
extern int g_dbg_cam;              /* something needs the camera and car each frame: a watcher, or a driving or teleport aid */
struct DbgDraw {
    u32 prim, count, nv, vt, fb, tex, vstart, istart;
    const float *world, *view, *proj;
    const float *cam, *car;
    const void *verts;             /* GeVert */
    u64 vb;
    u32 state;                     /* z test, z write, z func, cull, blend, alpha test, tex map mode, lit: packed */
    float hide;                    /* the traffic fade this draw would take */
    int merged;
};
void dbg_init(void);
void dbg_draw(const struct DbgDraw *d);
void dbg_frame_end(void);                               /* on the GE's side, just before a present */
void dbg_image(const u8 *rgba, int w, int h);              /* the frame being presented, read back */
void dbg_cam(CPU *c);                                      /* entry to mclr_cam_orbit */
void dbg_car(CPU *c, u32 car);                             /* the player's car, once a frame in a race */
u32 dbg_drive(u8 *mx, u8 *my);                             /* pad bits and stick from the driving aids */
void dbg_city_frame(CPU *c, u32 self, u32 ct);             /* top of mclr_city_more */
void dbg_city_stats(u32 na, u32 nb, u32 extra, int ret);   /* what it did: ret 1 short draw distance, 2 lists too long */
void dbg_city_seen(u32 o, int extra, u32 mask);            /* an entry the renderer read */
const float *dbg_car_pos(void);
void dbg_vcache(u32 limit, u32 made, u32 used, u32 fail_limit, u32 fail_full, u32 pool);
