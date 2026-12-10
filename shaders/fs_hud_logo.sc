$input v_texcoord0

#include <bgfx_shader.sh>

SAMPLER2D(s_logoTex, 0);
// u_logoParams: x = isDarkTheme (0/1), y = alphaScale
uniform vec4 u_logoParams;

void main()
{
    vec4 c = texture2D(s_logoTex, v_texcoord0);
    if (c.a < 0.004)
        discard;

    vec3 rgb = c.rgb;
    if (u_logoParams.x > 0.5)
    {
        float chroma = max(rgb.r, max(rgb.g, rgb.b)) - min(rgb.r, min(rgb.g, rgb.b));
        if (chroma < 0.12)
            rgb = vec3(0.86, 0.90, 0.96);
    }
    gl_FragColor = vec4(rgb, clamp(c.a * u_logoParams.y, 0.0, 1.0));
}
