//
//	fe_repro —— "fe" 首候选出现编码方块的复现驱动。
//
//	走完整 moqi 引擎路径（enginecore + LocalRerank），逐层打印：
//	  - rime 原始候选序（EngineState.raw.candidates）
//	  - 重排后显示序（DisplayState.display + displayPerm）
//	候选文本逐字节转义，编码方块会以 \xNN 形式现形。
//
#include "enginecore.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

using moqi::DisplayState;
using moqi::EngineCore;
using moqi::RimeRuntime;
using moqi::rimeapi::SessionId;

static void hexdump(const std::string& s) {
  for (unsigned char c : s) std::printf("\\x%02x", c);
}

static void dump(const DisplayState& d) {
  std::printf("composition=%s composing=%d highlight=%d\n",
              d.raw.composition.c_str(), d.composing, d.displayedCursor);
  std::printf("rime 原始序（%zu 个，前 10）:\n", d.raw.candidates.size());
  for (size_t i = 0; i < d.raw.candidates.size() && i < 10; ++i) {
    std::printf("  raw[%zu] text=%s hex=", i, d.raw.candidates[i].first.c_str());
    hexdump(d.raw.candidates[i].first);
    std::printf(" comment=%s\n", d.raw.candidates[i].second.c_str());
  }
  std::printf("显示序（perm %zu 个）:\n", d.displayPerm.size());
  for (size_t i = 0; i < d.display.size() && i < 10; ++i) {
    std::printf("  disp[%zu] text=%s hex=", i, d.display[i].first.c_str());
    hexdump(d.display[i].first);
    std::printf("\n");
  }
}

int main() {
  setenv("MOQI_RIME_LIB", "/home/dev/.local/lib/moqi-im/librime.so", 1);
  setenv("MOQI_RIME_DATA", "/home/dev/.local/lib/moqi-im/rime", 1);
  setenv("MOQI_RIME_USER_DATA", "/tmp/fe-user", 1);

  EngineCore& core = EngineCore::instance();
  RimeRuntime& runtime = RimeRuntime::instance();
  if (!core.ensureEngine()) {
    std::printf("ensureEngine FAIL\n");
    return 2;
  }
  std::printf("等待部署...");
  for (int i = 0; i < 600; ++i) {
    if (runtime.maintenanceDone()) break;
    std::this_thread::sleep_for(std::chrono::seconds(1));
    if (i % 10 == 0) std::printf(".");
    std::fflush(stdout);
  }
  std::printf("\nmaintenanceDone=%d\n", runtime.maintenanceDone());
  if (!runtime.maintenanceDone()) return 2;

  SessionId sid = runtime.createSession();
  if (sid == 0) {
    std::printf("createSession FAIL\n");
    return 2;
  }

  std::string tracked, atCommit;
  Moqi::ContextualCommits commits;
  DisplayState empty;

  for (int key : {'f', 'e'}) {
    core.processKey(sid, key, 0, false, false, {}, -1, false, empty);
    DisplayState d = core.buildDisplay(sid, tracked, atCommit, commits, 0);
    std::printf("\n===== 键 '%c' 之后 =====\n", key);
    dump(d);
  }

  // 释放会话，避免驱动退出时 userdb 状态混乱。
  runtime.destroySession(sid);
  return 0;
}
