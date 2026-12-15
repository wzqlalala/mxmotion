$input a_position, a_normal, a_color0, a_texcoord0
$output v_worldPos, v_worldNormal, v_clipPos, v_color0, v_texcoord0, v_femBary

#include <bgfx_shader.sh>

uniform vec4 u_baseColor;
uniform vec4 u_sectionStyle;

void main()
{
    vec4 worldPos = mul(u_model[0], vec4(a_position, 1.0));
    vec3 worldNrm = normalize(mul(u_model[0], vec4(a_normal, 0.0)).xyz);
    vec4 clipPos  = mul(u_viewProj, worldPos);
    // 当作为子曲面/整件高亮覆盖通道 (u_sectionStyle.z > 0) 提交时，施加微裁剪深度拉近，
    // 彻底消除非实例化 m_progSolid 与硬件实例化 m_progSolidInstanced 间的 1-ULP 浮点深度精度失配
    if (u_sectionStyle.z > 0.001)
    {
        clipPos.z -= 2.2e-5 * clipPos.w;
    }
    gl_Position   = clipPos;

    v_worldPos    = worldPos.xyz;
    v_worldNormal = worldNrm;
    v_clipPos     = gl_Position;
    v_color0      = vec4(a_color0.rgb * u_baseColor.rgb, a_color0.a * u_baseColor.a);
    v_texcoord0   = a_texcoord0;

    float femMask = floor((max(a_texcoord0.x, 0.0) + 0.1) * 0.25);
    float femB0   = a_texcoord0.x - femMask * 4.0;
    float femB1   = a_texcoord0.y;
    v_femBary     = vec4(femB0, femB1, 1.0 - femB0 - femB1, femMask);
}
