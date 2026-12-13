// HXEngine Android editor bridge.
//
// The Android editor deliberately keeps the engine viewport native and the
// editor chrome in Java. This keeps the touch UI responsive while reusing the
// same Scene/Renderer code as the desktop and runtime builds.

#include "HXRuntime/EngineContext.h"

#include "HXCore/Config.h"
#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"
#include "HXCore/Window.h"
#include "HXRender/SceneManager.h"

#include <android/log.h>
#include <android/native_window_jni.h>
#include <jni.h>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <sstream>
#include <string>

namespace {

struct AndroidEditorState {
    hx::Window Window;
    hx::EngineContext Context;
    ANativeWindow* NativeWindow = nullptr;
    std::string ProjectPath;
    int Selected = -1;
    int DragMode = 0;
    bool Ready = false;
    bool Dragging = false;
    uint32_t Width = 1;
    uint32_t Height = 1;
    std::mutex Mutex;
};

AndroidEditorState* g_editor = nullptr;

std::string FromJava(JNIEnv* env, jstring value) {
    if (!value) return {};
    const char* chars = env->GetStringUTFChars(value, nullptr);
    std::string result = chars ? chars : "";
    if (chars) env->ReleaseStringUTFChars(value, chars);
    return result;
}

std::string EscapeJson(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            default: out += c; break;
        }
    }
    return out;
}

hx::Scene* CurrentScene() {
    if (!g_editor || !g_editor->Ready) return nullptr;
    if (g_editor->Context.Scenes.Scenes.empty()) return nullptr;
    return &g_editor->Context.Scenes.Current();
}

bool ScreenRay(float x, float y, hx::Vec3& origin, hx::Vec3& direction) {
    hx::Scene* scene = CurrentScene();
    if (!scene) return false;
    hx::Camera& camera = scene->ViewCamera;
    camera.Aspect = static_cast<float>(g_editor->Width) / std::max(1.0f, static_cast<float>(g_editor->Height));
    const float ndcX = (x / static_cast<float>(g_editor->Width)) * 2.0f - 1.0f;
    const float ndcY = (y / static_cast<float>(g_editor->Height)) * 2.0f - 1.0f;
    const hx::Vec3 forward = camera.Forward();
    hx::Vec3 right = hx::Normalize(hx::Cross(forward, hx::Vec3{0, 1, 0}));
    if (hx::Length(right) < 1e-5f) right = {1, 0, 0};
    const hx::Vec3 up = hx::Cross(right, forward);
    const float tanHalf = std::tan(hx::Radians(camera.FovYDegrees) * 0.5f);
    origin = camera.Position();
    direction = hx::Normalize(forward + right * (ndcX * tanHalf * camera.Aspect) - up * (ndcY * tanHalf));
    return true;
}

int PickEntity(float x, float y) {
    hx::Scene* scene = CurrentScene();
    if (!scene) return -1;
    hx::Vec3 origin;
    hx::Vec3 direction;
    if (!ScreenRay(x, y, origin, direction)) return -1;
    float best = 1e30f;
    int bestIndex = -1;
    for (int i = 0; i < static_cast<int>(scene->Entities.size()); ++i) {
        const hx::Entity& entity = scene->Entities[static_cast<size_t>(i)];
        const hx::Vec3 oc = entity.Position - origin;
        const float tca = hx::Dot(oc, direction);
        if (tca < 0.0f) continue;
        const float radius = std::max({entity.Scale.x, entity.Scale.y, entity.Scale.z}) * 1.2f;
        const float d2 = hx::Dot(oc, oc) - tca * tca;
        if (d2 > radius * radius) continue;
        const float t = tca - std::sqrt(std::max(0.0f, radius * radius - d2));
        if (t < best) {
            best = t;
            bestIndex = i;
        }
    }
    return bestIndex;
}

