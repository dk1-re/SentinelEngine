#version 330 core
uniform sampler2D scene;
uniform int viewMode;
in vec2 uv;
out vec4 frag;

void main() {
    vec3 color = texture(scene,uv).rgb;
    if (viewMode != 0) {
        frag = vec4(color,1.0);
        return;
    }
    vec2 texel = 1.0/vec2(textureSize(scene,0));
    vec3 bloom = vec3(0);
    for (int i=0; i<12; ++i) {
        float a = float(i)*2.399963;
        vec2 offset = vec2(cos(a),sin(a))*texel*(1.1+float(i)*0.60);
        bloom += max(texture(scene,uv+offset).rgb-0.76, vec3(0))*(1.0-float(i)*0.041);
    }
    color += bloom*0.062;
    vec2 delta = uv - 0.5;
    color *= 1.06-0.55*dot(delta,delta);
    color = 1.0-exp(-color*1.04);
    color = pow(max(color,vec3(0)),vec3(0.49));
    frag = vec4(color,1.0);
}
