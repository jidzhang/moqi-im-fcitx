//
//	moqiengine.h —— fcitx5 输入法引擎前端（对应 MoqiTextService 的角色）。
//
//	针对 fcitx5 5.0.21（UOS/Deepin 20 软件源版本）真实接口：
//	keyEvent(entry, KeyEvent) 为 void + filterAndAccept() 控制消费；
//	entry 经 listInputMethods() 提供（5.0.x 无 inputmethod conf 机制）。
//
//	MoqiState：每 InputContext 的会话态（session / raw 跟踪 / 短窗连贯 /
//	当前显示态），对应 MoqiClient 的会话生命周期。
//
#ifndef MOQI_ENGINE_H_
#define MOQI_ENGINE_H_

#include "enginecore.h"

#include <fcitx/addonfactory.h>
#include <fcitx/addoninstance.h>
#include <fcitx/event.h>
#include <fcitx/inputcontextproperty.h>
#include <fcitx/inputmethodengine.h>
#include <fcitx/instance.h>

#include <memory>
#include <vector>

namespace moqi {

class MoqiEngine;

class MoqiState : public fcitx::InputContextProperty {
 public:
  explicit MoqiState(MoqiEngine* engine);
  ~MoqiState() override;

  rimeapi::SessionId session(bool create = true);
  void releaseSession();

  void updateUI(fcitx::InputContext* ic);
  void clearComposition();

  // 当前显示态（displayPerm 供数字/空格重映射与候选 select 使用）。
  const DisplayState& display() const { return display_; }
  void setKeyComposingBefore(bool v) { keyComposingBefore_ = v; }
  bool keyComposingBefore() const { return keyComposingBefore_; }
  void setDisplay(DisplayState&& d) { display_ = std::move(d); }
  DisplayState& display() { return display_; }
  std::string& tracked() { return tracked_; }
  std::string& atCommit() { return atCommit_; }
  Moqi::ContextualCommits& commits() { return commits_; }

 private:
  MoqiEngine* engine_;
  rimeapi::SessionId session_ = 0;
  std::string tracked_;
  std::string atCommit_;
  Moqi::ContextualCommits commits_;
  DisplayState display_;
  bool keyComposingBefore_ = false;  // 本键处理前的组字状态
};

class MoqiEngine : public fcitx::InputMethodEngine {
 public:
  explicit MoqiEngine(fcitx::Instance* instance);
  ~MoqiEngine() override;

  std::vector<fcitx::InputMethodEntry> listInputMethods() override;
  void activate(const fcitx::InputMethodEntry& entry,
                fcitx::InputContextEvent& event) override;
  void deactivate(const fcitx::InputMethodEntry& entry,
                  fcitx::InputContextEvent& event) override;
  void reset(const fcitx::InputMethodEntry& entry,
             fcitx::InputContextEvent& event) override;
  void keyEvent(const fcitx::InputMethodEntry& entry,
                fcitx::KeyEvent& event) override;

  MoqiState* state(fcitx::InputContext* ic) {
    return ic->propertyFor(&factory_);
  }
  fcitx::Instance* instance() { return instance_; }

 private:
  fcitx::Instance* instance_;
  EngineCore& core_;
  fcitx::FactoryFor<MoqiState> factory_;
  // 组字中 Shift 松开：抢先上屏（PreInputMethod，先于 fcitx5 热键）。
  std::unique_ptr<fcitx::HandlerTableEntry<fcitx::EventHandler>> shiftWatcher_;
};

class MoqiEngineFactory : public fcitx::AddonFactory {
 public:
  fcitx::AddonInstance* create(fcitx::AddonManager* manager) override;
};

}  // namespace moqi

#endif  // MOQI_ENGINE_H_
