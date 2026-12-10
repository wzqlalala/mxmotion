$input v_worldPos, v_clipPos, v_color0, v_texcoord0

#include <bgfx_shader.sh>

uniform vec4 u_sectionPlane;
uniform vec4 u_sectionStyle;
uniform vec4 u_edgeParams;

void main()
{
    if (u_sectionStyle.x > 0.5)
    {
        float dist = dot(v_worldPos, u_sectionPlane.xyz) + u_sectionPlane.w;
        if (dist > 0.0)
            discard;
    }

    // u_edgeParams.y > 0 时绘制隐藏线虚线 (HLR Dashed Hidden Edges)
    if (u_edgeParams.y > 0.01)
    {
        float phase = fract(v_texcoord0.x * u_edgeParams.y);
        if (phase > 0.55)
            discard;
    }

    gl_FragColor = v_color0;
}
