vec3 v_worldPos    : TEXCOORD0 = vec3(0.0, 0.0, 0.0);
vec3 v_worldNormal : TEXCOORD1 = vec3(0.0, 0.0, 1.0);
vec4 v_clipPos     : TEXCOORD2 = vec4(0.0, 0.0, 0.0, 1.0);
vec2 v_texcoord0   : TEXCOORD3 = vec2(0.0, 0.0);
vec4 v_femBary     : TEXCOORD4 = vec4(1.0, 1.0, 1.0, 0.0);
vec4 v_color0      : COLOR0    = vec4(0.75, 0.78, 0.82, 1.0);

vec3 a_position    : POSITION;
vec3 a_normal      : NORMAL;
vec4 a_color0      : COLOR0;
vec2 a_texcoord0   : TEXCOORD0;

vec4 i_data0       : TEXCOORD31;
vec4 i_data1       : TEXCOORD30;
vec4 i_data2       : TEXCOORD29;
vec4 i_data3       : TEXCOORD28;
vec4 i_data4       : TEXCOORD27;
