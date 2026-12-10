$input v_worldPos, v_texcoord0

#include <bgfx_shader.sh>

uniform vec4 u_sectionPlane;
uniform vec4 u_sectionStyle;

vec4 packId24(float rawId)
{
    float id = floor(rawId + 0.5);
    float b0 = mod(id, 256.0);
    float b1 = mod(floor(id / 256.0), 256.0);
    float b2 = mod(floor(id / 65536.0), 256.0);
    float b3 = mod(floor(id / 16777216.0), 256.0);
    return vec4(b0, b1, b2, b3) / 255.0;
}

void main()
{
    if (u_sectionStyle.x > 0.5)
    {
        float dist = dot(v_worldPos, u_sectionPlane.xyz) + u_sectionPlane.w;
        if (dist > 0.0)
            discard;
    }

    // MRT0: 装配节点 InstanceNodeId; MRT1: 子拓扑编码 (TopoKind << 16 | SubShapeIndex, 24-bit 精确无损)
    gl_FragData[0] = packId24(v_texcoord0.x);
    gl_FragData[1] = packId24(v_texcoord0.y);
}
