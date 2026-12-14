#version 450

layout(set = 0, binding = 0) uniform sampler2D albedo;

layout(location = 0) in vec4 vColor;
layout(location = 1) in vec2 vUV;

layout(location = 0) out vec4 outColor;

void main() {
    vec4 texel = texture(albedo, vUV);
    vec4 color = texel * vColor;
    // Premultiplied-alpha output prevents dark halos on 2D outlines.
    outColor = vec4(color.rgb * color.a, color.a);
}
