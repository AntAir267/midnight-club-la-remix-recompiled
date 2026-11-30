/* Midnight Club: L.A. Remix's own render passes: vk_glow.h (MC3 glow) and vk_scene.h (scene passes: reflections, headlights, mist,
   lightning, shadows, ambient occlusion, anti-aliasing, speed blur, sun glow, the second city draw), moved unchanged from
   mclr-native 9d73e4c, where vk.c included them. Here they are their own file on the toolkit's exported renderer (vk_game.h): the
   names they used inside vk.c are mapped to it below, so the two headers didn't change. */
#define _GNU_SOURCE
#include "kernel.h"
#include "vk_game.h"
#include "mclr.h"
#include <string.h>
#include <time.h>
typedef VkgTarget RT;
#define FRAMES VKG_FRAMES
#define dev vkg_device()
#define phys vkg_physical()
#define pcache vkg_pipeline_cache()
#define pl vkg_ge_layout()
#define F vkg_frame()
#define frame_i vkg_frame_index()
#define cur_rt vkg_target()
#define rt_find vkg_target_at
#define in_pass vkg_in_pass()
#define g_scale vkg_scale()
#define SC vkg_sc
#define white (*vkg_white())
#define ubo_align vkg_ubo_align()
#define push_ds vkg_push_ds
#define barrier vkg_barrier
#define make_image vkg_make_image
#define defer_free vkg_defer_free
#define start_pass vkg_start_pass
#define end_pass vkg_end_pass
#define flush_draws vkg_flush_draws
#define last_valid_reset vkg_state_reset
#define flush_frame_if_full vkg_room
#include "vk_glow.h"
#include "vk_scene.h"
