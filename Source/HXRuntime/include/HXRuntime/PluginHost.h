#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace hx {

// Minimal C ABI for native editor plugins. A plugin DLL exports:
//   const char* HXPlugin_GetName();
//   void HXPlugin_Update(float deltaSeconds);
//   void HXPlugin_Shutdown();
// The host watches the DLL timestamp and can hot-reload it without restarting
// the editor.
class PluginHost {
public:
    bool LoadAll(const std::string& directory);
    void Update(float deltaSeconds);
    void ReloadChanged();
    void UnloadAll();
    const std::vector<std::string>& LoadedNames() const { return m_names; }

private:
    struct Plugin {
        void* Module = nullptr;
        void* Update = nullptr;
        void* Shutdown = nullptr;
        uint64_t WriteTime = 0;
        std::string Path;
        std::string Name;
    };
    void Unload(Plugin& plugin);
    bool Load(const std::string& path, Plugin& plugin);
    std::vector<Plugin> m_plugins;
    std::vector<std::string> m_names;
    std::string m_directory;
};

} // namespace hx
