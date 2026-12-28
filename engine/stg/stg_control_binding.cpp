module dnc.engine.stg.game;
import std;
import dnc.engine.core.directory;
import dnc.engine.asset.unicode;
import dnc.engine.core.type;

namespace engine::stg::game {
using script::common_key;

namespace {
template<class T>
auto stg_make(auto&&... args) -> std::shared_ptr<T> {
  if constexpr (std::same_as<T, VirtualKey>) return std::make_unique<T>(input::Binding{args...});
  else {
    auto obj = std::make_unique<T>(std::forward<decltype(args)>(args)...);
    if constexpr (std::same_as<T, Texture>) obj->device = &context();
    return obj;
  }
}

auto stg_directory(File& file) -> bool { return file.ensure_directory(); }

auto stg_username(ReplayInformation& replay) { return replay.user_name; }

auto stg_fps() { return &context(); }

auto stg_textures() { return &context(); }

auto stg_input() { return &context(); }


}  // namespace

auto bounded_increment(CounterUpdate update) noexcept -> std::int64_t {
  auto [current, amount] = update;
  using Range            = std::numeric_limits<std::int64_t>;
  auto delta             = number<std::int64_t>(amount);
  if (current > 0) return std::ranges::min(delta, Range::max() - current);
  if (current < 0) return std::ranges::max(delta, Range::min() - current);
  return delta;
}

auto StgControlScript::Func_SaveCommonDataAreaA1(std::string const& area) -> bool {
  if (!system_controller_) return {};
  std::shared_ptr<StgSystemInformation> info_system = system_controller_->get_system_information();
  if (info_system == nullptr) return {};

  std::string              s_area              = common_key(script::to_script_text(area));
  ScriptCommonDataManager* common_data_manager = get_common_data_manager();
  if (common_data_manager == nullptr) return {};
  std::shared_ptr<ScriptCommonData> shared_area = common_data_manager->get_data(s_area);
  if (shared_area == nullptr) return false;

  auto const main_info = info_system->get_main_script_information();
  if (main_info == nullptr) return {};
  std::string path_main = main_info->get_script_path();
  std::string path_save = EPathProperty::get_common_data_path(path_main, area);
  if (profile_.semantics.typed_int64) return common_file(area, path_save, true);
  std::string dir_save  = PathProperty::get_file_directory(path_save);

  File f_dir(dir_save);
  if (!stg_directory(f_dir)) return false;

  RecordBuffer record;
  if (!shared_area->write_record(record)) return false;
  bool res = record.write_to_file(path_save);

  return res;
}

auto StgControlScript::Func_LoadCommonDataAreaA1(std::string const& area) -> bool {
  if (!system_controller_) return {};
  std::shared_ptr<StgSystemInformation> info_system = system_controller_->get_system_information();
  if (info_system == nullptr) return {};

  std::string              s_area              = common_key(script::to_script_text(area));
  ScriptCommonDataManager* common_data_manager = get_common_data_manager();
  if (common_data_manager == nullptr) return {};

  auto const main_info = info_system->get_main_script_information();
  if (main_info == nullptr) return {};
  std::string path_main = main_info->get_script_path();
  std::string path_save = EPathProperty::get_common_data_path(path_main, area);
  if (profile_.semantics.typed_int64) return common_file(area, path_save, false);
  RecordBuffer record;
  bool         res = record.read_from_file(path_save);
  if (!res) return false;

  std::shared_ptr<ScriptCommonData> shared_area = std::make_unique<ScriptCommonData>();
  if (shared_area == nullptr) return {};
  if (!shared_area->read_record(record)) return false;
  common_data_manager->set_data(s_area, shared_area);

  return true;
}

auto StgControlScript::Func_SaveCommonDataAreaA2(SaveCommonDataAreaA2Args const& params) -> bool {
  auto& [area_name, path_save] = params;
  if (!system_controller_) return {};
  if (profile_.semantics.typed_int64) return common_file(area_name, path_save, true);

  std::string              area                = common_key(script::to_script_text(area_name));
  ScriptCommonDataManager* common_data_manager = get_common_data_manager();
  if (common_data_manager == nullptr) return {};
  std::shared_ptr<ScriptCommonData> shared_area = common_data_manager->get_data(area);
  if (shared_area == nullptr) return false;

  std::string dir_save = PathProperty::get_file_directory(path_save);

  File f_dir(dir_save);
  if (!stg_directory(f_dir)) return false;

  RecordBuffer record;
  if (!shared_area->write_record(record)) return false;
  bool res = record.write_to_file(path_save, "RecordBufferFile", false);

  return res;
}

auto StgControlScript::Func_LoadCommonDataAreaA2(LoadCommonDataAreaA2Args const& params) -> bool {
  auto& [area_name, path_save] = params;
  if (!system_controller_) return {};
  if (profile_.semantics.typed_int64) return common_file(area_name, path_save, false);

  std::string              area                = common_key(script::to_script_text(area_name));
  ScriptCommonDataManager* common_data_manager = get_common_data_manager();
  if (common_data_manager == nullptr) return {};

  RecordBuffer record;
  bool         res = record.read_from_file(path_save);
  if (!res) return false;

  std::shared_ptr<ScriptCommonData> shared_area = std::make_unique<ScriptCommonData>();
  if (shared_area == nullptr) return {};
  if (!shared_area->read_record(record)) return false;
  common_data_manager->set_data(area, shared_area);

  return true;
}

auto StgControlScript::Func_AddVirtualKey(AddVirtualKeyArgs params) -> void {
  auto& [id, key, gamepad_button] = params;
  if (!stg_input()) return;
  EDirectInput* input     = stg_input();
  int           pad_index = input->get_pad_index();

  std::shared_ptr<VirtualKey> vkey = stg_make<VirtualKey>(key, pad_index, gamepad_button);
  if (vkey == nullptr) return;
  input->add_key_map(id, vkey);
}

auto StgControlScript::Func_AddReplayTargetVirtualKey(int id) -> void {
  if (!system_controller_) return;
  std::shared_ptr<StgSystemInformation> info_system = system_controller_->get_system_information();
  if (info_system == nullptr) return;
  StgStageController* stage_controller = system_controller_->get_stage_controller();

  info_system->add_replay_target_key(id);
  if (stage_controller != nullptr) {
    auto key_replay_manager = stage_controller->get_key_replay_manager();
    if (key_replay_manager != nullptr) key_replay_manager->add_target(id);
  }
}

auto StgControlScript::Func_SetSkipModeKey(int id) -> void {
  if (!stg_fps()) return;
  EFpsController* fps_controller = stg_fps();
  fps_controller->set_fast_mode_key(id);
}

auto StgControlScript::Func_GetScore() -> double {
  if (!system_controller_) return {};
  StgStageController* stage_controller = system_controller_->get_stage_controller();
  if (stage_controller == nullptr) return 0.0;

  auto info = stage_controller->get_stage_information();
  return info == nullptr ? 0. : static_cast<double>(info->get_score());
}

auto StgControlScript::Func_AddScore(double inc) -> void {
  if (!system_controller_) return;
  StgStageController* stage_controller = system_controller_->get_stage_controller();
  if (stage_controller == nullptr) return;

  auto info = stage_controller->get_stage_information();
  if (info != nullptr) info->add_score(bounded_increment({info->get_score(), inc}));
}

auto StgControlScript::Func_GetGraze() -> double {
  if (!system_controller_) return {};
  StgStageController* stage_controller = system_controller_->get_stage_controller();
  if (stage_controller == nullptr) return 0.0;

  auto info = stage_controller->get_stage_information();
  return info == nullptr ? 0. : static_cast<double>(info->get_graze());
}

auto StgControlScript::Func_AddGraze(double inc) -> void {
  if (!system_controller_) return;
  StgStageController* stage_controller = system_controller_->get_stage_controller();
  if (stage_controller == nullptr) return;

  auto info = stage_controller->get_stage_information();
  if (info != nullptr) info->add_graze(bounded_increment({info->get_graze(), inc}));
}

auto StgControlScript::Func_GetPoint() -> double {
  if (!system_controller_) return {};
  StgStageController* stage_controller = system_controller_->get_stage_controller();
  if (stage_controller == nullptr) return 0.0;

  auto info = stage_controller->get_stage_information();
  return info == nullptr ? 0. : static_cast<double>(info->get_point());
}

auto StgControlScript::Func_AddPoint(double inc) -> void {
  if (!system_controller_) return;
  StgStageController* stage_controller = system_controller_->get_stage_controller();
  if (stage_controller == nullptr) return;

  auto info = stage_controller->get_stage_information();
  if (info != nullptr) info->increase_points(bounded_increment({info->get_point(), inc}));
}

auto StgControlScript::Func_IsReplay() -> bool {
  if (!system_controller_) return {};
  StgStageController* stage_controller = system_controller_->get_stage_controller();
  if (stage_controller == nullptr) return false;

  auto const stage_info = stage_controller->get_stage_information();
  if (stage_info == nullptr) return {};
  bool res = stage_info->is_replay();
  return res;
}

auto StgControlScript::Func_AddArchiveFile(ScriptValue const& path) -> bool {
  if (!stg_files(*this)) return {};
  auto* files = stg_files(*this);
  auto  epoch = files->mount_epoch();
  if (archive_epoch_ == epoch && archive_key_.shares(path)) return true;
  auto raw = io::utf8_path(path.as_string());
  if (!files->is_archive_mounted(raw) && !files->add_archive_file(raw, &epoch)) return false;
  archive_key_   = path;
  archive_epoch_ = epoch;
  return true;
}

auto StgControlScript::AddArchiveFile(std::string const& path, std::int64_t offset) -> bool {
  if (offset < 0) return false;
  auto& host{context().control};
  if (host.mount_at) return (*host.mount_at)(path, static_cast<std::uint64_t>(offset));
  return offset == 0 && (context().is_archive_mounted(path) || context().add_archive_file(path));
}

auto StgControlScript::GetArchiveFilePathList(std::string const& path, bool full) -> std::vector<std::string> {
  auto& paths{context().control.archive_paths};
  return paths ? (*paths)(path, full) : std::vector<std::string>{};
}

auto StgControlScript::GetConfigVirtualKeyMapping(int key) -> ScriptValue {
  auto& map{context().control.key_mapping};
  auto const binding{map ? (*map)(key) : KeyMapping{}};
  std::vector pair{ScriptValue::integer(binding.key), ScriptValue::integer(binding.button)};
  return create_value_array_value(pair);
}

auto StgControlScript::GetConfigWindowSizeList() -> ScriptValue {
  auto* types{get_default_script_type_manager()};
  auto* array{types->get_array_type(types->get_array_type(types->get_int_type()))};
  auto result{ScriptValue::from_cell(script::Value::sequence(array))};
  if (auto& sizes{context().control.window_sizes}; sizes)
    for (auto size: (*sizes)()) {
      std::vector pair{ScriptValue::integer(size.width), ScriptValue::integer(size.height)};
      result.append(array, create_value_array_value(pair));
    }
  return result;
}

auto StgControlScript::GetCurrentRenderFps() -> double {
  auto& fps{context().control.render_fps};
  return fps ? (*fps)() : context().get_current_fps();
}

auto StgControlScript::GetCurrentUpdateFps() -> double {
  return context().get_current_work_fps();
}

auto StgControlScript::SaveSnapShotA3(std::string const& path, int left, int top, int right, int bottom, int format) -> bool {
  auto const clamped = std::ranges::clamp(format, 0, 5);
  if (auto& save{context().control.snapshot}; save) return (*save)(path, {left, top, right, bottom}, clamped);
  if (!system_controller_ || !ports_.services.graphics || !ports_.graphics || !stg_textures() || !ports_.graphics->rendering())
    return false;
  auto* texture_manager = stg_textures();
  auto* graphics        = static_cast<DirectGraphics*>(ports_.graphics);
  auto  texture         = texture_manager->get_texture(TextureManager::TARGET_TRANSITION);
  if (!texture) return false;
  int max_priority = 100;
  if (auto* stage = system_controller_->get_stage_controller()) {
    if (auto manager = stage->get_main_object_manager())
      max_priority = std::ranges::max(0, static_cast<int>(manager->get_render_bucket_capacity()) - 1);
  } else if (auto* package = system_controller_->get_package_controller()) {
    if (auto manager = package->get_main_object_manager())
      max_priority = std::ranges::max(0, static_cast<int>(manager->get_render_bucket_capacity()) - 1);
  }
  graphics->with_render_target(texture, [&] {
    graphics->begin_scene(true);
    system_controller_->render_script_object(0, max_priority);
    graphics->end_scene();
  });
  File f_dir(PathProperty::get_file_directory(path));
  if (!stg_directory(f_dir)) return false;
  RECT rect{left, top, right, bottom};
  ports_.graphics->save_surface(texture.get(), path, &rect);
  return true;
}

auto StgControlScript::SetEnableUnfocusedProcessing(bool enable) -> void {
  auto& host{context().control};
  host.process_unfocused = enable;
  if (host.set_unfocused) (*host.set_unfocused)(enable);
}

auto StgControlScript::SetWindowTitle(std::string const& title) -> void {
  if (auto& set{context().control.set_title}; set) (*set)(title);
}

auto StgControlScript::GetConfigWindowSizeIndex() -> int {
  auto& read{context().control.size_index};
  return read ? (*read)() : -1;
}

auto StgControlScript::GetConfigWindowTitle() -> std::string {
  auto& read{context().control.default_title};
  return read ? (*read)() : std::string{};
}

auto StgControlScript::GetLastFrameUpdateSpeed() -> std::int64_t {
  auto& read{context().control.update_time};
  return read ? (*read)() : 0;
}

auto StgControlScript::GetLastFrameRenderSpeed() -> std::int64_t {
  auto& read{context().control.render_time};
  return read ? (*read)() : 0;
}

auto StgControlScript::IsWindowFocused() -> bool {
  auto& read{context().control.focused};
  return read ? (*read)() : true;
}

auto StgControlScript::IsEngineFastMode() -> bool {
  auto& read{context().control.fast_mode};
  return read ? (*read)() : false;
}

auto StgControlScript::SetGraze(std::int64_t amount) -> void {
  if (auto* stage{system_controller_ ? system_controller_->get_stage_controller() : nullptr})
    if (auto info{stage->get_stage_information()}) info->set_graze(amount);
}

auto StgControlScript::SetScore(std::int64_t amount) -> void {
  if (auto* stage{system_controller_ ? system_controller_->get_stage_controller() : nullptr})
    if (auto info{stage->get_stage_information()}) info->set_score(amount);
}

auto StgControlScript::SetPoint(std::int64_t amount) -> void {
  if (auto* stage{system_controller_ ? system_controller_->get_stage_controller() : nullptr})
    if (auto info{stage->get_stage_information()}) info->set_point(amount);
}

auto StgControlScript::RenderToTextureA2(std::string const& name, int first, int last, bool clear) -> void {
  if (auto& render{context().control.render_range}; render) {
    (*render)(name, first, last, clear);
    return;
  }
  if (!system_controller_ || !ports_.services.graphics || !ports_.graphics || !stg_textures() || !ports_.graphics->rendering())
    return;
  auto*                    texture_manager = stg_textures();
  auto*                    graphics        = static_cast<DirectGraphics*>(ports_.graphics);
  std::shared_ptr<Texture> texture         = find_texture(name);
  if (!texture) texture = texture_manager->get_texture(name);
  if (!texture && texture_manager->is_data_exists(name)) {
    texture = stg_make<Texture>();
    if (!texture || !texture->create_target_texture(name)) return;
  }
  if (!texture) return;
  graphics->with_render_target(texture, [&] {
    graphics->set_allow_render_target_change(true);
    graphics->begin_scene(clear);
    system_controller_->render_script_object(first, last);
    graphics->end_scene();
  });
}

auto StgControlScript::RenderToTextureB2(std::string const& name, int id, bool clear) -> void {
  if (auto& render{context().control.render_object}; render) {
    (*render)(name, id, clear);
    return;
  }
  if (!ports_.services.graphics || !ports_.graphics || !stg_textures() || !ports_.graphics->rendering()) return;
  auto*                 texture_manager = stg_textures();
  auto*                 raw             = get_object_pointer(id);
  DxScriptRenderObject* obj             = raw ? raw->render_part() : nullptr;
  if (!obj && !object_table().is_sprite_slot(id)) return;
  auto*                    graphics = static_cast<DirectGraphics*>(ports_.graphics);
  std::shared_ptr<Texture> texture  = find_texture(name);
  if (!texture) texture = texture_manager->get_texture(name);
  if (!texture && texture_manager->is_data_exists(name)) {
    texture = stg_make<Texture>();
    if (!texture || !texture->create_target_texture(name)) return;
  }
  if (!texture) return;
  graphics->with_render_target(texture, [&] {
    graphics->set_allow_render_target_change(true);
    graphics->begin_scene(clear);
    if (obj) obj->render_frame();
    else object_table().draw_sprite(static_cast<unsigned>(id));
    graphics->end_scene();
  });
}

auto StgControlScript::Func_GetCurrentFps() -> double {
  return typed_script() ? GetCurrentRenderFps() : GetCurrentUpdateFps();
}

auto StgControlScript::Func_GetStageTime() -> ScriptValue {
  auto* controller{system_controller_ ? system_controller_->get_stage_controller() : nullptr};
  auto info{controller ? controller->get_stage_information() : nullptr};
  auto const start{info ? info->get_stage_start_time() : 0};
  auto const now{context().elapsed_clock()};
  auto const elapsed{start > 0 && now >= start ? now - start : 0};
  return typed_script() ? ScriptValue::integer(elapsed) : create_real_value(static_cast<double>(elapsed));
}

auto StgControlScript::Func_GetStageTimeF() -> double {
  if (!system_controller_) return {};
  StgStageController* stage_controller = system_controller_->get_stage_controller();
  if (stage_controller == nullptr) return 0.0;

  auto const& info_stage = stage_controller->get_stage_information();
  if (info_stage == nullptr) return {};
  double res = info_stage->get_current_frame();
  return res;
}

auto StgControlScript::Func_GetPackageTime() -> ScriptValue {
  auto* controller{system_controller_ ? system_controller_->get_package_controller() : nullptr};
  auto info{controller ? controller->get_package_information() : nullptr};
  auto const start{info ? info->get_package_start_time() : 0};
  auto const now{context().elapsed_clock()};
  auto const elapsed{start > 0 && now >= start ? now - start : 0};
  return typed_script() ? ScriptValue::integer(elapsed) : create_real_value(static_cast<double>(elapsed));
}

auto StgControlScript::Func_GetStgFrameLeft() -> double {
  if (!system_controller_) return {};
  StgStageController* stage_controller = system_controller_->get_stage_controller();

  double res = 0;
  if (stage_controller != nullptr) {
    auto const stage_info = stage_controller->get_stage_information();
    if (stage_info == nullptr) return {};
    RECT rect = stage_info->get_stg_frame_rect();
    res       = rect.left;
  }
  return res;
}

auto StgControlScript::Func_GetStgFrameTop() -> double {
  if (!system_controller_) return {};
  StgStageController* stage_controller = system_controller_->get_stage_controller();

  double res = 0;
  if (stage_controller != nullptr) {
    auto const stage_info = stage_controller->get_stage_information();
    if (stage_info == nullptr) return {};
    RECT rect = stage_info->get_stg_frame_rect();
    res       = rect.top;
  }
  return res;
}

auto StgControlScript::Func_GetStgFrameWidth() -> double {
  if (!system_controller_) return {};
  StgStageController* stage_controller = system_controller_->get_stage_controller();

  double res = 0;
  if (stage_controller != nullptr) {
    auto const stage_info = stage_controller->get_stage_information();
    if (stage_info == nullptr) return {};
    RECT rect = stage_info->get_stg_frame_rect();
    res       = rect.right - rect.left;
  }
  return res;
}

auto StgControlScript::Func_GetStgFrameHeight() -> double {
  if (!system_controller_) return {};
  StgStageController* stage_controller = system_controller_->get_stage_controller();

  double res = 0;
  if (stage_controller != nullptr) {
    auto const stage_info = stage_controller->get_stage_information();
    if (stage_info == nullptr) return {};
    RECT rect = stage_info->get_stg_frame_rect();
    res       = rect.bottom - rect.top;
  }
  return res;
}

auto StgControlScript::Func_GetMainPackageScriptPath() -> std::string {
  if (!system_controller_) return {};
  StgPackageController* package_controller = system_controller_->get_package_controller();

  std::string path;
  if (package_controller != nullptr) {
    auto const package_info = package_controller->get_package_information();
    if (package_info == nullptr) return {};
    std::shared_ptr<ScriptInformation> info_script = package_info->get_main_script_information();
    if (info_script == nullptr) return {};
    path = info_script->get_script_path();
  }

  return path;
}

auto StgControlScript::Func_GetScriptPathList(GetScriptPathListArgs params) -> std::vector<std::string> {
  auto& [dir, type_script] = params;
  std::vector<std::string> list_res;
  dir = PathProperty::get_file_directory(dir);

  std::vector<std::string> list_file = File::get_file_path_list(dir);
  for (int i_file = 0; std::cmp_less(i_file, list_file.size()); i_file++) {
    std::string path = list_file[i_file];

    std::string ext = PathProperty::get_file_extension(path);
    if (ScriptInformation::is_exclude_extension(ext)) continue;

    path = PathProperty::get_unique(path);
    std::shared_ptr<ScriptInformation> info_script =
      ScriptInformation::create_script_information(client_ports(), path, true);
    if (info_script == nullptr) continue;
    if (type_script != TYPE_SCRIPT_ALL && type_script != info_script->type_code()) continue;

    map_script_info_[path] = info_script;
    list_res.push_back(path);
  }

  return list_res;
}

auto StgControlScript::Func_GetScriptInfoA1(GetScriptInfoA1Args const& params) -> ScriptValue {
  auto& [path, type]                             = params;
  std::shared_ptr<ScriptInformation> info_script = nullptr;
  if (map_script_info_.find(path) != map_script_info_.end()) info_script = map_script_info_[path];
  else {
    info_script            = ScriptInformation::create_script_information(client_ports(), path, true);
    map_script_info_[path] = info_script;
  }
  if (info_script == nullptr) {
    report_script_error(script::to_script_text(ErrorUtility::get_file_not_found_error_message(path)));
    return {};
  }

  ScriptValue res;
  switch (type) {
  case INFO_SCRIPT_TYPE       : res = create_real_value(info_script->type_code()); break;
  case INFO_SCRIPT_PATH       : res = create_string_value(script::to_script_text(info_script->get_script_path())); break;
  case INFO_SCRIPT_ID         : res = create_string_value(script::to_script_text(info_script->id_value())); break;
  case INFO_SCRIPT_TITLE      : res = create_string_value(script::to_script_text(info_script->get_title())); break;
  case INFO_SCRIPT_TEXT       : res = create_string_value(script::to_script_text(info_script->get_text())); break;
  case INFO_SCRIPT_IMAGE      : res = create_string_value(script::to_script_text(info_script->get_image_path())); break;
  case INFO_SCRIPT_REPLAY_NAME: res = create_string_value(script::to_script_text(info_script->get_replay_name())); break;
  default                     : break;
  }

  return res;
}

auto StgControlScript::Func_ClearInvalidRenderPriority() -> void {
  if (!system_controller_) return;
  StgSystemController* system_controller = system_controller_;
  if (system_controller == nullptr) return;
  std::shared_ptr<StgSystemInformation> info_system = system_controller->get_system_information();
  if (info_system == nullptr) return;
  info_system->set_invalid_render_priority(-1, -1);
}

auto StgControlScript::Func_SetInvalidRenderPriorityA1(SetInvalidRenderPriorityA1Args params) -> void {
  auto& [pri_min, pri_max] = params;
  if (!system_controller_) return;
  StgSystemController* system_controller = system_controller_;
  if (system_controller == nullptr) return;
  std::shared_ptr<StgSystemInformation> info_system = system_controller->get_system_information();
  if (info_system == nullptr) return;

  info_system->set_invalid_render_priority(pri_min, pri_max);
}

auto StgControlScript::Func_GetReservedRenderTargetName(int index) -> std::string {
  if (!stg_textures()) return {};
  ETextureManager* texture_manager = stg_textures();
  std::string     name            = texture_manager->get_reserved_render_target_name(index);

  return name;
}

auto StgControlScript::Func_RenderToTextureA1(RenderToTextureA1Args const& params) -> void {
  auto& [name, pri_min, pri_max, clear_target] = params;
  if (!system_controller_) return;
  if (!ports_.services.graphics || !ports_.graphics) return;
  if (!stg_textures()) return;
  if (!ports_.graphics->rendering()) return;
  ETextureManager*     texture_manager   = stg_textures();
  StgSystemController* system_controller = system_controller_;
  if (system_controller == nullptr) return;

  DirectGraphics*          graphics = static_cast<DirectGraphics*>(ports_.graphics);
  std::shared_ptr<Texture> texture  = find_texture(name);
  if (texture == nullptr) texture = texture_manager->get_texture(name);
  if (texture == nullptr && texture_manager->is_data_exists(name)) {
    texture = stg_make<Texture>();
    if (texture == nullptr) return;
    if (!texture->create_target_texture(name)) return;
  }
  if (texture == nullptr) return;

  graphics->with_render_target(texture, [&] {
    graphics->set_allow_render_target_change(false);
    graphics->begin_scene(clear_target);

    system_controller->render_script_object(pri_min, pri_max);

    graphics->end_scene();
  });
}

auto StgControlScript::Func_RenderToTextureB1(RenderToTextureB1Args const& params) -> void {
  auto& [name, id, clear_target] = params;
  if (!ports_.services.graphics || !ports_.graphics) return;
  if (!stg_textures()) return;
  if (!ports_.graphics->rendering()) return;
  ETextureManager* texture_manager = stg_textures();

  auto*                 raw = get_object_pointer(id);
  DxScriptRenderObject* obj = raw ? raw->render_part() : nullptr;
  if (obj == nullptr && !object_table().is_sprite_slot(id)) return;

  DirectGraphics*          graphics = static_cast<DirectGraphics*>(ports_.graphics);
  std::shared_ptr<Texture> texture  = find_texture(name);
  if (texture == nullptr) texture = texture_manager->get_texture(name);

  if (texture == nullptr && texture_manager->is_data_exists(name)) {
    texture = stg_make<Texture>();
    if (texture == nullptr) return;
    if (!texture->create_target_texture(name)) return;
  }
  if (texture == nullptr) return;

  graphics->with_render_target(texture, [&] {
    graphics->set_allow_render_target_change(false);
    graphics->begin_scene(clear_target);

    if (obj) obj->render_frame();
    else object_table().draw_sprite(static_cast<unsigned>(id));

    graphics->end_scene();
  });
}

auto StgControlScript::Func_SaveSnapShotA1(std::string const& path) -> ScriptValue {
  if (typed_script()) return create_boolean_value(SaveSnapShotA3(path, 0, 0, context().get_screen_width(), context().get_screen_height(), 0));
  if (!system_controller_) return {};
  if (!ports_.services.graphics || !ports_.graphics) return {};
  if (!stg_textures()) return {};
  if (!ports_.graphics->rendering()) return {};
  ETextureManager*     texture_manager   = stg_textures();
  StgSystemController* system_controller = system_controller_;
  if (system_controller == nullptr) return {};

  DirectGraphics*          graphics = static_cast<DirectGraphics*>(ports_.graphics);
  std::shared_ptr<Texture> texture  = texture_manager->get_texture(TextureManager::TARGET_TRANSITION);
  if (texture == nullptr) return {};

  int max_priority = 100;
  if (auto* stage = system_controller->get_stage_controller()) {
    if (auto manager = stage->get_main_object_manager())
      max_priority = std::ranges::max(0, static_cast<int>(manager->get_render_bucket_capacity()) - 1);
  } else if (auto* package = system_controller->get_package_controller()) {
    if (auto manager = package->get_main_object_manager())
      max_priority = std::ranges::max(0, static_cast<int>(manager->get_render_bucket_capacity()) - 1);
  }
  graphics->set_render_target(texture);
  graphics->begin_scene(true);
  system_controller->render_script_object(0, max_priority);
  graphics->end_scene();
  graphics->set_render_target(nullptr);

  std::string dir = PathProperty::get_file_directory(path);
  File         f_dir(dir);
  if (!stg_directory(f_dir)) return {};

  RECT rect = {0, 0, graphics->get_screen_width(), graphics->get_screen_height()};
  ports_.graphics->save_surface(texture.get(), path, &rect);
  return {};
}

auto StgControlScript::Func_SaveSnapShotA2(SaveSnapShotA2Args const& params) -> ScriptValue {
  auto& [path, rc_left, rc_top, rc_right, rc_bottom] = params;
  if (typed_script()) return create_boolean_value(SaveSnapShotA3(path, rc_left, rc_top, rc_right, rc_bottom, 0));
  if (!system_controller_) return {};
  if (!ports_.services.graphics || !ports_.graphics) return {};
  if (!stg_textures()) return {};
  if (!ports_.graphics->rendering()) return {};
  ETextureManager*     texture_manager   = stg_textures();
  StgSystemController* system_controller = system_controller_;
  if (system_controller == nullptr) return {};

  DirectGraphics*          graphics = static_cast<DirectGraphics*>(ports_.graphics);
  std::shared_ptr<Texture> texture  = texture_manager->get_texture(TextureManager::TARGET_TRANSITION);
  if (texture == nullptr) return {};

  int max_priority = 100;
  if (auto* stage = system_controller->get_stage_controller()) {
    if (auto manager = stage->get_main_object_manager())
      max_priority = std::ranges::max(0, static_cast<int>(manager->get_render_bucket_capacity()) - 1);
  } else if (auto* package = system_controller->get_package_controller()) {
    if (auto manager = package->get_main_object_manager())
      max_priority = std::ranges::max(0, static_cast<int>(manager->get_render_bucket_capacity()) - 1);
  }
  graphics->set_render_target(texture);
  graphics->begin_scene(true);
  system_controller->render_script_object(0, max_priority);
  graphics->end_scene();
  graphics->set_render_target(nullptr);

  std::string dir = PathProperty::get_file_directory(path);
  File         f_dir(dir);
  if (!stg_directory(f_dir)) return {};

  RECT rect = {rc_left, rc_top, rc_right, rc_bottom};
  ports_.graphics->save_surface(texture.get(), path, &rect);
  return {};
}

auto StgControlScript::Func_GetPlayerID() -> std::string {
  if (!system_controller_) return {};
  StgStageController* stage_controller = system_controller_->get_stage_controller();
  if (stage_controller == nullptr) return std::string();

  auto const stage_info = stage_controller->get_stage_information();
  if (stage_info == nullptr) return {};
  auto const player_info = stage_info->get_player_script_information();
  if (player_info == nullptr) return {};
  std::string id = player_info->id_value();
  return id;
}

auto StgControlScript::Func_GetPlayerReplayName() -> std::string {
  if (!system_controller_) return {};
  StgStageController* stage_controller = system_controller_->get_stage_controller();
  if (stage_controller == nullptr) return std::string();

  auto const stage_info = stage_controller->get_stage_information();
  if (stage_info == nullptr) return {};
  auto const player_info = stage_info->get_player_script_information();
  if (player_info == nullptr) return {};
  std::string replay_label = player_info->get_replay_name();
  return replay_label;
}

auto StgControlScript::Func_SetPauseScriptPath(std::string path) -> void {
  if (!system_controller_) return;
  if (auto const& info = system_controller_->get_system_information()) info->set_pause_script_path(std::move(path));
}

auto StgControlScript::Func_SetEndSceneScriptPath(std::string path) -> void {
  if (!system_controller_) return;
  if (auto const& info = system_controller_->get_system_information()) info->set_end_scene_script_path(std::move(path));
}

auto StgControlScript::Func_SetReplaySaveSceneScriptPath(std::string path) -> void {
  if (!system_controller_) return;
  if (auto const& info = system_controller_->get_system_information())
    info->set_replay_save_scene_script_path(std::move(path));
}

auto StgControlScript::Func_GetLoadFreePlayerScriptList() -> double {
  if (!system_controller_) return {};
  StgControlScriptInformation* info_control_script = system_controller_->get_control_script_information();
  if (info_control_script == nullptr) return {};

  info_control_script->load_free_player_list();
  return static_cast<double>(info_control_script->get_free_player_list().size());
}

auto StgControlScript::Func_GetFreePlayerScriptCount() -> double {
  if (!system_controller_) return {};
  StgControlScriptInformation* info_control_script = system_controller_->get_control_script_information();
  if (info_control_script == nullptr) return {};
  return static_cast<double>(info_control_script->get_free_player_list().size());
}

auto StgControlScript::Func_GetFreePlayerScriptInfo(GetFreePlayerScriptInfoArgs params) -> ScriptValue {
  auto& [index, type] = params;
  if (!system_controller_) return {};
  StgControlScriptInformation* info_control_script = system_controller_->get_control_script_information();
  if (info_control_script == nullptr) return {};
  auto const& list_free_player = info_control_script->get_free_player_list();

  if (index < 0 || std::cmp_greater_equal(index, list_free_player.size())) {
    report_script_error(script::to_script_text(ErrorUtility::error_message_text(ErrorUtility::ERROR_OUTOFRANGE_INDEX)));
    return {};
  }

  auto const& info_player = list_free_player[index];
  if (info_player == nullptr) return {};
  ScriptValue res;
  switch (type) {
  case INFO_SCRIPT_PATH       : res = create_string_value(script::to_script_text(info_player->get_script_path())); break;
  case INFO_SCRIPT_ID         : res = create_string_value(script::to_script_text(info_player->id_value())); break;
  case INFO_SCRIPT_TITLE      : res = create_string_value(script::to_script_text(info_player->get_title())); break;
  case INFO_SCRIPT_TEXT       : res = create_string_value(script::to_script_text(info_player->get_text())); break;
  case INFO_SCRIPT_IMAGE      : res = create_string_value(script::to_script_text(info_player->get_image_path())); break;
  case INFO_SCRIPT_REPLAY_NAME: res = create_string_value(script::to_script_text(info_player->get_replay_name())); break;
  default                     : break;
  }
  return res;
}

auto StgControlScript::Func_LoadReplayList() -> void {
  if (!system_controller_) return;
  StgControlScriptInformation* info_control_script = system_controller_->get_control_script_information();
  if (info_control_script == nullptr) return;
  std::shared_ptr<StgSystemInformation> info_system = system_controller_->get_system_information();
  if (info_system == nullptr) return;

  auto const main_info = info_system->get_main_script_information();
  if (main_info == nullptr) return;
  std::string path_main_script = main_info->get_script_path();
  info_control_script->load_replay_information(path_main_script);
}

auto StgControlScript::Func_GetValidReplayIndices() -> std::vector<double> {
  if (!system_controller_) return {};
  StgControlScriptInformation* info_control_script = system_controller_->get_control_script_information();
  if (info_control_script == nullptr) return {};
  ReplayInformationManager* replay_info_manager = info_control_script->get_replay_information_manager();
  if (replay_info_manager == nullptr) return {};

  std::vector<int> list_valid_indices = replay_info_manager->get_index_list();
  auto             list               = list_valid_indices | std::ranges::to<std::vector<double>>();
  return list;
}

auto StgControlScript::Func_IsValidReplayIndex(int index) -> bool {
  if (!system_controller_) return {};
  StgControlScriptInformation* info_control_script = system_controller_->get_control_script_information();
  if (info_control_script == nullptr) return {};
  ReplayInformationManager* replay_info_manager = info_control_script->get_replay_information_manager();
  if (replay_info_manager == nullptr) return {};

  bool res = replay_info_manager->get_information(index) != nullptr;
  return res;
}

auto StgControlScript::Func_GetReplayInfo(GetReplayInfoArgs params) -> ScriptValue {
  auto& [index, type] = params;
  if (!system_controller_) return {};
  StgControlScriptInformation* info_control_script = system_controller_->get_control_script_information();
  if (info_control_script == nullptr) return {};
  ReplayInformationManager* replay_info_manager = info_control_script->get_replay_information_manager();
  if (replay_info_manager == nullptr) return {};
  std::shared_ptr<StgSystemInformation> info_system = system_controller_->get_system_information();
  if (info_system == nullptr) return {};

  std::shared_ptr<ReplayInformation> replay_info;
  if (index == ReplayInformation::INDEX_ACTIVE) replay_info = info_system->get_active_replay_information();
  else replay_info = replay_info_manager->get_information(index);

  if (replay_info == nullptr) {
    report_script_error(script::to_script_text(ErrorUtility::error_message_text(ErrorUtility::ERROR_OUTOFRANGE_INDEX)));
    return {};
  }

  ScriptValue res;
  switch (type) {
  case REPLAY_FILE_PATH       : res = create_string_value(script::to_script_text(replay_info->get_path())); break;
  case REPLAY_DATE_TIME       : res = create_string_value(script::to_script_text(replay_info->get_date_as_string())); break;
  case REPLAY_USER_NAME       : res = create_string_value(script::to_script_text(stg_username(*replay_info))); break;
  case REPLAY_TOTAL_SCORE     : res = create_real_value(static_cast<double>(replay_info->get_total_score())); break;
  case REPLAY_FPS_AVERAGE     : res = create_real_value(replay_info->get_average_fps()); break;
  case REPLAY_PLAYER_NAME     : res = create_string_value(script::to_script_text(replay_info->get_player_script_replay_name())); break;
  case REPLAY_STAGE_INDEX_LIST: {
    std::vector<int>    list_stage_i = replay_info->get_stage_index_list();
    std::vector<double> list_stage_d;
    for (int i_stage = 0; std::cmp_less(i_stage, list_stage_i.size()); i_stage++) {
      double stage = list_stage_i[i_stage];
      list_stage_d.push_back(stage);
    }
    res = create_real_array_value(list_stage_d);
    break;
  }
  case REPLAY_STAGE_START_SCORE_LIST: {
    std::vector<int>    list_stage = replay_info->get_stage_index_list();
    std::vector<double> list_score_d;
    for (int i_stage = 0; std::cmp_less(i_stage, list_stage.size()); i_stage++) {
      int                                           stage = list_stage[i_stage];
      std::shared_ptr<ReplayInformation::StageData> data  = replay_info->get_stage_data(stage);

      double score = static_cast<double>(data->get_start_score());
      list_score_d.push_back(score);
    }
    res = create_real_array_value(list_score_d);
    break;
  }
  case REPLAY_STAGE_LAST_SCORE_LIST: {
    std::vector<int>    list_stage = replay_info->get_stage_index_list();
    std::vector<double> list_score_d;
    for (int i_stage = 0; std::cmp_less(i_stage, list_stage.size()); i_stage++) {
      int                                           stage = list_stage[i_stage];
      std::shared_ptr<ReplayInformation::StageData> data  = replay_info->get_stage_data(stage);

      double score = static_cast<double>(data->get_last_score());
      list_score_d.push_back(score);
    }
    res = create_real_array_value(list_score_d);
    break;
  }
  case REPLAY_COMMENT: res = create_string_value(script::to_script_text(replay_info->get_comment())); break;
  default            : break;
  }
  return res;
}

auto StgControlScript::Func_SetReplayInfo(SetReplayInfoArgs params) -> void {
  auto& [type, data] = params;
  if (!system_controller_) return;
  StgControlScriptInformation* info_control_script = system_controller_->get_control_script_information();
  if (info_control_script == nullptr) return;
  std::shared_ptr<StgSystemInformation> info_system = system_controller_->get_system_information();
  if (info_system == nullptr) return;
  std::shared_ptr<ReplayInformation> replay_info = info_system->get_active_replay_information();
  if (replay_info == nullptr) return report_script_error(L"save target replay not found");

  switch (type) {
  case REPLAY_COMMENT: replay_info->set_comment(text::to_utf8(data.as_string()).value_or("")); break;
  default            : break;
  }
}

auto StgControlScript::Func_GetReplayUserData(GetReplayUserDataArgs const& params) -> ScriptValue {
  auto& [index, field] = params;
  if (!system_controller_) return {};
  StgControlScriptInformation* info_control_script = system_controller_->get_control_script_information();
  if (info_control_script == nullptr) return {};
  ReplayInformationManager* replay_info_manager = info_control_script->get_replay_information_manager();
  if (replay_info_manager == nullptr) return {};
  std::shared_ptr<StgSystemInformation> info_system = system_controller_->get_system_information();
  if (info_system == nullptr) return {};

  std::string key = common_key(script::to_script_text(field));

  std::shared_ptr<ReplayInformation> replay_info;
  if (index == ReplayInformation::INDEX_ACTIVE) replay_info = info_system->get_active_replay_information();
  else replay_info = replay_info_manager->get_information(index);

  if (replay_info == nullptr) {
    report_script_error(script::to_script_text(ErrorUtility::error_message_text(ErrorUtility::ERROR_OUTOFRANGE_INDEX)));
    return {};
  }

  ScriptValue res = replay_info->get_user_data(key);
  return res;
}

auto StgControlScript::Func_SetReplayUserData(SetReplayUserDataArgs const& params) -> void {
  auto& [key_arg, data] = params;
  if (!system_controller_) return;
  StgControlScriptInformation* info_control_script = system_controller_->get_control_script_information();
  if (info_control_script == nullptr) return;
  std::shared_ptr<StgSystemInformation> info_system = system_controller_->get_system_information();
  if (info_system == nullptr) return;
  std::shared_ptr<ReplayInformation> replay_info = info_system->get_active_replay_information();
  if (replay_info == nullptr) return report_script_error(L"save target replay not found");

  std::string key = common_key(script::to_script_text(key_arg));
  auto const& val = data;
  replay_info->set_user_data(key, val);
}

auto StgControlScript::Func_IsReplayUserDataExists(IsReplayUserDataExistsArgs const& params) -> bool {
  auto& [index, field] = params;
  if (!system_controller_) return {};
  StgControlScriptInformation* info_control_script = system_controller_->get_control_script_information();
  if (info_control_script == nullptr) return {};
  ReplayInformationManager* replay_info_manager = info_control_script->get_replay_information_manager();
  if (replay_info_manager == nullptr) return {};
  std::shared_ptr<StgSystemInformation> info_system = system_controller_->get_system_information();
  if (info_system == nullptr) return {};

  std::string key = common_key(script::to_script_text(field));

  std::shared_ptr<ReplayInformation> replay_info;
  if (index == ReplayInformation::INDEX_ACTIVE) replay_info = info_system->get_active_replay_information();
  else replay_info = replay_info_manager->get_information(index);

  if (replay_info == nullptr) {
    report_script_error(script::to_script_text(ErrorUtility::error_message_text(ErrorUtility::ERROR_OUTOFRANGE_INDEX)));
    return {};
  }

  bool res = replay_info->is_user_data_exists(key);
  return res;
}

auto StgControlScript::Func_SaveReplay(SaveReplayArgs const& params) -> bool {
  auto& [index, replay_user] = params;
  if (!system_controller_) return {};
  std::shared_ptr<StgSystemInformation> info_system = system_controller_->get_system_information();
  if (info_system == nullptr) return {};
  std::shared_ptr<ScriptInformation> info_main = info_system->get_main_script_information();
  if (info_main == nullptr) return false;

  std::shared_ptr<ReplayInformation> replay_info_active = info_system->get_active_replay_information();
  if (replay_info_active == nullptr) {
    report_script_error(L"replay information not found");
    return {};
  }

  if (index <= 0) {
    report_script_error(L"replay index error");
    return {};
  }

  replay_info_active->set_user_name(replay_user);

  bool res = replay_info_active->save_to_file(info_main->get_script_path(), index);
  if (!res)
    ELogger::write_error(
      "SaveReplay failed: "
      + PathProperty::reduce_module_directory(info_main->get_script_path())
      + " slot "
      + std::to_string(index)
    );
  return res;
}
}  // namespace engine::stg::game
