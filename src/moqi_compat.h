//
//	moqi_compat.h —— LocalRerank.cpp 的 Linux 兼容层。
//
//	跨平台单一事实源原则：LocalRerank.cpp 在 Windows 由 RimeCore.h +
//	windows.h 提供的环境（ULONGLONG / GetTickCount64 / utf8ToWide），本头文件
//	在 Linux 提供语义等价物，调用点（含 `::GetTickCount64()`、
//	`ifstream(utf8ToWide(...))`）无需任何改动。
//
//	- GetTickCount64：仅用于 mtime 去重与 TTL 窗口，要求单调递增毫秒刻度，
//	  steady_clock 满足语义（无需与 Windows FILETIME 数值互通）。
//	- utf8ToWide：Linux 文件 API 原生接受 UTF-8 窄路径，恒等化即可；
//	  wstring 落点（fileMtime / saveLocked 的目录段）已用 _WIN32 分支隔离。
//
#ifndef MOQI_COMPAT_H_
#define MOQI_COMPAT_H_

#include <cstdint>
#include <chrono>
#include <cmath>  // log()：MSVC 由 windows.h 传递可得，GCC 需显式包含
#include <string>

#include <sys/stat.h>
#include <sys/types.h>

#include <json/json.h>  // 与 RimeCore.h 相同的 jsoncpp-first 纪律

typedef std::uint64_t ULONGLONG;

inline ULONGLONG GetTickCount64() {
  return static_cast<ULONGLONG>(
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count());
}

inline std::string utf8ToWide(const char* utf8) { return std::string(utf8); }

#endif  // MOQI_COMPAT_H_
