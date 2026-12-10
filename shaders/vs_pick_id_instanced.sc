$input a_position, a_texcoord0, i_data0, i_data1, i_data2, i_data3, i_data4
$output v_worldPos, v_texcoord0

#include <bgfx_shader.sh>

// i_data4.x = instanceNodeId, a_texcoord0.y = encodedSubShape ((topoKind << 16) | subId)
uniform vec4 u_pickEntity;

void main()
{
    mat4 model    = mtxFromCols(i_data0, i_data1, i_data2, i_data3);
    vec4 worldPos = mul(model, vec4(a_position, 1.0));
    vec4 clipPos  = mul(u_viewProj, worldPos);
    clipPos.z    -= u_pickEntity.z * clipPos.w;
    gl_Position   = clipPos;

    v_worldPos    = worldPos.xyz;
    float subCode = (u_pickEntity.w > 0.5) ? a_texcoord0.y : u_pickEntity.y;
    v_texcoord0   = vec2(i_data4.x, subCode);
}
