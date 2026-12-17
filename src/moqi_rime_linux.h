//
//	moqi_rime_linux.h —— RimeCore.cpp（Windows rime.dll 运行时加载器）的
//	Linux 等价实现。
//
//	契约与 Windows 版逐点对齐：
//	- dlopen 随包发布的 librime.so，经 **rime_get_api()** 取 RimeApi 结构表
//	  （librime 官方推荐的动态使用方式；Windows 版的逐符号 dlsym 在 Linux
//	  不可行——除 rime_get_api 外导出均为 C++ mangled 名）；
//	- 可选成员（highlight_candidate_on_current_page / change_page）判空降级，
//	  语义同 Windows 版 procAvailable；
//	- 结构 data_size 版本化：RIME_STRUCT_INIT 宏填 size；
//	- librime 非线程安全：所有 API 调用必须持有 runtime.mutex()；
//	- 引擎启动（setup/initialize/maintenance）一次性、幂等、后台线程。
//
//	rimeapi 命名空间下提供 librime 类型的别名桥，调用方代码与 Windows
//	侧 RimeCore.h 的镜像类型名保持一致（enginecore.cpp 等零改动）。
//
#ifndef MOQI_RIME_LINUX_H_
#define MOQI_RIME_LINUX_H_

#include <rime_api.h>

#include <cstdint>
#include <dlfcn.h>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace moqi {

namespace rimeapi {
// 别名桥：Windows 侧 RimeCore.h 的镜像类型名 → librime 官方类型。
typedef ::RimeSessionId SessionId;
typedef ::RimeTraits Traits;
typedef ::RimeComposition Composition;
typedef ::RimeCandidate Candidate;
typedef ::RimeMenu Menu;
typedef ::RimeCommit Commit;
typedef ::RimeContext Context;
typedef ::RimeSchemaListItem RimeSchemaListItem;
typedef ::RimeSchemaList RimeSchemaList;
}  // namespace rimeapi

// 引擎状态快照：形状与 moqi-daemon DaemonEngine::EngineState 一致，
// 保证热路径移植逐行对齐。
struct EngineState {
  std::string commit;
  std::string composition;
  int compositionLength = 0;
  int cursorPos = 0;
  int selStart = 0;
  int selEnd = 0;
  int highlightedIndex = -1;
  int pageNo = 0;
  int isLastPage = 0;
  std::string selectKeys;
  std::vector<std::pair<std::string, std::string>> candidates;  // (text, comment)
  bool asciiMode = false;
  bool fullShape = false;
  bool asciiPunct = false;
};

#ifndef MOQI_FCITX_VERSION
#define MOQI_FCITX_VERSION "0.1.0"
#endif

class RimeRuntime {
 public:
  static RimeRuntime& instance() {
    static RimeRuntime runtime;
    return runtime;
  }

  // 引擎 API 调用必须持锁（librime 非线程安全，与 Windows 版一致）。
  std::recursive_mutex& mutex() { return apiMutex_; }

  // dlopen + 取 API 结构表。失败返回 false。
  bool load(const std::string& libPath) {
    std::lock_guard<std::mutex> lock(loadMutex_);
    if (module_) return api_ != nullptr;
    module_ = ::dlopen(libPath.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!module_) return false;
    auto* getApi =
        reinterpret_cast<RimeApi* (*)(void)>(::dlsym(module_, "rime_get_api"));
    if (!getApi) {
      ::dlclose(module_);
      module_ = nullptr;
      return false;
    }
    api_ = getApi();
    if (!api_ || !api_->setup || !api_->initialize || !api_->start_maintenance ||
        !api_->process_key) {
      ::dlclose(module_);
      module_ = nullptr;
      api_ = nullptr;
      return false;
    }
    return true;
  }

  bool loaded() const { return module_ != nullptr && api_ != nullptr; }

  // 一次性引擎启动：setup → initialize → maintenance（后台线程）→ join。
  // 幂等；由 ensureSession 在首键时调用。维护模式下 process_key 返回
  // False，与 Windows daemon 行为一致。
  void ensureStarted(const std::string& sharedDataDir,
                     const std::string& userDataDir, const std::string& logDir) {
    std::lock_guard<std::mutex> lock(startMutex_);
    if (started_ || !loaded()) return;
    rimeapi::Traits traits = {};
    RIME_STRUCT_INIT(rimeapi::Traits, traits);
    traits.shared_data_dir = sharedDataDir.c_str();
    traits.user_data_dir = userDataDir.c_str();
    traits.distribution_name = "Moqi";
    traits.distribution_code_name = "moqi-im-fcitx";
    traits.distribution_version = MOQI_FCITX_VERSION;
    traits.app_name = "rime.moqi-im-fcitx";
    const char* logLevel = ::getenv("MOQI_RIME_LOG_LEVEL");
    traits.min_log_level = logLevel && *logLevel ? ::atoi(logLevel) : 1;
    traits.log_dir = logDir.c_str();
    {
      std::lock_guard<std::recursive_mutex> apiLock(apiMutex_);
      api_->setup(&traits);
      api_->initialize(&traits);
    }
    // 部署（编译词典）放后台线程；期间 process_key 返回 False。
    std::thread([this]() {
      api_->start_maintenance(False);
      if (api_->join_maintenance_thread) {
        api_->join_maintenance_thread();
      }
      std::lock_guard<std::mutex> lock(startMutex_);
      maintenanceDone_ = true;
    }).detach();
    started_ = true;
  }

