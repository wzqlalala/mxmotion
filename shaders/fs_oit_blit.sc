$input v_texcoord0

#include <bgfx_shader.sh>

SAMPLER2D(s_oitAccum,   0);
SAMPLER2D(s_oitReveal,  1);

void main()
{
    vec4  accum   = texture2D(s_oitAccum,  v_texcoord0);
    float reveal  = texture2D(s_oitReveal, v_texcoord0).x;
    // reveal 在 BGFX_STATE_BLEND_ZERO, BGFX_STATE_BLEND_INV_SRC_COLOR 下保存 prod(1 - alpha_i)
    float opacity = clamp(1.0 - reveal, 0.0, 1.0);
    if (opacity < 1e-4)
        discard;
    vec3 avgColor = accum.rgb / max(accum.a, 1e-4);
    gl_FragColor  = vec4(avgColor, opacity);
}
