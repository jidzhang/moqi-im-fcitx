//
//	engine_bench —— 引擎侧每键耗时基准。
//
//	模拟真实打字：整句拼音输入 + 空格选词 + 继续下一句，统计
//	processKey + buildDisplay 的每键耗时分布（均值/中位/P95/最大）。
//	口径对齐 Windows 版"每键处理时间"（前端链路的引擎部分）。
//
#include "enginecore.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

using moqi::DisplayState;
using moqi::EngineCore;
using moqi::RimeRuntime;
using moqi::rimeapi::SessionId;
using namespace moqi::rimeapi;

// 典型打字序列：句子拼音 + 空格选词。用拼音字母模拟（不依赖真实词库命中）。
static const char* kSentences[] = {
    "jintiantianqizenmeyang",
    "moqishurufazhenhaoyong",
    "woxiangyaoyigengkuaideshurufa",
    "shurufadeshuchusuduyuokuaiyuehao",
    "zhegebanbendeyinqingfeichangkuai",
    "meigeanjiansudeyouhuadouyoujiazhijiazhi",
};

int main(int argc, char** argv) {
  EngineCore& core = EngineCore::instance();
  RimeRuntime& rt = RimeRuntime::instance();
  if (!core.ensureEngine()) { std::printf("engine fail\n"); return 1; }
  for (int i = 0; i < 600 && !rt.maintenanceDone(); ++i)
    std::this_thread::sleep_for(std::chrono::seconds(1));

  SessionId sid = rt.createSession();
  std::string tracked, atCommit;
  Moqi::ContextualCommits commits;

  std::vector<double> keyMs;      // 组字键
  std::vector<double> selectMs;   // 选择键（空格）
  int passes = argc > 1 ? std::atoi(argv[1]) : 5;

  for (int p = 0; p < passes; ++p) {
    for (const char* sent : kSentences) {
      std::string pending;
      for (const char* c = sent; *c; ++c) {
        pending.push_back(*c);
        auto t0 = std::chrono::steady_clock::now();
        bool handled = core.processKey(sid, *c, 0, false, !pending.empty() && pending.size() > 1,
                                       {}, -1, false, DisplayState{});
        core.updateTrackedRawInput(tracked, atCommit, *c, handled, false);
        DisplayState d = core.buildDisplay(sid, tracked, atCommit, commits, 0);
        auto t1 = std::chrono::steady_clock::now();
        double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        if (d.composing) keyMs.push_back(ms);
        // 每 4~6 个字母模拟一次空格选词
        if (pending.size() % 5 == 0 && d.composing && !d.display.empty()) {
          auto s0 = std::chrono::steady_clock::now();
          core.processKey(sid, ' ', 0, false, true, d.displayPerm,
                          d.displayedCursor, false, d);
          DisplayState after = core.buildDisplay(sid, tracked, atCommit, commits, 0);
          auto s1 = std::chrono::steady_clock::now();
          selectMs.push_back(std::chrono::duration<double, std::milli>(s1 - s0).count());
          if (!after.raw.commit.empty()) { tracked.clear(); pending.clear(); }
        }
      }
      // 句尾 Escape 清组字
      core.processKey(sid, 0xff1b, 0, false, false, {}, -1, false, DisplayState{});
      tracked.clear(); atCommit.clear(); pending.clear();
    }
  }

  auto stats = [](std::vector<double>& v, const char* label) {
    if (v.empty()) { std::printf("%s: 无样本\n", label); return; }
    std::sort(v.begin(), v.end());
    double sum = 0; for (double x : v) sum += x;
    std::printf("%s: n=%zu avg=%.3fms p50=%.3f p95=%.3f max=%.3f\n",
                label, v.size(), sum / v.size(),
                v[v.size() / 2], v[(size_t)(v.size() * 0.95)], v.back());
  };
  stats(keyMs, "组字键（processKey+buildDisplay）");
  stats(selectMs, "选择键（空格，含候选上屏）");

  // 分解：processKey 与 buildDisplay 各自的占比（单独再测一轮）
  std::vector<double> pkMs, bdMs;
  std::string tracked2, atCommit2;
  Moqi::ContextualCommits commits2;
  std::string pending = "jin";
  for (char ch : std::string("tiantianqizenmeyangbucuo")) {
    pending.push_back(ch);
    auto t0 = std::chrono::steady_clock::now();
    core.processKey(sid, ch, 0, false, true, {}, -1, false, DisplayState{});
    auto t1 = std::chrono::steady_clock::now();
    core.buildDisplay(sid, tracked2, atCommit2, commits2, 0);
    auto t2 = std::chrono::steady_clock::now();
    pkMs.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    bdMs.push_back(std::chrono::duration<double, std::milli>(t2 - t1).count());
    core.updateTrackedRawInput(tracked2, atCommit2, ch, true, false);
  }
  stats(pkMs, "  ├ processKey（rime 按键处理）");
  stats(bdMs, "  └ buildDisplay（快照+rerank+UI 数据）");

  rt.destroySession(sid);
  return 0;
}
