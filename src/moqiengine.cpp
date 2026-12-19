//
//	moqiengine.cpp —— fcitx5 5.0.21 前端实现。
//
//	按键语义对齐：MoqiClient.filterKeyDown/onKeyDown + DaemonEngine
//	（filter 与 process 两阶段合并在 keyEvent 里）。
//
#include "moqiengine.h"

#include "moqicandidate.h"

#include <fcitx/addonmanager.h>
#include <fcitx/inputpanel.h>
#include <fcitx/text.h>
#include <fcitx/userinterface.h>
#include <fcitx-utils/i18n.h>
#include <fcitx-utils/textformatflags.h>

namespace moqi {

namespace {
// 修饰位换算（fcitx5-rime 同款）：Alt(Mod1)/CapsLock/Shift/Ctrl/Super 保留，
// Super→Super2（Gtk 虚拟位），释放键打 IBUS_RELEASE_MASK（1<<30）。
uint32_t rimeModifiers(const fcitx::Key& rawKey, bool isRelease) {
  auto states = rawKey.states() &
                fcitx::KeyStates{fcitx::KeyState::Mod1,
                                 fcitx::KeyState::CapsLock,
                                 fcitx::KeyState::Shift,
                                 fcitx::KeyState::Ctrl,
                                 fcitx::KeyState::Super};
  if (states.test(fcitx::KeyState::Super)) {
    states |= fcitx::KeyState::Super2;
  }
  uint32_t mask = static_cast<uint32_t>(states);
  if (isRelease) mask |= (1u << 30);
  return mask;
}
}  // namespace

MoqiState::MoqiState(MoqiEngine* engine) : engine_(engine) {}

MoqiState::~MoqiState() { releaseSession(); }

rimeapi::SessionId MoqiState::session(bool create) {
  if (!session_ && create) {
    session_ = RimeRuntime::instance().createSession();
  }
  return session_;
}

void MoqiState::releaseSession() {
  if (session_) {
    RimeRuntime::instance().destroySession(session_);
    session_ = 0;
  }
}

void MoqiState::clearComposition() {
  if (session_) {
    RimeRuntime::instance().clearComposition(session_);
  }
  tracked_.clear();
  atCommit_.clear();
  display_ = DisplayState{};
  keyComposingBefore_ = false;
}

void MoqiState::updateUI(fcitx::InputContext* ic) {
  auto& panel = ic->inputPanel();
  if (!panel.empty()) {
    panel.reset();
  }

  const EngineState& comp = display_.raw;
  if (comp.compositionLength > 0 && !comp.composition.empty()) {
    // 拼音串只在候选窗顶部显示（panel preedit），不嵌入应用文本框：
    // 嵌入串与候选窗内拼音串重复（用户反馈 2026-12-17）。无背景色，
    // 仅下划线区分组字边界（Windows 微软式）。
    const int len = comp.compositionLength;
    const int selStart = comp.selStart;
    const int selEnd = comp.selEnd;
    if (selStart >= 0 && selStart <= selEnd && selEnd <= len) {
      fcitx::Text preedit;
      if (selStart > 0) {
        preedit.append(comp.composition.substr(0, selStart),
                       fcitx::TextFormatFlag::Underline);
      }
      if (selStart < selEnd) {
        preedit.append(comp.composition.substr(selStart, selEnd - selStart),
                       fcitx::TextFormatFlag::Underline);
      }
      if (selEnd < len) {
        preedit.append(comp.composition.substr(selEnd),
                       fcitx::TextFormatFlag::Underline);
      }
      preedit.setCursor(comp.cursorPos);
      panel.setPreedit(preedit);
      // 不嵌入应用文本框（clientPreedit 置空）
      panel.setClientPreedit(fcitx::Text{});
    }
  }

  if (!display_.display.empty()) {
    panel.setCandidateList(
        std::make_unique<MoqiCandidateList>(engine_, ic, display_));
  } else {
    panel.setCandidateList(nullptr);
  }

  ic->updatePreedit();
  ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
}

MoqiEngine::MoqiEngine(fcitx::Instance* instance)
    : instance_(instance), core_(EngineCore::instance()),
      factory_{[this](fcitx::InputContext&) {
        return new MoqiState(this);
      }} {
  instance_->inputContextManager().registerProperty("moqi-state", &factory_);

  // 组字中按 Shift 松开：拼音串直接上屏，然后切英文（对齐 Windows 版）。
  //
  // 用 PreInputMethod watcher 而非 keyEvent：fcitx5 默认 AltTriggerKeys=
  // Shift_L，其热键 watcher（InputMethod phase）先于引擎执行，按下事件被
  // filter 后分发器即 break，keyEvent 收不到组字中的 Shift。
  //
  // 只在释放时抢先上屏、不 filter，放行给热键 watcher 做 altTrigger 切换
  //（reason=AltTrigger）。不要自己调 Instance::deactivate()：reason 为
  // Deactivate 时 canAltTrigger() 在英文态为 false，再按 Shift 回不到中文。
  shiftWatcher_ = instance_->watchEvent(
      fcitx::EventType::InputContextKeyEvent,
      fcitx::EventWatcherPhase::PreInputMethod,
      [this](fcitx::Event& event) {
        auto& keyEvent = static_cast<fcitx::KeyEvent&>(event);
        if (!keyEvent.isRelease()) return;
        const auto norm = keyEvent.origKey().normalize();
        // 仅“单独按 Shift”，Shift+字母等组合键不动。
        if (norm.sym() != FcitxKey_Shift_L && norm.sym() != FcitxKey_Shift_R) {
          return;
        }
        if (norm.states() != fcitx::KeyStates{} &&
            norm.states() != fcitx::KeyStates{fcitx::KeyState::Shift}) {
          return;
        }
        auto* ic = keyEvent.inputContext();
        auto* state = ic ? this->state(ic) : nullptr;
        if (!state || !state->display().composing) return;
        if (!core_.ensureEngine()) return;
        RimeRuntime& runtime = RimeRuntime::instance();
        const std::string raw = runtime.getInput(state->session());
        if (!raw.empty()) ic->commitString(raw);
        state->clearComposition();
        state->updateUI(ic);
      });
}

MoqiEngine::~MoqiEngine() = default;

std::vector<fcitx::InputMethodEntry> MoqiEngine::listInputMethods() {
  // InputMethodEntry move-only：每次调用现造一份（框架会缓存）。
  // initializer_list 会拷贝构造（被删），必须走 move。
  fcitx::InputMethodEntry entry("moqi", _("Moqi Pinyin"), "zh", "moqi");
  entry.setIcon("moqi").setLabel("\xe5\xa2\xa8");  // 墨
  std::vector<fcitx::InputMethodEntry> methods;
  methods.emplace_back(std::move(entry));
  return methods;
}

void MoqiEngine::activate(const fcitx::InputMethodEntry&,
                          fcitx::InputContextEvent& event) {
  // 首激活即启动引擎（dlopen + deployment），与 daemon 的懒启动一致。
  core_.ensureEngine();
  auto* state = this->state(event.inputContext());
  if (state) {
    state->session(true);
  }
}

void MoqiEngine::deactivate(const fcitx::InputMethodEntry&,
                            fcitx::InputContextEvent& event) {
  auto* state = this->state(event.inputContext());
  if (state && state->display().composing) {
    state->clearComposition();
    state->updateUI(event.inputContext());
  }
}

void MoqiEngine::reset(const fcitx::InputMethodEntry&,
                       fcitx::InputContextEvent& event) {
  auto* state = this->state(event.inputContext());
  if (state) {
    state->clearComposition();
    state->updateUI(event.inputContext());
  }
}

void MoqiEngine::keyEvent(const fcitx::InputMethodEntry&, fcitx::KeyEvent& event) {
  auto* ic = event.inputContext();
  auto* state = this->state(ic);

  if (!core_.ensureEngine()) return;
  RimeRuntime& runtime = RimeRuntime::instance();
  // 部署进行中：透传（与 daemon 维护模式一致）。
  if (!runtime.maintenanceDone()) return;

  const bool isRelease = event.isRelease();
  const uint32_t mask = rimeModifiers(event.rawKey(), isRelease);
  const int keycode = static_cast<int>(event.rawKey().sym());

  // 键前组字状态（DaemonEngine::processKey 的 keyComposing_ 语义）。
  if (!isRelease) {
    state->setKeyComposingBefore(state->display().composing);
  }

  const DisplayState& before = state->display();
  const bool handled =
      core_.processKey(state->session(true), keycode, static_cast<int>(mask),
                       isRelease, state->keyComposingBefore(),
                       before.displayPerm, before.displayedCursor,
                       /*displayedCursorOverride=*/false, before);

  if (!handled) {
    if (!isRelease) return;  // 按下未消费：透传给应用
    // 释放键永远不透传：rime 只消费按下、拒绝释放，若原样发给应用，
    // 部分应用（deepin editor / 部分 Qt 版本）会把孤立的 key-release 当作
    // 字符输入——拼音串因此漏进编辑器（2026-12-19 调试日志实锤：每个键的
    // 松开事件都走此分支漏出）。
    event.filter();
    return;
  }

  // raw 跟踪（updateTrackedRawInput：字母/撇号入串，退格弹出，
  // 空格/回车/数字快照，ESC 双清）。字母键不会被重映射，原始 sym 即可。
  const bool digitSelection =
      !isRelease && mask == 0 && state->keyComposingBefore() &&
      keycode >= '1' && keycode <= '9';
  core_.updateTrackedRawInput(state->tracked(), state->atCommit(), keycode,
                              handled, digitSelection);

  // 键后快照 + 重排 + 提交处理（buildDisplay 内完成 TypoMemory/
  // ContextualCommits/tracked 清理）。
  DisplayState disp =
      core_.buildDisplay(state->session(), state->tracked(), state->atCommit(),
                         state->commits(), /*candidateCount=*/0);
  state->setDisplay(std::move(disp));

  if (!state->display().raw.commit.empty()) {
    ic->commitString(state->display().raw.commit);
    instance_->resetCompose(ic);
  }

  state->updateUI(ic);
  event.filterAndAccept();
}

fcitx::AddonInstance* MoqiEngineFactory::create(fcitx::AddonManager* manager) {
  return new MoqiEngine(manager->instance());
}

}  // namespace moqi

FCITX_ADDON_FACTORY(moqi::MoqiEngineFactory);
