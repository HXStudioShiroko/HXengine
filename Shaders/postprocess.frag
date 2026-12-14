#version 450

layout(set = 0, binding = 0) uniform sampler2D sceneColor;

layout(push_constant) uniform PushConstants {
    vec4 params; // xy resolution, z time, w enabled
} push;

layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 outColor;

vec3 ACESFilm(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main() {
    if (push.params.w < 0.5) {
        outColor = texture(sceneColor, vUV);
        return;
    }
    vec2 uv = vUV;
    float aberration = 0.0018 * (1.0 + length(uv - 0.5) * 2.0);
    vec3 color;
    color.r = texture(sceneColor, uv + vec2(aberration, 0.0)).r;
    color.g = texture(sceneColor, uv).g;
    color.b = texture(sceneColor, uv - vec2(aberration, 0.0)).b;

    // Cheap 8-tap bloom approximation around highlights.
    vec3 bloom = vec3(0.0);
    vec2 texel = 1.0 / push.params.xy;
    for (int i = 0; i < 8; ++i) {
        float angle = float(i) * 0.785398;
        vec2 offset = vec2(cos(angle), sin(angle)) * texel * 6.0;
        vec3 sampleColor = texture(sceneColor, uv + offset).rgb;
        bloom += max(sampleColor - vec3(0.65), vec3(0.0));
    }
    color += bloom * 0.075;

    float vignette = smoothstep(0.85, 0.25, length(uv - 0.5));
    color *= mix(0.72, 1.0, vignette);
    color = pow(ACESFilm(color), vec3(1.0 / 2.2));
    outColor = vec4(color, 1.0);
}
