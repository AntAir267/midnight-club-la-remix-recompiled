/* Included by vk.c. Upgrades over the finished 3D scene, run at the marker before the game's bloom so the HUD stays out:
   live car reflections, road reflections, headlights, mist, sky flash. Rendering only: nothing reads back into the
   game. See MC3-UPGRADE.md. Scene target: 0x04088000. */
#include "scene_vert.h"
#include "scene_frag.h"
typedef struct { float inv[16], fwd[16], a[4], b[4], c[4], d[4], e[4], f[4], spheres[48][4]; } SceneU;
int g_fx_sun, g_fx_detail, g_fx_env, g_fx_mirror, g_fx_lamps, g_fx_mist, g_fx_flash, g_fx_shadow, g_fx_aa, g_fx_ao;
float g_sun[12]; int g_sun_on;
float g_fx_night, g_fx_rain, g_fx_dawn, g_fx_flash_level, g_fx_bolt_x = 0.5f, g_fx_bolt_seed = 1.f;

static VkPipelineLayout sc_pl; static VkDescriptorSetLayout sc_dsl; static VkShaderModule sc_v, sc_f;
static VkPipeline sc_add, sc_mul, sc_mix, sc_env, sc_zero, sc_copy;
static VkSampler sc_lin, sc_near;

/* ---- what the frame's 3D draws told us */
static struct { float view[16], proj[16], vps[4], vpc[4], rt[4], fogc[4]; int valid; float cam[3]; } cam;
static float car_world[16], car_pos[3], car_best, car_ground; static int car_valid, car_nv;
static void inv3x4_cam(const float *v, float *out) {     /* camera position from a rotation + translation view matrix */
    out[0] = -(v[0] * v[12] + v[1] * v[13] + v[2] * v[14]);
    out[1] = -(v[4] * v[12] + v[5] * v[13] + v[6] * v[14]);
    out[2] = -(v[8] * v[12] + v[9] * v[13] + v[10] * v[14]);
}
void vk_scene_note(const float *world, const float *view, const float *proj, const float *vps, const float *vpc, const float *rt, const float *fogc, const GeVert *v, int nv, int is_env) {
    memcpy(cam.view, view, 64); memcpy(cam.proj, proj, 64); memcpy(cam.vps, vps, 16); memcpy(cam.vpc, vpc, 16); memcpy(cam.rt, rt, 16); memcpy(cam.fogc, fogc, 16);
    cam.valid = 1;
    inv3x4_cam(view, cam.cam);
    float s = sqrtf(world[0] * world[0] + world[1] * world[1] + world[2] * world[2]);
    if (s < 0.1f || s > 0.5f) return;              /* cars are drawn at this scale [verified: runtime log]; city and props aren't */
    float dx = world[12] - cam.cam[0], dy = world[13] - cam.cam[1], dz = world[14] - cam.cam[2], dd = dx * dx + dy * dy + dz * dz;
    /* The player's car: the nearest car part with a reflection, and for its direction the biggest draw near it, the body:
       wheels are drawn with their own spinning matrices [guess: from the first pool landing off to the side] */
    if (is_env && (!car_valid || dd < car_best)) { car_valid = 1; car_best = dd; memcpy(car_pos, world + 12, 12); car_ground = 1e9f; car_nv = 0; }
    if (!car_valid) return;
    float gx = world[12] - car_pos[0], gy = world[13] - car_pos[1], gz = world[14] - car_pos[2];
    if (gx * gx + gy * gy + gz * gz > 16.f) return;
    if (is_env && nv > car_nv) { car_nv = nv; memcpy(car_world, world, 64); }
    if (car_valid) { memcpy(g_env2_rel, car_pos, 12); g_env2_rel_ok = 1; }
    for (int i = 0; i < nv; i += 4) {
        float y = world[1] * v[i].x + world[5] * v[i].y + world[9] * v[i].z + world[13];
        if (y < car_ground) car_ground = y;
    }
}
int vk_scene_camera(float *out) { if (!cam.valid) return 0; memcpy(out, cam.cam, 12); return 1; }
/* ---- the game's blob shadow: 7 vertices and a blurred dark rectangle under each car [verified: draw dump, texture dump]. With
   the option on those draws are held back, and their position, direction and size drawn on the real ground instead. */
enum { MAX_SHADOW = 8 };
static float sh_cars[MAX_SHADOW][8]; static int sh_n;
void vk_shadow_note(const float *world, const GeVert *v, int nv) {
    if (sh_n >= MAX_SHADOW) return;
    float mnx = 1e9f, mxx = -1e9f, mnz = 1e9f, mxz = -1e9f, y = 1e9f;
    for (int i = 0; i < nv; i++) {
        if (v[i].x < mnx) mnx = v[i].x;
        if (v[i].x > mxx) mxx = v[i].x;
        if (v[i].z < mnz) mnz = v[i].z;
        if (v[i].z > mxz) mxz = v[i].z;
        float wy = world[1] * v[i].x + world[5] * v[i].y + world[9] * v[i].z + world[13];
        if (wy < y) y = wy;
    }
    float cx = (mnx + mxx) * 0.5f, cz = (mnz + mxz) * 0.5f;
    float *o = sh_cars[sh_n++];
    float ax = world[8], az = world[10], lz = sqrtf(ax * ax + az * az), lx = sqrtf(world[0] * world[0] + world[2] * world[2]);
    o[0] = world[0] * cx + world[8] * cz + world[12];
    o[1] = y;
    o[2] = world[2] * cx + world[10] * cz + world[14];
    /* the game's blob reaches past the car; its dark core is about 0.7 of it [guess: from the texture] */
    o[3] = (mxz - mnz) * 0.5f * lz * 0.7f;
    o[4] = lz > 0 ? ax / lz : 0; o[5] = lz > 0 ? az / lz : 1;
    o[6] = (mxx - mnx) * 0.5f * lx * 0.7f;
    o[7] = 0;
}

