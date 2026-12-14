#pragma once

#include <cstdint>
#include <string>
#include <string>
#include <vector>

namespace hx {

enum class LogLevel : uint8_t { Trace = 0, Info, Warn, Error };

struct LogLine {
    std::string time;
    LogLevel level = LogLevel::Info;
    std::string text;
};

class Log {
public:
    static void Init(const std::string& filePath = {}, bool console = true);
    static void EnableConsole(const std::wstring& title = L"HXEngine 实时日志");
    static void Shutdown();

    static void Write(LogLevel level, const char* format, ...);
    static void WriteModule(LogLevel level, const char* module, const char* format, ...);
    static std::vector<LogLine> Snapshot();
    static void Clear();

    static const char* LevelName(LogLevel level);
};

} // namespace hx

#define HX_LOG_TRACE(...) ::hx::Log::Write(::hx::LogLevel::Trace, __VA_ARGS__)
#define HX_LOG_INFO(...)  ::hx::Log::Write(::hx::LogLevel::Info, __VA_ARGS__)
#define HX_LOG_WARN(...)  ::hx::Log::Write(::hx::LogLevel::Warn, __VA_ARGS__)
#define HX_LOG_ERROR(...) ::hx::Log::Write(::hx::LogLevel::Error, __VA_ARGS__)

// spdlog-style module prefixes without forcing every caller through a new
// argument list. Example: HX_LOG_MODULE_INFO("Renderer", "frame %u", n).
#define HX_LOG_MODULE_TRACE(module, ...) ::hx::Log::WriteModule(::hx::LogLevel::Trace, module, __VA_ARGS__)
#define HX_LOG_MODULE_INFO(module, ...)  ::hx::Log::WriteModule(::hx::LogLevel::Info, module, __VA_ARGS__)
#define HX_LOG_MODULE_WARN(module, ...)  ::hx::Log::WriteModule(::hx::LogLevel::Warn, module, __VA_ARGS__)
#define HX_LOG_MODULE_ERROR(module, ...) ::hx::Log::WriteModule(::hx::LogLevel::Error, module, __VA_ARGS__)
