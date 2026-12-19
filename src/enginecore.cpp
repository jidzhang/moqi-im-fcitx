//
//	enginecore.cpp —— 引擎热路径实现（对应 moqi-daemon DaemonEngine.cpp）。
//
#include "enginecore.h"

#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdlib>
#include <fstream>

namespace moqi {

namespace {

// Linux 搜索序列：env → 构建期注入路径（开发/打包两种落位）→ 系统。
// 与 Windows 版 loadLibrary 的"随包 rime.dll 优先"一致。
std::string findRimeLibrary() {
  const char* env = ::getenv("MOQI_RIME_LIB");
  if (env && *env) return env;
#ifdef MOQI_RIME_LIB_BUILD
  {
    struct ::stat st = {};
    if (::stat(MOQI_RIME_LIB_BUILD, &st) == 0) return MOQI_RIME_LIB_BUILD;
  }
#endif
  {
    const std::string pkg = "/usr/lib/moqi-im/librime.so";
    struct ::stat st = {};
    if (::stat(pkg.c_str(), &st) == 0) return pkg;
  }
  return "librime.so";  // 交给系统搜索路径
}

// 数据目录解析与创建（对应 daemon 的 moqiAppDataDir / input_methods 布局）。
// - sharedDataDir：白霜方案 + 词库 + zh-bigram.tsv（deb 落位
//   /usr/share/moqi-im/rime；开发期 MOQI_RIME_DATA 直指 rime-frost 检出）。
// - userDataDir：标准 Rime 用户目录（~/.local/share/moqi-im/rime），
//   单 user dir + 一次部署（Rime 生态约束，同 daemon）。
std::string homeDir() {
  const char* h = ::getenv("HOME");
  return h && *h ? std::string(h) : std::string("/");
}

void ensureDir(const std::string& path) { ::mkdir(path.c_str(), 0755); }

}  // namespace

EngineCore& EngineCore::instance() {
  static EngineCore core;
  return core;
}

bool EngineCore::ensureEngine() {
  std::lock_guard<std::mutex> lock(startMutex_);
  if (started_) return true;

  RimeRuntime& runtime = RimeRuntime::instance();
  if (!runtime.load(findRimeLibrary())) return false;

  // 共享数据目录：env → 构建期路径 → deb 落位。
  const char* envData = ::getenv("MOQI_RIME_DATA");
  if (envData && *envData) {
    sharedDataDir_ = envData;
  }
#ifdef MOQI_RIME_DATA_BUILD
  if (sharedDataDir_.empty()) {
    struct ::stat st = {};
    if (::stat(MOQI_RIME_DATA_BUILD, &st) == 0) sharedDataDir_ = MOQI_RIME_DATA_BUILD;
  }
#endif
  if (sharedDataDir_.empty()) sharedDataDir_ = "/usr/share/moqi-im/rime";

  const std::string dataRoot = homeDir() + "/.local/share/moqi-im";
  appDataRoot_ = dataRoot;
  userDataDir_ = dataRoot + "/rime";
  // 测试隔离：无头驱动与运行中的 fcitx5 共享用户词典会撞 LevelDB 锁，
  // 测试用拷贝目录（daemon 测试同款需求）。
  if (const char* envUser = ::getenv("MOQI_RIME_USER_DATA")) {
    if (*envUser) userDataDir_ = envUser;
  }
  ensureDir(homeDir() + "/.local/share");
  ensureDir(dataRoot);
  ensureDir(userDataDir_);

  // 重排数据（zh-bigram.tsv / contextual_lift.json / typo_memory.tsv）。
  // 表缺失时各层优雅降级（floorCount 保护），不影响主体打字。
  Moqi::RerankData::instance().ensureLoaded(sharedDataDir_, appDataRoot_);
  Moqi::TypoMemoryStore::instance().ensureLoaded(appDataRoot_);

  runtime.ensureStarted(sharedDataDir_, userDataDir_, dataRoot + "/log");
  started_ = true;
  return true;
}

bool EngineCore::processKey(rimeapi::SessionId session, int keycode, int mask,
                            bool isUp, bool composingBefore,
                            const std::vector<int>& displayPerm,
                            int displayedCursor, bool displayedCursorOverride,
                            const DisplayState& beforeArrow) {
  RimeRuntime& runtime = RimeRuntime::instance();
  if (session == 0 || !runtime.findSession(session)) return false;

  const bool isArrow =
      !isUp && (keycode == 0xff52 /*Up*/ || keycode == 0xff54 /*Down*/);
  EngineState beforeState;
  if (isArrow) beforeState = runtime.currentState(session);

  int effKeycode = keycode;
  if (!isUp && mask == 0 && composingBefore) {
    // 重排后的索引换算（DaemonEngine::processKey）：显示序与引擎序不一致
    // 时，空格/数字指向显示位次，必须换算成引擎索引再发给引擎，否则
    // 按 2 选错词（历史实报教训）。
    int target = -1;
    if (keycode == ' ') {
      target = displayedCursor;
    } else if (keycode >= '1' && keycode <= '9') {
      target = keycode - '1';
    }
    if (target >= 0 &&
        target < static_cast<int>(displayPerm.size()) && !displayPerm.empty()) {
      const int engineIdx = displayPerm[target];
      if (((keycode == ' ' && displayedCursorOverride) ||
           engineIdx != target) &&
          engineIdx >= 0 &&
          engineIdx < static_cast<int>(beforeArrow.raw.candidates.size())) {
        effKeycode = '1' + engineIdx;  // 数字 keysym == ASCII
      }
    }
  }

  const bool backendRet = runtime.processKey(session, effKeycode, mask);

  if (isArrow && mask == 0 && !beforeState.candidates.empty()) {
    // 箭头导航回退：引擎忽略 Up/Down 时自己移动高亮
    // （backend applyArrowNavigationFallback）。
    const EngineState afterState = runtime.currentState(session);
    if (!afterState.candidates.empty() &&
        afterState.highlightedIndex == beforeState.highlightedIndex) {
      int target =
          beforeState.highlightedIndex < 0 ? 0 : beforeState.highlightedIndex;
      if (keycode == 0xff52 && target > 0) {
        --target;
      } else if (keycode == 0xff54 &&
                 target < static_cast<int>(afterState.candidates.size()) - 1) {
        ++target;
      }
      if (target != afterState.highlightedIndex &&
          runtime.highlightCandidateOnCurrentPage(session,
                                                  static_cast<size_t>(target))) {
        return true;
      }
    }
  }

  if (!backendRet) {
    // Return 在组字中即使引擎未消费也标记消费（上屏原始输入语义）；
    // Shift/CapsLock 单独按下不透传（中英切换由引擎选项承载）。
    if (composingBefore && keycode == 0xff0d /*Return*/) return true;
    if ((keycode == 0xffe1 /*Shift_L*/ || keycode == 0xffe2 /*Shift_R*/ ||
         keycode == 0xffe5 /*CapsLock*/) &&
        (mask == 0 || (mask & (1 << 30)))) {
      return true;
    }
  }
  return backendRet;
}

void EngineCore::updateTrackedRawInput(std::string& tracked,
                                       std::string& atCommit, int keysym,
                                       bool handled, bool isDigitSelection) {
  if (!handled) return;
  // keysym == ASCII（字母小写/数字/撇号/退格/空格/回输/ESC 均为 XK ASCII 区）。
  if (keysym == 0xff08 /*BackSpace*/) {
    if (!tracked.empty()) tracked.pop_back();  // 跟踪串只含 ASCII
    return;
  }
  if (keysym == ' ' || keysym == 0xff0d /*Return*/) {
    atCommit = tracked;
    return;
  }
  if (keysym == 0xff1b /*Escape*/) {
    atCommit.clear();
    tracked.clear();
    return;
  }
  const bool digit = (keysym >= '1' && keysym <= '9');
  if (digit || isDigitSelection) {
    atCommit = tracked;
    return;
  }
  if (keysym >= 'a' && keysym <= 'z') {
    tracked.push_back(static_cast<char>(keysym));
    return;
  }
  if (keysym == '\'' && !tracked.empty() && tracked.back() != '\'') {
    tracked.push_back('\'');
    return;
  }
  if (!tracked.empty() && keysym >= 0x20 && keysym != '\'') {
    tracked.clear();
  }
}

DisplayState EngineCore::buildDisplay(rimeapi::SessionId session,
                                      std::string& tracked,
                                      std::string& atCommit,
                                      Moqi::ContextualCommits& commits,
                                      int candidateCount) {
  RimeRuntime& runtime = RimeRuntime::instance();
  const EngineState state = runtime.currentState(session);

  DisplayState out;
  out.raw = state;

  const Moqi::RerankConfig& rerankCfg = Moqi::RerankData::instance().config();

  // 提交侧（DaemonEngine::buildResponse 提交分支，去 AI/explicitMemory）。
  // raw 优先取当前跟踪值，回退提交按键上的快照。
  const std::string raw = !tracked.empty() ? tracked : atCommit;
  if (!state.commit.empty()) {
    if (!raw.empty()) {
      Moqi::TypoMemoryStore::instance().record(raw, state.commit);
    }
    commits.push(state.commit, rerankCfg.windowSeconds);
    atCommit.clear();
    tracked.clear();
  }

  if (state.composition.empty()) {
    out.composing = false;
    out.displayedCursor = 0;
    return out;
  }
  out.composing = true;

  size_t visible = state.candidates.size();
  if (candidateCount > 0 && visible > static_cast<size_t>(candidateCount)) {
    visible = static_cast<size_t>(candidateCount);
  }
  if (visible == 0) {
    out.displayedCursor = state.highlightedIndex;
    return out;
  }

  // 截断后的候选进重排流水线（与 Go currentVisibleBackendState 一致）。
  std::vector<Moqi::Cand> cands(state.candidates.begin(),
                                state.candidates.begin() +
                                    static_cast<long>(visible));
  int cursor = state.highlightedIndex;
  const std::vector<Moqi::Cand> engineOrder = cands;
  std::string tail;
  if (commits.activeTail(rerankCfg.windowSeconds, &tail)) {
    Moqi::applyContextualLift(tail, cands, cursor);
    Moqi::applyBigramRerank(tail, cands, cursor);
  }
  Moqi::applyMixedPairRerank(state.composition, cands, cursor);
  // 整句搭配证据换位（2026-11-20 搭配层两案）：mixedPair 未动时用
  // bigram 后继表的"有据对数优势"翻罚分(-4)杀不动的固定搭配病句。
  Moqi::applyCollocationRerank(state.composition, cands, cursor);
  out.displayPerm = Moqi::buildDisplayPerm(engineOrder, cands);

  // 错字记忆提顶：同一 raw 上次选过的词已在候选里则提到第 1 位（仅改
  // 显示，displayPerm 同步旋转；与 Go 行为逐位一致）。
  if (!tracked.empty() && cands.size() > 1) {
    const std::string remembered =
        Moqi::TypoMemoryStore::instance().lookup(tracked);
    if (!remembered.empty() && cands[0].first != remembered) {
      for (size_t i = 1; i < cands.size(); ++i) {
        if (cands[i].first == remembered) {
          const Moqi::Cand item = cands[i];
          cands.erase(cands.begin() + static_cast<long>(i));
          cands.insert(cands.begin(), item);
          // 2026-11-02 修复：提顶改了显示顺序，displayPerm 必须同步旋转
          //（buildDisplayPerm 在"同序"时返回空——恒等映射；提顶恰恰
          // 打破恒等，必须显式生成旋转后的映射）。
          if (out.displayPerm.empty()) {
            out.displayPerm.resize(cands.size());
            for (size_t k = 0; k < cands.size(); ++k) out.displayPerm[k] = static_cast<int>(k);
          }
          if (i < out.displayPerm.size()) {
            const int picked = out.displayPerm[i];
            out.displayPerm.erase(out.displayPerm.begin() + static_cast<long>(i));
            out.displayPerm.insert(out.displayPerm.begin(), picked);
          }
          break;
        }
      }
    }
  }

  out.display = std::move(cands);
  out.displayedCursor = cursor;
  return out;
}

}  // namespace moqi
