$input v_worldPos, v_worldNormal, v_clipPos, v_color0, v_texcoord0

#include <bgfx_shader.sh>

// u_cameraAndFlags: xyz = cameraEyeWorld, w = mode (0=normal shaded, 1=flat unlit/gizmo, 2=section cap pass)
uniform vec4 u_cameraAndFlags;
// u_sectionPlane: xyz = unit normal pointing to clipped half-space, w = -dot(n, pointOnPlane)
uniform vec4 u_sectionPlane;
// u_sectionStyle: x = sectionEnabled (0/1), y = hatchScale, z = highlightMix (0..1), w = metallic
uniform vec4 u_sectionStyle;
uniform vec4 u_highlightColor;

vec3 shadeStudioCad(vec3 baseAlbedo, vec3 N, vec3 V, float metallic)
{
    // 工业 CAE Studio 三灯照明（主顶前暖白光 + 侧冷蓝补光 + 底部环境反光）
    vec3 L1 = normalize(vec3(0.45, -0.55, 0.70));
    vec3 L2 = normalize(vec3(-0.65, 0.35, 0.55));
    vec3 L3 = normalize(vec3(0.05, 0.80, -0.55));

    // 双面法向修正，保证薄壳与剖切内壁同样清晰受光
    if (dot(N, V) < 0.0)
        N = -N;

    float ndl1 = max(dot(N, L1), 0.0);
    float ndl2 = max(dot(N, L2), 0.0);
    float ndl3 = max(dot(N, L3), 0.0);

    vec3 H1 = normalize(L1 + V);
    vec3 H2 = normalize(L2 + V);
    float specPower = mix(28.0, 72.0, metallic);
    float spec1 = pow(max(dot(N, H1), 0.0), specPower) * mix(0.22, 0.48, metallic);
    float spec2 = pow(max(dot(N, H2), 0.0), specPower * 0.6) * 0.12;

    // 菲涅尔轮廓微增亮，增强圆柱/圆角特征空间层次
    float fresnel = pow(1.0 - max(dot(N, V), 0.0), 3.5) * 0.10;

    vec3 ambient = baseAlbedo * vec3(0.28, 0.30, 0.33);
    vec3 diffuse = baseAlbedo * (ndl1 * vec3(0.62, 0.61, 0.59)
                               + ndl2 * vec3(0.24, 0.27, 0.32)
                               + ndl3 * vec3(0.12, 0.13, 0.15));
    vec3 spec    = vec3_splat(spec1 + spec2 + fresnel);
    return clamp(ambient + diffuse + spec, 0.0, 1.0);
}

void main()
{
    if (u_sectionStyle.x > 0.5)
    {
        float dist = dot(v_worldPos, u_sectionPlane.xyz) + u_sectionPlane.w;
        if (dist > 0.0)
            discard;
    }

    float mode = u_cameraAndFlags.w;
    vec3 albedo = mix(v_color0.rgb, u_highlightColor.rgb, u_sectionStyle.z);

    if (mode > 1.5)
    {
        // 机械工程剖切封盖面：45° 斜线剖面阴影纹理
        float scale = max(u_sectionStyle.y, 0.15);
        float coord = (v_worldPos.x + v_worldPos.y + v_worldPos.z) * scale;
        float stripe = abs(fract(coord) - 0.5);
        vec3 capBase = mix(albedo * 0.88, vec3(0.96, 0.52, 0.22), 0.35);
        vec3 capLine = capBase * 0.68;
        vec3 capCol  = mix(capLine, capBase, smoothstep(0.06, 0.14, stripe));
        gl_FragColor = vec4(capCol, 1.0);
        return;
    }

    if (mode > 0.5)
    {
        gl_FragColor = vec4(albedo, v_color0.a);
        return;
    }

    vec3 V = normalize(u_cameraAndFlags.xyz - v_worldPos);
    vec3 N = normalize(v_worldNormal);
    vec3 lit = shadeStudioCad(albedo, N, V, u_sectionStyle.w);
    gl_FragColor = vec4(lit, v_color0.a);
}
