#pragma once
// ============================================================================
//  Console.h —— 调试控制台（仅依赖 Windows SDK）
//
//  用途：GUI 程序调试时临时挂一个控制台窗口，把 printf / std::cout 的内容
//        显示出来，相当于易语言「调试输出」的环境准备。
//
//  说明：
//    * 已经存在控制台时不会重复 AllocConsole。
//    * 只在「新分配了控制台」或「进程原本没有标准输出」（GUI 程序的典型情况）
//      时才做 freopen 重定向，所以从 cmd 启动并重定向到文件/管道的程序不会
//      被抢走 stdout。
//    * 代码页只在分配新控制台时切成 UTF-8，避免污染父进程的 cmd 窗口。
//    * 所有接口在没有控制台时都安全返回，不会崩溃。
// ============================================================================
#include <string>

namespace utils {

// 分配（或复用）控制台并把 stdin/stdout/stderr 重定向过去。
// title 为 UTF-8，空串表示不改标题。
// 返回值：true = 控制台可用；false = 分配或重定向失败。
bool OpenConsole(const std::string& title = std::string());

// 释放控制台。调用后 printf / std::cout 自动指向 NUL，不会因句柄失效出错。
void CloseConsole();

// 当前是否已挂接控制台。
bool HasConsole();

// 设置控制台标题（UTF-8）。没有控制台时返回 false。
bool SetConsoleTitleText(const std::string& title);

} // namespace utils