std::string SceneInfo() {
    std::ostringstream stream;
    stream << "{";
    hx::Scene* scene = CurrentScene();
    if (!scene) {
        stream << "\"ready\":false}";
        return stream.str();
    }
    stream << "\"ready\":true,\"scene\":\"" << EscapeJson(scene->Name) << "\",\"selected\":"
           << g_editor->Selected << ",\"entities\":[";
    for (size_t i = 0; i < scene->Entities.size(); ++i) {
        const hx::Entity& entity = scene->Entities[i];
        if (i) stream << ',';
        stream << "{\"index\":" << i << ",\"name\":\"" << EscapeJson(entity.Name) << "\",\"x\":"
               << entity.Position.x << ",\"y\":" << entity.Position.y << ",\"z\":" << entity.Position.z
               << ",\"sx\":" << entity.Scale.x << ",\"sy\":" << entity.Scale.y << ",\"sz\":"
               << entity.Scale.z << ",\"terrain\":" << (entity.Terrain.Enabled ? 1 : 0) << "}";
    }
    stream << "]}";
    return stream.str();
}

void SaveProject() {
    if (!g_editor || !g_editor->Ready) return;
    const std::string path = g_editor->Context.CurrentProject.IsLoaded()
                                 ? g_editor->Context.CurrentProject.SceneFile()
                                 : hx::FileSystem::Join(g_editor->ProjectPath, "Config/Scenes.hxscene");
    if (g_editor->Context.Scenes.SaveToFile(path)) {
        HX_LOG_INFO("Android 编辑器：场景已保存 %s", path.c_str());
    } else {
        HX_LOG_ERROR("Android 编辑器：场景保存失败 %s", path.c_str());
    }
}

} // namespace

