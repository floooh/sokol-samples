@ctype mat4 mat44_t
@ctype vec4 vec4_t

@vs vs
layout(binding=0) uniform vs_params {
    mat4 mvp;
    mat4 model;
};
layout(location=0) in vec4 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec2 texcoord;
out vec3 nrm;
out vec2 uv;

void main() {
    gl_Position = mvp * position;
    nrm = (model * vec4(normal, 0.0)).xyz;
    uv = texcoord;
}
@end

@fs fs
layout(binding=1) uniform fs_params {
    vec4 color;
    float is_wall;  // 1.0: wall with checker pattern, 0.0: normal object
};
in vec3 nrm;
in vec2 uv;
out vec4 frag_color;

void main() {
    // wall: invert normal
    vec3 n = normalize(nrm) * (1.0 - 2.0 * is_wall);
    float light = 0.55 + 0.45 * dot(n, normalize(vec3(0.4, 0.8, 0.6)));
    vec2 c = floor(uv * 6.0);
    float checker = mix(1.0, 0.75 + 0.25 * mod(c.x + c.y, 2.0), is_wall);
    frag_color = vec4(color.rgb * light * checker, 1.0);
}
@end

@program stencilref vs fs
