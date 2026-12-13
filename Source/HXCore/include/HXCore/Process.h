#pragma once

#include <cstdint>
#include <string>

namespace hx {

// Runs a command line with stdout/stderr redirected to a temporary log file.
// This deliberately avoids pipe deadlocks with tools such as ffmpeg that write
// a lot of progress output. Returns false if the process could not be started.
bool RunProcess(const std::string& commandLine, uint32_t& exitCode, std::string* output = nullptr,
                const std::string& workingDirectory = {});

std::wstring Utf8ToWide(const std::string& text);
std::string WideToUtf8(const std::wstring& text);
std::string QuoteArgument(const std::string& argument);

} // namespace hx