/* ---- set-up */
static VkPipeline sc_make(int mode) {
    VkPipelineShaderStageCreateInfo st[2] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = sc_v, .pName = "main"},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = sc_f, .pName = "main"}};
    VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkPipelineViewportStateCreateInfo vp = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1};
    VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1.0f};
    VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
    VkPipelineDepthStencilStateCreateInfo ds = {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    VkPipelineColorBlendAttachmentState ba = {.colorWriteMask = 7, .colorBlendOp = VK_BLEND_OP_ADD, .alphaBlendOp = VK_BLEND_OP_ADD, .srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO, .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE};
    if (mode == 0) ba.colorWriteMask = 15;
    if (mode == 1) { ba.blendEnable = 1; ba.srcColorBlendFactor = VK_BLEND_FACTOR_ONE; ba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE; }
    if (mode == 2) { ba.blendEnable = 1; ba.srcColorBlendFactor = VK_BLEND_FACTOR_DST_COLOR; ba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE; }
    if (mode == 4) { ba.blendEnable = 1; ba.srcColorBlendFactor = VK_BLEND_FACTOR_DST_COLOR; ba.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO; }
    if (mode == 3) { ba.blendEnable = 1; ba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA; ba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; }
    VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &ba};
    VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dy = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = dyn};
    VkFormat cf = VK_FORMAT_R8G8B8A8_UNORM;
    VkPipelineRenderingCreateInfo ren = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 1, .pColorAttachmentFormats = &cf};
    VkGraphicsPipelineCreateInfo ci = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &ren, .stageCount = 2, .pStages = st,
        .pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs, .pMultisampleState = &ms,
        .pDepthStencilState = &ds, .pColorBlendState = &cb, .pDynamicState = &dy, .layout = sc_pl};
    VkPipeline p; VKC(vkCreateGraphicsPipelines(dev, pcache, 1, &ci, NULL, &p));
    return p;
}
static void sc_init(void) {
    if (sc_pl) return;
    VkDescriptorSetLayoutBinding bs[5] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT},
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT},
        {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT},
        {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT},
        {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT}};
    VkDescriptorSetLayoutCreateInfo dl = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR, .bindingCount = 5, .pBindings = bs};
    VKC(vkCreateDescriptorSetLayout(dev, &dl, NULL, &sc_dsl));
    VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &sc_dsl};
    VKC(vkCreatePipelineLayout(dev, &pli, NULL, &sc_pl));
    VkShaderModuleCreateInfo si = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof scene_vert, .pCode = scene_vert};
    VKC(vkCreateShaderModule(dev, &si, NULL, &sc_v));
    si.codeSize = sizeof scene_frag; si.pCode = scene_frag;
    VKC(vkCreateShaderModule(dev, &si, NULL, &sc_f));
    sc_env = sc_make(0); sc_add = sc_make(1); sc_mul = sc_make(2); sc_mix = sc_make(3); sc_zero = sc_make(4); sc_copy = sc_make(5);
    VkSamplerCreateInfo sc = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
    VKC(vkCreateSampler(dev, &sc, NULL, &sc_lin));
    sc.magFilter = sc.minFilter = VK_FILTER_NEAREST;
    VKC(vkCreateSampler(dev, &sc, NULL, &sc_near));
}
static VkImageView sc_live;         /* what mode 11 reads; other passes never look at it */
static void sc_step(VkImageView into, int w, int h, VkPipeline p, VkImageView tex, VkImageView frame, VkImageView depth, const SceneU *u) {
    int load = p != sc_env && p != sc_copy;
    VkRenderingAttachmentInfo ca = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = into, .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = load ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE, .storeOp = VK_ATTACHMENT_STORE_OP_STORE};
    VkRenderingInfo ri = {VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = {{0, 0}, {w, h}}, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &ca};
    VkCommandBuffer c = F->cmd;
    vkCmdBeginRendering(c, &ri);
    VkViewport vp = {0, 0, (float)w, (float)h, 0, 1}; VkRect2D sc = {{0, 0}, {w, h}};
    vkCmdSetViewport(c, 0, 1, &vp); vkCmdSetScissor(c, 0, 1, &sc);
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
    u32 uoff = F->uo;
    memcpy(F->up_p + uoff, u, sizeof *u);
    F->uo = (uoff + sizeof *u + ubo_align - 1) & ~(ubo_align - 1);
    VkDescriptorBufferInfo bi = {F->ub, uoff, sizeof *u};
    VkDescriptorImageInfo i1 = {sc_lin, tex, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}, i2 = {sc_near, depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL}, i3 = {sc_lin, frame, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkDescriptorImageInfo i4 = {sc_lin, sc_live ? sc_live : tex, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet wr[5] = {
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .pBufferInfo = &bi},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &i1},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = 2, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &i2},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = 3, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &i3},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = 4, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &i4}};
    push_ds(c, VK_PIPELINE_BIND_POINT_GRAPHICS, sc_pl, 0, 5, wr);
    vkCmdDraw(c, 3, 1, 0, 0);
    vkCmdEndRendering(c);
}

/* ---- matrices: column-major 4x4 */
static void m4_mul(float *o, const float *a, const float *b) {
    float t[16];
    for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) { float s = 0; for (int k = 0; k < 4; k++) s += a[k * 4 + r] * b[c * 4 + k]; t[c * 4 + r] = s; }
    memcpy(o, t, 64);
}
static int m4_inv(float *out, const float *m) {
    double a[4][8];
    for (int r = 0; r < 4; r++) { for (int c = 0; c < 4; c++) { a[r][c] = m[c * 4 + r]; a[r][c + 4] = r == c; } }
    for (int i = 0; i < 4; i++) {
        int p = i; for (int r = i + 1; r < 4; r++) if (fabs(a[r][i]) > fabs(a[p][i])) p = r;
        if (fabs(a[p][i]) < 1e-12) return 0;
        if (p != i) for (int c = 0; c < 8; c++) { double t = a[i][c]; a[i][c] = a[p][c]; a[p][c] = t; }
        double d = a[i][i]; for (int c = 0; c < 8; c++) a[i][c] /= d;
        for (int r = 0; r < 4; r++) if (r != i) { double f = a[r][i]; if (f != 0) for (int c = 0; c < 8; c++) a[r][c] -= f * a[i][c]; }
    }
    for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) out[c * 4 + r] = (float)a[r][c + 4];
    return 1;
}

