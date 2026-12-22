#pragma once
#include "../Common/StgSystem.hpp"
class StgSystemController : public TaskBase, public engine::stg::game::StgSystemController {
public:
  StgSystemController() { ended.emplace([this]{ DoEnd(); }); retry_handler.emplace([this]{ DoRetry(); }); }
  void Work(){ engine::stg::game::StgSystemController::Work(); }
  void Render(){ engine::stg::game::StgSystemController::Render(); }
  virtual void DoEnd()=0;
  virtual void DoRetry()=0;
};
class EStgSystemController : public StgSystemController {
  void DoEnd() override;
  void DoRetry() override;
};
class PStgSystemController : public StgSystemController {
  void DoEnd() override;
  void DoRetry() override;
};
