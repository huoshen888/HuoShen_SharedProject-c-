#include "Logger.h"

#include <atomic>
#include <mutex>

namespace {

std::mutex g_mutex;                                     // 保护文件句柄
HANDLE g_file = INVALID_HANDLE_VALUE;                    // 日志文件句柄，只在 Init 时打开一次
std::atomic<bool> g_initialized{ false };                // 是否已初始化
std::atomic<int> g_minLevel{ static_cast<int>(utils::LogLevel::Debug) };
std::atomic<bool> g_toFile{ true };
std::atomic<bool> g_toDebugger{ true };

const char* LevelTag(utils::LogLevel level)
{
    switch (level) {
    case utils::LogLevel::Debug:
        return "DEBUG";
    case utils::LogLevel::Info:
        return "INFO ";
    case utils::LogLevel::Warn:
        return "WARN ";
    case utils::LogLevel::Error:
        return "ERROR";
    default:
        return "-----";
    }
}

// 取文件名部分，日志里不用打完整路径
const char* BaseName(const char* path)
{
    if (path == nullptr) {
        return "";
    }
    const char* base = path;
    for (const char* p = path; *p != '\0'; ++p) {
        if (*p == '\\' || *p == '/') {
            base = p + 1;
        }
    }
    return base;
}

} // namespace

namespace utils {

bool LoggerInit(const std::wstring& filePath, LogLevel minLevel, bool toFile, bool toDebugger)
{
    std::lock_guard<std::mutex> lock(g_mutex);

    if (g_file != INVALID_HANDLE_VALUE) {
        (void)::CloseHandle(g_file);
        g_file = INVALID_HANDLE_VALUE;
    }

    g_minLevel.store(static_cast<int>(minLevel));
    g_toDebugger.store(toDebugger);
    g_toFile.store(false);
    g_initialized.store(true);

    if (!toFile || filePath.empty()) {
        return true;
    }

    // FILE_APPEND_DATA + OPEN_ALWAYS：文件不存在则创建，存在则续写
    g_file = ::CreateFileW(filePath.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (g_file == INVALID_HANDLE_VALUE) {
        return false;
    }

    g_toFile.store(true);
    return true;
}

bool LoggerInit(const std::string& filePath, LogLevel minLevel, bool toFile, bool toDebugger)
{
    const std::wstring w = Utf8ToUtf16(filePath);
    if (!filePath.empty() && w.empty()) {
        // 保留窄版原有语义：路径无法解码时仍然完成初始化（关闭旧文件、更新级别），
        // 但文件不打开并返回 false
        (void)LoggerInit(std::wstring(), minLevel, false, toDebugger);
        return false;
    }
    return LoggerInit(w, minLevel, toFile, toDebugger);
}

void LoggerShutdown()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file != INVALID_HANDLE_VALUE) {
        (void)::CloseHandle(g_file);
        g_file = INVALID_HANDLE_VALUE;
    }
    g_toFile.store(false);
    g_initialized.store(false);
}

bool LoggerIsEnabled(LogLevel level)
{
    return g_initialized.load() && static_cast<int>(level) >= g_minLevel.load();
}

void LoggerSetLevel(LogLevel minLevel)
{
    g_minLevel.store(static_cast<int>(minLevel));
}

void LoggerSetFileEnabled(bool enabled)
{
    g_toFile.store(enabled);
}

void LoggerSetDebuggerEnabled(bool enabled)
{
    g_toDebugger.store(enabled);
}

void LogWrite(LogLevel level, const char* file, int line, const char* function, const std::string& msg)
{
    if (!g_initialized.load()) {
        return;
    }

    SYSTEMTIME st{};
    ::GetLocalTime(&st);
    const unsigned long tid = static_cast<unsigned long>(::GetCurrentThreadId());

    std::string text = Format("[%04d-%02d-%02d %02d:%02d:%02d.%03d][T%lu][%s] %s:%d %s | ",
                              static_cast<int>(st.wYear), static_cast<int>(st.wMonth),
                              static_cast<int>(st.wDay), static_cast<int>(st.wHour),
                              static_cast<int>(st.wMinute), static_cast<int>(st.wSecond),
                              static_cast<int>(st.wMilliseconds), tid, LevelTag(level),
                              BaseName(file), line, function != nullptr ? function : "");
    text += msg;
    text += "\r\n";

    std::lock_guard<std::mutex> lock(g_mutex);

    if (g_toFile.load() && g_file != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        // 写失败不重试、不重开文件，也不抛异常，避免影响主流程
        (void)::WriteFile(g_file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    }

    if (g_toDebugger.load()) {
        const std::wstring w = Utf8ToUtf16(text);
        ::OutputDebugStringW(w.c_str());
    }
}

} // namespace utils