extern "C" {

JNIEXPORT jboolean JNICALL Java_com_hxengine_editor_EditorSurface_nativeCreate(JNIEnv* env, jobject,
                                                                                jobject surface,
                                                                                jstring projectPath,
                                                                                jint width, jint height) {
    if (!surface) return JNI_FALSE;
    if (g_editor) {
        delete g_editor;
        g_editor = nullptr;
    }
    g_editor = new AndroidEditorState();
    g_editor->NativeWindow = ANativeWindow_fromSurface(env, surface);
    if (!g_editor->NativeWindow) {
        delete g_editor;
        g_editor = nullptr;
        return JNI_FALSE;
    }
    g_editor->ProjectPath = FromJava(env, projectPath);
    hx::WindowDesc desc;
    desc.Title = "HXEngine Android Editor";
    desc.Width = static_cast<uint32_t>(std::max(1, static_cast<int>(width)));
    desc.Height = static_cast<uint32_t>(std::max(1, static_cast<int>(height)));
    desc.NativeWindow = g_editor->NativeWindow;
    if (!g_editor->Window.Create(desc)) {
        ANativeWindow_release(g_editor->NativeWindow);
        delete g_editor;
        g_editor = nullptr;
        return JNI_FALSE;
    }
    g_editor->Width = g_editor->Window.Width();
    g_editor->Height = g_editor->Window.Height();
    hx::EngineConfig config = hx::EngineConfig::Load("Config/HXEngine.ini");
    config.ProjectPath = g_editor->ProjectPath;
    config.EditorMode = true;
    config.DemoMode = false;
    config.ShowHud = false;
    config.Validation = false;
    config.FramesInFlight = 2;
    config.Width = g_editor->Width;
    config.Height = g_editor->Height;
    config.Vulkan = hx::DefaultVulkanVersion();
    if (!g_editor->Context.Init(config, &g_editor->Window)) {
        HX_LOG_ERROR("Android 编辑器：EngineContext 初始化失败");
        g_editor->Window.Destroy();
        ANativeWindow_release(g_editor->NativeWindow);
        delete g_editor;
        g_editor = nullptr;
        return JNI_FALSE;
    }
    g_editor->Ready = true;
    HX_LOG_INFO("Android 编辑器已启动：%ux%u，项目 %s", g_editor->Width, g_editor->Height,
                g_editor->ProjectPath.c_str());
    return JNI_TRUE;
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeDestroy(JNIEnv*, jobject) {
    AndroidEditorState* state = g_editor;
    if (!state) return;
    g_editor = nullptr;
    {
        std::lock_guard<std::mutex> lock(state->Mutex);
        if (state->Ready) {
            state->Context.Device.WaitIdle();
            state->Context.Shutdown();
            state->Window.Destroy();
            ANativeWindow_release(state->NativeWindow);
        }
    }
    delete state;
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeResize(JNIEnv*, jobject, jint width,
                                                                           jint height) {
    if (!g_editor || !g_editor->Ready || width <= 0 || height <= 0) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    g_editor->Width = static_cast<uint32_t>(width);
    g_editor->Height = static_cast<uint32_t>(height);
    g_editor->Window.OnResized(g_editor->Width, g_editor->Height);
    g_editor->Context.RecreateSwapchain(g_editor->Width, g_editor->Height);
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeFrame(JNIEnv*, jobject) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    if (g_editor->Window.IsMinimized()) return;
    if (g_editor->Window.ConsumeResized()) {
        g_editor->Context.RecreateSwapchain(g_editor->Window.Width(), g_editor->Window.Height());
    }
    uint32_t imageIndex = 0;
    VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
    if (!g_editor->Context.Device.BeginFrame(g_editor->Context.Swapchain, imageIndex, commandBuffer)) {
        g_editor->Context.RecreateSwapchain(g_editor->Window.Width(), g_editor->Window.Height());
        return;
    }
    g_editor->Context.RenderFrame(commandBuffer, imageIndex, g_editor->Context.Swapchain.Extent());
    if (!g_editor->Context.Device.EndFrame(commandBuffer, imageIndex)) {
        g_editor->Context.RecreateSwapchain(g_editor->Window.Width(), g_editor->Window.Height());
    }
}

JNIEXPORT jint JNICALL Java_com_hxengine_editor_EditorSurface_nativePick(JNIEnv*, jobject, jfloat x,
                                                                         jfloat y) {
    if (!g_editor || !g_editor->Ready) return -1;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    g_editor->Selected = PickEntity(x, y);
    return g_editor->Selected;
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeTap(JNIEnv*, jobject, jfloat x,
                                                                        jfloat y) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    g_editor->Selected = PickEntity(x, y);
    g_editor->Dragging = false;
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeBeginDrag(JNIEnv*, jobject, jfloat x,
                                                                             jfloat y, jint mode) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    g_editor->Selected = PickEntity(x, y);
    g_editor->Dragging = g_editor->Selected >= 0;
    g_editor->DragMode = mode;
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeDrag(JNIEnv*, jobject, jfloat dx,
                                                                        jfloat dy) {
    if (!g_editor || !g_editor->Ready || !g_editor->Dragging) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || g_editor->Selected < 0 || g_editor->Selected >= static_cast<int>(scene->Entities.size())) return;
    hx::Entity& entity = scene->Entities[static_cast<size_t>(g_editor->Selected)];
    if (g_editor->DragMode == 1) {
        entity.Position.y -= dy * 0.02f;
    } else if (g_editor->DragMode == 2) {
        entity.RotationDegrees.y += dx * 0.4f;
    } else {
        const hx::Vec3 forward = scene->ViewCamera.Forward();
        hx::Vec3 flat = hx::Normalize(hx::Vec3{forward.x, 0, forward.z});
        if (hx::Length(flat) < 1e-4f) flat = {0, 0, -1};
        hx::Vec3 right = hx::Normalize(hx::Cross(flat, hx::Vec3{0, 1, 0}));
        if (hx::Length(right) < 1e-4f) right = {1, 0, 0};
        entity.Position += right * (dx * 0.015f) + flat * (-dy * 0.015f);
    }
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeOrbit(JNIEnv*, jobject, jfloat dx,
                                                                         jfloat dy) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene) return;
    if (!scene->ViewCamera.Free) scene->ViewCamera.SetFree(scene->ViewCamera.Position(), scene->ViewCamera.LookTarget());
    scene->ViewCamera.FreeLook(dx * 0.18f, -dy * 0.18f);
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeZoom(JNIEnv*, jobject, jfloat delta) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene) return;
    if (!scene->ViewCamera.Free) scene->ViewCamera.SetFree(scene->ViewCamera.Position(), scene->ViewCamera.LookTarget());
    scene->ViewCamera.FreeMove(scene->ViewCamera.Forward() * delta * 0.35f);
}

JNIEXPORT jint JNICALL Java_com_hxengine_editor_EditorSurface_nativeAddCube(JNIEnv*, jobject) {
    if (!g_editor || !g_editor->Ready) return -1;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene) return -1;
    const hx::Vec3 position = scene->ViewCamera.LookTarget();
    g_editor->Selected = scene->AddCube("方块", hx::Vec3{position.x, std::max(0.5f, position.y), position.z});
    SaveProject();
    return g_editor->Selected;
}

