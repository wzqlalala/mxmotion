$input v_worldPos, v_worldNormal, v_clipPos, v_color0, v_texcoord0

#include <bgfx_shader.sh>

uniform vec4 u_cameraAndFlags;
uniform vec4 u_sectionPlane;
uniform vec4 u_sectionStyle;
uniform vec4 u_highlightColor;

void main()
{
    if (u_sectionStyle.x > 0.5)
    {
        float dist = dot(v_worldPos, u_sectionPlane.xyz) + u_sectionPlane.w;
        if (dist > 0.0)
            discard;
    }

    vec3 V = normalize(u_cameraAndFlags.xyz - v_worldPos);
    vec3 N = normalize(v_worldNormal);
    if (dot(N, V) < 0.0)
        N = -N;

    vec3 L1 = normalize(vec3(0.45, -0.55, 0.70));
    vec3 L2 = normalize(vec3(-0.65, 0.35, 0.55));
    vec3 H1 = normalize(L1 + V);

    vec3 albedo = mix(v_color0.rgb, u_highlightColor.rgb, u_sectionStyle.z);
    float ndl1 = max(dot(N, L1), 0.0);
    float ndl2 = max(dot(N, L2), 0.0);
    float spec = pow(max(dot(N, H1), 0.0), 42.0) * 0.32;
    vec3 lit = clamp(albedo * (0.32 + 0.56 * ndl1 + 0.22 * ndl2) + vec3_splat(spec), 0.0, 1.0);

    float alpha = clamp(v_color0.a, 0.04, 0.96);
    float depth = clamp(v_clipPos.z / max(v_clipPos.w, 1e-4), 0.0, 1.0);
    // Weighted Blended OIT (McGuire & Bavoil) 深度权重函数：消除多层半透明壳体旋转跳变
    float weight = alpha * clamp(0.03 / (1e-5 + pow(depth * 1.4, 4.0)), 0.01, 3000.0);

    gl_FragData[0] = vec4(lit * alpha, alpha) * weight;
    gl_FragData[1] = vec4_splat(alpha);
}
