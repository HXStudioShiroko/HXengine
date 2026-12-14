# HXEngine GLSL IDE 使用说明

Windows Editor 内置的 GLSL 片元着色器 IDE，基于 `ImGuiColorTextEdit`。

## 打开

菜单：**项目 → GLSL IDE - 场景着色器**

## 界面

- **scene.frag**：主编辑器
  - 行号、当前行高亮、括号匹配
  - GLSL 关键字/类型/内置函数高亮
  - 撤销/重做、复制/粘贴、Tab 缩进、鼠标选择
  - 底部状态显示行/列
- **编译输出**：显示 `glslc` 的 stdout/stderr
- **内置 Uniforms**：列出当前源码里的 `uniform` 声明，以及引擎固定接口
- 工具栏：
  - `编译并应用 (F7)`
  - `保存源码 (Ctrl+S)`
  - `重新载入场景源码`
  - `导入 .frag/.glsl`
  - `恢复内置模板`
  - `清除场景 Shader`
  - `保存时编译`

## 快捷键

| 按键 | 功能 |
|---|---|
| F7 | 编译并应用 |
| Ctrl+S | 保存；勾选“保存时编译”时直接编译 |
| Ctrl+Z | 文本撤销 |
| Ctrl+Y / Ctrl+Shift+Z | 文本重做 |
| Tab | 缩进 |

## 编译

1. 编辑器把源码写到项目：
   `Assets/Shaders/scene_<场景索引>.frag`
2. 调用 Vulkan SDK 的 `glslc.exe -fshader-stage=frag`
3. 输出：
   `Assets/Shaders/scene_<场景索引>.spv`
4. 更新场景的 `CustomShaderSpv` 与 `CustomShaderRevision`
5. ForwardRenderer 检测到 revision 变化后重新创建 Pipeline

因此编译成功即热重载，不需要重启编辑器或运行时。

## 编译失败

失败时：

- 底部出现持久红色错误面板，显示完整 `glslc` 输出
- `file.frag:行: error:` 会被解析成编辑器红色错误行标记
- 鼠标悬停错误行可看到错误信息
- 场景继续使用上一次成功的 Shader 或内置 Shader，不会崩溃

修复后按 F7 重新编译。

## 固定 Shader 契约

```glsl
layout(set = 0, binding = 0) uniform FrameUniforms {
    mat4 viewProjection;
    vec4 lightDirection;
    vec4 cameraPosition;
    vec4 ambientTime; // rgb=ambient, w=time
} frame;

layout(set = 1, binding = 0) uniform sampler2D albedo;\nlayout(set = 2, binding = 0) uniform sampler2D shadowMap;

layout(location = 0) in vec3 vNormal;
layout(location = 1) in vec3 vWorldPosition;
layout(location = 2) in vec4 vColor;
layout(location = 3) in vec2 vUV;
layout(location = 0) out vec4 outColor;
```

自定义片元必须保持：

- 顶点着色器使用引擎内置 mesh vertex
- 上述输入/输出 location 不变
- 输出变量名为 `outColor`

## 示例：方向光渐变

```glsl
#version 450
layout(set = 0, binding = 0) uniform FrameUniforms {
    mat4 viewProjection;
    vec4 lightDirection;
    vec4 cameraPosition;
    vec4 ambientTime; // rgb=ambient, w=time
} frame;
layout(set = 1, binding = 0) uniform sampler2D albedo;\nlayout(set = 2, binding = 0) uniform sampler2D shadowMap;

layout(location = 0) in vec3 vNormal;
layout(location = 1) in vec3 vWorldPosition;
layout(location = 2) in vec4 vColor;
layout(location = 3) in vec2 vUV;
layout(location = 0) out vec4 outColor;

void main() {
    vec4 texel = texture(albedo, vUV);
    vec3 normal = normalize(vNormal);
    float ndl = max(dot(normal, normalize(-frame.lightDirection.xyz)), 0.0);
    outColor = vec4(vColor.rgb * texel.rgb * (0.2 + 0.8 * ndl), vColor.a * texel.a);
}
```

## 注意

- `glslc.exe` 必须存在于 Vulkan SDK 的 `Bin/` 下，并且项目设置中的工具链指向该 SDK
- Android 编辑器只接收预编译 `.spv`，不运行 glslc
- `保存时编译` 默认开启；只想保存源码时取消勾选
- 错误面板不会自动关闭，必须编译成功或点击清除场景 Shader