  bool maintenanceDone() const {
    std::lock_guard<std::mutex> lock(startMutex_);
    return maintenanceDone_;
  }

  // ---- 会话 ----
  rimeapi::SessionId createSession() {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    return api_->create_session();
  }
  bool findSession(rimeapi::SessionId id) {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    return api_->find_session(id) != 0;
  }
  void destroySession(rimeapi::SessionId id) {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    api_->destroy_session(id);
  }

  // ---- 按键 ----
  bool processKey(rimeapi::SessionId id, int keycode, int mask) {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    return api_->process_key(id, keycode, mask) != 0;
  }
  void clearComposition(rimeapi::SessionId id) {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    api_->clear_composition(id);
  }

  // ---- 提交 ----
  bool getCommit(rimeapi::SessionId id, rimeapi::Commit* commit) {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    return api_->get_commit(id, commit) != 0;
  }
  void freeCommit(rimeapi::Commit* commit) {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    api_->free_commit(commit);
  }

  // ---- 上下文 ----
  bool getContext(rimeapi::SessionId id, rimeapi::Context* context) {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    return api_->get_context(id, context) != 0;
  }
  void freeContext(rimeapi::Context* context) {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    api_->free_context(context);
  }

  // ---- 原始输入串（组字中 Shift 上屏用）----
  std::string getInput(rimeapi::SessionId id) {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    if (!api_->get_input) return "";
    const char* in = api_->get_input(id);
    return in ? std::string(in) : std::string();
  }

  // ---- 选项 ----
  void setOption(rimeapi::SessionId id, const char* option, bool value) {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    api_->set_option(id, option, value ? True : False);
  }
  bool getOption(rimeapi::SessionId id, const char* option) {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    return api_->get_option(id, option) != 0;
  }

  // ---- 候选操作 ----
  bool selectCandidateOnCurrentPage(rimeapi::SessionId id, size_t index) {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    return api_->select_candidate_on_current_page(id, index) != 0;
  }
  bool highlightCandidateOnCurrentPage(rimeapi::SessionId id, size_t index) {
    // 可选成员：缺失（老 librime）时优雅降级。
    if (!api_->highlight_candidate_on_current_page) return false;
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    return api_->highlight_candidate_on_current_page(id, index) != 0;
  }
  bool changePage(rimeapi::SessionId id, bool backward) {
    if (!api_->change_page) return false;
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    return api_->change_page(id, backward ? True : False) != 0;
  }

  // ---- 状态快照（整份持锁拷贝，避免 commit/context/options 三段漂移）----
  EngineState currentState(rimeapi::SessionId id) {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    EngineState state;
    if (id == 0 || !api_->find_session(id)) return state;
    rimeapi::Commit commit = {};
    RIME_STRUCT_INIT(rimeapi::Commit, commit);
    if (api_->get_commit(id, &commit)) {
      state.commit = commit.text ? commit.text : "";
      api_->free_commit(&commit);
    }
    rimeapi::Context context = {};
    RIME_STRUCT_INIT(rimeapi::Context, context);
    if (api_->get_context(id, &context)) {
      state.composition =
          context.composition.preedit ? context.composition.preedit : "";
      state.compositionLength = context.composition.length;
      state.cursorPos = context.composition.cursor_pos;
      state.selStart = context.composition.sel_start;
      state.selEnd = context.composition.sel_end;
      state.highlightedIndex = context.menu.highlighted_candidate_index;
      state.pageNo = context.menu.page_no;
      state.isLastPage = context.menu.is_last_page;
      state.selectKeys =
          context.menu.select_keys ? context.menu.select_keys : "";
      const int count = context.menu.num_candidates;
      if (count > 0 && context.menu.candidates) {
        state.candidates.reserve(count);
        for (int i = 0; i < count; ++i) {
          const rimeapi::Candidate& c = context.menu.candidates[i];
          state.candidates.emplace_back(c.text ? c.text : "",
                                        c.comment ? c.comment : "");
        }
      }
      api_->free_context(&context);
    }
    state.asciiMode = api_->get_option(id, "ascii_mode") != 0;
    state.fullShape = api_->get_option(id, "full_shape") != 0;
    state.asciiPunct = api_->get_option(id, "ascii_punct") != 0;
    return state;
  }

  // ---- 方案 ----
  std::string currentSchema(rimeapi::SessionId id) {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    char buf[128] = {};
    if (api_->get_current_schema) {
      api_->get_current_schema(id, buf, sizeof(buf));
    }
    return buf;
  }
  bool selectSchema(rimeapi::SessionId id, const char* schemaId) {
    std::lock_guard<std::recursive_mutex> lock(apiMutex_);
    if (!api_->select_schema) return false;
    return api_->select_schema(id, schemaId) != 0;
  }

  static const char* version() { return MOQI_FCITX_VERSION; }

 private:
  RimeRuntime() = default;
  ~RimeRuntime() {
    if (module_) ::dlclose(module_);
  }

  void* module_ = nullptr;
  RimeApi* api_ = nullptr;
  std::mutex loadMutex_;
  mutable std::mutex startMutex_;
  std::recursive_mutex apiMutex_;
  bool started_ = false;
  bool maintenanceDone_ = false;
};

}  // namespace moqi

#endif  // MOQI_RIME_LINUX_H_
