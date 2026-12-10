$input a_position, a_texcoord0
$output v_worldPos, v_texcoord0

#include <bgfx_shader.sh>

// u_pickEntity: x = instanceNodeId, y = encodedSubShape ((topoKind << 16) | subId), z = clipZBias, w = useVertexSubId (0/1)
uniform vec4 u_pickEntity;

void main()
{
    vec4 worldPos = mul(u_model[0], vec4(a_position, 1.0));
    vec4 clipPos  = mul(u_viewProj, worldPos);
    clipPos.z    -= u_pickEntity.z * clipPos.w;
    gl_Position   = clipPos;

    v_worldPos    = worldPos.xyz;
    float subCode = (u_pickEntity.w > 0.5) ? a_texcoord0.y : u_pickEntity.y;
    v_texcoord0   = vec2(u_pickEntity.x, subCode);
}