JNIEXPORT jint JNICALL Java_com_hxengine_editor_EditorSurface_nativeAddTerrain(JNIEnv*, jobject, jint resolution,
                                                                               jfloat width, jfloat depth,
                                                                               jfloat heightScale) {
    if (!g_editor || !g_editor->Ready) return -1;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene) return -1;
    hx::Entity terrain;
    terrain.Name = "地形";
    terrain.Color = {0.42f, 0.46f, 0.38f, 1.0f};
    terrain.Terrain.Enabled = true;
    terrain.Terrain.Resolution = std::clamp(static_cast<int>(resolution), 8, 256);
    terrain.Terrain.Width = std::clamp(width, 1.0f, 500.0f);
    terrain.Terrain.Depth = std::clamp(depth, 1.0f, 500.0f);
    terrain.Terrain.HeightScale = std::clamp(heightScale, 0.1f, 100.0f);
    const int row = terrain.Terrain.Resolution + 1;
    terrain.Terrain.Heights.assign(static_cast<size_t>(row) * row, 0.0f);
    terrain.Terrain.Revision = 1;
    scene->Entities.push_back(std::move(terrain));
    g_editor->Selected = static_cast<int>(scene->Entities.size()) - 1;
    SaveProject();
    return g_editor->Selected;
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSave(JNIEnv*, jobject) {
    if (!g_editor) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeResetCamera(JNIEnv*, jobject) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene) return;
    scene->ViewCamera.Free = false;
    scene->ViewCamera.Reset();
    scene->ViewCamera.Aspect = static_cast<float>(g_editor->Width) / std::max(1.0f, static_cast<float>(g_editor->Height));
}

JNIEXPORT jstring JNICALL Java_com_hxengine_editor_EditorSurface_nativeInfo(JNIEnv* env, jobject) {
    if (!g_editor) return env->NewStringUTF("{\"ready\":false}");
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    return env->NewStringUTF(SceneInfo().c_str());
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetSelected(JNIEnv*, jobject, jint index) {
    if (!g_editor) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    g_editor->Selected = index;
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetPosition(JNIEnv*, jobject, jint index,
                                                                                 jfloat x, jfloat y, jfloat z) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || index < 0 || index >= static_cast<int>(scene->Entities.size())) return;
    scene->Entities[static_cast<size_t>(index)].Position = {x, y, z};
    SaveProject();
}

JNIEXPORT void JNICALL Java_com_hxengine_editor_EditorSurface_nativeSetScale(JNIEnv*, jobject, jint index,
                                                                              jfloat x, jfloat y, jfloat z) {
    if (!g_editor || !g_editor->Ready) return;
    std::lock_guard<std::mutex> lock(g_editor->Mutex);
    hx::Scene* scene = CurrentScene();
    if (!scene || index < 0 || index >= static_cast<int>(scene->Entities.size())) return;
    scene->Entities[static_cast<size_t>(index)].Scale = {std::max(0.01f, x), std::max(0.01f, y), std::max(0.01f, z)};
    SaveProject();
}

} // extern "C"
