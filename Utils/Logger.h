#pragma once
// ============================================================================
//  Logger.h —— 日志（仅依赖 Windows SDK）
//
//  特性：
//    * 级别 debug / info / warn / error，达到设定级别才输出
//    * 每行带本地时间（含毫秒）和线程 ID
//    * 可同时输出到文件与 OutputDebugStringW（DbgView 可见），可分别开关
//    * 线程安全；文件句柄只在 Init 时打开一次
//    * 文件打不开时不影响程序运行，只是不写文件
//
//  用法：
//    utils::LoggerInit("D:\\log\\app.log", utils::LogLevel::Info);
//    LOG_INFO("连接成功，耗时 %d ms", 12);
//    utils::LoggerShutdown();
// ============================================================================
#include <string>

#include "utils.h"

namespace utils {

enum class LogLevel {
    Debug = 0,
    Info = 1,
    Warn = 2,
    Error = 3
};

// 初始化日志。filePath 为 UTF-8 路径，空串或 toFile = false 时不写文件。
// 返回值：true = 初始化完成；false = 文件打开失败（调试器输出仍然可用）。
// 重复调用会关闭旧文件并重新打开。
bool LoggerInit(const std::string& filePath, LogLevel minLevel = LogLevel::Debug,
                bool toFile = true, bool toDebugger = true);

// 宽字符版本：filePath 按 UTF-16 传入，其余语义与窄版本一致（共用同一套实现）。
bool LoggerInit(const std::wstring& filePath, LogLevel minLevel = LogLevel::Debug,
                bool toFile = true, bool toDebugger = true);

// 关闭日志文件并停止输出。
void LoggerShutdown();

// 该级别当前是否会真正输出（宏用它避免无谓的 Format 开销）。
bool LoggerIsEnabled(LogLevel level);

void LoggerSetLevel(LogLevel minLevel);
void LoggerSetFileEnabled(bool enabled);
void LoggerSetDebuggerEnabled(bool enabled);

// 写一条日志（msg 为 UTF-8）。一般用下面的宏调用。
void LogWrite(LogLevel level, const char* file, int line, const char* function, const std::string& msg);

} // namespace utils

// 日志宏：先判断级别，再复用 utils::Format 组装内容
#define LOG_DEBUG(...)                                                                       \
    do {                                                                                     \
        if (::utils::LoggerIsEnabled(::utils::LogLevel::Debug)) {                             \
            ::utils::LogWrite(::utils::LogLevel::Debug, __FILE__, __LINE__, __FUNCTION__,     \
                              ::utils::Format(__VA_ARGS__));                                 \
        }                                                                                    \
    } while (0)

#define LOG_INFO(...)                                                                        \
    do {                                                                                     \
        if (::utils::LoggerIsEnabled(::utils::LogLevel::Info)) {                              \
            ::utils::LogWrite(::utils::LogLevel::Info, __FILE__, __LINE__, __FUNCTION__,      \
                              ::utils::Format(__VA_ARGS__));                                 \
        }                                                                                    \
    } while (0)

#define LOG_WARN(...)                                                                        \
    do {                                                                                     \
        if (::utils::LoggerIsEnabled(::utils::LogLevel::Warn)) {                              \
            ::utils::LogWrite(::utils::LogLevel::Warn, __FILE__, __LINE__, __FUNCTION__,      \
                              ::utils::Format(__VA_ARGS__));                                 \
        }                                                                                    \
    } while (0)

#define LOG_ERROR(...)                                                                       \
    do {                                                                                     \
        if (::utils::LoggerIsEnabled(::utils::LogLevel::Error)) {                             \
            ::utils::LogWrite(::utils::LogLevel::Error, __FILE__, __LINE__, __FUNCTION__,     \
                              ::utils::Format(__VA_ARGS__));                                 \
        }                                                                                    \
    } while (0)
