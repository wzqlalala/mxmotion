$input v_worldPos, v_worldNormal, v_clipPos, v_color0, v_texcoord0

#include <bgfx_shader.sh>

uniform vec4 u_cameraAndFlags;
uniform vec4 u_sectionPlane;
uniform vec4 u_sectionStyle;
uniform vec4 u_highlightColor;
uniform vec4 u_oitParams;

vec3 shadeTranslucentCad(vec3 baseAlbedo, vec3 N, vec3 V, float metallic, float isBackFace)
{
    if (dot(N, V) < 0.0)
        N = -N;

    vec3 refUp    = (abs(V.z) < 0.94) ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 1.0, 0.0);
    vec3 camRight = normalize(cross(refUp, V));
    vec3 camUp    = normalize(cross(V, camRight));

    vec3 Lkey  = normalize(V * 0.62 - camRight * 0.46 + camUp * 0.64);
    vec3 Lfill = normalize(V * 0.48 + camRight * 0.68 - camUp * 0.32);
    vec3 Lrim  = normalize(-V * 0.25 + camUp * 0.88 - camRight * 0.20);

    float ndlKey  = max(dot(N, Lkey),  0.0);
    float ndlFill = max(dot(N, Lfill), 0.0);
    float ndlRim  = max(dot(N, Lrim),  0.0);
    float wrapKey = ndlKey * 0.80 + 0.20;

    float hemi    = clamp(N.z * 0.5 + 0.5, 0.0, 1.0);
    vec3 hemiAmb  = mix(vec3(0.26, 0.29, 0.33), vec3(0.36, 0.39, 0.44), hemi);

    vec3 Hkey = normalize(Lkey + V);
    float ndh = max(dot(N, Hkey), 0.0);
    float specMask   = mix(1.0, 0.22, isBackFace);
    float broadSheen = pow(ndh, 20.0) * mix(0.07, 0.14, metallic) * specMask;
    float crispSpec  = pow(ndh, mix(48.0, 92.0, metallic)) * mix(0.12, 0.28, metallic) * specMask;
    float fresnel    = pow(1.0 - max(dot(N, V), 0.0), 3.6) * 0.11 * specMask;

    vec3 ambient = baseAlbedo * hemiAmb;
    vec3 diffuse = baseAlbedo * (wrapKey * vec3(0.55, 0.55, 0.54)
                               + ndlFill * vec3(0.21, 0.23, 0.27)
                               + ndlRim  * vec3(0.08, 0.09, 0.11));
    vec3 spec = (broadSheen + crispSpec + fresnel) * vec3_splat(1.0);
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

    vec3 V = normalize(u_cameraAndFlags.xyz - v_worldPos);
    vec3 N = normalize(v_worldNormal);
    vec3 albedo = mix(v_color0.rgb, u_highlightColor.rgb, u_sectionStyle.z);
    vec3 lit = shadeTranslucentCad(albedo, N, V, u_sectionStyle.w, u_oitParams.z);

    float alpha = clamp(v_color0.a * max(u_oitParams.y, 0.05), 0.03, 0.96);

    float mode = u_cameraAndFlags.w;
    if (mode > 3.5)
    {
        float pxScale  = max(u_highlightColor.a, 1.0);
        bool  featOnly = (mode > 4.5);

        float m  = floor((max(v_texcoord0.x, 0.0) + 1.0) * 0.25);
        float b0 = clamp(v_texcoord0.x - m * 4.0, 0.0, 1.0);
        float b1 = clamp(v_texcoord0.y, 0.0, 1.0);
        vec3 bary = vec3(b0, b1, clamp(1.0 - b0 - b1, 0.0, 1.0));

        float s2 = floor(m / 16.0);
        float r2 = m - s2 * 16.0;
        float s1 = floor(r2 / 4.0);
        float s0 = r2 - s1 * 4.0;

        vec3 bx   = dFdx(bary);
        vec3 by   = dFdy(bary);
        vec3 grad = max(sqrt(bx * bx + by * by), vec3_splat(1.0e-6));
        vec3 dPx  = (bary / grad) / pxScale;
        float triSizePx = (1.0 / max(max(grad.x, grad.y), grad.z)) / pxScale;
        float ndv = abs(dot(N, V));

        float elemFade = smoothstep(0.95, 1.9, triSizePx)
                       * smoothstep(0.10, 0.34, ndv)
                       * mix(1.0, 0.35, u_oitParams.z);
        float featFade = smoothstep(0.85, 2.3, triSizePx) * mix(1.0, 0.45, u_oitParams.z);

        float wElem = 0.0;
        float wFeat = 0.0;
        if (s0 > 1.5)      wFeat = max(wFeat, (1.0 - smoothstep(0.46, 1.18, dPx.x)) * featFade);
        else if (s0 > 0.5 && !featOnly) wElem = max(wElem, (1.0 - smoothstep(0.28, 0.92, dPx.x)) * elemFade);
        if (s1 > 1.5)      wFeat = max(wFeat, (1.0 - smoothstep(0.46, 1.18, dPx.y)) * featFade);
        else if (s1 > 0.5 && !featOnly) wElem = max(wElem, (1.0 - smoothstep(0.28, 0.92, dPx.y)) * elemFade);
        if (s2 > 1.5)      wFeat = max(wFeat, (1.0 - smoothstep(0.46, 1.18, dPx.z)) * featFade);
        else if (s2 > 0.5 && !featOnly) wElem = max(wElem, (1.0 - smoothstep(0.28, 0.92, dPx.z)) * elemFade);

        vec3 edgeTint = mix(lit * 0.36, vec3(0.16, 0.24, 0.34), 0.65);
        float edgeW   = clamp(max(wElem * 0.48, wFeat * 0.76), 0.0, 1.0);
        lit   = mix(lit, edgeTint, edgeW);
        alpha = clamp(alpha + edgeW * alpha * 0.45, 0.03, 0.96);
    }

    float depth = clamp(v_clipPos.z / max(v_clipPos.w, 1e-4), 0.0, 1.0);
    // 平滑单调指数深度权重：消除高幂次分式在正交投影下的万倍权重断崖与壳体三角片跳变
    float weight = max(alpha, 0.04) * exp(-2.2 * depth) * 3.0;

    gl_FragData[0] = vec4(lit * alpha, alpha) * weight;
    gl_FragData[1] = vec4_splat(alpha);
}
