#include "HXRuntime/PluginHost.h"

#include "HXCore/BuildConfig.h"
#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"

#include <filesystem>

#if HX_PLATFORM_WINDOWS
#include <windows.h>
#endif

namespace hx {

namespace {
using UpdateFn = void (*)(float);
using ShutdownFn = void (*)();
using NameFn = const char* (*)();

uint64_t FileWriteTime(const std::string& path) {
    std::error_code ec;
    const auto time = std::filesystem::last_write_time(std::filesystem::path(path), ec);
    if (ec) return 0;
    return static_cast<uint64_t>(time.time_since_epoch().count());
}

void SafeShutdown(void* fn) {
    if (fn) reinterpret_cast<ShutdownFn>(fn)();
}
} // namespace

void PluginHost::Unload(Plugin& plugin) {
#if HX_PLATFORM_WINDOWS
    SafeShutdown(plugin.Shutdown);
    if (plugin.Module) FreeLibrary(reinterpret_cast<HMODULE>(plugin.Module));
#endif
    plugin.Module = nullptr;
    plugin.Update = nullptr;
    plugin.Shutdown = nullptr;
}

bool PluginHost::Load(const std::string& path, Plugin& plugin) {
#if HX_PLATFORM_WINDOWS
    HMODULE module = LoadLibraryW(std::filesystem::path(path).wstring().c_str());
    if (!module) return false;
    auto update = GetProcAddress(module, "HXPlugin_Update");
    auto shutdown = GetProcAddress(module, "HXPlugin_Shutdown");
    auto name = GetProcAddress(module, "HXPlugin_GetName");
    if (!update) {
        FreeLibrary(module);
        return false;
    }
    plugin.Module = module;
    plugin.Update = reinterpret_cast<void*>(update);
    plugin.Shutdown = reinterpret_cast<void*>(shutdown);
    plugin.Path = path;
    plugin.WriteTime = FileWriteTime(path);
    plugin.Name = name ? reinterpret_cast<NameFn>(name)() : std::filesystem::path(path).stem().string();
    return true;
#else
    (void)path;
    (void)plugin;
    return false;
#endif
}

bool PluginHost::LoadAll(const std::string& directory) {
    UnloadAll();
    m_directory = directory;
    std::error_code ec;
    if (!std::filesystem::is_directory(directory, ec)) return false;
    for (const auto& entry : std::filesystem::directory_iterator(directory, ec)) {
        if (!entry.is_regular_file()) continue;
        if (entry.path().extension() != ".dll") continue;
        Plugin plugin;
        if (Load(entry.path().string(), plugin)) {
            m_plugins.push_back(std::move(plugin));
            m_names.push_back(m_plugins.back().Name);
            HX_LOG_MODULE_INFO("Plugin", "已加载 %s", m_plugins.back().Name.c_str());
        }
    }
    return !m_plugins.empty();
}

void PluginHost::Update(float deltaSeconds) {
    for (Plugin& plugin : m_plugins) {
        if (plugin.Update) reinterpret_cast<UpdateFn>(plugin.Update)(deltaSeconds);
    }
}

void PluginHost::ReloadChanged() {
    for (Plugin& plugin : m_plugins) {
        if (FileWriteTime(plugin.Path) == plugin.WriteTime) continue;
        const std::string path = plugin.Path;
        Unload(plugin);
        Plugin reloaded;
        if (Load(path, reloaded)) {
            plugin = std::move(reloaded);
            HX_LOG_MODULE_INFO("Plugin", "热重载 %s", plugin.Name.c_str());
        } else {
            HX_LOG_MODULE_ERROR("Plugin", "热重载失败 %s", path.c_str());
        }
    }
}

void PluginHost::UnloadAll() {
    for (Plugin& plugin : m_plugins) Unload(plugin);
    m_plugins.clear();
    m_names.clear();
}

} // namespace hx
