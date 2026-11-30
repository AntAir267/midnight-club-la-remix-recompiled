/* Included by vk.c. The full-screen glow: bright parts of the frame to a half-size image, blurred across and down, laid
   back over the frame. Runs where the game would draw its own bloom, so the HUD stays out of it. */
#include "glow_vert.h"
#include "glow_frag.h"
typedef struct { float levels[4], uv[4], dir[4], taps[64][4]; } GlowU;
static VkPipeline glow_pipe, glow_add;
static VkSampler glow_samp;
static VkImage glow_img[2]; static VkImageView glow_view[2]; static VkDeviceMemory glow_mem[2];
static int glow_w, glow_h; static VkImageLayout glow_layout[2];
static VkPipeline glow_make(VkShaderModule v, VkShaderModule f, int add) {
    VkPipelineShaderStageCreateInfo st[2] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = v, .pName = "main"},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = f, .pName = "main"}};
    VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkPipelineViewportStateCreateInfo vp = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1};
    VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1.0f};
    VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
    VkPipelineDepthStencilStateCreateInfo ds = {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    /* screen blend: bright areas don't clip */
    VkPipelineColorBlendAttachmentState ba = {.blendEnable = add, .srcColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR, .dstColorBlendFactor = VK_BLEND_FACTOR_ONE, .colorBlendOp = VK_BLEND_OP_ADD,
        .srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO, .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE, .alphaBlendOp = VK_BLEND_OP_ADD, .colorWriteMask = 7};
    VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &ba};
    VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dy = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = dyn};
    VkFormat cf = VK_FORMAT_R8G8B8A8_UNORM;
    VkPipelineRenderingCreateInfo ren = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 1, .pColorAttachmentFormats = &cf};
    VkGraphicsPipelineCreateInfo ci = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &ren, .stageCount = 2, .pStages = st,
        .pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs, .pMultisampleState = &ms,
        .pDepthStencilState = &ds, .pColorBlendState = &cb, .pDynamicState = &dy, .layout = pl};
    VkPipeline p; VKC(vkCreateGraphicsPipelines(dev, pcache, 1, &ci, NULL, &p));
    return p;
}
static void glow_step(VkImageView into, int w, int h, VkPipeline p, VkImageView from, const GlowU *u) {
    VkRenderingAttachmentInfo ca = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = into, .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = p == glow_add ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE, .storeOp = VK_ATTACHMENT_STORE_OP_STORE};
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
    VkDescriptorImageInfo ii = {glow_samp, from, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet wr[2] = {
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .pBufferInfo = &bi},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii}};
    push_ds(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 2, wr);
    vkCmdDraw(c, 3, 1, 0, 0);
    vkCmdEndRendering(c);
}
static void glow_layout_to(int i, VkImageLayout to) {
    if (glow_layout[i] != to) { barrier(F->cmd, glow_img[i], VK_IMAGE_ASPECT_COLOR_BIT, glow_layout[i], to); glow_layout[i] = to; }
}
/* levels: taken off the frame. taps: {offset in half-size pixels of a 640x480 screen, weight}, weights already scaled. */
void vk_glow_over(void);
static int glow_ready;
void vk_glow(const float *levels, const float (*taps)[2], int n) {
    glow_ready = 0;
    if (!cur_rt) return;
    flush_frame_if_full(0, 0, 4 * (sizeof(GlowU) + ubo_align));
    end_pass();
    last_valid_reset();
    RT *r = cur_rt;
    if (!glow_pipe) {
        VkShaderModuleCreateInfo si = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof glow_vert, .pCode = glow_vert};
        VkShaderModule v, f;
        VKC(vkCreateShaderModule(dev, &si, NULL, &v));
        si.codeSize = sizeof glow_frag; si.pCode = glow_frag;
        VKC(vkCreateShaderModule(dev, &si, NULL, &f));
        glow_pipe = glow_make(v, f, 0); glow_add = glow_make(v, f, 1);
        VkSamplerCreateInfo sc = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR,
            .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
        VKC(vkCreateSampler(dev, &sc, NULL, &glow_samp));
    }
    int fw = SC(480), fh = SC(272), w = fw / 2, h = fh / 2;
    if (w > 720) { h = h * 720 / w; w = 720; }      /* a blur: no need for more [verified: 0.58 ms at 6x before] */
    if (SC(r->w) < fw || SC(r->h) < fh) return;
    if (w != glow_w || h != glow_h) {
        for (int i = 0; i < 2; i++) {
            if (glow_img[i]) defer_free(glow_img[i], glow_view[i], glow_mem[i]);
            make_image(w, h, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, &glow_img[i], &glow_mem[i], &glow_view[i]);
            glow_layout[i] = VK_IMAGE_LAYOUT_UNDEFINED;
        }
        glow_w = w; glow_h = h;
    }
    /* MC3's blur works on 320x240. One of its pixels here is h / 240 of ours in both directions, so the glow stays round. */
    float k = h / 240.0f;
    GlowU u; memset(&u, 0, sizeof u);
    if (n > 64) n = 64;
    for (int i = 0; i < n; i++) { u.taps[i][0] = taps[i][0]; u.taps[i][1] = taps[i][1]; }
    memcpy(u.levels, levels, 3 * sizeof(float));
    /* the bright parts */
    if (r->layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
        barrier(F->cmd, r->color, VK_IMAGE_ASPECT_COLOR_BIT, r->layout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        r->layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
    glow_layout_to(0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    u.uv[0] = (float)fw / (SC(r->w)); u.uv[1] = (float)fh / (SC(r->h));
    glow_step(glow_view[0], w, h, glow_pipe, r->cview, &u);
    /* across */
    glow_layout_to(0, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    glow_layout_to(1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    u.uv[0] = u.uv[1] = 1;
    u.dir[0] = k / w; u.dir[1] = 0; u.dir[2] = 1; u.dir[3] = (float)n;
    glow_step(glow_view[1], w, h, glow_pipe, glow_view[0], &u);
    /* down */
    glow_layout_to(1, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    glow_layout_to(0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    u.dir[0] = 0; u.dir[1] = k / h;
    glow_step(glow_view[0], w, h, glow_pipe, glow_view[1], &u);
    glow_layout_to(0, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    glow_ready = 1;
    last_valid_reset();
}
/* The blurred image, over the frame as it is now. */
void vk_glow_over(void) {
    if (!cur_rt || !glow_ready) return;
    glow_ready = 0;
    flush_frame_if_full(0, 0, sizeof(GlowU) + ubo_align);
    end_pass();
    last_valid_reset();
    RT *r = cur_rt;
    if (r->layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL) {
        barrier(F->cmd, r->color, VK_IMAGE_ASPECT_COLOR_BIT, r->layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        r->layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    GlowU u; memset(&u, 0, sizeof u);
    u.uv[0] = u.uv[1] = 1; u.dir[2] = 2;
    glow_step(r->cview, SC(480), SC(272), glow_add, glow_view[0], &u);
    last_valid_reset();
}
