#version 450
layout(set = 0, binding = 0, std140) uniform U { vec4 levels; vec4 uv; vec4 dir; vec4 taps[64]; };
layout(location = 0) out vec2 v_uv;
void main() {
    vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    v_uv = p * uv.xy;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
