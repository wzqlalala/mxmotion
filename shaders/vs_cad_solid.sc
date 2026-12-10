$input a_position, a_normal, a_color0, a_texcoord0
$output v_worldPos, v_worldNormal, v_clipPos, v_color0, v_texcoord0

#include <bgfx_shader.sh>

uniform vec4 u_baseColor;

void main()
{
    vec4 worldPos = mul(u_model[0], vec4(a_position, 1.0));
    vec3 worldNrm = normalize(mul(u_model[0], vec4(a_normal, 0.0)).xyz);
    gl_Position   = mul(u_viewProj, worldPos);

    v_worldPos    = worldPos.xyz;
    v_worldNormal = worldNrm;
    v_clipPos     = gl_Position;
    v_color0      = vec4(a_color0.rgb * u_baseColor.rgb, a_color0.a * u_baseColor.a);
    v_texcoord0   = a_texcoord0;
}
