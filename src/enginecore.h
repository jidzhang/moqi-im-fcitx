//
//	enginecore.h —— 墨奇引擎热路径（fcitx5 前端内嵌版）。
//
//	与 moqi-daemon/src/DaemonEngine.cpp 逐行对齐的子集（Lite 口径）：
//	processKey + 数字/空格显示序→引擎序重映射、箭头高亮回退、
//	Return/Shift/CapsLock 消费回退、raw input 跟踪、LocalRerank 四层
//	流水线 + 错字提顶、短窗连贯记忆。跳过：AI/overlay/数字直通/
//	分号次选（TSF 特有或依赖未随 Lite 移植的模块）。
//
//	组织方式：重排 / 连贯 / 错字记忆来自 moqi-engine-core 静态库
//	（extern/moqi-engine-core submodule），与 moqi-im-windows / moqi-daemon
//	共享同一份调优参数。
//
#ifndef MOQI_ENGINECORE_H_
#define MOQI_ENGINECORE_H_

#include <moqi/engine/LocalRerank.h>
#include "moqi_rime_linux.h"

#include <mutex>
#include <string>
#include <vector>

namespace moqi {

// 重排后的显示状态（buildResponse 的结构化等价物）。
struct DisplayState {
  EngineState raw;
  std::vector<Moqi::Cand> display;   // 重排后显示序候选
  std::vector<int> displayPerm;      // 显示序 → 引擎序（空表=恒等）
  int displayedCursor = 0;           // 显示序高亮（-1=无）
  bool composing = false;
};

class EngineCore {
 public:
  static EngineCore& instance();

  // 搜索并 dlopen librime.so；再启动引擎（幂等）。失败返回 false，
  // 前端降级为不接管按键。
  bool ensureEngine();

  // 一次按键处理（ DaemonEngine::processKey 等价）。
  // 返回值：backendRet（引擎是否消费，含 Return/Shift/Caps 消费回退）。
  bool processKey(rimeapi::SessionId session, int keycode, int mask,
                  bool isUp, bool composingBefore,
                  const std::vector<int>& displayPerm, int displayedCursor,
                  bool displayedCursorOverride, const DisplayState& beforeArrow);

  // 键后快照 + rerank 流水线（ DaemonEngine::buildResponse 等价）。
  // 提交处理在内部完成：TypoMemory record、ContextualCommits push、
  // raw 跟踪串清理（tracked / atCommit 由调用方的会话状态持有）。
  DisplayState buildDisplay(rimeapi::SessionId session,
                            std::string& tracked, std::string& atCommit,
                            Moqi::ContextualCommits& commits,
                            int candidateCount);

  // raw input 跟踪（ DaemonEngine::updateTrackedRawInput 等价）。
  // keyAscii: 0=非 ASCII 键；keycodeSym: fcitx keysym；handled: 引擎消费。
  void updateTrackedRawInput(std::string& tracked, std::string& atCommit,
                             int keysym, bool handled, bool isDigitSelection);

 private:
  EngineCore() = default;
  bool started_ = false;
  std::mutex startMutex_;
  std::string sharedDataDir_;
  std::string userDataDir_;
  std::string appDataRoot_;
};

// fcitx keysym → rime keycode 换算与 ASCII 判定的共享工具。
// 空格/数字/字母在组字中的选择判定与 DaemonEngine 的 vkSpace/1..9 一致。
inline bool isAsciiCodepoint(const std::string& s) {
  return s.size() == 1 && static_cast<unsigned char>(s[0]) < 0x80;
}

}  // namespace moqi

#endif  // MOQI_ENGINECORE_H_