/* ---- live reflections: one image per reflection texture the cars use */
enum { MAX_ENV = 4, ENV_SIZE = 256 };
typedef struct { VkTexRef *src; u32 addr; float l0[3], l1[3]; VkImage img; VkImageView view; VkDeviceMemory mem; VkImageLayout layout; VkTexRef ref; int ready, used, seen; } Env;
static Env envs[MAX_ENV];
/* The second city draw (Car reflections, setting 2). As MC3 [verified: 0x331a30, 0x332bd0]: from 1 m above the car towards the game's camera, 256 by 256,
   140 degrees, near 0.25, far 1000. The game's world matrices are relative to its camera, so the car's spot in that space is all it takes.
   MC3 turns its matrix's x and z round after building it; which way that leaves it facing isn't settled by reading [guess: at the camera, the
   only way that shows what a chase view's car faces]. */
float g_env2_view[16], g_env2_rel[3], g_env2_a, g_env2_b; int g_env2_w, g_env2_rel_ok;
static float env2_rot[9]; static int env2_fresh;
int vk_env2_begin(void) {
    env2_fresh = 0;
    if (!g_env2_rel_ok) return 0;
    float e[3] = {g_env2_rel[0], g_env2_rel[1] + 1.f, g_env2_rel[2]}, l = sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
    if (l < 1.5f) return 0;                 /* a view from the car itself: nothing to aim at */
    float f[3] = {-e[0] / l, -e[1] / l, -e[2] / l}, rr[3] = {-f[2], 0, f[0]}, m = sqrtf(rr[0] * rr[0] + rr[2] * rr[2]);
    if (m < 0.01f) return 0;
    rr[0] /= m; rr[2] /= m;
    float up[3] = {rr[1] * f[2] - rr[2] * f[1], rr[2] * f[0] - rr[0] * f[2], rr[0] * f[1] - rr[1] * f[0]};
    float *v = g_env2_view;
    for (int k = 0; k < 3; k++) { v[k * 4] = rr[k]; v[k * 4 + 1] = up[k]; v[k * 4 + 2] = -f[k]; v[k * 4 + 3] = 0; }
    v[12] = -(rr[0] * e[0] + rr[1] * e[1] + rr[2] * e[2]);
    v[13] = -(up[0] * e[0] + up[1] * e[1] + up[2] * e[2]);
    v[14] = f[0] * e[0] + f[1] * e[1] + f[2] * e[2];
    v[15] = 1;
    for (int k = 0; k < 3; k++) { env2_rot[k * 3] = rr[k]; env2_rot[k * 3 + 1] = up[k]; env2_rot[k * 3 + 2] = -f[k]; }
    /* reversed depth, as the game's: 1 at near, 0 at far */
    const float n = 0.25f, fr = 1000.f;
    g_env2_b = 1.f / (1.f / n - 1.f / fr); g_env2_a = g_env2_b / fr;
    g_env2_w = (int)ceilf(256.f / g_scale); if (g_env2_w < 16) g_env2_w = 16;
    vk_set_target(ENV2_FB, 512, 3, g_env2_w, g_env2_w);
    if (!in_pass) start_pass();
    flush_draws();
    VkClearAttachment ca[2] = {{VK_IMAGE_ASPECT_COLOR_BIT, 0, {.color = {.float32 = {cam.fogc[0], cam.fogc[1], cam.fogc[2], 1}}}},
        {VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT, 0, {.depthStencil = {0, 0}}}};
    VkClearRect cr = {{{0, 0}, {(u32)SC(g_env2_w), (u32)SC(g_env2_w)}}, 0, 1};
    vkCmdClearAttachments(F->cmd, 2, ca, 1, &cr);
    last_valid_reset();
    return 1;
}
void vk_env2_end(void) { env2_fresh = 1; }
/* Soft effects work at a capped size: at 6x their full cost was 6.4 ms a frame [verified: MCLR_FX_TIME] */
static void fx_size(int fw, int fh, int *w, int *h, int cap) { *w = fw / 2; *h = fh / 2; if (*w > cap) { *h = *h * cap / *w; *w = cap; } }
static VkImage road_img; static VkImageView road_view; static VkDeviceMemory road_mem; static VkImageLayout road_layout; static int road_w, road_h;
static VkImage ao_img, ao_img2; static VkImageView ao_view, ao_view2; static VkDeviceMemory ao_mem, ao_mem2; static VkImageLayout ao_layout, ao_layout2; static int ao_w, ao_h;
VkTexRef *vk_env_swap(VkTexRef *t, u32 addr, const float *view, const float *pos0, const float *pos1) {
    if (!g_fx_env) return t;
    Env *e = NULL;
    for (int i = 0; i < MAX_ENV; i++) if (envs[i].addr == addr && envs[i].used) e = &envs[i];
    if (!e) for (int i = 0; i < MAX_ENV; i++) if (!envs[i].used) { e = &envs[i]; e->addr = addr; e->ready = 0; break; }
    if (!e) return t;
    e->used = 1; e->src = t;                 /* the game's image is only good for this frame */
    e->seen = 1;
    for (int k = 0; k < 3; k++) {
        e->l0[k] = view[0 + k] * pos0[0] + view[4 + k] * pos0[1] + view[8 + k] * pos0[2];
        e->l1[k] = view[0 + k] * pos1[0] + view[4 + k] * pos1[1] + view[8 + k] * pos1[2];
    }
    float a = sqrtf(e->l0[0] * e->l0[0] + e->l0[1] * e->l0[1] + e->l0[2] * e->l0[2]), b = sqrtf(e->l1[0] * e->l1[0] + e->l1[1] * e->l1[1] + e->l1[2] * e->l1[2]);
    if (a > 0 && b > 0) for (int k = 0; k < 3; k++) { e->l0[k] /= a; e->l1[k] /= b; }
    return e->ready ? &e->ref : t;
}

