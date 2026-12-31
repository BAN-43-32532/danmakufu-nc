module dnc.engine.stg.controller;
import std;
import dnc.engine.core.callback;
import dnc.engine.stg.replay;
import dnc.engine.stg.metadata;
import dnc.engine.stg.actor;

namespace ranges = std::ranges;

namespace engine::stg {
auto Bounds::half_width() const noexcept -> int { return static_cast<int>((std::int64_t{right} - left) / 2); }

auto Bounds::half_height() const noexcept -> int { return static_cast<int>((std::int64_t{bottom} - top) / 2); }

auto StageState::advance() noexcept -> void {
  if (frame < std::numeric_limits<int>::max()) ++frame;
}

auto StageState::inherit(StageState const& previous) noexcept -> void {
  score = previous.score;
  graze = previous.graze;
  point = previous.point;
}

auto StageState::restore(StageReplayData const& data) noexcept -> PlayerStats {
  score = data.start_score;
  graze = data.graze;
  point = data.point;
  return {
    .life          = data.player_life,
    .spell         = data.player_bombs,
    .power         = data.player_power,
    .rebirth_frame = data.rebirth_frame
  };
}

auto StageState::record(StageReplayData& data) const noexcept -> void {
  data.start_score = score;
  data.graze       = graze;
  data.point       = point;
}

auto StageState::close(StageReplayData& data, int now) noexcept -> void {
  end_time = now;
  if (!replay) {
    data.end_frame  = static_cast<std::uint32_t>(frame);
    data.last_score = score;
  }
}

auto StageState::work(FrameInput input, engine::FunctionRef<void(Phase)> dispatch) -> void {
  using enum Phase;
  if (!input.package && input.retry && !replay) {
    dispatch(Phase::retry);
    return;
  }
  dispatch(observe);
  if (input.package && paused) return;
  if (input.pause && !input.package) {
    dispatch(paused ? resume : pause);
    return;
  }
  if (paused) {
    dispatch(pause_work);
    return;
  }
  for (auto p: {keys, system, stage, shot, item, move_player, player}) dispatch(p);
  if (ended) return;
  for (auto p: {objects, enemies, Phase::shots, Phase::items, enemy_hits, shot_hits, collisions, finish_hits})
    dispatch(p);
  if (!replay && frame % 60 == 0) dispatch(sample);
  advance();
}

auto StageState::render(engine::FunctionRef<void(Phase)> dispatch) const -> void {
  dispatch(paused ? Phase::pause_render : Phase::render);
}

auto package_work(engine::FunctionRef<void()> work, engine::FunctionRef<bool()> closed) -> void {
  work();
  if (closed()) work();
}

auto PseudoSlowInformation::add(int rate, SlowOwner owner, int target) -> void {
  auto index = std::to_underlying(owner);
  if (index < sources_.size()) sources_[index][target] = ranges::clamp(rate, 1, standard_);
}

auto PseudoSlowInformation::remove(SlowOwner owner, int target) -> void {
  auto index = std::to_underlying(owner);
  if (index < sources_.size()) sources_[index].erase(target);
}

auto PseudoSlowInformation::fps() const noexcept -> int {
  int rate = standard_;
  for (auto const& source: sources_)
    if (auto pos = source.find(all); pos != source.end()) rate = ranges::min(rate, pos->second);
  return rate;
}

auto PseudoSlowInformation::next() noexcept -> void {
  auto rate = fps();
  valid_    = true;
  if (rate == standard_) return;
  current_ += rate;
  valid_    = current_ >= standard_;
  if (valid_) current_ -= standard_;
}

auto ErrorQueue::push(std::string message) -> void {
  std::scoped_lock lock(mutex_);
  messages_.emplace_back(std::move(message));
}

auto ErrorQueue::clear() -> void {
  std::scoped_lock lock(mutex_);
  messages_.clear();
}

auto ErrorQueue::pending() const -> bool {
  std::scoped_lock lock(mutex_);
  return !messages_.empty();
}

auto ErrorQueue::text() const -> std::string {
  std::scoped_lock lock(mutex_);
  std::string      result;
  for (auto const& message: messages_)
    if (message != "Retry") {
      result += message;
      result += "\r\n\r\n";
    }
  return result;
}

SystemState::SystemState(std::string const& directory):
  pause_path(directory + "Default_Pause.txt"),
  end_path(directory + "Default_EndScene.txt"),
  save_path(directory + "Default_ReplaySaveScene.txt") {}

auto stage_script(ScriptPaths source) -> StageScript {
  if (source.type == ScriptType::single)
    return {std::string(source.resources) + "script/System_SingleStage.txt", false};
  if (source.type == ScriptType::plural)
    return {std::string(source.resources) + "script/System_PluralStage.txt", false};
  return {std::string(source.main), true};
}

auto SystemState::start(bool package_mode, engine::FunctionRef<void(Scene)> launch) -> void {
  if (package_mode) scene = Scene::package;
  launch(package_mode ? Scene::package : Scene::stage);
}

auto SystemState::enter_stage(engine::FunctionRef<void()> initialize) -> void {
  scene = Scene::stage;
  initialize();
}

auto SystemState::enter_save(engine::FunctionRef<void()> initialize) -> void {
  initialize();
  scene = Scene::save;
}

auto SystemState::reset_retry() -> void {
  ended = false;
  retry = false;
  errors.clear();
}

auto SystemState::ranges(int capacity, engine::FunctionRef<void(PriorityRange)> draw) const -> void {
  if (invalid.first < 0 && invalid.last < 0) {
    draw({0, capacity});
    return;
  }
  draw({0, invalid.first <= 0 ? -1 : ranges::min(capacity, invalid.first - 1)});
  draw(
    {invalid.last >= capacity ? capacity : ranges::max(0, invalid.last + 1),
     invalid.last >= capacity ? -1 : capacity}
  );
}

auto render_layers(StageState const& stage, PriorityRange range, engine::FunctionRef<void(Layer, int)> draw) -> void {
  bool entered = false, exited = false;
  for (std::int64_t i = ranges::max(0, range.first); i <= range.last; ++i) {
    auto priority = static_cast<int>(i);
    if (!entered && priority >= stage.lower) {
      draw(Layer::enter, priority);
      entered = true;
    }
    draw(Layer::stage, priority);
    draw(Layer::package, priority);
    if (priority == stage.camera) draw(Layer::center, priority);
    if (!exited && priority >= stage.upper) {
      draw(Layer::exit, priority);
      exited = true;
    }
  }
}

auto SystemState::control(
  bool                                  package_mode,
  engine::FunctionRef<void(SystemStep)> dispatch,
  engine::FunctionRef<StageState*()>    current,
  engine::FunctionRef<bool()>           down
) -> void {
  if (package_mode) dispatch(SystemStep::package);
  auto const before = scene;
  switch (before) {
  case Scene::stage: {
    auto* state = current();
    if (!state) {
      errors.push("missing stage");
      return;
    }
    if (!state->ended) dispatch(SystemStep::stage);
    if (!state->ended) break;
    dispatch(SystemStep::close);
    if (package_mode) {
      dispatch(SystemStep::transition);
      if (state->result == Result::unknown) state->result = down() ? Result::down : Result::cleared;
      scene = Scene::package;
      dispatch(SystemStep::finish);
    } else dispatch(SystemStep::go_end);
    break;
  }
  case Scene::end : dispatch(SystemStep::end); break;
  case Scene::save: dispatch(SystemStep::save); break;
  default         : break;
  }
  if (package_mode && before != scene) dispatch(SystemStep::package_again);
}

auto SystemState::finish_work(engine::FunctionRef<void(SystemStep)> dispatch) -> void {
  if (retry) {
    errors.push("Retry");
    dispatch(SystemStep::clear_sound);
    dispatch(SystemStep::retry);
    return;
  }
  if (!errors.pending() && !ended) return;
  dispatch(SystemStep::reset);
  if (!errors.pending()) dispatch(SystemStep::clear_sound);
  else if (!errors.text().empty()) {
    dispatch(SystemStep::show_error);
    dispatch(SystemStep::clear_sound);
  }
  dispatch(SystemStep::stop);
}

auto SystemState::render(engine::FunctionRef<void(SystemStep)> dispatch) const -> void {
  if (errors.pending()) return;
  switch (scene) {
  case Scene::stage  :
  case Scene::package: dispatch(SystemStep::objects); break;
  case Scene::end    : dispatch(SystemStep::render_end); break;
  case Scene::save   : dispatch(SystemStep::render_save); break;
  default            : break;
  }
}

auto SystemState::enter_end(bool replay, engine::FunctionRef<bool()> prepare) -> void {
  if (replay) ended = true;
  else if (prepare()) scene = Scene::end;
}

auto SystemState::start_extension(
  Extension                                kind,
  StageState*                              stage,
  engine::FunctionRef<void(ExtensionStep)> dispatch,
  bool                                     extended
) const -> void {
  if (!extended && kind == Extension::pause) dispatch(ExtensionStep::enter);
  dispatch(ExtensionStep::manager);
  if (kind != Extension::save) dispatch(ExtensionStep::transition);
  dispatch(ExtensionStep::script);
  if (extended && kind == Extension::pause) dispatch(ExtensionStep::enter);
  if (kind == Extension::pause && stage) stage->paused = true;
}

auto SystemState::finish_extension(
  Extension                                kind,
  StageState*                              stage,
  bool                                     running,
  engine::FunctionRef<void(ExtensionStep)> dispatch
) const -> void {
  if (kind == Extension::pause && stage) stage->paused = false;
  if (!running) return;
  dispatch(ExtensionStep::finalize);
  if (kind == Extension::pause) dispatch(ExtensionStep::leave);
}

auto SystemState::resolve_extension(
  Extension                                kind,
  StageState*                              stage,
  bool                                     package_mode,
  double                                   value,
  engine::FunctionRef<void(ExtensionStep)> dispatch
) -> void {
  if (!std::isfinite(value) || value < std::numeric_limits<int>::min() || value > std::numeric_limits<int>::max())
    return;
  auto result = static_cast<int>(value);
  if (result == std::to_underlying(Choice::finish)) {
    if (kind == Extension::pause && package_mode && stage) {
      stage->result = Result::aborted;
      stage->ended  = true;
    } else ended = true;
  } else if (
    result == std::to_underlying(Choice::retry)
    && (kind == Extension::end || (kind == Extension::pause && stage && !stage->replay))
  )
    retry = true;
  else if (kind == Extension::end && result == std::to_underlying(Choice::save)) dispatch(ExtensionStep::go_save);
  else if (kind == Extension::save && result == std::to_underlying(Choice::cancel)) dispatch(ExtensionStep::go_end);
  dispatch(ExtensionStep::reset_input);
  finish_extension(kind, stage, true, dispatch);
}

auto terminate_all(engine::FunctionRef<void(ScriptGroup, std::string const&)> stop) -> void {
  std::string const message = "force terminate";
  for (auto group: {ScriptGroup::package, ScriptGroup::stage, ScriptGroup::pause, ScriptGroup::end, ScriptGroup::save})
    stop(group, message);
}

auto ActiveReplay::append(StageReplayData const& data) -> void {
  header.average_fps += data.average_fps();
  ++count;
}

auto ActiveReplay::finish(std::int64_t score, ReplayDate date) const -> ReplayHeader {
  auto result        = header;
  result.date        = date;
  result.total_score = score;
  if (count) result.average_fps /= static_cast<double>(count);
  return result;
}
}  // namespace engine::stg
