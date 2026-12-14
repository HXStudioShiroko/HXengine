#version 450

layout(set = 0, binding = 0) uniform FrameUniforms {
    mat4 viewProjection;
    vec4 lightDirection;
    vec4 cameraPosition;
    vec4 ambientTime;
} frame;

layout(set = 1, binding = 0) uniform sampler2D albedo;

layout(location = 0) in vec3 vNormal;
layout(location = 1) in vec3 vWorldPosition;
layout(location = 2) in vec4 vColor;
layout(location = 3) in vec2 vUV;

layout(location = 0) out vec4 outColor;

vec3 ACESFilm(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main() {
    vec3 normal = normalize(vNormal);
    vec3 light = normalize(-frame.lightDirection.xyz);
    float direct = max(dot(normal, light), 0.0);

    float ambient = frame.ambientTime.x + 0.16 * max(normal.y, 0.0);
    vec4 texel = texture(albedo, vUV);
    vec3 base = vColor.rgb * texel.rgb;
    vec3 color = base * (ambient + 0.78 * direct);

    vec3 viewDirection = normalize(frame.cameraPosition.xyz - vWorldPosition);
    float rim = pow(1.0 - max(dot(normal, viewDirection), 0.0), 3.0) * 0.12;
    color += rim * base;

    color = pow(ACESFilm(color), vec3(1.0 / 2.2));
    outColor = vec4(color, vColor.a * texel.a);
}
