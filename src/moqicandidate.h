//
//	moqicandidate.h —— fcitx5 候选列表桥（对应 MoqiCandidateWindow 的
//	数据面）。显示序 = LocalRerank 重排后的顺序；select() 做
//	显示序→引擎序重映射后进引擎。
//
//	针对 fcitx5 5.0.21（UOS/Deepin 20 软件源版本）接口：
//	PageableCandidateList 需要 usedNextBefore()；无 pageSize/pageSize。
//
#ifndef MOQI_CANDIDATE_H_
#define MOQI_CANDIDATE_H_

#include "enginecore.h"

#include <fcitx-utils/keysym.h>
#include <fcitx/candidatelist.h>
#include <fcitx/inputcontext.h>

#include <memory>
#include <stdexcept>
#include <vector>

namespace moqi {

class MoqiEngine;
class MoqiState;

class MoqiCandidateWord : public fcitx::CandidateWord {
 public:
  MoqiCandidateWord(MoqiEngine* engine, const Moqi::Cand& cand, int idx)
      : engine_(engine), idx_(idx) {
    // 5.0.x 的 CandidateWord 无独立 comment；编码提示（comment）暂丢弃。
    setText(fcitx::Text{cand.first});
  }

  void select(fcitx::InputContext* inputContext) const override;

 private:
  MoqiEngine* engine_;
  int idx_;
};

class MoqiCandidateList final : public fcitx::CandidateList,
                                public fcitx::PageableCandidateList,
                                public fcitx::BulkCandidateList {
 public:
  MoqiCandidateList(MoqiEngine* engine, fcitx::InputContext* ic,
                    const moqi::DisplayState& display);

  const fcitx::Text& label(int idx) const override {
    checkIndex(idx);
    return labels_[idx];
  }
  const fcitx::CandidateWord& candidate(int idx) const override {
    checkIndex(idx);
    return *candidateWords_[idx];
  }
  int size() const override { return static_cast<int>(candidateWords_.size()); }
  int cursorIndex() const override { return cursor_; }

  fcitx::CandidateLayoutHint layoutHint() const override {
    return fcitx::CandidateLayoutHint::NotSet;
  }

  bool hasPrev() const override { return hasPrev_; }
  bool hasNext() const override { return hasNext_; }
  bool usedNextBefore() const override { return usedNextBefore_; }
  // 翻页走 Page_Up/Down 键进引擎（与 daemon 的翻页路径一致）。
  void prev() override {
    pressKeyInEngine(FcitxKey_Page_Up);
    usedNextBefore_ = true;
  }
  void next() override {
    pressKeyInEngine(FcitxKey_Page_Down);
    usedNextBefore_ = true;
  }
  int totalPages() const override { return -1; }
  int currentPage() const override { return display_.raw.pageNo; }

  int totalSize() const override { return size(); }
  const fcitx::CandidateWord& candidateFromAll(int idx) const override {
    checkIndex(idx);
    return *candidateWords_[idx];
  }

 private:
  void checkIndex(int idx) const {
    if (idx < 0 || idx >= static_cast<int>(candidateWords_.size())) {
      throw std::invalid_argument("Invalid candidate index");
    }
  }
  void pressKeyInEngine(fcitx::KeySym sym);
  MoqiState* state() const;

  MoqiEngine* engine_;
  fcitx::InputContext* ic_;
  const moqi::DisplayState& display_;
  std::vector<fcitx::Text> labels_;
  std::vector<std::unique_ptr<MoqiCandidateWord>> candidateWords_;
  int cursor_ = -1;
  bool hasPrev_ = false;
  bool hasNext_ = false;
  bool usedNextBefore_ = false;
};

}  // namespace moqi

#endif  // MOQI_CANDIDATE_H_
