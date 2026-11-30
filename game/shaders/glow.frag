#version 450
/* Full-screen glow: the steps Midnight Club 3 uses, see MC3-UPGRADE.md. dir.z: 0 bright parts, 1 blur, 2 plain copy */
layout(set = 0, binding = 0, std140) uniform U { vec4 levels; vec4 uv; vec4 dir; vec4 taps[64]; };
layout(set = 0, binding = 1) uniform sampler2D t;
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o;
void main() {
    int mode = int(dir.z);
    if (mode == 0) {
        o = vec4(max(texture(t, v_uv).rgb - levels.rgb, 0.0) * 2.0, 1.0);
    } else if (mode == 1) {
        vec3 s = vec3(0.0);
        int n = int(dir.w);
        for (int i = 0; i < n; i++) s += texture(t, v_uv + dir.xy * taps[i].x).rgb * taps[i].y;
        o = vec4(s, 1.0);
    } else {
        o = vec4(texture(t, v_uv).rgb, 1.0);
    }
}
