module dnc.engine.stg.game;
import std;
import dnc.engine.core.type;

namespace chrono = std::chrono;

namespace engine::stg::game {
auto StgPackageScript::next_stage_ready() -> bool {
  auto package = package_controller_;
  if (!package) return false;
  auto info = package->get_package_information();
  if (info == nullptr) return false;
  auto next = info->get_next_stage_data();
  if (next != nullptr && next->get_stage_information() != nullptr) return true;
  report_script_error(L"not initialized stage data");
  return false;
}

auto StgPackageScript::Func_ClosePackage() -> void {
  if (!package_controller_) return;
  if (auto* owner = package_controller_->get_system_controller()) owner->commit_stage(true);
  StgPackageController* package_controller = package_controller_;

  auto* info_package = package_controller->get_package_information();
  if (info_package == nullptr) return;
  info_package->set_end();
}

auto StgPackageScript::Func_InitializeStageScene() -> void {
  if (!package_controller_) return;
  if (auto* owner = package_controller_->get_system_controller()) owner->commit_stage(true);
  StgPackageController* package_controller = package_controller_;

  StgSystemController* system_controller = package_controller->get_system_controller();
  if (system_controller == nullptr) return;
  auto* info_system = system_controller->get_system_information();
  if (info_system == nullptr) return;
  info_system->set_active_replay_information(nullptr);

  auto* info_package = package_controller->get_package_information();
  if (info_package == nullptr) return;
  info_package->initialize_stage_data();
}

auto StgPackageScript::Func_FinalizeStageScene() -> void {
  if (!package_controller_) return;
  if (auto* owner = package_controller_->get_system_controller()) owner->commit_stage(true);
  StgPackageController* package_controller = package_controller_;
  StgSystemController*  system_controller  = package_controller->get_system_controller();
  if (system_controller == nullptr) return;
  auto* info_system = system_controller->get_system_information();
  if (info_system == nullptr) return;

  auto* info_package = package_controller->get_package_information();
  if (info_package == nullptr) return;
  if (
    info_package->get_next_stage_data() != nullptr
    && info_package->get_next_stage_data()->get_prev_stage_information() == nullptr
  )
    return report_script_error(L"not finished stage");

  auto const& list_stage = info_package->get_stage_data_list();
  if (!list_stage.empty()) {
    auto const& stage_data = list_stage.back();
    if (stage_data == nullptr) return;
    std::shared_ptr<StgStageInformation> info_stage = stage_data->get_stage_information();
    if (info_stage == nullptr) return;
    bool replaying = info_stage->is_replay();
    if (replaying) return;
  }

  auto info_replay = system_controller->create_replay_information();
  if (info_replay == nullptr) return report_script_error(script::to_script_text(info_system->error_message_text()));
  info_system->set_active_replay_information(std::move(info_replay));
}

auto StgPackageScript::Func_StartStageScene() -> void {
  auto const started{chrono::steady_clock::now()};
  if (!package_controller_) return;
  if (auto* owner = package_controller_->get_system_controller()) owner->commit_stage(true);
  StgPackageController* package_controller = package_controller_;
  if (!next_stage_ready()) return;

  StgSystemController* system_controller = package_controller->get_system_controller();
  if (system_controller == nullptr) return;
  auto* info_system = system_controller->get_system_information();
  if (info_system == nullptr) return;
  auto* info_package = package_controller->get_package_information();
  if (info_package == nullptr) return;
  std::shared_ptr<StgStageStartData> next_stage_data = info_package->get_next_stage_data();
  if (next_stage_data == nullptr) return;
  std::shared_ptr<StgStageInformation> info_stage = next_stage_data->get_stage_information();
  if (info_stage == nullptr) return;

  int         stage_index = info_stage->get_stage_index();
  auto*       info_replay = info_package->get_replay_information();
  std::string replay_player_id;
  std::string replay_player_script_file_name;
  if (info_replay != nullptr) {
    std::shared_ptr<ReplayInformation::StageData> replay_stage_data = info_replay->get_stage_data(stage_index);
    if (replay_stage_data == nullptr) return report_script_error(L"invalid replay stage index");
    next_stage_data->set_stage_replay_data(replay_stage_data);

    replay_player_id               = replay_stage_data->get_player_script_id();
    replay_player_script_file_name = replay_stage_data->get_player_script_file_name();
  } else {
    std::shared_ptr<ScriptInformation const> info_player = info_stage->get_player_script_information();
    if (info_player != nullptr) {
      replay_player_id               = info_player->id_value();
      replay_player_script_file_name = PathProperty::get_file_name(info_player->get_script_path());
    }
  }

  info_stage->set_player_script_information(nullptr);
  std::shared_ptr<ScriptInformation const> info_main = info_system->get_main_script_information();
  if (info_main == nullptr) return;
  std::vector<std::shared_ptr<ScriptInformation const>> list_player;
  std::vector<std::string>                              list_player_path = info_main->get_player_list();
  if (list_player_path.size() == 0) {
    std::string dir = EPathProperty::get_player_script_root_directory();
    list_player     = ScriptInformation::find_player_script_information_list(dir, typed_script());
  } else {
    list_player = info_main->create_player_script_information_list(client_ports());
  }

  for (int i_player = 0; std::cmp_less(i_player, list_player.size()); i_player++) {
    auto const& t_info = list_player[static_cast<std::size_t>(i_player)];
    if (t_info == nullptr) continue;
    if (t_info->id_value() != replay_player_id) continue;
    std::string t_player_script_file_name = PathProperty::get_file_name(t_info->get_script_path());
    if (t_player_script_file_name != replay_player_script_file_name) continue;

    info_stage->set_player_script_information(t_info);
    break;
  }

  if (info_stage->get_player_script_information() == nullptr) return report_script_error(L"player not found");

  system_controller->start_stg_scene(next_stage_data);
  io::diagnostic(
    std::format(
      "stage_start_ms={}\n",
      chrono::duration<double, std::milli>{chrono::steady_clock::now() - started}.count()
    )
  );
  if (info_system->is_error()) return report_script_error(script::to_script_text(info_system->error_message_text()));
}

auto StgPackageScript::Func_SetStageIndex(int stage_index) -> void {
  if (!package_controller_) return;
  StgPackageController* package_controller = package_controller_;
  if (!next_stage_ready()) return;

  auto* info_package = package_controller->get_package_information();
  if (info_package == nullptr) return;
  std::shared_ptr<StgStageStartData> next_stage_data = info_package->get_next_stage_data();
  if (next_stage_data == nullptr) return;
  std::shared_ptr<StgStageInformation> info_stage = next_stage_data->get_stage_information();
  if (info_stage == nullptr) return;

  auto const& list_stage = info_package->get_stage_data_list();
  for (auto const& stage_data: list_stage) {
    if (stage_data == nullptr || stage_data->get_stage_information() == nullptr) continue;
    if (stage_index == stage_data->get_stage_information()->get_stage_index())
      return report_script_error(L"stage index already used");
  }

  info_stage->set_stage_index(stage_index);
}

auto StgPackageScript::Func_SetStageMainScript(std::string const& path) -> void {
  if (!package_controller_) return;
  StgPackageController* package_controller = package_controller_;
  if (!next_stage_ready()) return;

  auto* info_package = package_controller->get_package_information();
  if (info_package == nullptr) return;
  std::shared_ptr<StgStageStartData> next_stage_data = info_package->get_next_stage_data();
  if (next_stage_data == nullptr) return;
  std::shared_ptr<StgStageInformation> info_stage = next_stage_data->get_stage_information();
  if (info_stage == nullptr) return;

  std::string error;
  auto        info_script = ScriptInformation::create_script_information(client_ports(), path, false, &error);
  if (info_script == nullptr)
    return report_script_error(
      script::to_script_text(error.empty() ? ErrorUtility::get_file_not_found_error_message(path) : error)
    );
  info_stage->set_main_script_information(info_script);
  if (auto* owner = package_controller->get_system_controller())
    owner->prime_script(info_script->get_script_path(), StgStageScript::TYPE_STAGE);
}

auto StgPackageScript::Func_SetStagePlayerScript(std::string const& path) -> bool {
  if (!package_controller_) return {};
  if (!stg_files(*this)) return {};
  StgPackageController* package_controller = package_controller_;
  if (!next_stage_ready()) return {};

  auto* info_package = package_controller->get_package_information();
  if (info_package == nullptr) return {};
  std::shared_ptr<StgStageStartData> next_stage_data = info_package->get_next_stage_data();
  if (next_stage_data == nullptr) return {};
  std::shared_ptr<StgStageInformation> info_stage = next_stage_data->get_stage_information();
  if (info_stage == nullptr) return {};

  auto        reader = stg_files(*this)->get_file_reader(path);
  std::string source;
  if (!reader || !reader->open_stream() || !read_player_source(*reader, source)) {
    report_script_error(script::to_script_text(ErrorUtility::get_file_not_found_error_message(path)));
    return false;
  }

  std::shared_ptr<ScriptInformation const> info_script =
    ScriptInformation::create_script_information(path, "", source, true, nullptr, typed_script());
  info_stage->set_player_script_information(info_script);
  if (info_script)
    if (auto* owner = package_controller->get_system_controller())
      owner->prime_script(info_script->get_script_path(), StgStageScript::TYPE_PLAYER);

  return true;
}

auto StgPackageScript::Func_SetStageReplayFile(std::string const& path_replay) -> void {
  if (!package_controller_) return;
  StgPackageController* package_controller = package_controller_;
  if (!next_stage_ready()) return;

  auto* info_package = package_controller->get_package_information();
  if (info_package == nullptr) return;

  auto replay_details = ReplayInformation::create_from_file(path_replay);
  if (replay_details == nullptr) {
    std::string path = ErrorUtility::get_file_not_found_error_message(path_replay);
    return report_script_error(script::to_script_text(path));
  }
  info_package->set_replay_information(std::move(replay_details));
}

auto StgPackageScript::Func_GetStageSceneState() -> int {
  if (!package_controller_) return {};
  StgPackageController* package_controller = package_controller_;
  StgSystemController*  system_controller  = package_controller->get_system_controller();
  if (system_controller == nullptr) return {};
  auto* info_system = system_controller->get_system_information();
  if (info_system == nullptr) return {};

  if (system_controller->preparing) return -1;
  int res   = -1;
  int scene = info_system->get_scene();
  if (scene == StgSystemInformation::SCENE_PACKAGE_CONTROL) res = STAGE_STATE_FINISHED;

  return res;
}

auto StgPackageScript::Func_GetStageSceneResult() -> int {
  if (!package_controller_) return {};
  StgPackageController* package_controller = package_controller_;
  if (!next_stage_ready()) return {};

  int   res          = StgStageInformation::RESULT_UNKNOWN;
  auto* info_package = package_controller->get_package_information();
  if (info_package == nullptr) return {};
  auto const& list_stage = info_package->get_stage_data_list();
  if (!list_stage.empty()) {
    auto const& stage_data = list_stage.back();
    if (stage_data == nullptr) return res;
    std::shared_ptr<StgStageInformation> info_stage = stage_data->get_stage_information();
    if (info_stage == nullptr) return res;
    res = info_stage->get_result();
  }

  return res;
}

auto StgPackageScript::Func_PauseStageScene(bool paused) -> void {
  if (!package_controller_) return;
  if (auto* owner = package_controller_->get_system_controller()) owner->commit_stage(true);
  StgPackageController* package_controller = package_controller_;
  StgSystemController*  system_controller  = package_controller->get_system_controller();
  if (system_controller == nullptr) return;
  StgStageController* stage_controller = system_controller->get_stage_controller();
  if (stage_controller == nullptr) return;

  StgStageScriptManager* stage_script_manager = stage_controller->get_script_manager_p();
  if (!stage_script_manager) return;
  std::shared_ptr<StgStageInformation> info_stage = stage_controller->get_stage_information();
  if (info_stage == nullptr) return;
  if (paused && !info_stage->is_pause())
    stage_script_manager->request_event_all(stage_event(StgStageScript::EV_PAUSE_ENTER));
  else if (!paused && info_stage->is_pause())
    stage_script_manager->request_event_all(stage_event(StgStageScript::EV_PAUSE_LEAVE));

  info_stage->set_pause(paused);
}

auto StgPackageScript::Func_TerminateStageScene() -> void {
  if (!package_controller_) return;
  if (auto* owner = package_controller_->get_system_controller()) owner->commit_stage(true);
  StgPackageController* package_controller = package_controller_;
  StgSystemController*  system_controller  = package_controller->get_system_controller();
  if (system_controller == nullptr) return;
  StgStageController* stage_controller = system_controller->get_stage_controller();
  if (stage_controller == nullptr) return;

  std::shared_ptr<StgStageInformation> info_stage = stage_controller->get_stage_information();
  if (info_stage == nullptr) return;
  info_stage->set_result(StgStageInformation::RESULT_BREAK_OFF);
  info_stage->set_end();
}
}  // namespace engine::stg::game
