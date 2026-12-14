#include <windows.h>

namespace {
float g_time = 0.0f;
}

extern "C" __declspec(dllexport) const char* HXPlugin_GetName() {
    return "Sample Plugin";
}

extern "C" __declspec(dllexport) void HXPlugin_Update(float deltaSeconds) {
    g_time += deltaSeconds;
}

extern "C" __declspec(dllexport) void HXPlugin_Shutdown() {
    g_time = 0.0f;
}
