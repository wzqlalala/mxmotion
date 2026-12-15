$input a_position, a_normal, a_color0, a_texcoord0, i_data0, i_data1, i_data2, i_data3, i_data4
$output v_worldPos, v_worldNormal, v_clipPos, v_color0, v_texcoord0

#include <bgfx_shader.sh>

// u_oitParams: x = clipZBias (背面微推远防共面贴合面Z冲突 / 正面微拉近), y = alphaScale, z = isBackFacePass, w = unused
uniform vec4 u_oitParams;

void main()
{
    mat4 model    = mtxFromCols(i_data0, i_data1, i_data2, i_data3);
    vec4 worldPos = mul(model, vec4(a_position, 1.0));
    vec3 worldNrm = normalize(mul(model, vec4(a_normal, 0.0)).xyz);
    vec4 clipPos  = mul(u_viewProj, worldPos);
    clipPos.z    += u_oitParams.x * clipPos.w;
    gl_Position   = clipPos;

    v_worldPos    = worldPos.xyz;
    v_worldNormal = worldNrm;
    v_clipPos     = clipPos;
    vec3 rgb      = (i_data4.a < 0.0) ? a_color0.rgb : i_data4.rgb;
    float alpha   = abs(i_data4.a);
    v_color0      = vec4(rgb, alpha);
    v_texcoord0   = a_texcoord0;
}
