#version 460
// SPDX-License-Identifier: GPL-3.0-or-later

layout(std140, binding = 0) uniform PresentUBO {
    vec4 uv_rect;     // (u0, v0, u1, v1)
    vec4 ndc_rect;    // (x0, y0, x1, y1) in NDC [-1, 1]
    vec4 cursor_info; // (left, top, texel size) in frame pixels; size <= 0 hides it
    vec4 filter_info; // (rcas_sharpness, inv_tex_w, inv_tex_h, enhance_flags)
    vec4 hud_info;    // (bldg_frac [-1=idle, 0..1, 2=READY], unit_frac [-1=idle, 0..1, 2=READY], slowmo, time_s)
    vec4 ui_info; // menu, wheel center, radius or negative status height
    vec4 map_full;
    vec4 map_shown;
    vec4 radar_src;
    vec4 radar_dst;
};

layout(location = 0) out vec2 out_uv;

void main() {
    // Two-triangle quad (6 vertices) or triangle strip (4 vertices):
    // 0: (x0, y0) -> (u0, v0)  top-left
    // 1: (x1, y0) -> (u1, v0)  top-right
    // 2: (x0, y1) -> (u0, v1)  bottom-left
    // 3: (x1, y1) -> (u1, v1)  bottom-right
    int id = gl_VertexID;
    float x = ((id & 1) != 0) ? ndc_rect.z : ndc_rect.x;
    float y = ((id & 2) != 0) ? ndc_rect.w : ndc_rect.y;
    float u = ((id & 1) != 0) ? uv_rect.z : uv_rect.x;
    float v = ((id & 2) != 0) ? uv_rect.w : uv_rect.y;
    gl_Position = vec4(x, y, 0.0, 1.0);
    out_uv = vec2(u, v);
}
