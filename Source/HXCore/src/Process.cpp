#include "HXCore/Process.h"

#include "HXCore/BuildConfig.h"
#include "HXCore/FileSystem.h"

#if HX_PLATFORM_WINDOWS
#include <windows.h>
#endif

#include <fstream>
#include <vector>

namespace hx {
namespace {

#if HX_PLATFORM_WINDOWS
bool IsValidUtf8(const std::string& text) {
    size_t index = 0;
    while (index < text.size()) {
        const unsigned char c = static_cast<unsigned char>(text[index]);
        if (c < 0x80) {
            ++index;
            continue;
        }
        int extra = 0;
        if ((c & 0xE0) == 0xC0) extra = 1;
        else if ((c & 0xF0) == 0xE0) extra = 2;
        else if ((c & 0xF8) == 0xF0) extra = 3;
        else return false;
        if (index + static_cast<size_t>(extra) >= text.size()) return false;
        for (int i = 1; i <= extra; ++i) {
            if ((static_cast<unsigned char>(text[index + i]) & 0xC0) != 0x80) return false;
        }
        index += static_cast<size_t>(extra) + 1;
    }
    return true;
}

std::string AnsiToUtf8(const std::string& text) {
    if (text.empty()) return text;
    const int wideSize = MultiByteToWideChar(CP_ACP, MB_ERR_INVALID_CHARS, text.data(),
                                             static_cast<int>(text.size()), nullptr, 0);
    if (wideSize <= 0) return text;
    std::wstring wide(static_cast<size_t>(wideSize), L'\0');
    MultiByteToWideChar(CP_ACP, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), wide.data(),
                        wideSize);
    const int utf8Size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), wideSize, nullptr, 0, nullptr, nullptr);
    if (utf8Size <= 0) return text;
    std::string utf8(static_cast<size_t>(utf8Size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), wideSize, utf8.data(), utf8Size, nullptr, nullptr);
    return utf8;
}
#endif

} // namespace

std::wstring Utf8ToWide(const std::string& text) {
#if HX_PLATFORM_WINDOWS
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
    return wide;
#else
    return std::wstring(text.begin(), text.end());
#endif
}

std::string WideToUtf8(const std::wstring& text) {
#if HX_PLATFORM_WINDOWS
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr,
                                         nullptr);
    std::string utf8(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), utf8.data(), size, nullptr, nullptr);
    return utf8;
#else
    return std::string(text.begin(), text.end());
#endif
}

std::string QuoteArgument(const std::string& argument) {
    std::string result = "\"";
    for (char c : argument) {
        if (c == '"') result += "\\\"";
        else result += c;
    }
    result += '"';
    return result;
}

bool RunProcess(const std::string& commandLine, uint32_t& exitCode, std::string* output,
                const std::string& workingDirectory) {
    exitCode = 1;
#if HX_PLATFORM_WINDOWS
    const std::string logPath = FileSystem::Join(FileSystem::ExecutableDir(), "process.log");
    SECURITY_ATTRIBUTES security{};
    security.nLength = sizeof(security);
    security.bInheritHandle = TRUE;

    HANDLE logHandle = CreateFileW(Utf8ToWide(logPath).c_str(), GENERIC_WRITE, FILE_SHARE_READ, &security,
                                   CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (logHandle == INVALID_HANDLE_VALUE) return false;

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    startup.hStdOutput = logHandle;
    startup.hStdError = logHandle;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

    PROCESS_INFORMATION process{};
    std::wstring mutableCommand = Utf8ToWide(commandLine);
    const std::wstring cwd = Utf8ToWide(workingDirectory);
    const BOOL created = CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                        nullptr, cwd.empty() ? nullptr : cwd.c_str(), &startup, &process);
    CloseHandle(logHandle);
    if (!created) return false;

    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    exitCode = static_cast<uint32_t>(code);

    if (output) {
        *output = FileSystem::ReadText(logPath);
        if (!IsValidUtf8(*output)) *output = AnsiToUtf8(*output);
    }
    DeleteFileW(Utf8ToWide(logPath).c_str());
    return true;
#else
    (void)commandLine;
    (void)output;
    (void)workingDirectory;
    return false;
#endif
}

} // namespace hx