/* ---- what each pass costs: MCLR_FX_TIME=1 logs GPU milliseconds every 240 frames */
enum { T_START, T_AO, T_SHADOW, T_ROAD, T_LAMP, T_MIST, T_FLASH, T_SUN, T_ENV, T_AA, T_GLOW, T_N };
static VkQueryPool t_pool[FRAMES]; static int t_on = -1, t_used[FRAMES]; static float t_ns; static double t_sum[T_N]; static int t_frames;
static void t_mark(int i) { if (t_on > 0) vkCmdWriteTimestamp(F->cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, t_pool[frame_i], i); }
static void t_begin(void) {
    if (t_on < 0) {
        t_on = getenv("MCLR_FX_TIME") != NULL;
        if (t_on) {
            VkPhysicalDeviceProperties pr; vkGetPhysicalDeviceProperties(phys, &pr); t_ns = pr.limits.timestampPeriod;
            VkQueryPoolCreateInfo q = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = T_N};
            for (int i = 0; i < FRAMES; i++) VKC(vkCreateQueryPool(dev, &q, NULL, &t_pool[i]));
        }
    }
    if (!t_on) return;
    if (t_used[frame_i]) {
        u64 v[T_N]; memset(v, 0, sizeof v);
        vkGetQueryPoolResults(dev, t_pool[frame_i], 0, T_N, sizeof v, v, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
        u64 last = v[0];
        for (int i = 1; i < T_N; i++) { if (v[i]) { t_sum[i] += (v[i] - last) * t_ns * 1e-6; last = v[i]; } }
        if (++t_frames == 240) {
            LOG("fx ms: ao %.2f shadow %.2f road %.2f lamp %.2f mist %.2f flash %.2f sun %.2f env %.2f aa %.2f glow %.2f", t_sum[T_AO] / 240, t_sum[T_SHADOW] / 240, t_sum[T_ROAD] / 240, t_sum[T_LAMP] / 240, t_sum[T_MIST] / 240, t_sum[T_FLASH] / 240, t_sum[T_SUN] / 240, t_sum[T_ENV] / 240, t_sum[T_AA] / 240, t_sum[T_GLOW] / 240);
            memset(t_sum, 0, sizeof t_sum); t_frames = 0;
        }
    }
    vkCmdResetQueryPool(F->cmd, t_pool[frame_i], 0, T_N);
    t_used[frame_i] = 1;
    t_mark(T_START);
}
static int t_began;
void vk_scene_time_glow(void) { if (t_began) t_mark(T_GLOW); t_began = 0; }

