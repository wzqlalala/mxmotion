$input a_position, a_color0, a_texcoord0
$output v_worldPos, v_clipPos, v_color0, v_texcoord0

#include <bgfx_shader.sh>

uniform vec4 u_baseColor;
// u_edgeParams: x = clipZBias (e.g. 0.00035), y = dashDensity, z = alphaScale, w = unused
uniform vec4 u_edgeParams;
uniform vec4 u_edgeScreenOffset;

void main()
{
    vec4 worldPos = mul(u_model[0], vec4(a_position, 1.0));
    vec4 clipPos  = mul(u_viewProj, worldPos);
    // 屏幕空间亚像素偏移加粗 + 齐次裁剪空间微深度拉近，根除 B-Rep 边线过细与 Z-Fighting 闪烁
    clipPos.xy   += u_edgeScreenOffset.xy * clipPos.w;
    clipPos.z    -= u_edgeParams.x * clipPos.w;
    gl_Position   = clipPos;

    v_worldPos    = worldPos.xyz;
    v_clipPos     = clipPos;
    v_color0      = vec4(a_color0.rgb * u_baseColor.rgb, a_color0.a * u_baseColor.a * u_edgeParams.z);
    v_texcoord0   = a_texcoord0;
}
