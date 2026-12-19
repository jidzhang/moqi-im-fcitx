//
//	rime_deploy_tool —— 无头部署工具。
//
//	触发 librime 全量部署（编译词典/配置）并等待完成，用于打包期
//	预编译词库：产物落在 <user_data_dir>/build/，由 build-deb.sh 收进
//	deb（/usr/share/moqi-im/rime/build/）。librime 的资源解析器在用户
//	build 缺失时自动回退该预编译目录（service.cc: fallback_root_path），
//	用户首键即可用，无需现场编译（标准档，对齐 Windows 版）。
//
//	用法: rime_deploy_tool <librime.so> <shared_data_dir> <user_data_dir>
//
#include "enginecore.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

using moqi::EngineCore;
using moqi::RimeRuntime;

int main(int argc, char** argv) {
  if (argc != 4) {
    std::fprintf(stderr, "用法: %s <librime.so> <shared_data_dir> <user_data_dir>\n",
                 argv[0]);
    return 2;
  }
  setenv("MOQI_RIME_LIB", argv[1], 1);
  setenv("MOQI_RIME_DATA", argv[2], 1);
  setenv("MOQI_RIME_USER_DATA", argv[3], 1);

  EngineCore& core = EngineCore::instance();
  RimeRuntime& runtime = RimeRuntime::instance();
  if (!core.ensureEngine()) {
    std::fprintf(stderr, "ensureEngine FAIL（librime.so 加载失败？）\n");
    return 1;
  }
  for (int i = 0; i < 1200; ++i) {  // 上限 20 分钟
    if (runtime.maintenanceDone()) {
      std::printf("部署完成（%d 秒）\n", i);
      return 0;
    }
    std::this_thread::sleep_for(std::chrono::seconds(1));
    if (i % 30 == 0 && i > 0) std::printf("...%ds\n", i);
  }
  std::fprintf(stderr, "部署超时\n");
  return 1;
}
