$input a_position, a_color0, a_texcoord0, i_data0, i_data1, i_data2, i_data3, i_data4
$output v_worldPos, v_clipPos, v_color0, v_texcoord0

#include <bgfx_shader.sh>

uniform vec4 u_baseColor;
uniform vec4 u_edgeParams;

void main()
{
    mat4 model    = mtxFromCols(i_data0, i_data1, i_data2, i_data3);
    vec4 worldPos = mul(model, vec4(a_position, 1.0));
    vec4 clipPos  = mul(u_viewProj, worldPos);
    clipPos.z    -= u_edgeParams.x * clipPos.w;
    gl_Position   = clipPos;

    v_worldPos    = worldPos.xyz;
    v_clipPos     = clipPos;
    float instAlpha = clamp(abs(i_data4.a), 0.15, 1.0);
    v_color0      = vec4(u_baseColor.rgb, u_baseColor.a * instAlpha * u_edgeParams.z);
    v_texcoord0   = a_texcoord0;
}
