#version 330 core
in vec3 world;
in vec3 N;
in vec2 uv;
in vec4 shadowCoord;
flat in vec4 base;
flat in vec4 flags;
uniform vec3 sun;
uniform vec3 eye;
uniform float clockTime;
uniform sampler2DShadow shadowMap;
uniform sampler2D paint;
uniform sampler2D visibility;
uniform int lightCount;
uniform vec4 lightPos[16];
uniform vec4 lightColor[16];
uniform int coneCount;
uniform int viewMode;
uniform vec4 coneAxis[8];
uniform vec4 coneParams[8];
out vec4 result;

float sunVisibility(vec3 n) {
    vec3 p = shadowCoord.xyz / shadowCoord.w * 0.5 + 0.5;
    if (any(greaterThan(abs(p - 0.5), vec3(0.5)))) return 1.0;
    float bias = max(0.00016, 0.00058 * (1.0 - dot(n,sun)));
    float sum = 0.0;
    vec2 texel = 1.0 / vec2(textureSize(shadowMap,0));
    for (int y=-1; y<=1; ++y) {
        for (int x=-1; x<=1; ++x) {
            sum += texture(shadowMap, vec3(p.xy+vec2(x,y)*texel*1.25, p.z-bias));
        }
    }
    return sum / 9.0;
}

// The one-dimensional distance field for each cone is raycast by the same
// collision space used for gameplay. Interpolate angular samples on the GPU.
vec3 scans(vec2 position) {
    vec3 light = vec3(0);
    for (int i=0; i<coneCount; ++i) {
        vec2 delta = position - coneAxis[i].xy;
        float r = length(delta);
        if (r > coneParams[i].y || r < 0.01) continue;
        vec2 axis = coneAxis[i].zw;
        float a = atan(axis.x*delta.y - axis.y*delta.x, dot(axis,delta));
        float arc = a / coneParams[i].x;
        if (abs(arc) >= 1.0) continue;
        float u = (0.5 + 127.0*(arc*0.5+0.5))/128.0;
        float range = texture(visibility,vec2(u,(float(i)+0.5)/8.0)).r;
        if (r > range) continue;
        float rim = min(range-r, (1.0-abs(arc))*r);
        float intensity = 0.12 + 0.45*(1.0-r/coneParams[i].y);
        intensity += 0.55*(1.0-smoothstep(0.01,0.07,rim));
        intensity += 0.15*smoothstep(0.96,1.0,cos(6.0*r-clockTime*5.0));
        light += vec3(1.0,0.065,0.02) * intensity * (1.0+coneParams[i].z);
    }
    return light;
}

const float pi = 3.14159265;
float masking(float cosTheta, float k) {
    return cosTheta / max(cosTheta * (1.0-k) + k, 0.0001);
}
// Cook-Torrance with GGX distribution, Schlick Fresnel and Smith masking.
vec3 shade(vec3 albedo, vec3 n, vec3 v, vec3 l, float rough, float metal) {
    float nl=max(0.0,dot(n,l)), nv=max(0.001,dot(n,v));
    if (nl<=0.0) return vec3(0);
    vec3 h=normalize(l+v);
    float nh=max(0.0,dot(n,h));
    float a2=rough*rough*rough*rough;
    float div=nh*nh*(a2-1.0)+1.0;
    float D=a2/max(pi*div*div,0.000001);
    float k=(rough+1.0)*(rough+1.0)*0.125;
    vec3 f0=mix(vec3(0.04),albedo,metal);
    vec3 F=f0+(1.0-f0)*pow(1.0-clamp(dot(v,h),0.0,1.0),5.0);
    float G=masking(nv,k)*masking(nl,k);
    vec3 spec=D*G*F/max(4.0*nl*nv,0.0001);
    return nl*((1.0-F)*(1.0-metal)*albedo/pi+spec);
}
void main() {
    vec3 n = normalize(N);
    vec3 v = normalize(eye-world);
    vec3 pigment = base.rgb;
    if (flags.x > 0.0) pigment *= texture(paint,uv*flags.x).rgb;
    float shadow = sunVisibility(n);
    if (viewMode == 1) {
        result = vec4(0.5*n+0.5,1.0);
        return;
    }
    if (viewMode == 2) {
        float diffuse = max(dot(n,sun),0.0);
        result = vec4(vec3(0.18 + 0.18*diffuse + shadow*0.62*diffuse),1.0);
        return;
    }
    if (viewMode == 3) { result=vec4(flags.z,flags.w,0.08,1.0); return; }
    if (flags.z>0.0) {
        float rough=clamp(flags.z,0.10,1.0),metal=clamp(flags.w,0.0,1.0);
        vec3 sky=mix(vec3(0.10,0.12,0.22),vec3(0.41,0.55,0.76),n.y*0.5+0.5);
        float edge=pow(1.0-clamp(dot(n,v),0.0,1.0),3.0);
        vec3 rgb=pigment*sky*(0.64-0.29*metal)+vec3(0.09,0.20,0.26)*edge*(0.42+metal);
        rgb+=vec3(3.8,3.46,3.06)*shadow*shade(pigment,n,v,sun,rough,metal);
        for (int i=0;i<lightCount;i++) {
            vec3 d=lightPos[i].xyz-world;
            float r2=dot(d,d);
            float t=r2/(lightPos[i].w*lightPos[i].w);
            if (t>=1.0 || r2<0.00001) continue;
            float attenuation=(1.0-t)*(1.0-t)/(1.0+r2);
            rgb+=shade(pigment,n,v,normalize(d),rough,metal)*lightColor[i].rgb*attenuation;
        }
        result=vec4(rgb+pigment*base.a,1.0);
        return;
    }
    float lambert = max(dot(n,sun),0.0);
    float spec = pow(max(0.0,dot(normalize(v+sun),n)),48.0);
    float horizon = 0.5+0.5*n.y;
    vec3 sky = mix(vec3(0.12,0.18,0.28),vec3(0.30,0.43,0.68),horizon);
    vec3 light = sky + shadow * lambert * vec3(1.10,1.05,0.98);
    vec3 shine = vec3(0.07 * spec * shadow);
    float rim = pow(1.0-clamp(dot(n,v),0.0,1.0),4.0);
    shine += vec3(0.025,0.055,0.09) * rim;
    for (int i=0; i<lightCount; ++i) {
        vec3 toLight = lightPos[i].xyz-world;
        float distance2 = dot(toLight,toLight);
        float radius = lightPos[i].w;
        if (distance2 > radius*radius) continue;
        vec3 l = toLight*inversesqrt(max(distance2,0.0001));
        float falloff = max(1.0-sqrt(distance2)/radius,0.0);
        vec3 local = lightColor[i].rgb * falloff * falloff;
        light += local * max(0.0,dot(n,l));
        shine += local * (0.014+0.19*pow(max(dot(n,normalize(l+v)),0.0),18.0));
    }
    vec3 rgb = pigment*light + shine + base.rgb*base.a;
    if (world.y < -0.28) rgb = pigment*sky + base.rgb*base.a;
    if (flags.y > 0.5) {
        rgb += scans(world.xz);
        vec2 border = min(uv,1.0-uv);
        rgb *= 0.79 + 0.21*smoothstep(0.0,0.027,min(border.x,border.y));
        float perimeter = min(15.0-abs(world.x),9.0-abs(world.z));
        rgb *= 0.54 + 0.46*smoothstep(0.0,2.4,perimeter);
    }
    result = vec4(rgb,1.0);
}
