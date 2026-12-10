$input v_texcoord0

#include <bgfx_shader.sh>

uniform vec4 u_skyTopColor;
uniform vec4 u_skyBottomColor;

void main()
{
    float t = clamp(v_texcoord0.y, 0.0, 1.0);
    // 微 S 曲线插值，消除中段条带感
    float s = smoothstep(0.0, 1.0, t);
    vec3 col = mix(u_skyTopColor.rgb, u_skyBottomColor.rgb, s);
    gl_FragColor = vec4(col, 1.0);
}
