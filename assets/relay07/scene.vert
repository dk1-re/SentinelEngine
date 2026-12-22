#version 330 core
layout(location=0) in vec3 vertex;
layout(location=1) in vec3 normal;
layout(location=2) in vec2 texcoord;
layout(location=3) in mat4 model;
layout(location=7) in vec4 tint;
layout(location=8) in vec4 surface;
layout(location=9) in vec4 colorFactor;
layout(location=10) in vec2 roughMetal;
layout(location=11) in vec4 joints;
layout(location=12) in vec4 weights;
uniform samplerBuffer poseTable;
mat4 jointMatrix(int k) {
    int n=int(surface.x)+4*k;
    return mat4(texelFetch(poseTable,n),texelFetch(poseTable,n+1),
                texelFetch(poseTable,n+2),texelFetch(poseTable,n+3));
}
uniform mat4 camera;
uniform mat4 sunVP;
out vec3 world;
out vec3 N;
out vec2 uv;
out vec4 shadowCoord;
flat out vec4 base;
flat out vec4 flags;

void main() {
    vec4 p=vec4(vertex,1.0);
    vec3 n=normal;
    if (surface.z < -1.5) {
        mat4 skin=mat4(0);
        for (int i=0;i<4;i++) if (weights[i]>0.0) skin+=jointMatrix(int(joints[i]))*weights[i];
        p=vec4((skin*p).xyz,1.0);
        vec3 unitNormal=mat3(skin)*normal;
        if (dot(unitNormal,unitNormal)>1e-12) n=unitNormal;
    }
    vec4 position = model * p;
    world = position.xyz;
    N = normalize(transpose(inverse(mat3(model))) * n);
    uv = texcoord;
    base = surface.z < 0.0 ? colorFactor : tint;
    if (surface.z < -1.5) base=texelFetch(poseTable,int(surface.y+texcoord.x));
    flags = surface.z < 0.0 ? vec4(0,0,roughMetal) : surface;
    shadowCoord = sunVP * position;
    gl_Position = camera * position;
}
