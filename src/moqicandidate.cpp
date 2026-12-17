//
//	moqicandidate.cpp —— 候选列表实现。
//
#include "moqicandidate.h"

#include "moqiengine.h"

namespace moqi {

MoqiCandidateList::MoqiCandidateList(MoqiEngine* engine,
                                     fcitx::InputContext* ic,
                                     const DisplayState& display)
    : engine_(engine), ic_(ic), display_(display),
      hasPrev_(display.raw.pageNo != 0),
      hasNext_(display.raw.isLastPage == 0) {
  setPageable(this);
  setBulk(this);

  const auto& selectKeys = display.raw.selectKeys;
  const size_t n = display.display.size();
  for (size_t i = 0; i < n; ++i) {
    std::string label;
    if (i < selectKeys.size()) {
      label = std::string(1, selectKeys[i]);
    } else {
      label = std::to_string((i + 1) % 10);
    }
    label.append(" ");
    labels_.emplace_back(label);
    candidateWords_.emplace_back(
        std::make_unique<MoqiCandidateWord>(engine_, display.display[i],
                                            static_cast<int>(i)));
  }
  cursor_ = display.displayedCursor;
  if (cursor_ < -1) cursor_ = -1;
  if (cursor_ >= static_cast<int>(n)) cursor_ = -1;
}

void MoqiCandidateWord::select(fcitx::InputContext* inputContext) const {
  // 显示序 → 引擎序重映射后进引擎（DaemonEngine selectCandidate 语义）。
  auto* state = engine_->state(inputContext);
  const auto& perm = state->display().displayPerm;
  int engineIdx = idx_;
  if (!perm.empty() && idx_ >= 0 && idx_ < static_cast<int>(perm.size())) {
    engineIdx = perm[idx_];
  }
  if (!RimeRuntime::instance().selectCandidateOnCurrentPage(
          state->session(), static_cast<size_t>(engineIdx))) {
    return;
  }
  DisplayState disp = EngineCore::instance().buildDisplay(
      state->session(), state->tracked(), state->atCommit(), state->commits(),
      0);
  state->setDisplay(std::move(disp));
  if (!state->display().raw.commit.empty()) {
    inputContext->commitString(state->display().raw.commit);
    engine_->instance()->resetCompose(inputContext);
  }
  state->updateUI(inputContext);
}

void MoqiCandidateList::pressKeyInEngine(fcitx::KeySym sym) {
  // 翻页键进引擎（daemon 无独立 changePage 调用，翻页由引擎键位处理）。
  RimeRuntime::instance().processKey(state()->session(),
                                     static_cast<int>(sym), 0);
  DisplayState disp = EngineCore::instance().buildDisplay(
      state()->session(), state()->tracked(), state()->atCommit(),
      state()->commits(), 0);
  // 更新 MoqiState 的显示态（display_ 引用指向它），再刷新 UI。
  state()->setDisplay(std::move(disp));
  if (!state()->display().raw.commit.empty()) {
    ic_->commitString(state()->display().raw.commit);
  }
  state()->updateUI(ic_);
}

MoqiState* MoqiCandidateList::state() const { return engine_->state(ic_); }

}  // namespace moqi
