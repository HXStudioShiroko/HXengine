#version 450

layout(push_constant) uniform PushConstants {
    mat4 projection;
} push;

layout(location = 0) in vec2 inPosition;
layout(location = 1) in vec2 inUV;
layout(location = 2) in vec4 inColor;

layout(location = 0) out vec4 vColor;
layout(location = 1) out vec2 vUV;

void main() {
    gl_Position = push.projection * vec4(inPosition, 0.0, 1.0);
    vColor = inColor;
    vUV = inUV;
}
