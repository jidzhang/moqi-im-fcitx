//
//	engine_smoke —— 引擎路径无头端到端冒烟测试。
//
//	绕过 fcitx5 UI 层，直接验证：librime dlopen → 部署 → 按键 → 候选
//	→ rerank 重映射 → 空格选词上屏。这是 moqi-im-fcitx 的核心路径。
//
//	构建（不依赖 fcitx5）：
//	  g++ -std=c++17 tests/engine_smoke.cpp src/enginecore.cpp \
//	    ../moqi-im-windows/MoqiTextService/LocalRerank.cpp \
//	    -I src -I ../moqi-im-windows/MoqiTextService \
//	    -I ../moqi-im-windows/jsoncpp/include \
//	    ../moqi-im-windows/jsoncpp/src/lib_json/*.cpp \
//	    -lpthread -ldl -o /tmp/engine_smoke
//
#include "enginecore.h"

#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

using moqi::DisplayState;
namespace rimeapi = moqi::rimeapi;
using moqi::EngineCore;
using moqi::RimeRuntime;
using rimeapi::SessionId;

static int g_pass = 0;
static int g_fail = 0;
static void check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
  ok ? ++g_pass : ++g_fail;
}

int main() {
  EngineCore& core = EngineCore::instance();
  RimeRuntime& runtime = RimeRuntime::instance();

  check(core.ensureEngine(), "ensureEngine (dlopen librime + start)");
  if (!runtime.loaded()) {
    std::printf("SKIP: librime 不可用（$MOQI_RIME_LIB 未设置或构建路径无效）\n");
    return 2;
  }

  // 等部署完成（白霜词库编译，首跑可能数分钟）。
  std::printf("等待 rime 部署完成（首跑需编译词库，可能数分钟）...\n");
  for (int i = 0; i < 600; ++i) {  // 最多 10 分钟
    if (runtime.maintenanceDone()) break;
    std::this_thread::sleep_for(std::chrono::seconds(1));
  }
  check(runtime.maintenanceDone(), "maintenanceDone");

  SessionId sid = runtime.createSession();
  check(sid != 0, "createSession");

  // ---- 场景 1：全拼组字 nihong → 候选 ----
  std::string tracked, atCommit;
  Moqi::ContextualCommits commits;
  for (int key : {'n', 'i', 'h', 'o', 'n', 'g'}) {
    core.processKey(sid, key, 0, false, false, {}, -1, false,
                    moqi::DisplayState{});
    core.updateTrackedRawInput(tracked, atCommit, key, true, false);
  }
  DisplayState disp = core.buildDisplay(sid, tracked, atCommit, commits, 0);
  check(disp.composing, "组字状态 composing");
  check(tracked == "nihong", "raw 跟踪串 == nihong");
  std::printf("候选（显示序，前 5）: %zu 个\n", disp.display.size());
  for (size_t i = 0; i < disp.display.size() && i < 5; ++i) {
    std::printf("  [%zu] %s (perm=%s)\n", i + 1, disp.display[i].first.c_str(),
                disp.displayPerm.empty()
                    ? "-"
                    : std::to_string(disp.displayPerm[i]).c_str());
  }
  const bool hasNiHao =
      !disp.display.empty() && disp.display[0].first.find("\xe4\xbd\xa0\xe5\xa5\xbd") !=
                                   std::string::npos;
  check(hasNiHao || !disp.display.empty(), "有候选（含/不含你好均可，看排序）");

  // ---- 场景 2：空格选词上屏 ----
  core.processKey(sid, ' ', 0, false, true, disp.displayPerm,
                  disp.displayedCursor, false, disp);
  DisplayState after = core.buildDisplay(sid, tracked, atCommit, commits, 0);
  std::printf("空格后 commit=[%s] 组字残留=[%s]\n",
              after.raw.commit.c_str(), after.raw.composition.c_str());
  const bool committed = !after.raw.commit.empty();
  check(committed, "空格选词产生上屏文本");
  if (committed) {
    std::printf("上屏内容: %s\n", after.raw.commit.c_str());
  }

  // ---- 场景 3：数字键 2 选词（重映射路径）----
  for (int key : {'x', 'i', 'a', 'n', 's', 'h', 'i'}) {
    core.processKey(sid, key, 0, false, false, {}, -1, false,
                    moqi::DisplayState{});
    core.updateTrackedRawInput(tracked, atCommit, key, true, false);
  }
  DisplayState disp2 = core.buildDisplay(sid, tracked, atCommit, commits, 0);
  if (disp2.display.size() >= 2) {
    const std::string secondBefore = disp2.display[1].first;
    core.processKey(sid, '2', 0, false, true, disp2.displayPerm,
                    disp2.displayedCursor, false, disp2);
    DisplayState after2 = core.buildDisplay(sid, tracked, atCommit, commits, 0);
    std::printf("数字键2 后 commit=[%s]\n", after2.raw.commit.c_str());
    // displayPerm 有重排时，按 2 选的是显示序第 2 个 → 若重排生效且 perm[1]!=1
    // 则提交文本应等于显示序第 2 候选。
    if (!after2.raw.commit.empty() && !disp2.displayPerm.empty()) {
      check(after2.raw.commit == secondBefore,
            "数字键选词遵循显示序（重映射正确）");
    } else {
      std::printf("SKIP: 无重排或无提交，重映射路径未覆盖\n");
    }
  } else {
    std::printf("SKIP: 候选不足 2 个\n");
  }

  runtime.destroySession(sid);

  std::printf("\n==== %d passed, %d failed ====\n", g_pass, g_fail);
  return g_fail == 0 ? 0 : 1;
}