/* ---- the marker */
/* Ends the game's pass over the scene target and readies it for passes over it: depth readable, and u's matrices and sizes. NULL if it can't. */
static RT *sc_begin(SceneU *pu, int *pfw, int *pfh) {
    RT *r = cur_rt;
    int fw = SC(480), fh = SC(272);
    if (SC(r->w) < fw || SC(r->h) < fh) return NULL;
    flush_frame_if_full(0, 0, 16 * (sizeof(SceneU) + ubo_align));
    end_pass();
    last_valid_reset();
    sc_init();
    r = cur_rt;
    /* screen and depth -> world */
    float S[16] = {0}, PV[16], M[16], inv[16];
    float rw = cam.rt[0], rh = cam.rt[1];
    S[0] = cam.vps[0] * 2 / rw; S[12 + 0] = 0;
    S[5] = cam.vps[1] * 2 / rh;
    S[10] = cam.vps[2] / 65535.f;
    S[12] = 0; S[13] = 0; S[14] = 0;
    S[8 + 0] = 0;
    /* the w column carries the offsets: x' = sx x + (cx - ox) w, as ge.vert */
    S[12] = (cam.vpc[0] - cam.rt[2]) / rw * 2 - 1;
    S[13] = (cam.vpc[1] - cam.rt[3]) / rh * 2 - 1;
    S[14] = cam.vpc[2] / 65535.f;
    S[15] = 1;
    m4_mul(PV, cam.proj, cam.view);
    m4_mul(M, S, PV);
    if (!m4_inv(inv, M)) return NULL;
    SceneU u; memset(&u, 0, sizeof u);
    memcpy(u.inv, inv, 64); memcpy(u.fwd, M, 64);
    /* c.xy: the visible part of the target. f.xy: a pixel. f.zw: uv to the camera's own target */
    u.c[0] = (float)fw / (SC(r->w)); u.c[1] = (float)fh / (SC(r->h));
    u.f[0] = 1.f / (SC(r->w)); u.f[1] = 1.f / (SC(r->h));
    u.f[2] = rw / r->w; u.f[3] = rh / r->h;
    if (u.f[2] <= 0) u.f[2] = 1;
    if (u.f[3] <= 0) u.f[3] = 1;
    u.d[2] = 0.00001f;     /* The game's depth is reversed: 0.008 at 12 m, 0.0004 at 200 m [verified: log]. Sky: nothing drawn nearer than this */
    /* depth readable for the rest */
    barrier(F->cmd, r->depth, VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT, r->dlayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    r->dlayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    if (r->layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL) {
        barrier(F->cmd, r->color, VK_IMAGE_ASPECT_COLOR_BIT, r->layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        r->layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    *pu = u; *pfw = fw; *pfh = fh;
    return r;
}
static float sc_vent[6][4]; static int sc_nvent;
/* up to 5 plumes, then slot 5: Tokyo steam's colour (glow.c mist_update) */
void vk_scene_vents(const float *v, int n) { sc_nvent = n > 5 ? 5 : n; memcpy(sc_vent, v, sizeof sc_vent); }
void vk_scene_pass(const float *mist, int nmist) {
    RT *r = cur_rt;
    int any = g_fx_env || g_fx_mirror || g_fx_lamps || g_fx_mist || g_fx_flash || g_fx_shadow || g_fx_aa || g_fx_ao || (g_fx_sun && g_sun_on);
    if (!any || !r || r->addr != 0x04088000 || !cam.valid) goto done;
    int fw, fh; SceneU u;
    t_begin(); t_began = 1;
    if (!(r = sc_begin(&u, &fw, &fh))) goto done;
    VkImageView none = white.view;
    if (g_fx_ao) {
        /* half size, then laid over the frame */
        int aw, ah; fx_size(fw, fh, &aw, &ah, 480);
        if (aw != ao_w || ah != ao_h) {
            if (ao_img) { defer_free(ao_img, ao_view, ao_mem); defer_free(ao_img2, ao_view2, ao_mem2); }
            make_image(aw, ah, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, &ao_img, &ao_mem, &ao_view);
            make_image(aw, ah, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, &ao_img2, &ao_mem2, &ao_view2);
            ao_layout = ao_layout2 = VK_IMAGE_LAYOUT_UNDEFINED; ao_w = aw; ao_h = ah;
        }
        barrier(F->cmd, ao_img, VK_IMAGE_ASPECT_COLOR_BIT, ao_layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        SceneU v = u;
        v.c[3] = 6; v.a[0] = 1.4f; v.a[1] = 1.5f; memcpy(v.b, cam.cam, 12);
        sc_step(ao_view, aw, ah, sc_env, none, none, r->dsamp, &v);
        barrier(F->cmd, ao_img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        ao_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        /* the depth-aware filter at the small size, then one lookup at full size */
        barrier(F->cmd, ao_img2, VK_IMAGE_ASPECT_COLOR_BIT, ao_layout2, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        v.c[3] = 7;
        sc_step(ao_view2, aw, ah, sc_env, ao_view, none, r->dsamp, &v);
        barrier(F->cmd, ao_img2, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        ao_layout2 = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        v.c[3] = 9;
        sc_step(r->cview, fw, fh, sc_zero, ao_view2, none, r->dsamp, &v);
    }
    t_mark(T_AO);
    if (g_fx_shadow && sh_n) {
        SceneU v = u;
        v.c[3] = 8; v.a[0] = 0.72f; v.b[3] = (float)sh_n;
        memcpy(v.spheres, sh_cars, sh_n * 32);
        sc_step(r->cview, fw, fh, sc_zero, none, none, r->dsamp, &v);
    }
    t_mark(T_SHADOW);
    if (g_fx_mirror) {
        /* Road reflections: each flat pixel's reflected ray is marched through the depth, at a capped size, then added */
        int rw, rh; fx_size(fw, fh, &rw, &rh, 720);
        if (rw != road_w || rh != road_h) {
            if (road_img) defer_free(road_img, road_view, road_mem);
            make_image(rw, rh, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, &road_img, &road_mem, &road_view);
            road_layout = VK_IMAGE_LAYOUT_UNDEFINED; road_w = rw; road_h = rh;
        }
        barrier(F->cmd, road_img, VK_IMAGE_ASPECT_COLOR_BIT, road_layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        barrier(F->cmd, r->color, VK_IMAGE_ASPECT_COLOR_BIT, r->layout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        r->layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        SceneU v = u;
        v.c[3] = 1; v.c[2] = 0;
        v.a[0] = car_valid && car_ground < 1e8f ? car_ground : cam.cam[1] - 2.5f;
        v.a[1] = 0.22f + 0.6f * g_fx_rain;
        memcpy(v.b, cam.cam, 12);
        sc_step(road_view, rw, rh, sc_env, r->cview, none, r->dsamp, &v);
        barrier(F->cmd, road_img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        road_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier(F->cmd, r->color, VK_IMAGE_ASPECT_COLOR_BIT, r->layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        r->layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        v.c[3] = 9;
        sc_step(r->cview, fw, fh, sc_add, road_view, none, r->dsamp, &v);
    }
    t_mark(T_ROAD);
    if (g_fx_lamps == 2 && car_valid) {
        float e_keep[4]; memcpy(e_keep, u.e, sizeof e_keep);
        /* MC3's headlights, default.mcspotlight's values [MC3: tune/vehicle/default.mcspotlight; work/mc3/spec_headlights.md]: offset 0.15 up and
           1.26 forward of the car, pitched down 0.24 rad, sharpness 0.91, falloff 1.05; cones 31.9 m at 33.1 x 14.3 degrees and 31.6 m at 26.6 x 14.3.
           MC3 has no time-of-day scaling: being additive it shows in the dark. Halogen tint (1, 0.9, 0.8): Remix's xenon flag isn't known.
           Which way MC3's offset runs on its car isn't settled [guess: forward]. Player's car only, as MC3. */
        float ax[3][3];
        for (int k = 0; k < 3; k++) { float l = sqrtf(car_world[k * 4] * car_world[k * 4] + car_world[k * 4 + 1] * car_world[k * 4 + 1] + car_world[k * 4 + 2] * car_world[k * 4 + 2]);
            for (int j = 0; j < 3; j++) ax[k][j] = l > 0 ? car_world[k * 4 + j] / l : 0; }
        /* high beam and camera [MC3: spec_headlights 4, 6; spec_round2 A.5]: Remix's eased flash amount hb (0..1) stands in for MC3's flag:
           pitch -0.24 + 0.20 hb, size x (1 + hb) wide and long, height x (1 + 1.008 hb), scene gain 4 - 2 hb. In the bumper camera MC3 moves
           the cone 1.5 m forward; in the other cameras above 60 mph (MC3's vehicle +0x284 [verified: 0xf6629]) each layer grows longer
           at 1 + 2 (falloff - 1). Test aid: MCLR_HIBEAM=0..1 forces hb. */
        extern float g_hibeam, g_car_mph; extern int g_cam_pov, g_dbg;
        float hb = g_hibeam; { static const char *fe; static int fi; if (!fi) { fi = 1; fe = getenv("MCLR_HIBEAM"); } if (fe) hb = (float)atof(fe); }
        hb = hb < 0 ? 0 : hb > 1 ? 1 : hb;
        float aim = -0.239991f + hb * 0.199984f, sxz = 1 + hb, sy = 1 + hb * 1.007972f;
        float fo = (!g_cam_pov && g_car_mph > 60.f) ? 1 + 2 * (1.049986f - 1) : 1.049986f, fwd = 1.259996f + (g_cam_pov ? 1.5f : 0);
        float fw3[3] = {-ax[2][0], -ax[2][1], -ax[2][2]}, pc = cosf(aim), ps = sinf(aim);
        float axis[3], up[3];
        for (int j = 0; j < 3; j++) { axis[j] = fw3[j] * pc + ax[1][j] * ps; up[j] = ax[1][j] * pc - fw3[j] * ps; }
        u.c[3] = 15;
        for (int j = 0; j < 3; j++) { u.a[j] = car_world[12 + j] + ax[1][j] * 0.149996f + fw3[j] * fwd; u.spheres[0][j] = ax[0][j]; u.spheres[1][j] = up[j]; u.spheres[2][j] = axis[j]; }
        const float D = 3.14159265f / 180.f;
        u.b[0] = tanf(33.1f * D); u.b[1] = tanf(14.3f * D) * sy / sxz; u.b[2] = tanf(26.6f * D); u.b[3] = tanf(14.3f * D) * sy / sxz;
        u.e[0] = 31.93f * sxz; u.e[1] = 31.62f * sxz; u.e[2] = 0.909981f; u.e[3] = fo;
        u.spheres[4][0] = 4 - 2 * hb;
        { static u32 n_; if (g_dbg && ++n_ % 600 == 1) LOG("headlights: hibeam %.2f pov %d mph %.0f stretch %d", hb, g_cam_pov, g_car_mph, fo > 1.06f); }
        u.spheres[3][0] = 1.f; u.spheres[3][1] = 0.9f; u.spheres[3][2] = 0.8f;
        /* each volume's share, from MC3's setup [MC3: 0x3cf2d-0x3d17f]: the cones draw with vertex alpha 1.0 (the byte 0xFF) into the 8-bit alpha of a
           half-size buffer, alpha writes only, blend ONE/ONE with the Xbox's signed ops (0xf005 on one face set, 0xf006 on the other). Read as a signed
           byte, 0xFF is one step, so each volume adds or takes away one 8-bit step: 1/255, and pass B doubles it, at most 32/255 = 0.125 where all 16
           cones meet. [likely: the signed ops' arithmetic isn't documented anywhere we found, and emulators run them as plain add and subtract;
           the sign that lights rather than saturates is the one Xbox footage shows.] 1/16 a cone washed the lit area to white [verified: T7 frames,
           work/t7/20261118-112730]; footage at night shows the road only lightly lit [YouTube w29C_M2gK6M, San Diego], and 0.005 matched it by eye
           before this reading. Test aid: MCLR_HL_SHARE overrides. */
        static float share = -1.f;
        if (share < 0) { const char *e = getenv("MCLR_HL_SHARE"); share = e ? (float)atof(e) : 1.f / 255.f; }
        u.spheres[3][3] = share;
        u.c[2] = 0; sc_step(r->cview, fw, fh, sc_mul, none, none, r->dsamp, &u);
        u.c[2] = 1; sc_step(r->cview, fw, fh, sc_add, none, none, r->dsamp, &u);
        memset(u.spheres, 0, sizeof u.spheres); memcpy(u.e, e_keep, sizeof u.e);
    } else if (g_fx_lamps && car_valid && g_fx_night > 0) {
        /* the car's forward axis is its model z [verified: lit area lies ahead in frames] */
        float fx = -car_world[8], fy = -car_world[9], fz = -car_world[10], fl = sqrtf(fx * fx + fy * fy + fz * fz);
        if (fl > 0) { fx /= fl; fy /= fl; fz /= fl; }
        u.c[3] = 2; u.c[2] = 0;
        u.a[0] = car_world[12] + fx * 1.8f; u.a[1] = car_ground + 0.7f; u.a[2] = car_world[14] + fz * 1.8f; u.a[3] = 0.9f * g_fx_night;
        u.b[0] = fx; u.b[1] = fy - 0.09f; u.b[2] = fz; u.b[3] = 75.f;
        { float l = sqrtf(u.b[0] * u.b[0] + u.b[1] * u.b[1] + u.b[2] * u.b[2]); u.b[0] /= l; u.b[1] /= l; u.b[2] /= l; }
        sc_step(r->cview, fw, fh, sc_mul, none, none, r->dsamp, &u);
    }
    t_mark(T_LAMP);
    if (g_fx_mist && (nmist > 0 || sc_nvent > 0)) {
        /* mist strips (glow.c mist_update): blended ones over the frame, then any additive ones added; steam vents after the strips, in the blend */
        int nadd = 0;
        for (int i = 0; i < nmist; i++) nadd += mist[i * 12 + 11] < 0;
        u.c[3] = 16; u.b[3] = (float)nmist; u.b[2] = (float)sc_nvent;
        { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); u.a[3] = (float)fmod(ts.tv_sec + ts.tv_nsec * 1e-9, 1000.0); }
        memcpy(u.spheres, mist, nmist * 48);
        memcpy(u.spheres[42], sc_vent, sizeof sc_vent);
        { extern int g_dbg; static u32 n_; if (g_dbg && ++n_ % 600 == 1) LOG("mist pass: %d strips (%d additive), %d plumes", nmist, nadd, sc_nvent); }
        if (nadd < nmist || sc_nvent) { u.c[2] = 0; sc_step(r->cview, fw, fh, sc_mix, none, none, r->dsamp, &u); }
        if (nadd) { u.c[2] = 1; sc_step(r->cview, fw, fh, sc_add, none, none, r->dsamp, &u); }
        u.c[2] = 0; memset(u.spheres, 0, sizeof u.spheres);
    }
    t_mark(T_MIST);
    if (g_fx_flash && g_fx_flash_level > 0.004f) {
        u.c[3] = 4;
        u.a[0] = 0.11f * g_fx_flash_level; u.a[1] = 0.11f * g_fx_flash_level; u.a[2] = 0.157f * g_fx_flash_level;   /* MC3's glow colour 0.66, 0.66, 0.94, scaled down since the PSP bloom amplifies it */ u.a[3] = 0.1f;
        u.e[0] = g_fx_bolt_x; u.e[1] = g_fx_bolt_seed; u.e[2] = g_fx_flash_level;
        sc_step(r->cview, fw, fh, sc_add, none, none, r->dsamp, &u);
    }
    t_mark(T_FLASH);
    if (g_fx_sun && g_sun_on) {
        /* MC3's sun glow [verified: 0x93fb0, 0x93c80, 0x988a0]: what shows of the sun's square on screen becomes a mask, halved four times so it's soft, and a wide glow is laid over
           through it, so it dims smoothly as buildings cross the sun; the disc itself is depth tested. MC3 writes the mask into frame alpha, copies it to 128 and halves through
           64, 32, 16, 8 (m_numDownSamples 4) inside its targets; the same halvings here, in images of those sizes, from the depth buffer. Its glow texture becomes a falloff. */
        float dir[3] = {g_sun[0], g_sun[1], g_sun[2]};
        float rt[3] = {cam.view[0], cam.view[4], cam.view[8]}, up[3] = {cam.view[1], cam.view[5], cam.view[9]};
        float cp[4], rp[4], up4[4];
        for (int i = 0; i < 4; i++) {
            cp[i] = M[i] * dir[0] + M[4 + i] * dir[1] + M[8 + i] * dir[2];
            rp[i] = cp[i] + (M[i] * rt[0] + M[4 + i] * rt[1] + M[8 + i] * rt[2]) * g_sun[3];
            up4[i] = cp[i] + (M[i] * up[0] + M[4 + i] * up[1] + M[8 + i] * up[2]) * g_sun[3];
        }
        if (cp[3] > 0.01f && rp[3] > 0.01f && up4[3] > 0.01f) {
            float cu = (cp[0] / cp[3] + 1) * 0.5f, cv = (cp[1] / cp[3] + 1) * 0.5f;
            float hu = fabsf((rp[0] / rp[3] + 1) * 0.5f - cu), hv = fabsf((up4[1] / up4[3] + 1) * 0.5f - cv);
            if (cu + hu > 0 && cu - hu < 1 && cv + hv > 0 && cv - hv < 1) {
                static VkImage img[4]; static VkImageView view[4]; static VkDeviceMemory mem[4]; static VkImageLayout lay[4];
                static const int SZ[4] = {64, 32, 16, 8};
                SceneU v = u;
                for (int i = 0; i < 4; i++) {
                    if (!img[i]) { make_image(SZ[i], SZ[i], 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, &img[i], &mem[i], &view[i]); lay[i] = VK_IMAGE_LAYOUT_UNDEFINED; }
                    barrier(F->cmd, img[i], VK_IMAGE_ASPECT_COLOR_BIT, lay[i], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
                    if (i == 0) { v.c[3] = 10; v.e[0] = cu; v.e[1] = cv; v.e[2] = hu; v.e[3] = hv; sc_step(view[0], SZ[0], SZ[0], sc_env, none, none, r->dsamp, &v); }
                    else { v.c[3] = 9; sc_step(view[i], SZ[i], SZ[i], sc_env, view[i - 1], none, r->dsamp, &v); }
                    barrier(F->cmd, img[i], VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                    lay[i] = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                }
                v = u;
                v.c[3] = 11; v.e[0] = cu; v.e[1] = cv; v.e[2] = hu; v.e[3] = hv;
                memcpy(v.a, g_sun + 4, 12); memcpy(v.b, g_sun + 8, 12);
                v.a[3] = g_sun[7] / g_sun[3];
                sc_step(r->cview, fw, fh, sc_add, view[3], none, r->dsamp, &v);
            }
        }
    }
    t_mark(T_SUN);
    /* live reflection images, for the next frame's cars */
    if (g_fx_env) {
        barrier(F->cmd, r->color, VK_IMAGE_ASPECT_COLOR_BIT, r->layout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        r->layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        /* near limit: depth of a point 12 m ahead, so the car itself stays out of its reflection */
        float zc = cam.proj[10] * -12.f + cam.proj[14], wc = cam.proj[11] * -12.f + cam.proj[15];
        float zn = (zc / wc * cam.vps[2] + cam.vpc[2]) / 65535.f;
        RT *er = g_fx_env == 2 && env2_fresh ? rt_find(ENV2_FB) : NULL;
        int live = er != NULL;
        if (live) { barrier(F->cmd, er->color, VK_IMAGE_ASPECT_COLOR_BIT, er->layout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL); er->layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL; }
        for (int i = 0; i < MAX_ENV; i++) {
            Env *e = &envs[i];
            if (!e->used || !e->seen) continue;
            e->seen = 0;
            if (!e->img) {
                make_image(ENV_SIZE, ENV_SIZE, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, &e->img, &e->mem, &e->view);
                e->layout = VK_IMAGE_LAYOUT_UNDEFINED;
                e->ref.img = e->img; e->ref.view = e->view; e->ref.w = ENV_SIZE; e->ref.h = ENV_SIZE;
            }
            barrier(F->cmd, e->img, VK_IMAGE_ASPECT_COLOR_BIT, e->layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            SceneU v = u;
            v.c[0] = u.c[0]; v.c[1] = u.c[1]; v.c[3] = live ? 11 : 0;
            memcpy(v.a, e->l0, 12); memcpy(v.b, e->l1, 12); v.b[3] = 0.85f;
            v.d[0] = cam.proj[0]; v.d[1] = cam.proj[5]; v.d[2] = zn;
            /* clip x -> part of the visible frame */
            v.e[0] = cam.vps[0] / 480.f; v.e[1] = cam.vps[1] / 272.f;
            v.e[2] = (cam.vpc[0] - cam.rt[2]) / 480.f; v.e[3] = (cam.vpc[1] - cam.rt[3]) / 272.f;
            if (live) {
                /* the view's directions to the second camera's: env2_rot x the view's rotation turned back */
                memset(v.fwd, 0, sizeof v.fwd); v.fwd[15] = 1;
                for (int cc = 0; cc < 3; cc++) for (int rw = 0; rw < 3; rw++) {
                    float s = 0;
                    for (int k = 0; k < 3; k++) s += env2_rot[k * 3 + rw] * cam.view[cc * 4 + k];
                    v.fwd[cc * 4 + rw] = s;
                }
                v.d[3] = 0.36397f;       /* 1 / tan(70 degrees) */
            }
            sc_live = live ? er->cview : VK_NULL_HANDLE;
            sc_step(e->view, ENV_SIZE, ENV_SIZE, sc_env, e->src->view, r->cview, r->dsamp, &v);
            sc_live = VK_NULL_HANDLE;
            barrier(F->cmd, e->img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            e->layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            e->ready = 1;
        }
        /* test aid: MCLR_ENV_SHOW=1 puts the second camera's picture on screen, 2 the reflection image built from it */
        { static int show = -1; if (show < 0) { const char *es = getenv("MCLR_ENV_SHOW"); show = es ? atoi(es) : 0; }
          if (show && live && envs[0].ready) {
            barrier(F->cmd, r->color, VK_IMAGE_ASPECT_COLOR_BIT, r->layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            SceneU v = u; v.c[3] = 9;
            sc_step(r->cview, fw, fh, sc_env, show == 1 ? er->cview : envs[0].view, none, r->dsamp, &v);
            r->layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
          } }
    }
    t_mark(T_ENV);
    /* anti-aliasing last, over everything in the 3D scene: the HUD isn't drawn yet */
    if (g_fx_aa) {
        float uvm[2];
        barrier(F->cmd, r->color, VK_IMAGE_ASPECT_COLOR_BIT, r->layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        r->layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        VkTexRef *snap = vk_rt_texture(0x04088000, 480, 272, uvm);
        barrier(F->cmd, r->color, VK_IMAGE_ASPECT_COLOR_BIT, r->layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        r->layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        if (snap) {
            u.c[3] = 5;
            sc_step(r->cview, fw, fh, sc_copy, snap->view, none, r->dsamp, &u);
        }
    }
    t_mark(T_AA);
    /* back for the game's bloom and HUD */
    if (r->layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL) {
        barrier(F->cmd, r->color, VK_IMAGE_ASPECT_COLOR_BIT, r->layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        r->layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    last_valid_reset();
done:
    car_valid = 0; sh_n = 0;
}
/* The frame's camera stays valid through the passes after the scene's (the speed blur), until here */
void vk_scene_frame_end(void) { cam.valid = 0; }

/* Speed blur as MC3 does it (work/mc3/spec_blurmask.md): a half-size copy of the frame carrying a mask in its alpha, from depth when
   driving (blurred near, sharp from 358 m, the sky sharp) and a screen-centred diamond in nitro; then the stretched copies of it,
   weighed by their mask, blended in MC3's order in one pass (a list of iteration alphas, in then out for each); then laid over the
   frame at four times the alpha they gathered, colour only. */
static VkImage bl_img[2]; static VkImageView bl_view[2]; static VkDeviceMemory bl_mem[2]; static VkImageLayout bl_layout[2]; static int bl_w, bl_h;
void vk_speed_blur(const float *alpha, float scale, int diamond, float cx, float cy, float tint) {
    if (!cam.valid || !cur_rt || cur_rt->addr != 0x04088000) return;
    SceneU u; int fw, fh;
    RT *r = sc_begin(&u, &fw, &fh);
    if (!r) return;
    int w, h; fx_size(fw, fh, &w, &h, 960);
    if (w != bl_w || h != bl_h) {
        for (int i = 0; i < 2; i++) {
            if (bl_img[i]) defer_free(bl_img[i], bl_view[i], bl_mem[i]);
            make_image(w, h, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, &bl_img[i], &bl_mem[i], &bl_view[i]);
            bl_layout[i] = VK_IMAGE_LAYOUT_UNDEFINED;
        }
        bl_w = w; bl_h = h;
    }
    VkImageView none = white.view;
    /* A: the frame and its mask */
    barrier(F->cmd, r->color, VK_IMAGE_ASPECT_COLOR_BIT, r->layout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    r->layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier(F->cmd, bl_img[0], VK_IMAGE_ASPECT_COLOR_BIT, bl_layout[0], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    SceneU v = u;
    v.c[3] = 12; v.a[0] = 1.f / 129.f; v.a[1] = 1.f / 358.f; v.a[3] = diamond; memcpy(v.b, cam.cam, 12);
    sc_step(bl_view[0], w, h, sc_env, none, r->cview, r->dsamp, &v);
    barrier(F->cmd, bl_img[0], VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    bl_layout[0] = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    /* B: the iterations */
    barrier(F->cmd, bl_img[1], VK_IMAGE_ASPECT_COLOR_BIT, bl_layout[1], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    v = u; v.c[3] = 13; v.e[0] = cx; v.e[1] = cy; v.e[2] = scale; v.e[3] = tint;
    for (int i = 0; i < 10; i++) v.spheres[i / 2][i % 2] = alpha[i];
    sc_step(bl_view[1], w, h, sc_env, bl_view[0], none, r->dsamp, &v);
    barrier(F->cmd, bl_img[1], VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    bl_layout[1] = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    /* over the frame */
    barrier(F->cmd, r->color, VK_IMAGE_ASPECT_COLOR_BIT, r->layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    r->layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    v = u; v.c[3] = 14;
    sc_step(r->cview, fw, fh, sc_mix, bl_view[1], none, r->dsamp, &v);
    last_valid_reset();
}
