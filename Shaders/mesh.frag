#version 450

struct Light {
    vec4 position;
    vec4 color;
    vec4 params;
};

layout(set = 0, binding = 0) uniform FrameUniforms {
    mat4 viewProjection;
    vec4 lightDirection;
    vec4 cameraPosition;
    vec4 ambientTime;
    vec4 lightCount;
    Light lights[8];
    mat4 lightSpace[3];
    vec4 cascadeSplits;
    vec4 shadowParams;
} frame;

layout(set = 1, binding = 0) uniform sampler2D albedo;
layout(set = 2, binding = 0) uniform sampler2DArray shadowMap;

layout(location = 0) in vec3 vNormal;
layout(location = 1) in vec3 vWorldPosition;
layout(location = 2) in vec4 vColor;
layout(location = 3) in vec2 vUV;

layout(location = 0) out vec4 outColor;

layout(push_constant) uniform PushConstants {
    mat4 model;
    vec4 color;
    vec4 material;
} push;

vec3 ACESFilm(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main() {
    vec3 normal = normalize(vNormal);
    vec4 texel = texture(albedo, vUV);
    vec3 base = vColor.rgb * texel.rgb;
    float ambient = frame.ambientTime.x + 0.16 * max(normal.y, 0.0);
    vec3 color = base * ambient;

    float shadow = 1.0;
    float viewDepth = length(frame.cameraPosition.xyz - vWorldPosition);
    int cascade = 0;
    if (viewDepth > frame.cascadeSplits.y) cascade = 2;
    else if (viewDepth > frame.cascadeSplits.x) cascade = 1;
    vec4 lightClip = frame.lightSpace[cascade] * vec4(vWorldPosition, 1.0);
    vec3 lightNdc = lightClip.xyz / max(lightClip.w, 0.0001);
    vec2 shadowUv = lightNdc.xy * 0.5 + 0.5;
    if (shadowUv.x > 0.0 && shadowUv.x < 1.0 && shadowUv.y > 0.0 && shadowUv.y < 1.0 &&
        lightNdc.z > 0.0 && lightNdc.z < 1.0) {
        float currentDepth = lightNdc.z - frame.shadowParams.x;
        float sum = 0.0;
        vec2 texel = 1.0 / vec2(textureSize(shadowMap, 0).xy);
        for (int y = -1; y <= 1; ++y) {
            for (int x = -1; x <= 1; ++x) {
                float closest = texture(shadowMap, vec3(shadowUv + vec2(x, y) * texel, cascade)).r;
                sum += currentDepth > closest ? 0.0 : 1.0;
            }
        }
        shadow = sum / 9.0;
    }

    int count = int(frame.lightCount.x);
    for (int i = 0; i < count; ++i) {
        vec4 lightPosition = frame.lights[i].position;
        vec4 lightColor = frame.lights[i].color;
        vec4 lightParams = frame.lights[i].params;
        vec3 toLight;
        float attenuation = 1.0;
        if (lightPosition.w < 0.5) {
            toLight = normalize(-lightPosition.xyz);
            attenuation = shadow;
        } else {
            vec3 delta = lightPosition.xyz - vWorldPosition;
            float distanceToLight = length(delta);
            toLight = normalize(delta);
            float range = max(lightParams.y, 0.001);
            attenuation = clamp(1.0 - distanceToLight / range, 0.0, 1.0);
            attenuation *= attenuation;
        }
        float ndl = max(dot(normal, toLight), 0.0);
        if (push.material.w > 0.5) {
            ndl = smoothstep(push.material.z - 0.04, push.material.z + 0.04, ndl);
        }
        color += base * lightColor.rgb * lightParams.x * attenuation * ndl;
        vec3 viewDir = normalize(frame.cameraPosition.xyz - vWorldPosition);
        vec3 halfDir = normalize(toLight + viewDir);
        float specPower = mix(96.0, 8.0, clamp(push.material.y, 0.0, 1.0));
        float specular = pow(max(dot(normal, halfDir), 0.0), specPower) * clamp(push.material.x, 0.0, 1.0);
        color += lightColor.rgb * specular * attenuation * lightParams.x;
    }

    vec3 viewDirection = normalize(frame.cameraPosition.xyz - vWorldPosition);
    float rim = pow(1.0 - max(dot(normal, viewDirection), 0.0), 3.0) * 0.12;
    color += rim * base;

    color = pow(ACESFilm(color), vec3(1.0 / 2.2));
    outColor = vec4(color, vColor.a * texel.a);
}
