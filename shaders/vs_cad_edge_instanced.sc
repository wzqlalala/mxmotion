$input a_position, a_color0, a_texcoord0, i_data0, i_data1, i_data2, i_data3, i_data4
$output v_worldPos, v_clipPos, v_color0, v_texcoord0

#include <bgfx_shader.sh>

uniform vec4 u_baseColor;
uniform vec4 u_edgeParams;
uniform vec4 u_edgeScreenOffset;

void main()
{
    mat4 model    = mtxFromCols(i_data0, i_data1, i_data2, i_data3);
    vec4 worldPos = mul(model, vec4(a_position, 1.0));
    vec4 clipPos  = mul(u_viewProj, worldPos);
    clipPos.xy   += u_edgeScreenOffset.xy * clipPos.w;
    clipPos.z    -= u_edgeParams.x * clipPos.w;
    gl_Position   = clipPos;

    v_worldPos    = worldPos.xyz;
    v_clipPos     = clipPos;
    float instAlpha = clamp(abs(i_data4.a), 0.15, 1.0);
    // u_edgeParams.w > 0.5 时乘以逐顶点颜色 a_color0（供多点耦合 RBE2/RBE3 蜘蛛网与彩色一维单元实例化绘制）
    vec3 lineRgb    = (u_edgeParams.w > 0.5) ? (a_color0.rgb * u_baseColor.rgb) : u_baseColor.rgb;
    float lineAlpha = ((u_edgeParams.w > 0.5) ? (a_color0.a * u_baseColor.a) : u_baseColor.a) * instAlpha * u_edgeParams.z;
    v_color0        = vec4(lineRgb, lineAlpha);
    v_texcoord0     = a_texcoord0;
}
