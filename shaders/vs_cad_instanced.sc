$input a_position, a_normal, a_color0, a_texcoord0, i_data0, i_data1, i_data2, i_data3, i_data4
$output v_worldPos, v_worldNormal, v_clipPos, v_color0, v_texcoord0, v_femBary

#include <bgfx_shader.sh>

void main()
{
    mat4 model    = mtxFromCols(i_data0, i_data1, i_data2, i_data3);
    vec4 worldPos = mul(model, vec4(a_position, 1.0));
    vec3 worldNrm = normalize(mul(model, vec4(a_normal, 0.0)).xyz);
    gl_Position   = mul(u_viewProj, worldPos);

    v_worldPos    = worldPos.xyz;
    v_worldNormal = worldNrm;
    v_clipPos     = gl_Position;
    // i_data4.rgb = 实例覆盖色 (若 i_data4.a < 0 则使用原型顶点色 a_color0.rgb，abs(i_data4.a) 为不透明度)
    vec3 rgb      = (i_data4.a < 0.0) ? a_color0.rgb : i_data4.rgb;
    float alpha   = abs(i_data4.a);
    v_color0      = vec4(rgb, alpha);
    v_texcoord0   = a_texcoord0;

    float femMask = floor((max(a_texcoord0.x, 0.0) + 0.1) * 0.25);
    float femB0   = a_texcoord0.x - femMask * 4.0;
    float femB1   = a_texcoord0.y;
    v_femBary     = vec4(femB0, femB1, 1.0 - femB0 - femB1, femMask);
}
