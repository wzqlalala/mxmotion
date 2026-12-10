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
    // 双面法向修正，保证薄壳与剖切内壁同样清晰受光
    if (dot(N, V) < 0.0)
        N = -N;

    // 构造相机相对正交基（工业 CAD/CAE 头灯跟随三点柔光棚，确保任意旋转视角下曲面均细腻通透）
    vec3 refUp = (abs(V.z) < 0.94) ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 1.0, 0.0);
    vec3 camRight = normalize(cross(refUp, V));
    vec3 camUp    = normalize(cross(V, camRight));

    vec3 Lkey  = normalize(V * 0.62 - camRight * 0.46 + camUp * 0.64);
    vec3 Lfill = normalize(V * 0.48 + camRight * 0.68 - camUp * 0.32);
    vec3 Lrim  = normalize(-V * 0.25 + camUp * 0.88 - camRight * 0.20);

    float ndlKey  = max(dot(N, Lkey),  0.0);
    float ndlFill = max(dot(N, Lfill), 0.0);
    float ndlRim  = max(dot(N, Lrim),  0.0);

    // 柔和半兰伯特漫反射包络，消除背光死黑折带
    float wrapKey = ndlKey * 0.82 + 0.18;

    // 世界空间天顶-地面微弱半球冷暖环境光，维持上下空间方位感
    float hemi = clamp(N.z * 0.5 + 0.5, 0.0, 1.0);
    vec3 hemiAmb = mix(vec3(0.24, 0.26, 0.30), vec3(0.34, 0.37, 0.41), hemi);

    // 双瓣高光（宽柔缎面光泽 + 紧致金属镜面高光）
    vec3 Hkey = normalize(Lkey + V);
    float ndh = max(dot(N, Hkey), 0.0);
    float broadSheen = pow(ndh, 18.0) * mix(0.08, 0.16, metallic);
    float crispSpec  = pow(ndh, mix(46.0, 96.0, metallic)) * mix(0.14, 0.34, metallic);

    // 掠射角微菲涅尔边缘提亮，强化圆柱/圆角过渡立体感
    float fresnel = pow(1.0 - max(dot(N, V), 0.0), 4.0) * 0.075;

    vec3 ambient = baseAlbedo * hemiAmb;
    vec3 diffuse = baseAlbedo * (wrapKey * vec3(0.56, 0.56, 0.55)
                               + ndlFill * vec3(0.20, 0.22, 0.26)
                               + ndlRim  * vec3(0.08, 0.09, 0.11));
    vec3 spec = mix(vec3_splat(1.0), baseAlbedo * 0.35 + vec3_splat(0.65), metallic * 0.4)
              * (broadSheen + crispSpec + fresnel);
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
        // 机械工程剖切封盖面：清爽 45° 斜线剖面阴影纹理
        float scale = max(u_sectionStyle.y, 0.15);
        float coord = (v_worldPos.x + v_worldPos.y + v_worldPos.z) * scale;
        float stripe = abs(fract(coord) - 0.5);
        vec3 capBase = mix(albedo * 0.90, vec3(0.88, 0.66, 0.38), 0.26);
        vec3 capLine = capBase * 0.76;
        vec3 capCol  = mix(capLine, capBase, smoothstep(0.05, 0.13, stripe));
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
