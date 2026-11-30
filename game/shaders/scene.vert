#version 450
layout(location = 0) out vec2 v_uv;
layout(std140, set = 0, binding = 0) uniform U { mat4 inv; mat4 fwd; vec4 a, b, c, d, e, f; vec4 spheres[16]; };
void main() {
    vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    v_uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
